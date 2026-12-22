// 功能导读  按人物和话题检查各项回应。关注已经答过与拿到奖励的区别，最后再看恢复存档后能否重复领取。
//
// D09  昀  验证每条回应和两段剧情
// 用独立对局遍历各人物的回答，再分别验证接受、婉拒、读档、下一段预告及期末判定。
// 自测  让陈默达到七十好感，分别在第十四周和第十五周检查故事。
// 独立验收对话配置。每个分支在全新对局中执行，避免跨天或其他事件干扰。
#include <algorithm>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>

#include "actions/Commands.h"
#include "ui/SocialMenu.h"
#include "core/ConfigManager.h"
#include "core/EventBus.h"
#include "core/GameContext.h"
#include "core/Random.h"
#include "player/Player.h"
#include "story/NpcSystem.h"
#include "time/TimeSystem.h"
#include "core/Session.h"
#include "economy/Market.h"
#include "events/EndingJudge.h"
#include "events/EventFactory.h"
#include "events/EventScheduler.h"
#include "events/GameEvent.h"
#include "events/Condition.h"
#include "events/Effect.h"
#include "core/IEffect.h"
#include "player/TradeSystem.h"
#include "story/StoryFlags.h"

static void require(bool condition, const std::string& what) {
    if (!condition) throw std::runtime_error(what);
}

static void checkBranches(const ConfigManager& cfg, const NpcDef& npc, const SocialPoolDef& pool) {
    std::set<std::string> prompts, replies;
    for (const auto& topic : pool.topics) {
        require(prompts.insert(topic.prompt).second, "开场重复：" + topic.prompt);
        std::set<int> scores;
        for (const auto& option : topic.choices) {
            scores.insert(option.delta);
            require(!option.reply.empty() && replies.insert(option.reply).second, "回应缺失或重复：" + option.text);
            Random rng(193);
            EventBus bus;
            GameContext c(cfg, rng, bus);
            c.initNewGame();
            c.locationId = npc.home;
            c.npcs->addAffinity(npc.id, 55);
            int energy = c.player->energy().get(), start = c.time->hour();
            const auto action = SocialPickCommand(npc.id, option.text, option.delta, option.reply);
            const auto result = action.execute(c);
            require(result.ok && result.msg.find(option.reply)!=std::string::npos, "选项的回应不匹配：" + option.text);
            int multiplier = c.time->week()==NpcSystem::birthWeek(npc.id) ? 2 : 1;
            require(c.npcs->affinity(npc.id)==55+option.delta*multiplier, "好感错误：" + option.text);
            require(c.time->hour()==start+cfg.balance().socialHours &&
                    c.player->energy().get()==energy-cfg.balance().socialStamina, "聊天耗时或体力不符");
            if (option.delta==0)
                require(action.execute(c).ok && c.npcs->affinity(npc.id)==55, "同日重复聊天误加好感");
        }
        require(scores==std::set<int>{-5,0,5}, "缺少分支：" + topic.prompt);
    }
    std::cout << npc.name << "  " << prompts.size() << " 段话题，" << replies.size() << " 个回应通过\n";
}

static void checkProgress(const ConfigManager& cfg, const NpcDef& npc, const SocialPoolDef& pool) {
    Random rng(252);
    NpcSystem npcs(cfg);
    std::string last;
    for (int score : {0,19,20,49,50,100}) {
        npcs.addAffinity(npc.id, score-npcs.affinity(npc.id));
        std::set<std::string> expected, seen;
        for (const auto& topic : pool.topics)
            if (topic.minAffinity<=score) expected.insert(topic.prompt);
        for (int i=0; i<250; ++i) {
            const auto topic=npcs.drawTopic(npc.id,rng);
            require(topic.prompt!=last || expected.size()==1,"连续两次同一话题");
            require(topic.choices.size()==3,"选项数错误");
            seen.insert(topic.prompt);
            last=topic.prompt;
        }
        require(seen==expected,"好感门槛与话题不符：" + npc.name);
    }
    EventBus bus;
    GameContext c(cfg,rng,bus);
    c.initNewGame();
    c.locationId=npc.home;
    // 先让这位角色的好感达到 99。
    c.npcs->addAffinity(npc.id,99);
    // 测试只放入 1 份对应的礼物。
    c.player->inventory().add(pool.giftGoods,1,0,1);
    // 送出这份礼物。
    auto gift=GiftCommand(npc.id).execute(c);
    require(gift.ok && !pool.giftReply.empty() && gift.msg.find(pool.giftReply)!=std::string::npos &&
            gift.msg.find("好感 +1")!=std::string::npos && c.npcs->affinity(npc.id)==100, "赠礼与上限不符");
    // 记住第一次送完后的时钟。
    const int time=c.time->hour();
    // 再送一次，检查失败而且时钟没变。
    require(!GiftCommand(npc.id).execute(c).ok && c.time->hour()==time,"重复送出同一份礼物");
    c.player->energy().spend(c.player->energy().get());
    require(!SocialPickCommand(npc.id,"测试",-5).execute(c).ok && c.time->hour()==time &&
            c.npcs->affinity(npc.id)==100,"体力不足仍然消耗时间或好感");
}

