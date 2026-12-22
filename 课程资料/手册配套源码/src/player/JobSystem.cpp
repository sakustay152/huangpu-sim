// C07  玺  让工作与学习各自处理条件
// 工作根据地点与时段结算报酬，学习记录平时分与本周投入。周末再处理学习衰减和考试结果。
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

    auto jobIt = b.jobs.find(ctx.locationId);
    const int lo = (jobIt == b.jobs.end()) ? 80  : jobIt->second.first;
    const int hi = (jobIt == b.jobs.end()) ? 100 : jobIt->second.second;

    JobResult r;
    auto nameIt = b.jobNames.find(ctx.locationId);
    r.jobName = (nameIt != b.jobNames.end()) ? nameIt->second : "打零工";

    r.pay = ctx.rng.range(lo, hi);
    if (ctx.npcs->atLeast("senior", 30))
        r.pay = static_cast<int>(r.pay * b.seniorWorkBonus);

    // 读当前体力，再问它是不是低于门槛。默认门槛为 30。
    r.lowEnergy = ctx.player->energy().isLow();          // < 30
    // 只有低于门槛时，这一行才会降低报酬。
    if (r.lowEnergy) r.pay = static_cast<int>(r.pay * b.lowEnergyPayRate);

    auto stIt = b.jobStamina.find(ctx.locationId);
    const int cost = (stIt != b.jobStamina.end()) ? stIt->second : 20;
    r.staminaCost = std::min(cost, ctx.player->energy().get()); // 扣到 0 为止，不为负
    ctx.player->energy().spend(r.staminaCost);
    // 把算好的报酬加进钱包。
    ctx.player->wallet().add(r.pay);
    ctx.player->addIncomeWork(r.pay); // R10：打工收入统计

    r.msg = r.jobName + "干了一天，工资 +¥" + std::to_string(r.pay);
    if (r.lowEnergy) r.msg += "（体力不支，只干出半份活）";
    return r;
}
