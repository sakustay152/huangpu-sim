# B 模块集成清单

早期交接记录保留在下方。目前可直接运行 B、C 两组练习，从报价一路查到拒单。编译入口见[五人练习导读](五人练习导读.md)。

## 放置文件

将本交付包中的目录复制到课程项目仓库根目录，保持目录结构：

- `include/economy/*.h` → 项目 `include/economy/`
- `src/economy/*.cpp` → 项目 `src/economy/`
- `data/goods.json`、`locations.json`、`location_routes.json` → 项目 `data/`
- `balance_B_patch.json` 的字段 → 逐项合并到根目录 `data/balance.json`
- `tests/economy_tests.cpp` → 项目 `tests/`

**不要覆盖** `include/core/ConfigDefs.h`、`ConfigManager.h`、`IPriceModel.h`、`Random.h`、`ISaveable.h`、`ITimeListener.h` 或 A/C/D/E 的文件。B 模块使用的是参考项目当前这些接口。

## 需要确认的两处跨模块决策

1. 本次上传的分工方案是 12 周 × 每周 6 个行动点，启动资金 ¥3,000、期末目标资产 ¥12,000；当前参考仓库 main 的 README 已演进到 16 教学周 + 2 考试周、另一套目标资产。`balance_12week_profile.json` 是本次分工方案的 12 周配置参考，必须由全组确认时间系统后再合并，不能把 12 周设置悄悄覆盖到仍按 18 周运行的游戏里。
2. 原分工的地点移动含时间/路费；参考仓库 main 的 README 后续版本描述为移动耗体力和时间、不收路费。`TravelSystem` 已按本次分工输出 `totalMinutes` 和 `totalFare`，最终由 A/C 决定是否实际扣费。

## 接口对接

| 模块 | 建议调用 | 说明 |
|---|---|---|
| C 交易 | `Market::buyPrice(loc, goods)` | 读取买入单价 |
| C 交易 | `Market::sellPrice(loc, goods)` | 读取卖出单价 |
| C 交易 | `Market::quotaLeft/consumeQuota` | `quotaLeft` 返回限购与库存中的较小值；成交时 `consumeQuota` 同时扣减二者 |
| C 移动/时间 | `TravelSystem::quote(from, to)` | 获得路径、分钟数、路费 |
| D 事件 | `Market::applyShock(goodsId, multiplier, days)` | 注入短期行情冲击 |
| C 情报购买 | `Market::rumorCost()` + `Market::rollRumor(source)` | C 先扣 ¥30 或消耗行动点，再生成额外情报 |
| A 时间 | `Market::onDayTick/onWeekStart` | 由时间系统调用 |
| A 存档 | `Market::toJson/fromJson` | 市场状态读写 |
| E UI | `Market::listAt/trendArrow/rumorTexts` | 行情清单、趋势箭头和情报文案；`Listing` 同时提供 `quotaLeft` 与 `stockLeft` |
| E UI | `GoodsDatabase::byCategory/availableAt` | 商品分类和地点商品展示 |

## CMake

当前参考仓库的 CMake 使用 `file(GLOB_RECURSE ... src/*.cpp)` 收集源码，因此把 `.cpp` 文件放入 `src/economy/` 后会自动进入 `huangpu_core`。

将 `CMakeLists_B_snippet.txt` 中的测试目标追加到根目录 CMakeLists.txt，然后运行：

```bash
cmake -S . -B build
cmake --build build --config Release
```

运行测试：

```bash
# Windows
build\\Release\\huangpu_economy_tests.exe --data data --routes data/location_routes.json

# macOS / Linux
./build/huangpu_economy_tests --data data --routes data/location_routes.json
```

## 本地检查清单

- [ ] 复制文件前备份原 `goods.json`、`locations.json` 和 `balance.json`。
- [ ] 确认 NPC 的 `home` 值仍使用原地点 ID。
- [ ] 确认事件 JSON 引用的商品 ID 仍存在。
- [ ] 确认全组选择 12 周还是 18 周后，再合并学期参数。
- [ ] 确认 C 是否需要扣路费；若不扣，只使用 `totalMinutes`。
- [ ] 将 `balance_B_patch.json` 的扩展字段合并到完整 `balance.json`；不要用补丁文件覆盖完整配置。
- [ ] 运行 `huangpu_economy_tests`。
- [ ] 运行项目原有 `huangpu_tests`，确保既有存档和其他模块未受影响。
- [ ] 用固定随机种子跑 1000 局，比较混合、只交易、只打工三种策略的资产和结局分布。