// 这组测试从玩家的行动入口开始，覆盖到读档和真实成交，避免只测单个函数。
static void checkStory(const ConfigManager& cfg, const NpcDef& npc, const SocialPoolDef& pool) {
    const bool senior = npc.id == "senior", ticket = npc.id == "xuejie";
    const std::string id = senior ? "senior_notes" : ticket ? "inner_ticket" : "bro_talk";
    const int gate = senior ? 40 : ticket ? 60 : 50;
    // 先试聊天，再试送礼。每种方法各试接受和婉拒，共四种走法。
    for (bool gift : {false, true}) for (int choice : {0, 1}) {
        Random rng(900 + choice);
        EventBus bus;
        GameContext c(cfg, rng, bus);
        c.initNewGame();
        c.locationId = npc.home;
        c.npcs->addAffinity(npc.id, gate - 1);
        require(!c.events->npcStory(c, npc.id), "还差一点好感就提前触发");
        const auto fail = Session::runAction(c, GiftCommand(npc.id));
        require(!fail.result.ok && !fail.event, "没有礼物也触发了剧情");
        const int gain = gift ? pool.giftAffinity : (NpcSystem::birthWeek(npc.id) == 1 ? 10 : 5);
        c.npcs->addAffinity(npc.id, 1 - gain);
        c.player->inventory().add(pool.giftGoods, 1, 0, 1);
        // 这里让程序真的走一次行动流程。这样才能知道调度器有没有接住刚才的动作。
        auto out = gift ? Session::runAction(c, GiftCommand(npc.id))
                        : Session::runAction(c, SocialPickCommand(npc.id, "聊天", 5));
        require(out.result.ok && c.npcs->affinity(npc.id) == gate, "没有刚好到达门槛");
        require(out.event && out.event->id == id && out.event->once, "没有优先触发本人的故事");
        c.locationId = senior ? "dorm" : "library";
        require(!out.event->canTrigger(c), "地点错误仍可触发");
        c.locationId = npc.home;
        Session::applyChoice(c, *out.event, -1);
        require(!c.flags->has("evt_done_" + id), "无效输入不应代替玩家做选择");
        const auto reply = Session::applyChoice(c, *out.event, choice);
        // 看两张记录。第一张问“答过吗”，第二张问“答应了吗”。拒绝时，答案分别是“是”和“否”。
        require(c.flags->has("evt_done_" + id) && c.flags->has(id) == (choice == 0), "把完成当成了奖励");
        require(choice == 0 || (!out.event->choices[1].reply.empty() &&
                reply.find(out.event->choices[1].reply) != std::string::npos), "缺少婉拒回应");
        const int expected = gate + (choice == 0 ? (senior ? 8 : ticket ? 0 : 10) : 0);
        require(c.npcs->affinity(npc.id) == expected, "支线好感错误");
        // 把此刻的状态记下来。下面先试重复回答，再把这些数据交给一个新对象。
        const auto saved = c.toJson();
        out.event->apply(c);
        require(c.toJson() == saved, "重复选择会改变结果");
        GameContext back(cfg, rng, bus);
        back.loadFromJson(saved);
        // 读回以后再找同一个故事，应该找不到。之前答应过的奖励仍然在。
        require(!back.events->npcStory(back, npc.id) && back.flags->has(id) == (choice == 0),
                "读档重复触发或丢失选择");
        if (!ticket && !senior) continue;
        const std::string goods = senior ? "kaoyan_notes" : "show_ticket";
        const int base = senior ? back.market->buyPrice(npc.home, goods) : back.market->sellPrice(npc.home, goods);
        const double factor = senior ? cfg.balance().kaoyanDiscount : cfg.balance().innerTicketBonus;
        const int price = choice == 0 ? static_cast<int>(base * factor) : base;
        const auto rows = back.trade->listings(back);
        const auto it = std::find_if(rows.begin(), rows.end(), [&](const auto& row){return row.goods->id == goods;});
        require(it != rows.end() && (senior ? it->buyPrice : it->sellPrice) == price, "市场没有显示人物价格");
        if (ticket) back.player->inventory().add(goods, 1, 0, 1);
        // 让程序买一份资料或卖一张门票。接下来会把实际金额和刚才的报价做比较。
        const auto receipt = senior ? back.trade->buy(back, goods, 1) : back.trade->sell(back, goods, 1);
        require(receipt.ok && receipt.amount == price, "报价和成交不一致");
    }
    std::cout << npc.name << " 聊天、赠礼、接受、婉拒、读档通过\n";
}

