# B 模块设计说明：经济、市场与地点（上海大学校园版）

先运行 B。打开 [Market.cpp 第 144 行](../src/economy/Market.cpp#L144) 看同一中间价怎样得到两侧价格。接着转到 [listingAt](../src/economy/Market.cpp#L162)，核对一行商品的报价、库存和剩余限额。改价后可运行 `huangpu_economy_tests.exe` 核对 53 项检查。

## 1. 负责范围

本模块对应课程分工文档第 7.3 节，交付商品定义与查询、市场行情、价格模型、地点关系与移动报价、情报系统、经济数值配置和专项测试。

| 负责内容 | 实现文件 | 对外用途 |
|---|---|---|
| 商品品类、商品只读视图 | `Goods.h/.cpp` | 按 ID、品类、地点筛选商品 |
| 商品数据库查询 | `GoodsDatabase` | 给交易与 UI 提供商品集合 |
| 市场行情与限购 | `Market.h/.cpp` | 买卖价、限购、趋势、天气、事件冲击 |
| 价格模型 | `PriceModels.h/.cpp` | Strategy + Decorator 价格链 |
| 地点数据视图 | `Location.h/.cpp` | 地点名称、说明、默认移动费用 |
| 地点拓扑 | `LocationGraph.h/.cpp` | 邻接关系、最短路径 |
| 移动报价 | `TravelSystem.h/.cpp` | 给 C 的时间/交易流程提供路线时长和路费 |
| 情报系统 | `Rumor.h`、`NewsSystem.h/.cpp` | 情报生成、准确率、趋势影响、存档 |
| 配置 | `data/*.json` | 商品、地点、路线和经济参数数据驱动 |

## 2. 模块边界与依赖

- A 负责 `ConfigManager`、`ConfigDefs`、`Random`、`IPriceModel`、`ISaveable`、`ITimeListener` 和 JSON 基础设施。本模块直接使用这些已冻结接口，不修改 A 的核心文件。
- C 负责玩家钱包、库存和交易流程。本模块只提供 `buyPrice/sellPrice/quotaLeft/consumeQuota` 等市场规则接口，不直接扣玩家资金或背包容量。
- D 负责事件触发。本模块提供 `Market::applyShock(goodsId, multiplier, days)`，事件效果调用它即可改变短期行情。
- E 负责行情 UI。本模块通过 `listAt`、`trendArrow`、`rumorTexts`、`LocationGraph` 提供展示数据，不依赖 UI。

## 3. 商品系统

### 3.1 商品数据

商品由 `data/goods.json` 驱动，当前设置 12 种商品和 6 个品类：

| 品类 | 商品 | 基准价 |
|---|---|---:|
| 教材资料 | 二手教材、考研资料、打印额度 | ¥25 / ¥40 / ¥15 |
| 饮品零食 | 咖啡券、奶茶券、零食箱 | ¥12 / ¥15 / ¥45 |
| 日用应急 | 雨伞 | ¥35 |
| 数码配件 | 充电宝、数据线 | ¥70 / ¥18 |
| 活动文创 | 社团徽章、演出门票 | ¥20 / ¥80 |
| 大件二手 | 二手自行车 | ¥320 |

### 3.2 类设计

`GoodsDef` 是项目原有的数据结构，由 A 的 `ConfigManager` 持有。`Goods` 是只读领域视图，避免重复维护商品数据。`GoodsDatabase` 是查询门面，负责按 ID、品类和销售地点筛选商品，并可进行商品引用完整性校验。

### 3.3 商品数据约束

- `basePrice > 0`、`slots > 0`、`limitPerDay > 0`。
- `0 <= spread < 1`，普通商品默认 8%，大件二手为 5%，演出门票为 10%。
- 每个商品至少有一个销售地点；`soldAt` 和 `locFactor` 中出现的地点 ID 必须存在。
- 商品 ID 是与 C/D/E 的跨模块接口，集成后不要随意改名。

## 4. 价格模型

### 4.1 价格公式

中间价：

`mid = basePrice × locationFactor × seasonFactor × trendFactor × shockFactor × noiseFactor`

买入价：

`buyPrice = round(mid × (1 + spread))`

卖出价：

`sellPrice = round(mid × (1 - spread))`

实现中趋势因子为 `1 + trend`，其余因子直接相乘。价格最终钳制到 `[1, 999999]`，再参与买卖价差计算。

### 4.2 Strategy + Decorator

默认组合顺序：

`BasePriceModel → SeasonDecorator → TrendDecorator → EventShockDecorator → NoiseDecorator → ClampDecorator`

- `BasePriceModel`：基准价 × 地点价格系数。
- `SeasonDecorator`：命中商品 `peakWeeks` 时乘以 `1 + seasonAmp`。
- `TrendDecorator`：乘以 `1 + trend`，表示本周市场整体涨跌。
- `EventShockDecorator`：乘以事件冲击系数。
- `NoiseDecorator`：乘以每日随机噪声。
- `ClampDecorator`：限制最终中间价，阻止负价和异常膨胀。

这种结构将不同价格因子分开，便于单独测试和调整；添加新因子时可以增加新的装饰器，而不必改动既有模型。

## 5. 市场规则

- 每个地点和商品组合独立维护每日限购额度与市场库存；`stockCapacityMultiplier` 默认令初始库存容量为每日限购量的 3 倍。
- `quotaLeft()` 返回每日限购与当前库存中的较小值，因而旧版 C 交易系统无需改调用方式就能读取实际可买量；`consumeQuota()` 成交时同时扣减限购和市场库存。
- `onDayTick()` 按 `dailyStockReplenishRatio`（默认 20%）补充市场库存，库存不超过容量；随后重置每日限购。
- 只有 `soldAt` 中声明的地点能够买入该商品；其他地点仍展示参考买卖价，但 `canBuy=false`。
- `consumeQuota` 拒绝 `qty <= 0`、不存在的商品、非销售地点和超过剩余限购的请求。
- `onDayTick()` 生成新噪声、推进事件冲击剩余天数、重置每日限购并抽取一组当日特惠。
- `onWeekStart()` 重新生成地点×商品的周趋势，并尝试应用上周情报，然后执行新一天刷新。
- `applyWeather(1)` 根据 `umbrellaRainFactor` 提高雨伞行情；非雨天恢复 1.0。
- `applyShock()` 将冲击倍率限制在 `[0.20, maxShockMultiplier]`，持续天数限制在 `[1, maxShockDays]`；默认上限分别为 3.0 倍和 30 天。
- 当日特惠对一个地点×商品组合生效，默认折扣为 75 折；折扣系数由 `dailySpecialDiscount` 配置。

## 6. 地点与移动

当前地点沿用项目 ID：`dorm`、`canteen`、`store`、`library`、`westgate`、`club`，仅修改面向玩家的中文名称和说明，使主题落在上海大学宝山校区校园生活。

`location_routes.json` 提供地点间双向边，每条边记录游戏内分钟数和路费。`LocationGraph` 使用 Dijkstra 算法计算最短耗时路径；若耗时相同，优先路费较低的路径。`TravelSystem::quote` 返回完整地点 ID 路径、总耗时和总路费；`describe` 会优先显示地点中文名称。

路线分钟数和路费属于游戏平衡参数，是校园示意路网，不代表上海大学官方地图测绘数据。C 可将 `totalMinutes`、`totalFare` 与自己的时间系统、钱包系统对接。

## 7. 情报系统

`NewsSystem` 每次生成一条 `Rumor`：指定商品、涨跌方向、来源、准确率、生成周和过期周。默认准确率读取 `BalanceDef::rumorAccuracy`。

情报只影响下一周趋势的生成，不直接修改价格，也不保证准确。`influenceTrend` 只有在商品 ID 匹配且目标周未过期时，才按准确率决定是否将趋势向情报方向偏移。情报生成和玩家支付费用分离：免费室友情报由 `Market::rollRumor()` 产生；额外情报的费用由 `Market::rumorCost()` 提供（默认 ¥30），C 完成扣款或行动点校验后再调用 `Market::rollRumor("学长")` 等接口，避免 B 直接操作钱包。

情报和市场状态均支持 JSON 序列化；`Market::fromJson` 兼容旧存档中的 `pendingRumor` / `rumorTexts` 字段。

## 8. 数据文件

- `goods.json`：12 种商品定义。
- `locations.json`：6 个上海大学主题地点定义，保持原有地点 ID。
- `location_routes.json`：地点之间的双向路径、游戏内通行时间和路费。
- `balance_B_patch.json`：B 模块需合并到总 `balance.json` 的价格边界、每日/每周波动上限、库存补货比例与容量倍数、事件冲击上限、特惠折扣和情报价格等数值字段。`Market` 会从总 `balance.json` 读取这些扩展字段；字段缺失时采用安全默认值。
- `balance_12week_profile.json`：按本次分工文档给出的 12 周、启动资金、周支出和目标资产整理的关键数值模板。它不是完整的全局配置，也不是自动覆盖文件；全组需要先确认时间系统采用 12 周制，再逐项合并相关字段。

## 9. 主要 OOP 设计点

- **封装**：`Market` 私有维护趋势、噪声、事件冲击、限购和天气状态；外部只能通过公开方法改变状态。
- **继承/多态**：各价格因子实现 `IPriceModel`，通过基类指针以多态方式计算价格。
- **组合**：`Market` 组合价格模型链和 `NewsSystem`；`GoodsDatabase` 组合使用 `ConfigManager` 提供的商品数据。
- **Strategy**：`IPriceModel` 定义可替换的定价策略。
- **Decorator**：季节、趋势、事件、噪声、钳制按层包装价格策略。
- **Facade**：`GoodsDatabase`、`TravelSystem` 为上层模块提供简单查询入口。

## 10. 测试覆盖

`tests/economy_tests.cpp` 覆盖：商品数据完整性、12 种商品与 6 个品类、按地点查询、地点图连通、最短路径、同地移动、价格正数、买价与卖价关系、限购拒绝负数/零数量、限购日刷新、雨天雨伞加价、事件冲击钳制、情报生成和市场状态存档恢复。
