# DD.ModLoader 文档

项目目标：在 DDModLoader 的基础上，为《暗黑地牢》增加 native 插件接口（DLL）和 Lua 脚本接口，用 xmake 构建，工程形式参照 `DD.Plugins`。

当前状态：P0–P4 已通过验收；U1（游戏更新的校验与修复）四个小阶段做完，等待对抗审核和用户验收，之后是 P5（回合外系统）。进度见 [04-roadmap.md](04-roadmap.md)，接手请先读 [08-handoff.md](08-handoff.md)。

| 文档 | 内容 |
| --- | --- |
| [01-research.md](01-research.md) | 启动时的调研：现有 modding 手段、原版加载器的问题、后续阶段的接入点线索 |
| [02-architecture.md](02-architecture.md) | 分层、工程结构、加载流程、native ABI、hook 仲裁 |
| [03-lua-system.md](03-lua-system.md) | Lua 系统的设计，对应五项需求 |
| [04-roadmap.md](04-roadmap.md) | 分阶段目标、交付物、验收标准、审核重点 |
| [06-workflow.md](06-workflow.md) | 阶段流程、验收分级、工具、派发和审核简报 |
| [07-event-coverage.md](07-event-coverage.md) | 事件主题覆盖表，由 `tools/event_coverage.py` 从 `test_events` 日志生成 |
| [08-handoff.md](08-handoff.md) | 接手说明：当前状态、下一步、未验证项、已知限制、遗留整理项 |
| [12-built-in-features.md](12-built-in-features.md) | 面向 MOD 制作者的预制功能说明（随安装包发布）：预制 DLL 用法、DDCore 新协议插件的 9 类 SDK 接口 |
| [09-lua-scenario.md](09-lua-scenario.md) | Lua 运行时的用户场景验收：部署、存档、流程、检查脚本 |
| [10-p4-scenario.md](10-p4-scenario.md) | P4（Effect、Buff、持久化）的用户场景验收：scenario4 方案、DDShield 的 Lua 复刻、存档读档、检查脚本 |
| [11-candidate-scenario.md](11-candidate-scenario.md) | 游戏更新后、accept 之前的候选版本场景（U1）：candidate 方案、`rig.py run --candidate`、每一步触发的布局项、`candidate_check.py` |
| [11-ddx-sideload.md](11-ddx-sideload.md) | DDX（coderdifference/ddx）的兼容性调研：版本门、加载契约、hook 争用、侧载落点 |
| [history/](history/) | 已完成阶段的审核发现索引（代码注释里的审核编号查这里） |
| [adr/](adr/) | 架构决策记录，见下表 |

游戏本体的逆向事实在 `../knowledge/`（同步区根目录），这里只引用。

## 架构决策记录