static void checkEndingsAndTime(const ConfigManager& cfg) {
    Random rng(78);
    EventBus bus;
    GameContext c(cfg,rng,bus);
    c.initNewGame();
    auto ending = [&]() { return EndingJudge::judge(c)->id; };
    require(ending()=="beyond", "缺少兜底结局");
    c.player->wallet().add(60000-c.player->wallet().get());
    c.npcs->addAffinity("xuejie",79);
    require(ending()=="steady", "资产与好感达标时应站稳脚跟");
    c.npcs->addAffinity("xuejie",1);
    // 先给内部票标记。只有这个记号，还不能和罗露西一起摆摊。
    c.flags->set("inner_ticket");
    require(ending()=="steady", "内部票不能替代入社资格");
    c.player->addStudy(90 - c.player->studyScore());
    require(ending()=="scholar", "达到学业门槛时应优先于站稳脚跟");
    c.flags->set("failed");
    require(ending()=="beyond", "挂科后不能进入学业结局");
    // 其他条件齐了，再补上入社记号。接下来才会找到“校园合伙人”。
    c.flags->set("club_member");
    require(ending()=="partner", "资产六万且入社、好感八十时合伙人优先");
    c.flags->set("bankrupt");
    require(c.hasEnded() && ending()=="bankrupt", "破产应提前结束");
    c.flags->set("sudden_death");
    require(ending()=="sudden_death", "提前结局优先级错误");

    GameContext late(cfg,rng,bus);
    late.initNewGame();
    late.npcs->addAffinity("roommate",50);
    late.time->fromJson(Json{{"week", 2}, {"day", 6}, {"hour", 25}});
    auto out=Session::runAction(late,SocialPickCommand("roommate","聊天",5));
    require(out.weekAdvanced && out.fainted && !out.event, "跨周昏迷时误弹剧情");
    GameContext saved(cfg,rng,bus);
    saved.loadFromJson(late.toJson());
    require(saved.player->energy().max()==late.player->energy().max(), "读档清除了本周体力惩罚");
    saved.player->energy().reduceMax(saved.player->energy().max()-cfg.balance().faintMaxStaminaLoss);
    saved.time->spendHours(18);
    std::string feedback;
    saved.handleFaintAndAdvance(feedback);
    // 这次体力上限已经是零。测试要求游戏停下来，并且不能再执行睡觉命令。
    require(saved.hasEnded() && EndingJudge::judge(saved)->id=="sudden_death" &&
            !Session::runAction(saved,SleepCommand()).result.ok, "零上限后仍可行动");
    const auto events = EventFactory::buildAll(cfg);
    int fixed=0, random=0, npc=0;
    for (const auto& ev:events) {
        if (dynamic_cast<const FixedEvent*>(ev.get())) ++fixed;
        if (dynamic_cast<const RandomEvent*>(ev.get())) ++random;
        if (dynamic_cast<const NpcEvent*>(ev.get())) ++npc;
        require(!ev->text.empty() && !ev->choices.empty(), "空事件");
    }
    require(fixed==7 && random==19 && npc==6, "本版事件配置数量变化，请检查支线");
    std::cout << "六个结局、优先级、跨周、体力读档和配置校验通过\n";
}

