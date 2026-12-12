# Black Reliquary Steam Win32 — observation SDK / 观察接口

This is the **2026.12.12-observer.1** playtest contract. Only the matching neutral DLL is accepted. There is no arbitrary DLL discovery, write service, save service, persistent scope or hot unloading. No validation in the actual game yet.

本版只加载配套中性 DLL。下列接口已经在自有 Win32 宿主完成调用，实际游戏待手测。不是 DD1 插件兼容层。修改示例后必须整套重建，单独替换 DLL 会导致指纹不符。

- [公共 ABI](../win32/sdk/include/dd/dd_api.h) / [BR 扩展](sdk/include/dd/br_observe.h)
- [中性插件](native/native_probe.c) / [无裸指针的事件访问示例](native/call_probe.inc)
- [构建、离线测试和版本隔离](../README.md)

## Services / 服务

`DDApi::query` 提供 `DD_SERVICE_LOG`、`DD_SERVICE_EVENTS` 和 `DD_SERVICE_BR_CATALOG` v1。按版本查询，检查非空、`header.size` 和所需函数指针。用 `DD_EVENT_SCOPE_PLUGIN` 在 Load 时申请主题。AppReady 后不追加原生监听或安装新的调用观察点。已申请的可用主题可在中枢退订、重订；订阅回滚只移除自己的订阅。按 `topic_available` 查询实际准入情况，不把枚举存在当作已安装。原生管理器变更后永久退役。

`br.catalog` 的 `count(table)` / `name(table,index)` 读取构建时核实的常量，不读取存档。stat/source/duration/rule 分别 88/34/11/48 项；来源保留 `bsrc_`。非法表号返回 0，查不到名字返回 NULL。不要沿用 DD1 表长或 `is_actor_status` 编号。本服务不是 `DD_SERVICE_COMBAT`，不提供游戏对象、PRNG 或 allocator。

## Events / 通知

All payloads are callback-local, main-thread, read-only, non-cancellable. A notification reports **what returned or dispatched**, not a guaranteed state delta. No deduplication based on clock time, GUID, actor position or matching addresses. No worker replay. Failure to receive an event does not imply that the behavior was absent.

| 主题 | 字段与边界 |
|---|---|
| `native.*` | flags 0，`name` 为去掉 `native.` 的原名。必需 `LocalizationAvailableEvent`、`BattleCreatedEvent`；可选 `BattleAttackEvent`、`BattleDestroyedEvent`、`DeathDamageEvent`、`ActorDazedEvent`、`RaidStartEvent`。不是完整存档作用域。 |
| `br.call.{hero,monster}.damage.post` | `input` (float via `get_float`)，返回指针不暴露。数值不是扣血。 |
| `br.call.{hero,monster}.{heal,stress,relief}.post` | `input`、`returned` 两个浮点字段，表示调用输入和原生返回量。普通怪物也能返回零。 |
| `br.call.{hero,monster}.buff_add.post` | 只有 `guid` (`get_int`，0 有效)，仅当前接收者的组内有意义；不用于反查、跨战斗或跨档。测试日志不打印 GUID。 |
| `br.flow.{skill,hit,miss,round,queue_scan,restore,skip,effect}.post` | `name` 是完整主题名。不读取队伍、角色、目标行或结果缓冲区。一次技能可有多个分支；一次外层效果可有多个内层返回。队列耗尽进入换回合时只发 `round`，失去回合观察时也停用 `queue_scan`。 |
| `br.flow.retreat.post` | `name` 及 `accepted` (`get_bool`)，仅返回的请求判定，不是清场完成。 |

`br.call` / `br.flow` 使用 `DD_EVENT_F_POST`。`hero`/`monster` 指入口所属虚表，不代表敌我；英雄模式怪物直接委托英雄实现时仍按外层入口计一次。每种字段按接口类型获取，缺失时必须检查错误码，不把缺失当作 0。不会交付字符串之外的游戏地址，不得缓存 `DDEvent*` 或事件字符串。

## 限制 / Limitations

实际支持上限为 7 个原生事件、10 个角色调用和 9 个流程返回。可选项校验失败时仅停用相关通知。没有回调不代表没有发生相应行为。`BattleAttackEvent` 不能证明命中，`BattleDestroyedEvent` 不能证明胜利，读档也可能绕过创建事件。

主线程回调本身不保证没有其他写入，同一地址也不能证明跨读档仍是同一对象。因此不提供角色和战斗对象快照、实际伤害结算、Buff 或 Effect 写入、存档操作。不要把 DD1 头文件中的服务声明当成 BR 能力列表。

**Testing:** The ABI and event contracts were checked on standalone PE32 programs, not in the game. For manual testing, compare the no-example case with the matched bundle on a separate test copy. Check startup, a battle, round changes and return to town. Report only redacted event names and error summaries.
