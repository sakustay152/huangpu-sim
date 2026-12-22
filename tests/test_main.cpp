// 功能导读  每组先准备对局和初值，再调用正式规则。失败路径要连同余额、时钟和库存一起核对。
//
// A16  林  验证跨模块规则
// 同一批断言既检查对象创建后的初值，也检查跨日、期末、存档和失败路径。先找测试准备的状态，再看改变了哪一个值。
// 自测  挑一条期末测试，说出输入、预期结果和再次读档后的结果。
// ============================================================
// [tests] 核心规则测试（组长 A；轻量断言框架，日后可平移到 Catch2）
// 覆盖分工 7.4 的单测点：钱守恒、容量、价格边界、存档往返、
// 结局判定、模拟器不变量（钱不为负 / 价格不爆）。
// 运行：huangpu_tests.exe [--data 目录]
// ============================================================
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "actions/Commands.h"
#include "core/ConfigManager.h"
#include "core/EventBus.h"
#include "core/DomainEvents.h"
#include "core/GameContext.h"
#include "core/Random.h"
#include "core/Session.h"
#include "core/WeekSettlement.h"
#include "economy/Market.h"
#include "events/EndingJudge.h"
#include "events/GameEvent.h"
#include "player/GoalTracker.h"
#include "player/Inventory.h"
#include "player/JobSystem.h"
#include "player/Player.h"
#include "player/StudySystem.h"
#include "player/TradeError.h"
#include "player/TradeSystem.h"
#include "save/SaveManager.h"
#include "simulate/SimulationRunner.h"
#include "stock/StockSystem.h"
#include "story/NpcSystem.h"
#include "story/StoryFlags.h"
#include "time/TimeSystem.h"

namespace {
int g_failed = 0;
int g_total = 0;

// check 接受一个判断结果和一段说明。用来核对游戏是不是按预期做事。
void check(bool cond, const std::string& what) {
    ++g_total;
    if (cond) {
        std::cout << "  [PASS] " << what << "\n";
    } else {
        ++g_failed;
        std::cout << "  [FAIL] " << what << "\n";
    }
}

std::string findDataDir() {
    namespace fs = std::filesystem;
    if (fs::exists("data/balance.json")) return "data";
    if (fs::exists("../data/balance.json")) return "../data";
    return "data";
}
} // namespace