// 同一份测试表覆盖三位同学。每次从独立对局开始，验证第二段的时间边界。
static void checkArcs(const ConfigManager& cfg) {
    struct Route { std::string who, place, id; int week, gate; };
    const Route routes[] = {{"roommate","dorm","bro_plan",12,80},
                            {"senior","library","senior_exam",15,70},
                            {"xuejie","club","xuejie_stall",10,80}};
    for (const auto& r : routes) {
        Random rng(66);
        EventBus bus;
        GameContext c(cfg,rng,bus);
        c.initNewGame();
        c.locationId = r.place;
        auto story = [&]() { return c.events->npcStory(c, r.who); };
        auto week = [&](int w) { c.time->fromJson(Json{{"week",w},{"day",0},{"hour",9}}); };
        require(c.events->arcs().size()==3,"剧情线数量错误");
        c.npcs->addAffinity(r.who, r.gate);
        const auto* first = story();
        require(first && first->minAffinity < r.gate,"跳过了第一段");
        Session::applyChoice(c,*first,1);
        week(r.week - 1);
        require(!story(),"第二段过早触发");
        // 还差一周时，不应弹出第二个故事。但打开社交菜单，应该能看见它的预告。
        const auto* preview = c.events->npcStory(c, r.who, true);
        require(preview && preview->id == r.id, "未到开放周时应能预告下一段");
        week(r.week);
        c.npcs->addAffinity(r.who, r.gate-1-c.npcs->affinity(r.who));
        require(!story(),"好感不够时触发");
        auto result = Session::runAction(c,SocialPickCommand(r.who,"聊天",1));
        require(result.event && result.event->id==r.id,"没有在本次聊天触发第二段");
        Session::applyChoice(c,*result.event,0);
        require(!story() && !c.events->npcStory(c,r.who,true),"完成后仍然重复邀请");
    }
    Random rng(19);
    EventBus bus;
    GameContext c(cfg,rng,bus);
    c.initNewGame();
    c.time->fromJson(Json{{"week",11},{"day",0},{"hour",8}});
    // 重新建立索引后，旧的固定事件和人物线不应重复登记。
    c.events->buildFromConfig();
    require(c.events->arcs().size() == 3, "重建后人物线数量错误");
    const auto fixed=c.events->fixedForWeek(11,c);
    require(fixed.size()==1 && fixed.front()->id=="w11_chrysanthemum","没有菊文化节");
    auto& e=c.player->energy();
    e.spend(e.get()-3);
    StaminaEffect(-10).apply(c);
    require(e.get()==0,"体力下限错误");
    StaminaEffect(200).apply(c);
    require(e.get()==e.max(),"体力上限错误");
    std::cout << "三条剧情的第二段、菊文化节与体力边界通过\n";
}

// 按钮和快捷键的编号相同。选命令只读菜单，真正执行时才消耗物品。
static void checkMenu(const ConfigManager& cfg, const NpcDef& npc, const SocialPoolDef& pool) {
    Random rng(193);
    EventBus bus;
    GameContext c(cfg, rng, bus);
    c.initNewGame();
    c.locationId = "canteen";
    const auto empty = SocialMenu::open(c);
    require(!empty.npc && !empty.choose(1), "无人时不能聊天");
    c.locationId = npc.home;
    const auto menu = SocialMenu::open(c);
    require(menu.npc && menu.npc->id == npc.id, "人物与地点不符");
    // 0、5 不是有效选项。这个背包里也没有礼物，所以 4 同样不会生成命令。
    require(!menu.choose(0) && !menu.choose(4) && !menu.choose(5), "无礼物或越界选项仍能提交");
    for (int i = 1; i <= 3; ++i) {
        auto command = menu.choose(i);
        require(command && command->name() == "社交", "没有生成聊天命令");
        const auto result = command->execute(c);
        require(result.ok && result.msg.find(menu.topic.choices[i - 1].reply) != std::string::npos,
                "打乱选项后回应错位");
    }
    auto& bag = c.player->inventory();
    bag.add(pool.giftGoods, 1, 0, 1);
    // 先选中礼物。接下来检查背包里的礼物还在不在。
    auto gift = SocialMenu::open(c).choose(4);
    require(gift && bag.find(pool.giftGoods), "选中礼物时提前扣除了物品");
    // 执行送礼后，礼物才从背包消失。再执行一次，接下来要求它失败。
    require(gift->execute(c).ok && !bag.find(pool.giftGoods), "执行送礼后没有消耗物品");
    require(!gift->execute(c).ok, "同一份礼物被送了两次");
}

int main() {
    try {
        ConfigManager cfg("data");
        for (const auto& npc:cfg.npcs()) {
            const auto* pool=cfg.socialPool(npc.id);
            require(pool && !pool->topics.empty(), "缺少话题：" + npc.name);
            checkMenu(cfg,npc,*pool);
            checkBranches(cfg,npc,*pool);
            checkProgress(cfg,npc,*pool);
            checkStory(cfg,npc,*pool);
        }
        checkArcs(cfg);
        checkEndingsAndTime(cfg);
        std::cout << "社交专项测试通过\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
