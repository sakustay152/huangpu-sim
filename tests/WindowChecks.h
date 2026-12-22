// 功能导读  这是编入窗口程序的自测入口。寻找 sfCheck 的两个参数，前者是要求成立的判断，后者说明检查内容。
// 跨文件追踪  F26。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
//
#pragma once
// 独立的回归用例。只在 --selftest 入口执行，正式游戏不创建测试存档。
// ============================================================
// --selftest：不开窗口/不发声，把 GUI 层的流程编排完整跑一遍
// ============================================================
namespace {
int g_sfFailed = 0;
int g_sfTotal = 0;
void sfCheck(bool cond, const std::string& what) {
    ++g_sfTotal;
    // 条件成立就显示 PASS，不成立就显示 FAIL。
    std::cout << (cond ? "  [PASS] " : "  [FAIL] ") << what << "\n";
    // 失败时把失败次数加 1。
    if (!cond) ++g_sfFailed;
}
} // namespace

// F26.07  这里是另一组无需显示窗口的逻辑检查。它验证按钮和页面状态，不能替代对实机画面和声音的观察。
static int runSelfTest() {
    std::cout << "GUI 自测（逻辑层，无窗口无音频）\n";
    GuiApp& app = *g_app;
    try {
        // 1. 新游戏
        app.newGame();
        sfCheck(app.ctx != nullptr, "新游戏创建 GameContext");
        sfCheck(app.sc == SC_CAMPUS, "新游戏进入校园屏");
        sfCheck(app.ctx->time->week() == 1, "第 1 周开始");
        GameContext& ctx = *app.ctx;

        // 2. 固定事件（开学）弹窗 → 选择第一项
        if (app.evCur_) {
            sfCheck(app.evCur_->choices.size() >= 1, "开学事件带选项");
            int n = static_cast<int>(app.evCur_->choices.size());
            app.evResult_ = Session::applyChoice(ctx, *app.evCur_, 0);
            app.evResolved_ = true;
            sfCheck(ctx.flags->has("evt_done_" + app.evCur_->id), "事件选择写入 flag");
            app.closeEvent();
            (void)n;
        } else {
            sfCheck(false, "开学事件弹窗");
        }

        // 3. 移动 → 学习
        ActionResult mv = MoveCommand("library").execute(ctx);
        sfCheck(mv.ok && ctx.locationId == "library", "移动到图书馆");
        int scoreBefore = ctx.player->studyScore();
        ActionResult st = StudyCommand().execute(ctx);
        sfCheck(st.ok && ctx.player->studyScore() == scoreBefore + ctx.config.balance().studyGain,
                "学习 +平时分");

        // 4. 社交（在图书馆对学长）+ 送礼前置
        ActionResult sp = SocialPickCommand("senior", "请教考研经验", 5).execute(ctx);
        sfCheck(sp.ok, "社交执行成功");
        ctx.player->inventory().add("milk_tea", 1, 0.0, 1);
        ctx.player->inventory().add("coffee_ticket", 2, 0.0, 1);

        // 5. 市场交易（教育超市买卖咖啡券）
        ActionResult mv2 = MoveCommand("store").execute(ctx);
        sfCheck(mv2.ok, "移动到教育超市");
        TradeResult tb = ctx.trade->buy(ctx, "coffee_ticket", 2);
        sfCheck(tb.ok, "买入咖啡券 x2");
        TradeResult ts = ctx.trade->sell(ctx, "coffee_ticket", 1);
        sfCheck(ts.ok, "卖出咖啡券 x1");

        // 6. 炒股：买入 → 清仓
        const auto walletBefore=ctx.player->wallet().get();
        const auto energyBeforeOrder=ctx.player->energy().get();
        const auto untouched=ctx.stock->toJson();
        sfCheck(!ctx.stock->buy(ctx,1).ok && !ctx.stock->buy(ctx,walletBefore+999).ok &&
                ctx.player->energy().get()==energyBeforeOrder && ctx.player->wallet().get()==walletBefore &&
                ctx.stock->toJson()==untouched && !ctx.flags->has("stock_traded"),
                "无效订单不扣体力、现金或解锁成就");
        const auto maxBudget=ctx.stock->maxBuyBudget(walletBefore);
        const auto maximum=ctx.stock->quoteBuy(maxBudget);
        sfCheck(maximum.shares>0 && maximum.cash<=walletBefore &&
                (maxBudget==walletBefore || ctx.stock->quoteBuy(maxBudget+1).cash>walletBefore),
                "最大买入自动预留佣金");
        const auto estimate=ctx.stock->quoteBuy(100);
        TradeResult sb = ctx.stock->buy(ctx, 100);
        sfCheck(sb.ok && walletBefore-ctx.player->wallet().get()==estimate.cash &&
                ctx.stock->shares()==estimate.shares, "买入实扣与试算一致");
        const auto saleEstimate=ctx.stock->quoteSale(ctx.stock->shares(),ctx.stock->price());
        sfCheck(sb.ok && ctx.stock->shares() > 0, "炒股买入建仓");
        TradeResult ss = ctx.stock->sellAll(ctx);
        sfCheck(ss.ok && ctx.stock->shares() == 0, "清仓平掉");
        sfCheck(ctx.player->wallet().get()==walletBefore-estimate.cash+saleEstimate.proceeds-estimate.loan,
                "清仓实收与试算一致");

        // 7. 咖啡提神
        int energyBefore = ctx.player->energy().get();
        ActionResult cf = CaffeineCommand().execute(ctx);
        sfCheck(cf.ok && ctx.player->energy().get() >= energyBefore, "咖啡提神回体力");

        // 8. 回宿舍睡觉 → 次日 8:00
        ActionResult mv3 = MoveCommand("dorm").execute(ctx);
        sfCheck(mv3.ok, "回宿舍");
        ActionResult sl = SleepCommand().execute(ctx);
        sfCheck(sl.ok && ctx.time->hour() == 8, "睡觉推进到次日 8:00");

        // 9. 快进到周日结算
        app.finishWeekNow();
        sfCheck(app.repActive_, "周结算弹出周报");
        sfCheck(!app.rep_.lines.empty(), "周报非空");
        sfCheck(ctx.time->week() >= 2, "进入第 2 周");
        onButton(B_REP_OK, 0); // 关闭周报（若有固定事件则入队）
        while (app.evCur_) {
            app.evResult_ = Session::applyChoice(ctx, *app.evCur_, 0);
            app.evResolved_ = true;
            app.closeEvent();
        }

        // 10. 存档/读档往返
        int moneyBefore = ctx.player->wallet().get();
        std::string err;
        sfCheck(app.saveGame(3, err), "保存到槽位 3");
        int weekBefore = ctx.time->week();
        ctx.player->wallet().add(777);
        sfCheck(app.loadGame(3, err), "读档槽位 3");
        sfCheck(app.ctx->player->wallet().get() == moneyBefore && app.ctx->time->week() == weekBefore,
                "读档后钱/周数一致");

        // 11. 成就：达标解锁，flag 防重复（股市买入已顺带解锁"初入股海"）
        auto newly = app.ctx->checkAchievements();
        app.ctx->player->wallet().add(20000); // 总资产超 8000
        newly = app.ctx->checkAchievements();
        sfCheck(!newly.empty(), "现金达标解锁成就");
        sfCheck(app.ctx->flags->has("ach_first_gold"), "成就 flag 写入");
        sfCheck(app.ctx->checkAchievements().empty(), "不重复解锁");
        app.saveGame(3, err); // 重存槽 3：带已解锁成就，供 GUI 成就页视觉验证

        // 12f. 股市 v1.2.3 新系统（成交量/账本/追保/盘前跳空/涨跌停）
        {
            // 成交量：每次 tick 出柱
            app.ctx->stock->onTick(*app.ctx);
            sfCheck(app.ctx->stock->bars().back().v > 0, "K 线带成交量（>0）");
            // 手续费：佣金最低 ¥5 计提（买 1000 元成本 → 佣金 max(5, 0.8) = 5）
            const long long feeBefore = app.ctx->stock->totalFees();
            const int rtBefore = app.ctx->stock->roundTrips();
            TradeResult tb = app.ctx->stock->buy(*app.ctx, 1000);
            sfCheck(tb.ok && app.ctx->stock->totalFees() >= feeBefore + 5, "买入佣金最低 ¥5 计提");
            TradeResult ts = app.ctx->stock->sellAll(*app.ctx);
            sfCheck(ts.ok && app.ctx->stock->roundTrips() == rtBefore + 1, "清仓 → 账本回合 +1");
            sfCheck(app.ctx->stock->totalFees() >= feeBefore + 10,
                    "卖出佣金 + 印花税计入累计手续费");
            sfCheck(app.ctx->stock->marginCallLevel() == 0, "空仓 → 无追保预警");
            // 盘前跳空：安全调用 + 价格仍为正
            app.ctx->stock->onNewDay(*app.ctx);
            sfCheck(app.ctx->stock->price() > 0.4 && app.ctx->stock->price() < 999.0,
                    "盘前跳空后价格在合法区间");
            // 涨跌停：全部 K 线收盘涨跌幅 ≤ ±10%
            bool limitOk = true;
            const auto& bars = app.ctx->stock->bars();
            for (std::size_t i = 1; i < bars.size(); ++i)
                if (bars[i].o > 0 && std::fabs(bars[i].c / bars[i].o - 1.0) > 0.101)
                    limitOk = false;
            sfCheck(limitOk, "全部 K 线收盘涨跌幅 ≤ ±10%（涨跌停板）");
        }

        // 12g. 整体版新机制（大宗折扣/通胀/情报翻倍/生日周/社交疲劳/坏档守门）
        {
            auto drain = [&app]() { // 随机事件弹窗排空（避免阻塞后续 performAction）
                while (app.evCur_) app.closeEvent();
            };
            // R2 通胀：week1 → week18 同参数比价（期间不重摇噪声/趋势）
            app.ctx->market->syncWeek(1);
            const int p1 = app.ctx->market->buyPrice("store", "coffee_ticket");
            app.ctx->market->syncWeek(18);
            const int p18 = app.ctx->market->buyPrice("store", "coffee_ticket");
            sfCheck(p18 > p1, "通货膨胀：期末物价高于期初");
            app.ctx->market->syncWeek(app.ctx->time->week());
            // R3 好友密报：追加后情报 2 条
            app.ctx->market->rollRumor();
            app.ctx->market->rollExtraRumor();
            sfCheck(app.ctx->market->rumorTexts().size() == 2, "好友密报 → 情报两条");
            // R6 生日周：确定性 + 区间合法
            sfCheck(NpcSystem::birthWeek("roommate") == NpcSystem::birthWeek("roommate") &&
                        NpcSystem::birthWeek("roommate") >= 1 &&
                        NpcSystem::birthWeek("roommate") <= 16,
                    "NPC 生日周确定性散列（1..16）");
            // R1 大宗折扣：去超市买入 10+ 件享受 95 折
            app.performAction(std::make_unique<MoveCommand>("store"));
            drain();
            bool bulkTested = false;
            for (const auto& li : app.ctx->market->listAt(app.ctx->locationId)) {
                if (!li.canBuy || li.quotaLeft < 5 || li.buyPrice < 3) continue;
                if (app.ctx->player->wallet().get() < li.buyPrice * 5) continue;
                TradeResult rb = app.ctx->trade->buy(*app.ctx, li.goods->id, 5);
                if (!rb.ok) {
                    std::cout << "  [dbg] 大宗尝试 " << li.goods->id << " 失败: " << rb.msg << "\n";
                    continue;
                }
                bulkTested = rb.msg.find("大宗折扣") != std::string::npos;
                if (!bulkTested)
                    std::cout << "  [dbg] 大宗尝试 " << li.goods->id << " 成功但无折扣标记: " << rb.msg << "\n";
                break;
            }
            sfCheck(bulkTested, "单次买入 ≥5 件触发大宗折扣 95 折");
            // R5 社交疲劳：回宿舍对室友连聊两次，第二次收益不高于第一次
            app.performAction(std::make_unique<MoveCommand>("dorm"));
            drain();
            const int aff0 = app.ctx->npcs->affinity("roommate");
            const SocialPickCommand s1("roommate", "闲聊一", 5);
            s1.execute(*app.ctx);
            const int aff1 = app.ctx->npcs->affinity("roommate");
            const SocialPickCommand s2("roommate", "闲聊二", 5);
            s2.execute(*app.ctx);
            const int aff2 = app.ctx->npcs->affinity("roommate");
            sfCheck((aff1 - aff0) >= (aff2 - aff1), "社交疲劳：同一天第二次收益不增");
            // R17 坏档守门：读失败/空槽不影响当前对局
            const int moneyNow = app.ctx->player->wallet().get();
            std::string err2;
            if (app.saves.load(5, &err2).is_null()) sfCheck(!app.loadGame(5, err2), "空槽读档安全失败");
            else app.saves.remove(5, &err2);
            sfCheck(app.ctx->player->wallet().get() == moneyNow, "读档失败不影响当前对局");
        }

        // 12b. 消息日志（R3）+ BGM 跟随地点（不同地点不同主题）
        const size_t logBefore = app.msgLog_.size();
        app.performAction(std::make_unique<StudyCommand>());
        sfCheck(app.msgLog_.size() > logBefore, "行动写入消息日志");
        sfCheck(app.msgLog_.size() <= 30, "消息日志上限 30 条");
        sfCheck(audio::currentTrack() == "campus", "宿舍 → 校园默认主题");
        app.performAction(std::make_unique<MoveCommand>("library"));
        while (app.evCur_) app.closeEvent(); // 随机事件排空（不阻塞后续行动）
        // 这项检查核对移动到图书馆后，程序记住的曲目名是否正确。
        sfCheck(audio::currentTrack() == "library", "移动到图书馆 → BGM 换图书馆主题");
        app.performAction(std::make_unique<MoveCommand>("dorm"));
        while (app.evCur_) app.closeEvent();
        sfCheck(audio::currentTrack() == "campus", "回宿舍 → BGM 换回校园主题");

        // 12c. GUI 配置持久化（R6）
        audio::setMuted(true);
        audio::setVolume(3);
        app.saveGuiConfig();
        audio::setMuted(false);
        audio::setVolume(0);
        app.loadGuiConfig();
        sfCheck(audio::muted() && audio::volume() == 3, "静音/音量配置往返一致");
        audio::setMuted(false);
        audio::setVolume(2);
        app.saveGuiConfig(); // 恢复默认，避免污染后续运行

        // 12d. 音轨系统（地点→音轨映射 + 切换只记录名，无音频时安全）
        sfCheck(std::string(audio::trackForLocation("library")) == "library",
                "图书馆 → library 主题");
        sfCheck(std::string(audio::trackForLocation("dorm")) == "campus" &&
                    std::string(audio::trackForLocation("nowhere")) == "campus",
                "宿舍/未知地点 → 校园默认主题");
        audio::switchTrack("stock");
        sfCheck(audio::currentTrack() == "stock", "音轨名切换成功（无音频初始化也安全）");
        audio::switchTrack("campus");

        // 12e. 存档删除（R7）
        sfCheck(app.saveGame(4, err), "保存槽 4 供删除测试");
        sfCheck(app.saves.remove(4, &err), "删除槽 4");
        sfCheck(app.saves.load(4, &err).is_null(), "删除后读档返回空");
        sfCheck(app.saves.remove(4, &err), "重复删除（不存在视为成功）");

        // 12. 成就数据带 hint（GUI 展示获取条件用）
        bool hasHint = true;
        for (const auto& a : app.cfg.achievements())
            if (a.hint.empty()) hasHint = false;
        sfCheck(hasHint, "全部成就带 hint 获取条件文本");

        // 杠杆买入、跨周利息与强平账本采用同一个净现金口径。
        {
            Random testRng(193);
            EventBus testBus;
            GameContext financed(app.cfg, testRng, testBus);
            financed.initNewGame();
            financed.stock->setLeverage(5);
            const int before = financed.player->wallet().get();
            const auto q = financed.stock->quoteBuy(600);
            const auto order = financed.stock->buy(financed, 600);
            sfCheck(order.ok && q.loan > 0 && q.loan == financed.stock->loan() &&
                    before - financed.player->wallet().get() == q.cash,
                    "杠杆买入与试算一致");
            const auto expectedInterest = financed.stock->weeklyInterest(q.loan);
            const auto interest = financed.stock->chargeWeeklyInterest();
            sfCheck(expectedInterest > 0 && interest == expectedInterest &&
                    financed.stock->loan() == q.loan + interest, "融资周息与试算一致");
            financed.stock->applyExternalShock(financed, 0.6);
            const auto pnl = financed.player->wallet().get() - before;
            sfCheck(financed.stock->shares() == 0 && financed.stock->loan() == 0 &&
                    pnl < -q.cash && financed.stock->realizedTotal() == pnl &&
                    financed.player->incomeStock() == pnl, "爆仓亏损包含融资缺口");
        }

        // 13. 结局判定 + 重新开局
        app.ctx->flags->set("bankrupt");
        app.checkBankruptcy();
        sfCheck(app.endingActive(), "破产 flag → 结局激活");
        sfCheck(app.ending_ != nullptr && app.endingPage_ == 0, "结局页 0（结局文本）");
        onButton(B_END_NEXT, 0);
        sfCheck(app.endingPage_ == 1, "结局页 1（重新开局）");
        onButton(B_END_RESTART, 0);
        sfCheck(!app.endingActive() && app.ctx && app.ctx->time->week() == 1, "重新开局回到第 1 周");
        // 新局复现答辩的键盘交易，并验证长按不会重复提交或代替确认。
        onKey('1', false);
        onKey(VK_RETURN, false);
        onKey('X', false);
        auto& trading = *app.ctx;
        const int cash = trading.player->wallet().get();
        const int energy = trading.player->energy().get();
        onKey('9', false);
        sfCheck(app.inputActive_ && app.inputStr_.empty(), "金额快捷键进入空白输入");
        onKey(VK_NUMPAD1, false);
        onButton(B_ST_B1, 0);
        onButton(B_ST_BALL, 0);
        sfCheck(!app.confirm_.active && trading.player->wallet().get() == cash &&
                trading.stock->shares() == 0 && app.inputStr_ == "1",
                "编辑自定义金额时忽略快捷交易，保留金额草稿");
        onKey(VK_RETURN, false);
        sfCheck(app.inputActive_ && app.inputStr_ == "1" &&
                app.stFeedback_.find("买入失败") != std::string::npos &&
                trading.player->wallet().get() == cash &&
                trading.player->energy().get() == energy && trading.stock->shares() == 0,
                "一元拒单保留草稿、现金、体力和持仓");
        onKey(VK_ESCAPE, false);
        onKey(VK_ESCAPE, true);
        sfCheck(!app.inputActive_ && app.sc == SC_STOCK, "长按 Esc 不会从金额框退到校园");
        const auto quote = trading.stock->quoteBuy(100);
        onKey('1', false);
        onKey('1', true);
        sfCheck(trading.stock->shares() == quote.shares &&
                cash - trading.player->wallet().get() == quote.cash,
                "长按快捷买入只成交一次");
        onKey('4', false);
        onKey(VK_RETURN, true);
        sfCheck(app.confirm_.active && trading.stock->shares() == quote.shares,
                "自动重复的回车不会确认清仓");
        onKey(VK_RETURN, false);
        sfCheck(!app.confirm_.active && trading.stock->shares() == 0, "重新按回车后清仓");
        onKey(VK_ESCAPE, false);
        onKey('X', false);
        sfCheck(app.stFeedback_ == GuiApp::kStockIntro && !app.msgLog_.empty(),
                "重新进入股市时恢复操作提示，保留消息日志");
        onKey(VK_ESCAPE, false);
        onKey('A', false);
        const auto savedBeforeCode = app.ctx->toJson();
        onKey(VK_F8, false);
        onKey('X', false);
        onKey(VK_RETURN, false);
        sfCheck(app.achievementCodeActive_ && app.ctx->toJson() == savedBeforeCode,
                "暗码输入拒绝无效值并保留当前对局");
        for (const char key : std::string("SHUALL")) onKey(key, false);
        onKey(VK_RETURN, false);
        sfCheck(!app.achievementCodeActive_ &&
                app.ctx->unlockedAchievementCount() == static_cast<int>(app.cfg.achievements().size()),
                "通过成就页暗码解锁全部成就");
        onButton(B_END_TITLE, 0);

        // 昀：复现答辩档中的按键，检查先显示礼物回应，再打开人物邀请。
        app.newGame();
        onKey('1', false);
        onKey(VK_RETURN, false);
        app.ctx->locationId = "library";
        app.ctx->npcs->addAffinity("senior", 32);
        app.ctx->player->inventory().add("coffee_ticket", 1, 0, 1);
        onKey('5', false);
        onKey('4', false);
        sfCheck(!app.soFeedback_.empty() && !app.evCur_ && app.evQueue_.size()==1 &&
                // 先检查好感是否从 32 加到了 40。此时要让人先读完陈默收礼的回答。
                app.ctx->npcs->affinity("senior")==40, "先读陈默收下咖啡的回应");
        onKey('4', false);
        onKey(VK_RETURN, false);
        sfCheck(app.evCur_ && app.evCur_->id=="senior_notes" && app.evQueue_.empty(),
                "重复按键只收到一次资料柜邀请");
        onKey('1', false);
        onKey(VK_RETURN, false);
        sfCheck(app.ctx->flags->has("senior_notes") && app.ctx->npcs->affinity("senior")==48 &&
                app.saveGame(4, err) && app.loadGame(4, err) &&
                // 接受邀请再读档，检查同一件事不会出现第二次。
                !app.ctx->events->npcStory(*app.ctx, "senior"), "陈默好感 48，读档后支线不重复");

        // 同一周末分别走快进、自然睡眠、读档三条路径。
        app.newGame();
        onKey('1', false);
        onKey(VK_RETURN, false);
        app.ctx->time->fromJson(Json{{"week", 7}, {"day", 6}, {"hour", 8}});
        app.finishWeekNow();
        sfCheck(app.repActive_ && !app.evCur_, "第 7 周快进先展示周报");
        onButton(B_REP_OK, 0);
        // 这项检查核对关闭周报后出现的是不是期中事件。
        sfCheck(app.evCur_ && app.evCur_->id == "w8_midterm", "关闭周报立即出现期中事件");
        sfCheck(app.loadGame(0, err) && app.evCur_ && app.evCur_->id == "w8_midterm",
                "自动档恢复待选期中事件");
        onButton(B_EV_CHOICE, 0);
        onButton(B_EV_OK, 0);
        sfCheck(app.saveGame(4, err) && app.loadGame(4, err) && !app.evCur_ &&
                app.ctx->flags->has("evt_done_w8_midterm"), "手动读档不重复已完成的期中选择");
        const Json autoBefore = app.saves.load(0);
        onButton(B_C_SAVE, 0);
        onKey('0', false);
        sfCheck(!app.confirm_.active && app.saves.load(0) == autoBefore, "键盘不能手动覆盖自动档");
        const Json manualBefore = app.saves.load(4);
        app.ctx->player->wallet().add(99);
        onKey('4', false);
        sfCheck(app.confirm_.active, "覆盖手动档需要确认");
        onKey(VK_ESCAPE, false);
        sfCheck(!app.confirm_.active && app.saves.load(4) == manualBefore, "取消覆盖保留原手动档");
        onKey('4', false);
        onKey(VK_RETURN, false);
        sfCheck(app.saves.load(4)["meta"]["money"] == app.ctx->player->wallet().get(),
                "确认后仅更新指定槽位");
        onKey(VK_ESCAPE, false);
        const Json beforeBadLoad = app.ctx->toJson();
        const Json rngBeforeBadLoad = app.rng.toJson();
        app.saves.save(5, Json{{"version", 1}});
        sfCheck(!app.loadGame(5, err) && app.ctx->toJson() == beforeBadLoad &&
                app.rng.toJson() == rngBeforeBadLoad, "缺字段坏档不改当前进度与随机状态");
        app.saves.remove(5);
        app.saves.remove(4);
        app.ctx->time->fromJson(Json{{"week", app.cfg.balance().weeks}, {"day", 6}, {"hour", 8}});
        onButton(B_C_SLEEP, 0);
        sfCheck(app.repActive_ && app.rep_.week == app.cfg.balance().weeks &&
                app.endAfterRep_ && !app.evCur_, "期末周日睡觉展示最后一份周报");
        onButton(B_REP_OK, 0);
        sfCheck(app.endingActive() && !app.repActive_, "期末周报关闭后直接查看结局");
        const int finalCash = app.ctx->player->wallet().get();
        const auto* finalEnding = app.ending_;
        app.backToTitle();
        sfCheck(app.loadGame(0, err) && app.endingActive() && app.ending_ == finalEnding &&
                app.ctx->player->wallet().get() == finalCash && !app.repActive_,
                "期末自动档恢复相同结局，不重复扣款");
        app.backToTitle();
        sfCheck(app.sc == SC_TITLE && !app.ctx, "回标题清空对局");
    } catch (const std::exception& e) {
        sfCheck(false, std::string("自测异常: ") + e.what());
    }
    std::cout << "==== GUI 自测结果: " << (g_sfTotal - g_sfFailed) << "/" << g_sfTotal << " 通过 ====\n";
    return g_sfFailed == 0 ? 0 : 1;
}