int main(int argc, char** argv) {
    std::string dataDir = findDataDir();
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--data" && i + 1 < argc) dataDir = argv[++i];
    }
    std::cout << "测试数据目录: " << dataDir << "\n";

    try {
        ConfigManager cfg(dataDir);

        // 睡前只差两点体力。即使按睡眠时长可以恢复更多，也只显示实际增加量。
        {
            Random random(42);
            EventBus bus;
            GameContext game(cfg, random, bus);
            game.initNewGame();
            auto& energy = game.player->energy();
            energy.restoreFull();
            energy.spend(2);
            game.time->spendHours(16, "测试晚睡");
            const auto sleep = SleepCommand().execute(game);
            check(sleep.ok && energy.get() == energy.max() &&
                  sleep.msg.find("体力 +2）") != std::string::npos, "临近体力上限时，睡眠提示与实际增加量一致");
        }

// C11  玺  让失败路径也有明确的预期
// 测试先保存行动前的余额、容量或时间，再提交请求并比较结果。不能只检查一条错误提示。
// 自测  找出一条同时核对余额和库存的失败断言。
        // ---------- 1. Wallet 封装：钱守恒 / 不为负 ----------
        std::cout << "\n== Wallet ==\n";
        // 建一个测试钱包，放入 100 元。
        Wallet w(100);
        // 付出 30 元，既要成功，也要剩下 70 元。
        check(w.spend(30) && w.get() == 70, "正常扣款 100-30=70");
        // 再试着付 999 元。这次要失败，而且还得剩 70 元。
        check(!w.spend(999) && w.get() == 70, "余额不足拒绝扣款");
        w.add(30);
        check(w.get() == 100, "收入入账");
        Json wj = w.toJson();
        Wallet w2;
        w2.fromJson(wj);
        check(w2.get() == 100, "钱包序列化往返");

        // ---------- 2. Inventory：容量 / 平均成本 ----------
        std::cout << "\n== Inventory ==\n";
        Inventory inv(10);
        check(inv.canFit(10, 1), "10 件 1 格商品可入");
        check(!inv.canFit(3, 4), "3 件 4 格大件超容拒绝");
        inv.add("umbrella", 4, 30.0, 1);
        inv.add("umbrella", 6, 40.0, 1);
        check(inv.find("umbrella")->qty == 10, "堆叠合并");
        check(std::abs(inv.find("umbrella")->avgCost - 36.0) < 1e-9, "加权均价 (4*30+6*40)/10=36");
        check(inv.usedSlots() == 10 && inv.freeSlots() == 0, "占格统计");
        check(inv.remove("umbrella", 12) == false, "超量出包拒绝");
        check(inv.remove("umbrella", 10), "全部出包");

// A16  林  验证跨模块规则
// 同一批断言既检查对象创建后的初值，也检查跨日、期末、存档和失败路径。先找测试准备的状态，再看改变了哪一个值。
// 自测  挑一条期末测试，说出输入、预期结果和再次读档后的结果。
        // ---------- 3. Random：同种子同序列 ----------
        std::cout << "\n== Random ==\n";
        // 先给两套随机数相同的起点 7，便于公平比较。
        Random r1(7), r2(7);
        bool same = true;
        for (int i = 0; i < 100; ++i)
            if (r1.range(1, 1000) != r2.range(1, 1000)) same = false;
        check(same, "同种子序列完全一致（bug 可复现）");

        // ---------- 3b. EventBus：退订 ----------
        std::cout << "\n== EventBus 退订 ==\n";
        {
            EventBus eb;
            int hits = 0;
            auto id = eb.subscribe<int>([&hits](const int&) { ++hits; });
            eb.publish(1);
            check(hits == 1, "订阅后收到事件");
            eb.unsubscribe(id);
            eb.publish(2);
            check(hits == 1, "退订后不再收到事件");
        }

// B09  铁  把经济规则变成可重复的检查
// 先设定地点、商品和时间，再分别验证报价、库存、限购与存档。失败路径要同时核对受影响的多个对象。
// 自测  刻意请求多买一件，说明哪些数据应该保持不变。
        // ---------- 4. Market：价格边界 ----------
        std::cout << "\n== Market ==\n";
        Random rng(1);
        EventBus bus;
        GameContext ctx(cfg, rng, bus);
        ctx.initNewGame();
        bool priceOk = true;
        for (const auto& l : cfg.locations())
            for (const auto& g : cfg.goods()) {
                if (ctx.market->buyPrice(l.id, g.id) < 1 || ctx.market->sellPrice(l.id, g.id) < 1)
                    priceOk = false;
                if (ctx.market->sellPrice(l.id, g.id) > ctx.market->buyPrice(l.id, g.id))
                    priceOk = false; // 卖价 ≤ 买价（价差保护）
            }
        // 再看另一项检查。商品价格要大于等于 1，卖价不能比买价高。
        check(priceOk, "全部 (6 地点 x 12 商品) 价格 ≥1 且 卖价≤买价");
        ctx.market->applyShock("umbrella", 1.8, 2);
        int shockPrice = ctx.market->buyPrice("store", "umbrella");
        check(shockPrice > 40, "暴雨冲击后雨伞买价暴涨（>40）");

// C11  玺  让失败路径也有明确的预期
// 测试先保存行动前的余额、容量或时间，再提交请求并比较结果。不能只检查一条错误提示。
// 自测  找出一条同时核对余额和库存的失败断言。
        // ---------- 5. 交易：守恒 / 校验 ----------
        std::cout << "\n== TradeSystem ==\n";
        ctx.locationId = "store";
        int before = ctx.player->wallet().get();
        auto rb = ctx.trade->buy(ctx, "coffee_ticket", 5);
        check(rb.ok, "教育超市买入咖啡券 x5");
        // 交易前的钱减去之后的钱，可以算出实际花费。
        int cost = before - ctx.player->wallet().get();
        // R1：单次买入 5 件触发大宗折扣 → 支出 = 数量 × 实际成交单价（unitPrice 含折扣）
        check(cost == 5 * rb.unitPrice && rb.unitPrice < ctx.market->buyPrice("store", "coffee_ticket"),
              "支出 = 数量x成交单价（钱守恒 + 大宗折扣生效）");
        check(!ctx.trade->buy(ctx, "show_ticket", 1).ok, "非本地点购买被拒绝");
        auto rs = ctx.trade->sell(ctx, "coffee_ticket", 5);
        check(rs.ok && ctx.player->wallet().get() < before, "卖出回款但低于成本（价差存在）");
        check(ctx.player->inventory().find("coffee_ticket") == nullptr, "卖光后背包清空");

        // ---------- 6. 时间系统与结算（v2：24 小时制） ----------
        std::cout << "\n== TimeSystem / WeekSettlement ==\n";
        check(ctx.time->canAct() && ctx.time->week() == 1 && ctx.time->day() == 0,
              "第 1 周周一可行动");
        ctx.locationId = "dorm";
        auto sl = Session::runAction(ctx, SleepCommand());
        check(sl.result.ok && ctx.time->hour() == 8 && ctx.time->day() == 1,
              "睡觉推进到周二 8:00");
        check(ctx.player->energy().get() == ctx.player->energy().max(),
              "睡满 8 小时体力回满");
        check(!sl.weekAdvanced, "周一睡觉不触发周结算");

        // 打工 8 小时班 ×2 → 16:00 → 24:00
        ctx.locationId = "canteen";
        Session::runAction(ctx, WorkCommand());
        Session::runAction(ctx, WorkCommand());
        check(ctx.time->hour() == 24, "两次 8 小时班后到 24:00");
        Session::runAction(ctx, WorkCommand()); // 24 → 32 越过凌晨 2 点 → 昏迷
        check(ctx.time->day() == 2 && ctx.time->hour() == 8, "熬过凌晨 2 点昏迷，次日 8:00 醒来");
        check(ctx.time->weeklyHours().at("打工") == 3 * cfg.balance().workHours,
              "周小时统计（3 班 × 8h）");
        check(ctx.locationId == "dorm", "昏迷后被送回宿舍");
        check(ctx.player->energy().max() == cfg.balance().staminaMax - cfg.balance().faintMaxStaminaLoss,
              "昏迷扣除体力上限");

        // 周结算：快进到周日结束
        int walletBefore = ctx.player->wallet().get();
        bool rolled = false;
        while (!rolled) {
            rolled = ctx.time->advanceDay();
            ctx.player->energy().restoreFull();
        }
        WeekSettlement settle(ctx);
        auto rep = settle.run();
        check(ctx.time->settledWeek() == 1, "结算的是第 1 周");
        check(ctx.player->wallet().get() <= walletBefore - cfg.balance().weeklyExpense + 1,
              "周支出已扣除");

// A16  林  验证跨模块规则
// 同一批断言既检查对象创建后的初值，也检查跨日、期末、存档和失败路径。先找测试准备的状态，再看改变了哪一个值。
// 自测  挑一条期末测试，说出输入、预期结果和再次读档后的结果。
        // ---------- 7. 存档往返 ----------
        std::cout << "\n== 存档往返 ==\n";
        ctx.player->wallet().add(500);
        // 把室友好感提高 25，准备一个容易检查的数。
        ctx.npcs->addAffinity("roommate", 25);
        Json save = ctx.toJson();
        GameContext ctx2(cfg, rng, bus);
        ctx2.initNewGame();
        // 把保存的内容放回另一个对局。
        ctx2.loadFromJson(save);
        check(ctx2.player->wallet().get() == ctx.player->wallet().get(), "现金一致");
        check(ctx2.time->week() == ctx.time->week(), "周数一致");
        // 比较读回来的室友好感是否为 25。
        check(ctx2.npcs->affinity("roommate") == 25, "好感一致");
        check(ctx2.player->inventory().capacity() == cfg.balance().maxSlots, "背包容量一致");

// D09  昀  验证每条回应和两段剧情
// 用独立对局遍历各人物的回答，再分别验证接受、婉拒、读档、下一段预告及期末判定。
// 自测  让陈默达到七十好感，分别在第十四周和第十五周检查故事。
        // ---------- 8. 结局判定 ----------
        std::cout << "\n== EndingJudge ==\n";
        GameContext e1(cfg, rng, bus);
        e1.initNewGame();
        check(std::string(EndingJudge::judge(e1)->id) == "beyond", "初始状态 → 账单之外（兜底）");
            e1.player->wallet().add(60000);
            e1.npcs->addAffinity("roommate", 70);
            check(std::string(EndingJudge::judge(e1)->id) == "steady", "达标+挚友 → 站稳脚跟");
            e1.npcs->addAffinity("xuejie", 85);
            // 另一组结局测试先给玩家加上社团成员记号。
            e1.flags->set("club_member");
            e1.player->wallet().add(60000);
            check(std::string(EndingJudge::judge(e1)->id) == "partner", "社团线+学姐 85 → 校园合伙人");

// A16  林  验证跨模块规则
// 同一批断言既检查对象创建后的初值，也检查跨日、期末、存档和失败路径。先找测试准备的状态，再看改变了哪一个值。
// 自测  挑一条期末测试，说出输入、预期结果和再次读档后的结果。
        // ---------- 9. 模拟器不变量（抽样 30 局） ----------
        std::cout << "\n== Simulation 不变量 ==\n";
        SimulationRunner runner(cfg);
        auto results = runner.runGames("mixed", 12345, 30);
        // 另一项检查要确认模拟结果有 30 局。
        bool noCrash = results.size() == 30;
        bool moneyOk = true, endingOk = true;
        for (const auto& r : results) {
            if (r.minMoney < 0) moneyOk = false;
            if (r.endingId.empty()) endingOk = false;
        }
        check(noCrash, "30 局 headless 无崩溃");
        check(moneyOk, "全程现金 ≥ 0（钱不为负不变量）");
        check(endingOk, "每局都能得到结局");

// C11  玺  让失败路径也有明确的预期
// 测试先保存行动前的余额、容量或时间，再提交请求并比较结果。不能只检查一条错误提示。
// 自测  找出一条同时核对余额和库存的失败断言。
        // ---------- 10. 炒股：体力 / 杠杆 / 爆仓 / 破产 ----------
        std::cout << "\n== StockSystem / Energy / 破产 ==\n";
        {
            GameContext sctx(cfg, rng, bus);
            sctx.initNewGame();

            // 体力
            EnergySystem& en = sctx.player->energy();
            check(en.get() == cfg.balance().staminaMax, "体力初始满值");
            check(!en.spend(9999), "体力不足拒绝消耗");
            check(en.spend(cfg.balance().staminaStockCost), "正常消耗体力");
            check(en.get() == cfg.balance().staminaMax - cfg.balance().staminaStockCost,
                  "体力扣减正确");
            en.add(40); // 睡觉/休息类恢复（数值任意）
            check(en.get() == std::min(cfg.balance().staminaMax,
                                       cfg.balance().staminaMax - cfg.balance().staminaStockCost +
                                           40),
                  "体力恢复（不超上限）");

            // Wallet：唯一允许负债的入口
            sctx.player->wallet().charge(cfg.balance().startMoney + 10);
            check(sctx.player->wallet().get() == -10, "charge 可扣成负数（债务）");
            sctx.player->wallet().add(cfg.balance().startMoney); // 回血，继续后续用例

            // 价格随机走：同种子完全一致（bug 可复现），且始终有界
            Random rw1(9), rw2(9);
            StockSystem st1(cfg, rw1), st2(cfg, rw2);
            for (int i = 0; i < 20; ++i) {
                st1.onTick(sctx);
                st2.onTick(sctx);
            }
            check(std::abs(st1.price() - st2.price()) < 1e-9, "同种子股价序列完全一致");
            check(st1.price() >= 0.5 && st1.price() <= 999.0, "股价始终在 [0.5, 999] 内");

            // 同一窗口的按钮和快捷键共用同一个方法。绕一圈后应回到初始选项。
            const int initialOption = st1.leverage();
            bool cycled = true;
            for (std::size_t i = 0; i < st1.leverageOptions().size(); ++i) {
                if (!st1.cycleLeverage().ok) cycled = false;
            }
            check(cycled && st1.leverage() == initialOption, "循环切换后回到第一个选项");

            // 杠杆买入：x5 投入 2900 → 仓位 14500
            sctx.stock->setLeverage(5);
            auto rb = sctx.stock->buy(sctx, 2900);
            check(rb.ok, "杠杆 x5 买入 2900 元");
            double p0 = sctx.stock->price();
            int expectShares = static_cast<int>(std::floor(2900.0 * 5 / p0));
            int expectCost = static_cast<int>(std::llround(expectShares * p0));
            check(sctx.stock->shares() == expectShares, "股数 = 投入×杠杆/现价");
            check(sctx.stock->loan() == expectCost - 2900, "融资负债 = 仓位 - 自有资金");

            // 爆仓：价格 ×0.25 → 净值 ≤ 0 → 强制平仓 → 负债 → 破产 flag
            sctx.stock->applyExternalShock(sctx, 0.25);
            check(sctx.stock->shares() == 0, "净值 ≤ 0 强制平仓");
            check(sctx.player->wallet().get() < 0, "爆仓后钱包为负（债务）");
            check(sctx.player->wallet().get() < -cfg.balance().bankruptcyDebt, "欠债超过破产线");
            check(sctx.flags->has("bankrupt"), "爆仓欠债 → 破产 flag");

            // 存档往返：股价/持仓/负债/体力
            Json sj = sctx.stock->toJson();
            GameContext lctx(cfg, rng, bus);
            lctx.initNewGame();
            lctx.stock->fromJson(sj);
            check(std::abs(lctx.stock->price() - sctx.stock->price()) < 1e-9, "股价存档往返");
            check(lctx.stock->loan() == sctx.stock->loan(), "融资负债存档往返");
            Json pj = sctx.player->toJson();
            lctx.player->fromJson(pj);
            check(lctx.player->energy().get() == sctx.player->energy().get(), "体力存档往返");
            check(lctx.player->stockSkill() == sctx.player->stockSkill(), "股力存档往返");
        }

        // ---------- 11. K 线形态 / 股力 / 学股市知识 ----------
        std::cout << "\n== K线 / 股力 ==\n";
        {
            GameContext kctx(cfg, rng, bus);
            kctx.initNewGame();

            // onTick 生成一根形态合法的 K 线
            std::size_t n0 = kctx.stock->bars().size();
            kctx.stock->onTick(kctx);
            // 测试也能比较列表前后长度。这里应比原来多 1 条。
            check(kctx.stock->bars().size() == n0 + 1, "onTick 生成一根新 K 线");
            const StockBar& b = kctx.stock->bars().back();
            check(b.h >= b.l && b.c <= b.h && b.c >= b.l && b.o <= b.h && b.o >= b.l,
                  "K 线 OHLC 形态合法（高≥开收低≥低）");

            // 学股市知识：耗大量体力 + 行动点，提升股力
            EnergySystem& ken = kctx.player->energy();
            int staminaBefore = ken.get();
            int skill0 = kctx.player->stockSkill();
            auto out = Session::runAction(kctx, LearnStockCommand());
            check(out.result.ok && out.result.consumedTime, "学股市知识消耗 2 小时");
            check(ken.get() == staminaBefore - cfg.balance().learnStockStaminaCost,
                  "学股市知识消耗大量体力");
            check(kctx.player->stockSkill() >= skill0 + cfg.balance().learnStockGainMin &&
                      kctx.player->stockSkill() <= skill0 + cfg.balance().learnStockGainMax,
                  "股力在增益区间内提升");

            // 股力越高 → 收阴概率越低（但有下限，永不稳赚）
            double pLow = kctx.stock->effectiveFailProb(kctx);
            kctx.player->addStockSkill(cfg.balance().stockSkillMax); // 拉满
            double pMax = kctx.stock->effectiveFailProb(kctx);
            check(pMax < pLow, "股力越高 K 线越偏向赚钱方向");
            check(pMax >= cfg.balance().stockSkillFailFloor - 1e-9, "满股力仍有最低收阴概率（可能亏钱）");
            double expected = std::max(cfg.balance().stockFailProb - kctx.player->stockSkill() * cfg.balance().stockSkillFactor,
                                       cfg.balance().stockSkillFailFloor);
            check(std::abs(pMax - expected) < 1e-9, "收阴概率 = 基准 - 股力修正（下限封顶）");
        }

        // ---------- 12. 猝死隐藏结局：体力上限归 0 ----------
        std::cout << "\n== 猝死隐藏结局 ==\n";
        {
            GameContext dctx(cfg, rng, bus);
            dctx.initNewGame();
            dctx.player->energy().reduceMax(cfg.balance().staminaMax); // 连续通宵：上限归 0
            check(dctx.player->energy().max() == 0, "体力上限归 0");
            dctx.updateBankruptcyFlag();
            check(dctx.flags->has("sudden_death"), "体力上限归 0 → 猝死 flag");
            check(std::string(EndingJudge::judge(dctx)->id) == "sudden_death",
                  "猝死结局优先判定（priority 0，高于破产）");
            dctx.player->energy().reduceMax(9999); // 再扣也不为负
            check(dctx.player->energy().max() == 0, "体力上限钳制到 0（不为负）");
        }

// C11  玺  让失败路径也有明确的预期
// 测试先保存行动前的余额、容量或时间，再提交请求并比较结果。不能只检查一条错误提示。
// 自测  找出一条同时核对余额和库存的失败断言。
        // ---------- 12. C 模块：交易错误码（W2） ----------
        std::cout << "\n== C 模块：交易错误码 ==\n";
        {
            // 共享 bus：验证 GameContext 析构时会退订，不会留下悬垂 Player
            GameContext t(cfg, rng, bus);
            t.initNewGame();
            t.locationId = "store";

            const int cash0 = t.player->wallet().get();

            // 容量 vs 限购：取两者的较小值作为期望 maxQty（数值全部来自配置）
            const int coffeeQuota = cfg.goods("coffee_ticket")->limitPerDay;
            const int coffeeFit = cfg.balance().maxSlots / cfg.goods("coffee_ticket")->slots;
            const int coffeeCap = std::min(coffeeQuota, coffeeFit);
            auto r1 = t.trade->buy(t, "coffee_ticket", 100);
            check(!r1.ok && (r1.code == TradeError::NotEnoughSlot ||
                             r1.code == TradeError::QuotaExceeded),
                  "买 100 件超容量/限购 → 被拒绝");
            check(r1.maxQty == coffeeCap, "失败时 maxQty = 可买上限（来自配置）");
            check(t.player->wallet().get() == cash0, "失败后现金不变");
            check(t.player->inventory().empty(), "失败后背包不变");

            // 限购：充电宝按当日限购拒绝
            const int pbQuota = cfg.goods("powerbank")->limitPerDay;
            auto r2 = t.trade->buy(t, "powerbank", pbQuota + 1);
            check(!r2.ok && r2.code == TradeError::QuotaExceeded,
                  "超限购 → QuotaExceeded");
            check(r2.maxQty == pbQuota, "超限购时 maxQty = 当日限购");

            // 现金：按当前报价留下正好够买一张的钱。
            const int oneCoffee = t.market->buyPrice("store", "coffee_ticket");
            t.player->wallet().spend(t.player->wallet().get() - oneCoffee);
            auto r3 = t.trade->buy(t, "coffee_ticket", 10);
            check(!r3.ok && r3.code == TradeError::NotEnoughCash,
                  "现金不足 → NotEnoughCash");
            check(r3.maxQty == 1, "现金不足时 maxQty=可买件数");

            // 数量非法
            auto r4 = t.trade->buy(t, "coffee_ticket", 0);
            // 数量为 0 的时候，检查系统有没有给出正确的拒绝原因。
            check(!r4.ok && r4.code == TradeError::InvalidCount, "数量 0 → InvalidCount");

            // 地点不卖
            t.locationId = "library";
            auto r5 = t.trade->buy(t, "coffee_ticket", 1);
            check(!r5.ok && r5.code == TradeError::WrongLocation,
                  "图书馆买咖啡券 → WrongLocation");

            // 成功路径：金额 = 单价 × 数量
            t.locationId = "store";
            t.player->wallet().add(500);
            auto ok = t.trade->buy(t, "coffee_ticket", 5);
            check(ok.ok && ok.code == TradeError::None, "正常买入成功");
            check(ok.amount == ok.unitPrice * 5, "amount = unitPrice × qty");

            // 卖出超量
            auto over = t.trade->sell(t, "coffee_ticket", 8);
            check(!over.ok && over.code == TradeError::NotOwned, "卖出超量 → NotOwned");
            check(t.player->inventory().find("coffee_ticket")->qty == 5,
                  "失败后仍持有 5 件");
        }

// C12  玺  验证时间边界
// 测试区分操作成功、实际耗时、日期变化和周变化。临近学期结束还要防止重复扣款。
// 自测  将期末周日正常休息与熬夜跨周两条路径放在一起读。
        // ---------- 13. C 模块：打工与体力（W3） ----------
        std::cout << "\n== C 模块：打工与体力 ==\n";
        {
            const BalanceDef& b = cfg.balance();
            GameContext j(cfg, rng, bus);
            j.initNewGame();

            j.locationId = "canteen";
            auto w1 = JobSystem(cfg).work(j);
            check(w1.ok && w1.pay >= 120 && w1.pay <= 160, "食堂工资 120–160");
            check(j.player->energy().get() == b.staminaMax - b.jobStamina.at("canteen"),
                  "食堂扣体力 20");

            j.locationId = "store";
            auto w2 = JobSystem(cfg).work(j);
            check(w2.pay >= 140 && w2.pay <= 180, "超市工资 140–180");
            check(j.player->energy().get() ==
                      b.staminaMax - b.jobStamina.at("canteen") - b.jobStamina.at("store"),
                  "超市扣体力 15");

            j.locationId = "westgate";
            auto w3 = JobSystem(cfg).work(j);
            check(w3.pay >= 100 && w3.pay <= 140, "西门工资 100–140");

            // 学长线：好感 30 → 日薪 ×1.2（食堂 120~160 → 144~192）
            j.npcs->addAffinity("senior", 30);
            j.locationId = "canteen";
            auto w4 = JobSystem(cfg).work(j);
            check(w4.pay >= 144 && w4.pay <= 192, "学长好感 30 → 日薪 ×1.2");

            // 低体力边界：30 不减半、29 减半
            // EnergySystem 没有 setter，用两个独立上下文分别造 30 / 29
            GameContext e30(cfg, rng, bus);
            e30.initNewGame();
            e30.locationId = "canteen";
            // 这组测试主动消耗体力，让玩家正好剩下 30 点，方便检查边界。
            e30.player->energy().spend(b.staminaMax - 30);    // 正好 30
            auto w30 = JobSystem(cfg).work(e30);
            check(!w30.lowEnergy && w30.pay >= 120 && w30.pay <= 160, "体力 30 不减半");

            GameContext e29(cfg, rng, bus);
            e29.initNewGame();
            e29.locationId = "canteen";
            e29.player->energy().spend(b.staminaMax - 29);    // 29
            auto w29 = JobSystem(cfg).work(e29);
            check(w29.lowEnergy && w29.pay >= 60 && w29.pay <= 80, "体力 29 收益减半");

            // 体力不足也照常打工，扣到 0 不为负
            GameContext z(cfg, rng, bus);
            z.initNewGame();
            z.locationId = "canteen";
            z.player->energy().spend(b.staminaMax - 5);
            auto wz = JobSystem(cfg).work(z);
            check(wz.ok && z.player->energy().get() == 0, "体力 5 打工扣到 0，不为负");
            check(wz.staminaCost == 5, "体力不足时只扣剩余体力");
        }

        // ---------- 14. C 模块：学业（W4） ----------
        std::cout << "\n== C 模块：学业 ==\n";
        {
            const BalanceDef& b = cfg.balance();

            StudySystem st(cfg);
            check(st.score() == b.studyStart, "初始平时分 40");

            EnergySystem en(cfg);
            std::string msg;
            for (int i = 0; i < 20; ++i) st.study(StudyMode::Normal, en, 1, msg); // +3/次
            check(st.score() == 100, "学习 20 次封顶 100");

            StudySystem st2(cfg);
            st2.setScore(10);
            auto d = st2.onWeekEnd(5, false);
            check(d.decay == b.studyDecay && st2.score() == 10 - b.studyDecay,
                  "一周不学 -4");

            StudySystem st3(cfg);
            st3.setScore(45);
            check(st3.onWeekEnd(b.midtermWeek, true).midtermWarn, "期中 <50 警告");

            StudySystem st4(cfg);
            st4.setScore(b.passScore - 5);
            auto f = st4.onWeekEnd(b.weeks, true);
            check(f.examHeld && !d.examHeld, "只有期末周标记已举行考试");
            check(f.failedNow && f.retakeFee == b.retakeFee && st4.failed(),
                  "期末 <60 挂科 + 补考费");

            // 考试波动确定性：得分 = clamp(平时分 ± (公式 % 范围), 0, 100)
            int examVar = ((b.weeks * 13 + (b.passScore - 5) * 7 + 5) % (2 * b.examVarianceRange + 1)) - b.examVarianceRange;
            check(f.examScore == std::clamp(b.passScore - 5 + examVar, 0, 100),
                  "期末得分 = 平时分 ± 波动（确定性公式）");

            StudySystem st5(cfg);
            st5.setScore(90); // 考试波动 -4 后仍 ≥85
            auto s5 = st5.onWeekEnd(b.weeks, true);
            check(!s5.failedNow && s5.scholarship == b.scholarship, "期末考试 ≥85 奖学金");

            StudySystem st6(cfg);
            EnergySystem en6(cfg);
            const int g = st6.study(StudyMode::AllNighter, en6, 1, msg);
            check(g == b.studyGain + b.studyNightBonus, "熬夜 +9");
            check(en6.get() == b.staminaMax - b.studyNightStamina, "熬夜 -15 体力");

            StudySystem st7(cfg);
            EnergySystem en7(cfg);
            const int g7 = st7.study(StudyMode::Normal, en7, b.examStartWeek, msg);
            check(g7 == b.studyGain + b.examStudyBonus, "考试周普通学习 +9");

            // 体力不足：熬夜退化为普通，且不扣体力
            GameContext q(cfg, rng, bus);
            q.initNewGame();
            q.player->energy().spend(b.staminaMax - 5);
            const int g8 = q.player->study().study(StudyMode::AllNighter,
                                                   q.player->energy(), 1, msg);
            check(g8 == b.studyGain && q.player->energy().get() == 5,
                  "体力 5 熬夜 → 退化普通，不扣体力");
        }

        // ---------- 15. C 模块：存档兼容（W4） ----------
// C12  玺  验证时间边界
// 测试区分操作成功、实际耗时、日期变化和周变化。临近学期结束还要防止重复扣款。
// 自测  将期末周日正常休息与熬夜跨周两条路径放在一起读。
        std::cout << "\n== C 模块：存档兼容 ==\n";
        {
            Json old = Json{
                {"wallet", {{"money", 1234}}},
                {"inventory", {{"capacity", 30}, {"items", Json::array()}}},
                {"studyScore", 77},
            };
            Player oldP(cfg);
            oldP.fromJson(old);
            check(oldP.studyScore() == 77, "旧档只有 studyScore 也能读");
            check(!oldP.study().failed(), "旧档默认未挂科");

            Json nj = oldP.toJson();
            check(nj.contains("study") && nj.contains("studyScore"), "新档同时写两个键");

            Player newP(cfg);
            newP.fromJson(nj);
            check(newP.studyScore() == 77, "新档往返分数一致");
        }

        // ---------- 16. C 模块：周结算挂科扣费（W4） ----------
        std::cout << "\n== C 模块：周结算挂科 ==\n";
        {
            const BalanceDef& b = cfg.balance();
            GameContext w(cfg, rng, bus);
            w.initNewGame();
            w.player->wallet().add(5000);

            // 快进：逐日推进，周翻转时结算第 1..17 周
            while (w.time->week() < b.weeks) {
                if (w.time->advanceDay()) {
                    WeekSettlement s(w);
                    s.run();
                }
            }
            check(w.time->settledWeek() == b.weeks - 1, "快进到第 18 周初");

            // 过完第 18 周：结算期末
            w.player->study().setScore(b.passScore - 5);
            const int cashBefore = w.player->wallet().get();
            while (w.time->week() == b.weeks) {
                if (w.time->advanceDay()) {
                    WeekSettlement last(w);
                    last.run();
                }
            }
            check(w.flags->has("failed"), "期末挂科设置 failed flag");
            check(cashBefore - w.player->wallet().get() >= b.retakeFee,
                  "扣补考费 2000");
        }

        // ---------- 16b. C 模块：期末通过文案（W4） ----------
        std::cout << "\n== C 模块：期末通过文案 ==\n";
        {
            const BalanceDef& b = cfg.balance();
            GameContext ok(cfg, rng, bus);
            ok.initNewGame();
            ok.player->wallet().add(6000);
            // 快进：逐日推进，周翻转时结算第 1..17 周
            while (ok.time->week() < b.weeks) {
                if (ok.time->advanceDay()) {
                    WeekSettlement s(ok);
                    s.run();
                }
            }
            // 过完第 18 周：期末结算
            ok.player->study().setScore(96);
            WeekSettlement::Report rep;
            while (ok.time->week() == b.weeks) {
                if (ok.time->advanceDay()) {
                    WeekSettlement last(ok);
                    rep = last.run(); // 第 18 周结束时结算（settledWeek=18）
                }
            }
            bool hasPass = false, hasScholarship = false;
            for (const auto& line : rep.lines) {
                if (line.find("考试通过") != std::string::npos) hasPass = true;
                if (line.find("奖学金") != std::string::npos) hasScholarship = true;
            }
            check(hasPass && hasScholarship && !ok.flags->has("failed"), "期末通过 + 奖学金文案");
        }

        // ---------- 17. C 模块：目标快照（W5） ----------
        std::cout << "\n== C 模块：目标快照 ==\n";
        {
            GameContext g(cfg, rng, bus);
            g.initNewGame();
            GoalTracker gt;
            GoalSnapshot s = gt.snapshot(g);

            // 另一组测试比较现金加背包价值是否等于页面总数。
            check(s.totalAssets == s.cash + s.inventoryValue, "总资产 = 现金 + 库存估值");
            check(s.totalAssets ==
                      g.player->wallet().get() + g.trade->estimatePortfolioValue(g),
                  "与结局判定口径一致");

            const int before = s.totalAssets;
            g.player->wallet().add(100);
            check(gt.snapshot(g).totalAssets == before + 100, "加钱后快照同步");

            check(s.weeks == cfg.balance().weeks && s.day == g.time->day() &&
                      s.hour == g.time->hour(),
                  "周数/日期时间来自时间系统");
        }

// D09  昀  验证每条回应和两段剧情
// 用独立对局遍历各人物的回答，再分别验证接受、婉拒、读档、下一段预告及期末判定。
// 自测  让陈默达到七十好感，分别在第十四周和第十五周检查故事。
        // ---------- 18. C 模块：事件效果联调（W5） ----------
        std::cout << "\n== C 模块：事件效果联调 ==\n";
        {
            // D 的 StudyEffect / MoneyEffect / ItemEffect 都走公开方法，这里只验证接口
            GameContext e(cfg, rng, bus);
            e.initNewGame();

            const int beforeScore = e.player->studyScore();
            e.player->addStudy(2);
            // 学业测试核对事件加分不超过 100。
            check(e.player->studyScore() == std::min(100, beforeScore + 2),
                  "事件加分走 addStudy，封顶 100");

            const int beforeCash = e.player->wallet().get();
            e.player->wallet().add(80);
            check(e.player->wallet().get() == beforeCash + 80, "事件加钱走 wallet().add");

            e.player->inventory().add("umbrella", 1, 0.0, 1);
            const Inventory::Item* item = e.player->inventory().find("umbrella");
            check(item && item->qty == 1 && item->slotsPer == 1,
                  "事件给物品走 inventory().add");
        }

        // ---------- 19. A 模块：v1.1.1 优化批次（衰减/天气/送礼/特惠/咖啡/成就/存档槽） ----------
        std::cout << "\n== A 模块：v1.1.1 优化批次 ==\n";
        {
            // 19.1 好感度自然衰减：本周社交过的不衰减，没社交的衰减
            {
                GameContext d(cfg, rng, bus);
                d.initNewGame();
                d.npcs->addAffinity("roommate", 50);
                d.npcs->addAffinity("senior", 50);
                d.npcs->markSocial("roommate", 1);
                d.npcs->applyWeeklyDecay(cfg.balance().affinityDecay, 1);
                check(d.npcs->affinity("roommate") == 50, "本周社交过 → 好感不衰减");
                check(d.npcs->affinity("senior") == 50 - cfg.balance().affinityDecay,
                      "本周未社交 → 好感自然衰减");
                Json dj = d.npcs->toJson();
                NpcSystem d2(cfg);
                d2.fromJson(dj);
                check(d2.affinity("senior") == 50 - cfg.balance().affinityDecay,
                      "好感 + lastSocialWeek 序列化往返");
            }

// B09  铁  把经济规则变成可重复的检查
// 先设定地点、商品和时间，再分别验证报价、库存、限购与存档。失败路径要同时核对受影响的多个对象。
// 自测  刻意请求多买一件，说明哪些数据应该保持不变。
            // 19.2 天气：切换/文案/序列化 + 雨天雨伞涨价
            {
                GameContext d(cfg, rng, bus);
                d.initNewGame();
                d.time->setWeather(1);
                check(d.time->weather() == 1 && std::string(d.time->weatherName()) == "雨",
                      "天气切换 + 文案");
                Json tj = d.time->toJson();
                TimeSystem t2(cfg);
                t2.fromJson(tj);
                check(t2.weather() == 1, "天气随存档走");
                d.market->applyWeather(0);
                // dry 记下没下雨时雨伞的买入价。
                int dry = d.market->buyPrice("store", "umbrella");
                // 让市场按下雨的情况算价。
                d.market->applyWeather(1);
                // wet 记下同一家店同一把伞的新价格。
                int wet = d.market->buyPrice("store", "umbrella");
                // 比较 wet 和 dry，检查雨天的数字有没有变大。
                check(wet > dry, "雨天雨伞买价上浮");
            }

// D09  昀  验证每条回应和两段剧情
// 用独立对局遍历各人物的回答，再分别验证接受、婉拒、读档、下一段预告及期末判定。
// 自测  让陈默达到七十好感，分别在第十四周和第十五周检查故事。
            // 19.3 送礼：专属赠礼出包 + 好感提升；无赠礼拒绝
            {
                GameContext g2(cfg, rng, bus);
                g2.initNewGame(); // 初始在宿舍 → 室友
                g2.player->inventory().add("snack_box", 1, 0.0, 1);
                const int affBefore = g2.npcs->affinity("roommate");
                ActionResult gr = GiftCommand("roommate").execute(g2);
                check(gr.ok, "送礼成功（宿舍 + 零食箱）");
                check(g2.npcs->affinity("roommate") == std::min(100, affBefore + 8),
                      "送礼好感 +giftAffinity");
                // 室友赠礼测试还核对那份零食已经从背包消失。
                check(g2.player->inventory().find("snack_box") == nullptr, "赠礼出包");
                ActionResult gr2 = GiftCommand("roommate").execute(g2);
                check(!gr2.ok, "背包无赠礼 → 拒绝送礼");
            }

// B09  铁  把经济规则变成可重复的检查
// 先设定地点、商品和时间，再分别验证报价、库存、限购与存档。失败路径要同时核对受影响的多个对象。
// 自测  刻意请求多买一件，说明哪些数据应该保持不变。
            // 19.4 每日特惠：onDayTick 摇出组合 + 存档契约 + 75 折生效
            {
                GameContext s1(cfg, rng, bus);
                s1.initNewGame();
                s1.market->onDayTick(); // 每日重摇（含每日特惠）
                check(s1.market->hasSpecial(), "每日特惠已摇出");
                Json mj = s1.market->toJson();
                // 用公开 JSON 契约把特惠固定为 store×umbrella，隔离噪声验证折扣
                mj["specialGoods"] = "umbrella";
                mj["specialLoc"] = "store";
                Market m2(cfg, rng);
                m2.fromJson(mj);
                check(m2.isSpecial("store", "umbrella"), "特惠组合随存档走");
                const int disc = m2.buyPrice("store", "umbrella");
                mj["specialGoods"] = "";
                mj["specialLoc"] = "";
                m2.fromJson(mj);
                const int full = m2.buyPrice("store", "umbrella");
                // 另一项测试比较有无特惠，另做一次以免混淆原因。
                check(disc < full && disc <= full * 3 / 4 + 1, "特惠组合买价 = 75 折");
                check(!m2.hasSpecial() || m2.specialGoods().empty(), "清空后无特惠");
            }

// C12  玺  验证时间边界
// 测试区分操作成功、实际耗时、日期变化和周变化。临近学期结束还要防止重复扣款。
// 自测  将期末周日正常休息与熬夜跨周两条路径放在一起读。
            // 19.5 咖啡提神：-1 咖啡券 +N 体力，不耗时间；边界拒绝
            {
                GameContext cf(cfg, rng, bus);
                cf.initNewGame();
                // 这次先放进两张咖啡券。
                cf.player->inventory().add("coffee_ticket", 2, 0.0, 1);
                // 先花 40 点体力，给恢复留出空间。
                cf.player->energy().spend(40);
                const int eBefore = cf.player->energy().get();
                // 记住喝之前的小时数。
                const int hourBefore = cf.time->hour();
                const Json stockBefore = cf.stock->toJson();
                // 让游戏执行一次提神动作。
                const auto coffee = Session::runAction(cf, CaffeineCommand());
                const auto& cr = coffee.result;
                // 检查没有耗时，没有新随机事件，图表数据也没改变。
                check(!cr.consumedTime && !coffee.event && cf.stock->toJson() == stockBefore,
                      "非耗时提神不推进行情或触发随机事件");
                check(cr.ok, "咖啡提神成功");
                check(cf.player->energy().get() ==
                          std::min(cf.player->energy().max(),
                                   eBefore + cfg.balance().caffeineStamina),
                      "体力恢复 caffeineStamina 点（封顶上限）");
                check(cf.time->hour() == hourBefore, "喝咖啡不耗时间");
                check(cf.player->inventory().find("coffee_ticket")->qty == 1, "咖啡券 -1");
                cf.player->energy().add(100); // 回满（add 自动封顶）
                check(!CaffeineCommand().execute(cf).ok, "满体力喝咖啡 → 拒绝");
                cf.player->energy().spend(40);
                cf.player->inventory().remove("coffee_ticket", 1);
                check(!CaffeineCommand().execute(cf).ok, "无咖啡券 → 拒绝");
            }

// D09  昀  验证每条回应和两段剧情
// 用独立对局遍历各人物的回答，再分别验证接受、婉拒、读档、下一段预告及期末判定。
// 自测  让陈默达到七十好感，分别在第十四周和第十五周检查故事。
            // 19.6 成就：达标解锁 + flag 防重复
            {
                GameContext a1(cfg, rng, bus);
                a1.initNewGame();
                check(a1.checkAchievements().empty(), "初始状态无成就解锁");
                a1.player->wallet().add(6000); // 3000+6000=9000 ≥ first_gold 的 8000
                auto newly = a1.checkAchievements();
                check(newly.size() == 1, "现金达标 → 解锁 1 个成就");
                check(a1.flags->has("ach_first_gold"), "成就 flag 已写入");
                // 成就测试检查同一个成就不能重复解锁。
                check(a1.checkAchievements().empty(), "同一次达不重复解锁");
                const auto before = a1.toJson();
                check(!a1.redeemAchievementCode("SHUALLX") && a1.toJson() == before, "错误暗码不改变当前对局");
                check(a1.redeemAchievementCode("  ShuAll  ") &&
                      a1.unlockedAchievementCount() == static_cast<int>(cfg.achievements().size()) &&
                      a1.checkAchievements().empty(), "暗码解锁配置中的全部成就");
                auto unlocked = a1.toJson();
                check(a1.redeemAchievementCode("SHUALL") && a1.toJson() == unlocked,
                      "成就暗码可以重复输入，结果一致");
                auto unchanged = unlocked;
                unchanged["flags"] = before["flags"];
                check(unchanged == before, "暗码仅写入成就标记");
                GameContext restored(cfg, rng, bus);
                restored.loadFromJson(unlocked);
                check(restored.unlockedAchievementCount() == a1.unlockedAchievementCount(),
                      "成就暗码的解锁状态随存档保留");
            }

// A16  林  验证跨模块规则
// 同一批断言既检查对象创建后的初值，也检查跨日、期末、存档和失败路径。先找测试准备的状态，再看改变了哪一个值。
// 自测  挑一条期末测试，说出输入、预期结果和再次读档后的结果。
            // 19.7 存档槽 3→5：槽 5 可存可读，槽位列表完整
            {
                check(SaveManager::kManualSlots == 5, "手动槽位扩到 5");
                namespace fs = std::filesystem;
                const fs::path tmp = fs::temp_directory_path() / "huangpu_slot5_test";
                std::filesystem::remove_all(tmp); // 干净起步
                SaveManager sm(tmp.string());
                Json data = Json{{"version", 1}, {"meta", Json{{"week", 3}}}};
                std::string err;
                check(sm.save(5, data, &err), "槽 5 保存成功");
                Json back = sm.load(5, &err);
                check(!back.is_null() && back["meta"]["week"] == 3, "槽 5 读回一致");
                check(static_cast<int>(sm.listSlots().size()) ==
                          SaveManager::kManualSlots + 1,
                      "槽位列表 = 自动档 + 5 手动槽");
                GameContext current(cfg, rng, bus);
                current.initNewGame();
                const Json expectedRng = rng.toJson();
                check(sm.saveGame(5, current, err), "完整对局覆盖原有槽位");
                const Json valid = sm.load(5);
                auto loaded = sm.loadGame(5, cfg, rng, bus, err);
                check(loaded && loaded->time->week() == 1 && rng.toJson() == expectedRng,
                      "读回完整对局和随机序列");
                Json legacy = valid;
                legacy["time"].erase("day");
                legacy["time"].erase("hour");
                legacy.erase("stock");
                legacy.erase("rng");
                sm.save(5, legacy);
                loaded = sm.loadGame(5, cfg, rng, bus, err);
                check(loaded && loaded->time->day() == 0 && loaded->time->hour() == 8,
                      "旧版行动点存档补齐星期和时间");
                Json bad = valid;
                bad["time"]["day"] = 7;
                sm.save(5, bad);
                const auto preview = sm.listSlots(&cfg);
                check(!sm.loadGame(5, cfg, rng, bus, err) && preview[5].exists &&
                      preview[5].summary.find("损坏") != std::string::npos,
                      "无效星期显示为损坏，不误报空槽");
                bad = valid;
                // 这里故意把应为数字的小时数改成文字，练习读坏档。
                bad["time"]["weeklyHours"]["自习"] = "错误值";
                sm.save(5, bad);
                const Json beforeLoad = rng.toJson();
                // 同时检查读档失败和随机数状态没有变化。
                check(!sm.loadGame(5, cfg, rng, bus, err) && rng.toJson() == beforeLoad,
                      "子系统恢复中途失败，随机序列不变");
                bad = valid;
                bad["player"].erase("wallet");
                sm.save(5, bad);
                check(!sm.loadGame(5, cfg, rng, bus, err), "有版本号但缺少钱包的档案拒绝载入");
                sm.save(5, valid);
                bad = valid;
                bad["meta"]["location"] = std::string(1, static_cast<char>(0xff));
                check(!sm.save(5, bad, &err) && sm.load(5) == valid,
                      "写入异常时旧文件仍可读");
                fs::remove_all(tmp);
            }

            // 期末的正常睡眠与熬夜跨周都必须结算本周，不启动下一学期。
            {
                EventBus termBus;
                int started = 0;
                termBus.subscribe<WeekStartedEvent>([&](const WeekStartedEvent&) { ++started; });
                GameContext term(cfg, rng, termBus);
                term.initNewGame();
                const int initial = started;
                term.player->study().setScore(43);
                term.time->fromJson(Json{{"week", cfg.balance().weeks}, {"day", 6}, {"hour", 25}});
                const auto out = Session::runAction(term, LearnStockCommand());
                check(out.weekAdvanced && out.fainted && !out.event && term.hasEnded(),
                      "最后一周熬到凌晨正常结束学期，无额外事件");
                const auto report = WeekSettlement(term).run();
                check(report.semesterOver && report.week == cfg.balance().weeks && started == initial,
                      "结算第 18 周，不广播第 19 周开始");
                const auto hasLine = [&](const std::string& text) {
                    return std::any_of(report.lines.begin(), report.lines.end(),
                        [&](const std::string& line) { return line.find(text) != std::string::npos; });
                };
                check(hasLine("43 → 39") && hasLine("考前 39 分，临场表现 -6 分，最终 33 分"),
                      "期末周报分列未学习扣分和考试波动");
            }
        }

    } catch (const std::exception& e) {
        std::cout << "[测试环境异常] " << e.what() << "\n";
        return 2;
    }

    std::cout << "\n==== 测试结果: " << (g_total - g_failed) << "/" << g_total << " 通过 ====\n";
    return g_failed == 0 ? 0 : 1;
}