| ADR | 决策 |
| --- | --- |
| [0001](adr/0001-repo-is-loader-workspace.md) | 本目录就是加载器仓库的工作区 |
| [0002](adr/0002-gpl-3-license.md) | 使用 GPL-3.0 协议，不分发 Spine 运行时 |
| [0003](adr/0003-thin-proxy-core-layering.md) | 代理保持精简，功能放在 DDCore，DDLua 只走 SDK |
| [0004](adr/0004-early-load-before-createappsystems.md) | 新协议插件在 CreateAppSystems 之前加载，旧式 DLL 不变 |
| [0005](adr/0005-c-abi-service-tables.md) | Native ABI 是纯 C 的服务表 |
| [0006](adr/0006-signature-addressing.md) | 地址只用特征码，缺失时停用而不是崩溃 |
| [0007](adr/0007-hooks-on-demand.md) | Hook 按需安装，优先虚表，内联补丁只在安全时机修改 |
| [0008](adr/0008-generic-listener-priority.md) | 通用 listener 在 Event 中排最前，在 Query 中排最后 |
| [0009](adr/0009-off-thread-events-deferred.md) | 非主线程的原生事件复制后排队到主线程 |
| [0010](adr/0010-damage-cancel-zero-damage.md) | damage.pre 的取消是把伤害改成 0，照常调用原函数 |
| [0011](adr/0011-pvp-no-mutating-dispatch.md) | PvP 对局中不派发会改变结算的订阅 |
| [0012](adr/0012-lua54-sol2.md) | Lua 5.4.9 + sol2 3.5.0，不用 LuaJIT |
| [0013](adr/0013-single-vm-per-mod-env.md) | 单个 Lua VM，每个 Mod 一张独立的 _ENV |
| [0014](adr/0014-sandbox-no-raw-memory.md) | Lua 默认沙箱，不开放裸内存 |
| [0015](adr/0015-scripts-follow-save-mods.md) | Lua 脚本按存档启用，DLL 仍然全局 |
| [0016](adr/0016-test-rig-and-manual-scenarios.md) | 只在测试目录跑游戏，进战斗的场景由用户验收 |
| [0017](adr/0017-no-legacy-plugin-compat.md) | 不兼容现有 DD 插件 |
| [0018](adr/0018-no-version-compat-until-p7.md) | P7 之前不做版本兼容 |
| [0019](adr/0019-lua-as-cpp-with-patches.md) | Lua 按 C++ 编译，并给源码打补丁 |
| [0020](adr/0020-lua-budget-best-effort.md) | 执行预算按真实时间，防住意外，不承诺挡住刻意构造的卡顿 |
| [0021](adr/0021-lua-vm-per-campaign.md) | 每次进存档新建 Lua VM |
| [0022](adr/0022-lua-subscription-per-sdk-subscription.md) | 每个 Lua 订阅对应一个 SDK 订阅，过滤放在 DDLua |
| [0023](adr/0023-lua-payload-and-coroutines.md) | 事件负载在回调返回后失效，协程只在帧边界恢复 |
| [0024](adr/0024-actor-handles-are-values.md) | Actor 句柄是不带指针的值 |
| [0025](adr/0025-combat-write-timing.md) | 写操作在安全点立即执行，事件回调里排队，规则回调里拒绝 |
| [0026](adr/0026-buff-topics-on-container-ops.md) | buff.* 主题挂在 buff 表的容器操作上，删除原因按调用栈判断 |
| [0027](adr/0027-script-buff-carrier.md) | 脚本 Buff 用游戏的 buff 条目做载体，状态按（actor，组 guid） |
| [0028](adr/0028-runtime-definitions.md) | 运行时定义：buff 只开放 POD 字段，effect 用游戏的解析器并先预检，每次进存档重新注册 |
| [0029](adr/0029-rule-extension-entry-hook.md) | 规则扩展复用 is_actor_status / actorStatus，在 479CD0 入口接管，可以交还原函数 |
| [0030](adr/0030-damage-final-absorb.md) | damage.final 在格挡判定处派发，吸收量可写 |
| [0031](adr/0031-persist-sidecar-content-hash.md) | 存档旁路按内容哈希核对，不一致时不给数据；观察 hook 常驻 |
| [0032](adr/0032-fs-write-data-dir.md) | dd.fs 只写本 Mod 的数据目录 |
| [0033](adr/0033-skill-pre-read-only.md) | skill.pre 不开放写入 |
| [0034](adr/0034-party-monster-enumeration.md) | 队伍、怪物、战斗状态的只读枚举先于 P5 的 dd.raid 提供 |
| [0035](adr/0035-update-pipeline.md) | 游戏更新走布局清单、基线、校验、修复这条流水线，宁可报需要人工也不给错的结论 |
| [0036](adr/0036-runtime-layout-check.md) | 运行时核对布局清单，不能核对的写能力停用，一组里有一项不成立整组停用（草稿，未知版本的默认值、组规则的代价待确认） |

新的决策按 `NNNN-slug.md` 顺序编号，同时加进上表。原决策表里的 RE 工具选型（Ghidra，见 `knowledge/README.md`）和「阶段顺序按路线图」没有单独成文。
