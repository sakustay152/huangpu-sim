// 功能导读  比较同一商品在不同地点和不同日期的报价，再看库存、限额以及存档恢复的测试。
//
// B09  铁  把经济规则变成可重复的检查
// 先设定地点、商品和时间，再分别验证报价、库存、限购与存档。失败路径要同时核对受影响的多个对象。
// 自测  刻意请求多买一件，说明哪些数据应该保持不变。
#include <cassert>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <string>

#include "actions/Commands.h"
#include "core/ConfigManager.h"
#include "core/DomainEvents.h"
#include "core/Session.h"
#include "stock/StockSystem.h"
#include "util/StringUtils.h"
#include "core/EventBus.h"
#include "core/GameContext.h"
#include "player/Player.h"
#include "player/TradeSystem.h"
#include "time/TimeSystem.h"
#include "core/Random.h"
#include "economy/Goods.h"
#include "economy/LocationGraph.h"
#include "economy/Market.h"
#include "economy/NewsSystem.h"
#include "economy/TravelSystem.h"

namespace {
int passed = 0;
int failed = 0;

void check(bool condition, const std::string& message) {
    if (condition) {
        ++passed;
        std::cout << "[PASS] " << message << '\n';
    } else {
        ++failed;
        std::cout << "[FAIL] " << message << '\n';
    }
}

// 6 个地点各有 12 行商品。逐行和单独询价比较，也核对菜单序号对应的商品。
void checkListings(const ConfigManager& config) {
    Random random(42);
    EventBus bus;
    GameContext game(config, random, bus);
    game.initNewGame();

    int checked = 0;
    for (const auto& place : config.locations()) {
        game.locationId = place.id;
        const auto rows = game.trade->listings(game);
        if (rows.size() != config.goods().size()) {
            check(false, place.id + " 的商品行数不对");
            return;
        }
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const auto& row = rows[i];
            const auto& id = config.goods()[i].id;
            if (!row.goods || row.goods->id != id ||
                row.sellPrice != game.trade->sellUnitPrice(game, place.id, id) ||
                (row.canBuy && row.buyPrice != game.trade->buyUnitPrice(game, place.id, id)) ||
                game.trade->maxBuyQuantity(game, row) != game.trade->maxBuyQuantity(game, id)) {
                check(false, place.id + " 的 " + id + " 报价或数量不一致");
                return;
            }
            ++checked;
        }
    }
    check(checked == 72, "6 个地点的 72 行商品顺序、报价和购买上限一致");

    // 手动遍历找出第一个最高价，和背包估值、模拟器共用的接口对照。
    for (const auto& goods : config.goods()) {
        auto best = game.trade->bestSale(game, goods.id);
        int expected = 0;
        std::string where;
        for (const auto& place : config.locations()) {
            const int price = game.trade->sellUnitPrice(game, place.id, goods.id);
            if (price > expected) {
                expected = price;
                where = place.id;
            }
        }
        if (best.price != expected || best.place != where) {
            check(false, goods.id + " 的最优卖价或地点不一致");
            return;
        }
    }
    check(true, "12 种商品的最高卖价和地点与逐个查价相同");
}

std::string findDataDir() {
    namespace fs = std::filesystem;
    if (fs::exists("data/balance.json")) return "data";
    if (fs::exists("../data/balance.json")) return "../data";
    return "data";
}
}

