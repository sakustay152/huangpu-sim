// 功能导读  按地点找工资区间，依次看学长好感和开工体力。工作命令还负责推进时间并处理额外小费。
// 跨文件追踪  F09。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/player/JobSystem.h
//
// C07  玺  让工作与学习各自处理条件
// 工作按地点、人物好感与体力结算报酬，学习记录平时分与本周投入。周末再处理学习衰减和考试结果。
// 自测  把有自习和无自习的两周并排，对照结算前后的分数。
#include "player/JobSystem.h"

#include <algorithm>

#include "core/ConfigManager.h"
#include "core/GameContext.h"
#include "core/Random.h"
#include "player/Energy.h"
#include "player/Player.h"
#include "story/NpcSystem.h"

JobResult JobSystem::work(GameContext& ctx) const {
    const BalanceDef& b = ctx.config.balance();

    // F09.02  用当前地点查工资区间。找不到对应条目时，下面的两个条件表达式提供默认上下限。
    auto jobIt = b.jobs.find(ctx.locationId);
    const int lo = (jobIt == b.jobs.end()) ? 80  : jobIt->second.first;
    const int hi = (jobIt == b.jobs.end()) ? 100 : jobIt->second.second;

    JobResult r;
    auto nameIt = b.jobNames.find(ctx.locationId);
    r.jobName = (nameIt != b.jobNames.end()) ? nameIt->second : "打零工";

    // F09.03  抽出基础工资。学长好感达到门槛时，再乘配置里的加成，转换成整数。
    r.pay = ctx.rng.range(lo, hi);
    if (ctx.npcs->atLeast("senior", 30))
        r.pay = static_cast<int>(r.pay * b.seniorWorkBonus);

    // 读当前体力，再问它是不是低于门槛。默认门槛为 30。
    // F09.04  判断用的是扣除工作消耗前的体力。开工时正好 30 点，在默认规则下不会触发低体力折减。
    r.lowEnergy = ctx.player->energy().isLow();          // < 30
    // 只有低于门槛时，这一行才会降低报酬。
    if (r.lowEnergy) r.pay = static_cast<int>(r.pay * b.lowEnergyPayRate);

    auto stIt = b.jobStamina.find(ctx.locationId);
    const int cost = (stIt != b.jobStamina.end()) ? stIt->second : 20;
    // F09.05  剩余体力不足整份消耗时只扣到零。对照送礼命令，两个功能的体力规则不同。
    r.staminaCost = std::min(cost, ctx.player->energy().get()); // 扣到 0 为止，不为负
    ctx.player->energy().spend(r.staminaCost);
    // 把算好的报酬加进钱包。
    // F09.06  把工资加进钱包，并单独记录打工收入。一个数表示还能花多少钱，另一个数用于统计来源。
    ctx.player->wallet().add(r.pay);
    ctx.player->addIncomeWork(r.pay); // R10：打工收入统计

    r.msg = r.jobName + "干了一天，工资 +¥" + std::to_string(r.pay);
    if (r.lowEnergy) r.msg += "（体力不支，只干出半份活）";
    return r;
}