int main(int argc, char** argv) {
    std::string dataDir = findDataDir();
    std::string routesPath = dataDir + "/location_routes.json";
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--data" && i + 1 < argc) dataDir = argv[++i];
        else if (arg == "--routes" && i + 1 < argc) routesPath = argv[++i];
    }
    if (routesPath == "data/location_routes.json" && dataDir != "data")
        routesPath = dataDir + "/location_routes.json";

    try {
        ConfigManager config(dataDir);
        checkListings(config);
        check(strutil::parseInt("12") == 12 && !strutil::parseInt("12本") &&
              !strutil::parseInt("") && !strutil::parseInt("999999999999999999999"),
              "菜单只接受完整且不溢出的整数");
        GoodsDatabase database(config);
        std::string reason;
        check(database.validate(&reason), "商品数据交叉校验通过" + (reason.empty() ? std::string{} : ": " + reason));
        check(database.all().size() == 12, "商品总数为 12");
        check(database.categories().size() == 6, "商品品类为 6 类");
        check(database.byCategory(GoodsCategory::TextbookMaterials).size() == 3, "教材资料类包含 3 种商品");
        check(database.availableAt("library").size() >= 3, "图书馆存在教材/资料类货源");
        check(!database.find("not_exists").valid(), "查询不存在的商品返回无效视图而非崩溃");

        LocationGraph graph(config, routesPath);
        TravelSystem travel(graph);
        check(graph.locationIds().size() == 6, "校园路网包含 6 个地点");
        check(graph.location("dorm").valid() && !graph.location("dorm").name().empty(),
              "地点图可以读取上海大学地点资料");
        const RoutePath route = travel.quote("dorm", "westgate");
        check(route.reachable && route.locationIds.size() >= 2, "宿舍到西门存在可达路径");
        check(route.totalMinutes > 0 && route.totalFare >= 0, "路径返回正耗时和非负路费");
        check(!travel.describe(route).empty(), "移动系统可以生成人类可读路线说明");
        const RoutePath same = travel.quote("dorm", "dorm");
        // 先看一个简单的检查。起点和终点相同，用时和费用都应为零。
        check(same.reachable && same.totalMinutes == 0 && same.totalFare == 0, "当前位置到自身不消耗时间和路费");
        check(!travel.canTravel("missing", "dorm"), "不存在的地点不能移动");

        Random random(20261211ull);
        Market market(config, random);
        market.syncWeek(2);
        market.onWeekStart();
        check(std::abs(market.trendValue("store", "umbrella")) <= 0.30,
              "周趋势始终受最大周波动幅度约束");
        const int before = market.buyPrice("store", "umbrella");
        const int sell = market.sellPrice("store", "umbrella");
        check(before >= 1 && sell >= 1, "市场价格始终为正数");
        check(before >= sell, "正常价差下买价不低于卖价");
        check(market.quotaLeft("store", "umbrella") == 4, "雨伞在教育超市每日限购为 4");
        check(market.stockCapacity("store", "umbrella") == 12 && market.stockLeft("store", "umbrella") == 12,
              "市场库存按每日限购的三倍初始化");
        check(!market.consumeQuota("store", "umbrella", 0), "数量为 0 的限购扣减被拒绝");
        check(!market.consumeQuota("store", "umbrella", -2), "负数数量不会反向增加限购");
        check(market.consumeQuota("store", "umbrella", 2), "正常购买成功扣减限购");
        check(market.quotaLeft("store", "umbrella") == 2, "限购正确减少到 2");
        check(market.stockLeft("store", "umbrella") == 10, "成交同时扣减市场库存");
        check(!market.consumeQuota("library", "umbrella", 1), "非销售地点不能扣减该商品限购");
        market.onDayTick();
        check(market.quotaLeft("store", "umbrella") == 4, "日刷新后限购恢复");
        check(market.stockLeft("store", "umbrella") == 12, "日补货按比例恢复库存且不超过容量");

        const int sunnyPrice = market.buyPrice("store", "umbrella");
        market.applyWeather(1);
        const int rainyPrice = market.buyPrice("store", "umbrella");
        check(rainyPrice >= sunnyPrice, "雨天提高雨伞行情");
        market.applyWeather(0);
        check(market.rainFactor() == 1.0, "非雨天恢复雨伞基础天气系数");

        const int unshocked = market.buyPrice("store", "powerbank");
        market.applyShock("powerbank", 2.0, 3);
        const int shocked = market.buyPrice("store", "powerbank");
        check(shocked >= unshocked, "正向事件冲击提高商品价格");
        market.applyShock("powerbank", 100000.0, 999);
        const int bounded = market.buyPrice("store", "powerbank");
        check(bounded <= 999999, "异常事件冲击被价格上限约束");
        market.applyShock("missing_goods", 1.5, 2);
        check(market.listAt("store").size() == 12, "未知商品事件不会破坏市场清单");

        check(market.rumorCost() == 30, "额外情报费用默认是 30 元");
        market.rollRumor();
        check(!market.rumorTexts().empty(), "每周免费室友情报可正常生成文本");
        market.rollRumor("学长");
        check(market.news().pending().has_value() && market.news().pending()->source == "学长",
              "支付费用后可通过来源参数生成额外情报");
        Json saved = market.toJson();
        Random random2(8ull);
        Market restored(config, random2);
        restored.fromJson(saved);
        check(restored.toJson().is_object(), "市场状态可完成 JSON 序列化与恢复");
        check(restored.rumorTexts().size() == market.rumorTexts().size(), "市场存档保留情报文本");

        market.rollRumor();
        const auto beforeTip = market.news().pending()->toJson();
        market.rollExtraRumor();
        check(market.rumorTexts().size() == 2 && market.news().pending()->toJson() == beforeTip,
              "好友密报追加展示，保留原来的待生效情报");

        EventBus bus;
        GameContext game(config, random2, bus);
        game.initNewGame();
        game.locationId = "store";
        const int cash = game.player->wallet().get();
        const int hour = game.time->hour();
        const int startingStock = game.market->stockLeft("store", "umbrella");
        int marketActions = 0;
        bus.subscribe<ActionTakenEvent>([&marketActions](const ActionTakenEvent& event) {
            if (event.actionName == "市场买入" || event.actionName == "市场卖出") ++marketActions;
        });
        const auto barsBefore = game.stock->bars().size();
        const auto rejected = Session::runAction(game, MarketTradeCommand(MarketSide::Buy, "umbrella", 5));
        check(!rejected.result.ok && game.player->wallet().get() == cash && game.player->inventory().empty()
                  && game.time->hour() == hour
                  && game.market->stockLeft("store", "umbrella") == startingStock
                  && game.market->quotaLeft("store", "umbrella") == 4,
              "整局交易拒单后现金、背包、时间、库存和限购均未变化");
        check(!rejected.result.consumedTime && !rejected.event &&
                  game.stock->bars().size() == barsBefore && marketActions == 0,
              "市场拒单不生成 K 线、行动事件或随机事件");
        const int maxBuy = game.trade->maxBuyQuantity(game, "umbrella");
        const auto purchased = Session::runAction(
            game, MarketTradeCommand(MarketSide::Buy, "umbrella", std::nullopt));
        check(maxBuy == 4 && purchased.result.ok && game.market->stockLeft("store", "umbrella") == 8,
              "可买上限和实际成交一致，成交使用市场库存");
        check(purchased.result.consumedTime && game.time->hour() == hour + config.balance().tradeHours &&
                  game.stock->bars().size() == barsBefore + 1 && marketActions == 1,
              "进货成功推进时钟并生成一根 K 线");
        const auto sold = Session::runAction(
            game, MarketTradeCommand(MarketSide::Sell, "umbrella", 1));
        check(sold.result.ok && game.player->inventory().find("umbrella")->qty == 3 &&
                  game.stock->bars().size() == barsBefore + 2 && marketActions == 2,
              "卖一件保留剩余货品，使用同一个行动流程");
        check(strutil::parseInt("12") == 12 && !strutil::parseInt("12x") &&
                  !strutil::parseInt("9999999999999") && !strutil::parseInt(""),
              "商品序号和数量必须是可完整解析的整数");

        Json legacy = game.market->toJson();
        legacy.erase("stock");
        legacy.erase("news");
        restored.fromJson(legacy);
        check(restored.stockLeft("store", "umbrella") == startingStock &&
                  restored.quotaLeft("store", "umbrella") == 0 && restored.news().hasPending(),
              "旧存档缺失库存字段时初始化库存，并保留限购和待生效情报");

        Json partial = game.market->toJson();
        partial["stock"]["store"]["umbrella"] = 1;
        partial["quota"]["store"]["umbrella"] = 4;
        restored.fromJson(partial);
        check(restored.stockLeft("store", "umbrella") == 1 && restored.quotaLeft("store", "umbrella") == 1,
              "有库存记录的存档保留库存且可买数受库存限制");
        restored.syncWeek(2);
        restored.onWeekStart();
        check(restored.stockLeft("store", "umbrella") == 1, "周趋势刷新只处理周状态");
        restored.onDayTick();
        check(restored.stockLeft("store", "umbrella") == 4, "跨天后只补货一次");

        Json lateSunday = game.time->toJson();
        lateSunday["day"] = 6;
        lateSunday["hour"] = TimeSystem::kCurfewHour - 1;
        game.time->fromJson(lateSunday);
        const auto soldLate = Session::runAction(
            game, MarketTradeCommand(MarketSide::Sell, "umbrella", std::nullopt));
        check(soldLate.result.ok && soldLate.fainted && soldLate.weekAdvanced &&
                  game.time->week() == 2 && game.time->day() == 0 && game.player->inventory().empty(),
              "周日深夜卖完时只跨一天，并通知界面进入周结算");

        NewsSystem news(config, random2);
        const Rumor rumor = news.rollRumor(4, "室友");
        check(rumor.valid() && !news.texts().empty(), "独立情报系统可生成带来源的 Rumor");
        NewsSystem newsRestored(config, random);
        newsRestored.fromJson(news.toJson());
        check(newsRestored.hasPending(), "Rumor 可通过 JSON 恢复待生效状态");

    } catch (const std::exception& error) {
        std::cerr << "测试初始化或执行异常: " << error.what() << '\n';
        return 2;
    }

    std::cout << "\nB 经济模块测试: " << passed << " passed, " << failed << " failed\n";
    return failed == 0 ? 0 : 1;
}
