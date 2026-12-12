# 候选版本的场景（游戏更新之后、accept 之前）

游戏更新后，`dd_update.py repair --apply` 把修复写进清单，同时写一行候选记录 `DD_CANDIDATE_BUILD("<新 exe 的 SHA1>", "<版本名>")`。重新构建 DDCore 之后、`accept` 之前，新 exe 是「候选版本」：在测试目录里按候选版本跑一次，DDCore 照已知版本运行（不因为「未知版本上不能核对」停用能力），DDCore、`test_events`、`probe_layout` 对清单里没有静态依据的项做合理性检查，每条结论写一行结构化核对记录（`LAYOUT-RECORD`）。accept 的确认清单拿这些记录确认对应的项（ADR 0035 的确认机制）。规则和安全性见 [ADR 0036](adr/0036-runtime-layout-check.md)「候选版本」。

主菜单能触发的项由自检就能产生记录（下面第 1 步）；其余的要进城镇、地牢、战斗，照 [ADR 0016](adr/0016-test-rig-and-manual-scenarios.md) 由用户来玩，就是这份脚本。

## 准备

- 在 guest 上构建：`source DD.ModLoader/tools/env.sh`，`dd_config`，`xmake build DDCore DDModLoader DDLua test_events test_combat probe_layout`。
- 先 `tasklist` 确认没有 `Darkest.exe` 在运行，`python -B DD.ModLoader/tools/rig.py deploy candidate`（DDCore、DDLua、`test_events`、`test_combat`、`probe_layout`，不带 Lua Mod）。`deploy` 同时写一份受管的 `DDModLoader\cfg\DDModLoader.cfg`：方案里的三个测试插件启用，测试目录里别人放的 DLL（`mods\DDShield`、`HeroLevelCap`、`Arena  Bosses` 的 `BeaconDLL`）禁用。加载器和 DDCore 对 cfg 里没列出的 DLL 一律不加载，不要手改这份 cfg、也不要在 GUI 里改测试目录的启用状态（下次 `deploy` 会重写它）。
- `rig.py status` 确认：方案是 `candidate`、真实安装未被改动、`test_events`、`test_combat`、`probe_layout` 三行是「会加载」、`DDShield` 是「配置已禁用」。
- 用一个测试存档，不要用正在玩的：`test_combat` 会给英雄临时加 buff（90 帧内删掉），`test_events` 会把英雄受到的伤害减半、交替取消压力效果。存档要满足：
  - 在城镇里，名册里有至少 4 个英雄，钱够招募、升级一次技能、治疗一次怪癖；
  - 存档的 Mod 列表里勾选了至少一个 Mod（启用列表的 `UgcIdSize` 要看到至少一项）；
  - 有一个能当天打完的短程地牢任务。
- **存档会被备份，但测试目录不隔离存档**：Steam 版的存档在 `<Steam>\userdata\<账号>\262060\remote`，测试目录和真实安装共用，还会被 Steam 云同步。候选模式会在还没确认的布局上照常写游戏内存，要核实的项万一真的变了，写坏的是真实的存档。`rig.py run` 启动游戏之前会把全部账号的 `userdata\<账号>\262060`、文档目录的 `Darkest`、测试目录的 `DDModLoader\save` 复制到 `DD.ModLoader\build\rig_backup\<时间>\`，打印这个位置，备份失败就不启动。记下打印的位置；要恢复时先退出游戏，`python -B DD.ModLoader/tools/rig.py restore-saves DD.ModLoader/build/rig_backup/<时间>`，在终端里输入 `yes`（被覆盖的目录改名保留；Steam 在运行时会提示云同步的冲突，按备份的版本选）。不放心时开始之前在 Steam 里对这个游戏关掉云同步。
- 启动：`python -B DD.ModLoader/tools/rig.py run --candidate --no-kill`。不要用测试目录的 `start.bat`：候选开关是环境变量，只有 `rig.py run --candidate` 会设（值是测试目录里 `Darkest.exe` 的 SHA1）。`--no-kill` 让 rig 等游戏自己退出。
- 进主菜单后看 `DDModLoader\log\DDCore.log` 的开头：要有「==== 候选版本 <版本名>，仅限测试目录 ====」，后面有「插件 test_events 加载成功」「插件 test_combat 加载成功」「插件 probe_layout 加载成功」三行。没有横幅、而是「候选开关 DD_LAYOUT_CANDIDATE 被忽略：…」时，按原因处理（多半是 `--apply` 之后没有重新构建 DDCore）；插件是「跳过（…）」时回去看 `rig.py status` 和 `DDModLoader.cfg`。这两种情况都不要继续。
- **主菜单左上角**要显示「版本：<构建号> / 加载器版本：<日期>.<序号>」（加载器只在清单核对通过时改这一处，新版本上没有这一行时看 `DDModLoader.log` 里「版本号」那一条为什么没装，不影响候选场景）。

## 步骤

每一步停留的时间是下限，多停没关系。括号里是这一步触发的项（检查名见 `python -B DD.ModLoader/tools/candidate_check.py --coverage`）。

1. **主菜单停 15 秒**（listener 注册 `ProtoListenerAdd`、`ProtoQueryListenerAdd`；`_Do_call` 的参数 `ProtoStdFuncDoCall`（`LocalizationAvailableEvent` 第一次通过 `_Do_call` 的护栏时记 `do_call_payload_class`）；RTTI 四项；已安装的 UGC 列表 `UserServicesInstalled`、`UgcPath`、`UgcObjectId` 等七项和 `StdVectorFirst`、`StdVectorLast`；读文件 hook `ProtoStorageReadFile`；每帧 hook `ProtoUpdateStateInternal`）。看一眼主菜单左上角的版本号。
2. **读测试存档，在城镇里停 20 秒**。**读档这一下要观察**：读档不闪退（加载器第四轮修复改了主菜单版本号的做法，读档闪退是之前那种做法的问题；闪退时记下时间，把 `DDModLoader\log` 整个存下来，用 `restore-saves` 恢复存档）。（选存档槽复制 backup `ProtoSaveSlotBackup`；`probe_layout` 遍历启用列表、名册、英雄职业的技能表、Buff 库、effect map、英雄的 buff 表：`UgcListKeyOffset`、`UgcIdSize`、`EntryHero`、`ClassIdCap`、`HeroClassSkills` 等技能八项、`GameHashMul`、`InstStat`、`SubStat*` 六张表、`LibraryAltMap`、`EffectName`、`EffectFlagSize` 等，以及 Buff::Instance 的位置型项：Buff 库每一条的 id 哈希等于键、sub_type 的哈希等于 +InstSubHash、amount 和两个 remove 标志和本体的 `shared/buffs/*.buffs.json` 对得上（`InstId`、`InstIdHash`、`InstSubType`、`InstSubHash`、`InstAmount`、`InstRemoveInactive`、`InstRemoveBattle`，进存档 3 秒后记）；`test_combat` 的城镇一轮：`buff_define`、`effect_define`、`buff_add`、`buff_remove` 触发 `ProtoBuffLibraryIndex`、`ProtoParseEffectFile`、`ProtoBuffInstanceCopy`、`ProtoAddBuff`、`ProtoVectorDtor64`、`ProtoEhVectorDtor`、`ProtoRemoveBuffs`、`ProtoBuffGroupAdd`、`ProtoBuffGroupErase`、`ProtoActorMaxStat`，`buff_remove` 的删除谓词核对游戏传来的参数是这个英雄 buff 表里的元素 `ProtoStdFuncDoCall`（`predicate_arg_in_table`，英雄身上要有 buff，表是空的时不记）；进城的事件 `PreOnStartTownVisit`、`TownEventOnStartTownVisit`、`TownVisitIdleStressBuff`、`ActivityFinished`；游戏自己的回调写 `TownVisitIdleStressBuff` 的压力缓解时，DDCore 核对写的字节正好落在登记的可写字段上 `game_listener_writes`）。
3. **城镇里依次做**：
   - 驿站马车招募一个英雄（`HeroRecruited`、`FindNonRosterHeroes`、`EstateCurrencyChange`）；
   - 解雇一个英雄（`HeroDismissed`）；
   - 公会给一个英雄升一级技能（`HeroSkillUpgraded`）；
   - 疗养院治疗一个负面怪癖，或者让一个怪癖被锁定（`QuirkApplied`）；
   - 把一个英雄送进酒馆或修道院（`ActivityOpened`、`IsDisabled`）；
   - 升级任意一个建筑（`BuildingStateChanged`）；
   - 选任务、编队，在补给界面买几样东西、点开物品说明（`ProvisionIsItemTooltipsEnabled`、`ProvisionSupplyBuff`、`InventoryExtraStackingLimit`），出发。
4. **进地牢后停 15 秒，再走五六步**（`RaidStart`、`TorchModified`；排队写存档 `ProtoStorageQueueWrite`、设备名 `StorageDeviceNameCap`；`test_combat` 的走廊一轮：`effect_apply` 触发 `EffectApplyResultSize`、`ProtoApplyEffect`、`ProtoPrngFloat`、`ProtoFreeU32Vector`；`probe_layout` 看到不在战斗里的 Battle 状态 `BattleStateNone`；buff 到期 `ProtoBuffDurationUpkeep`）。
5. **开一个奇物**（`CurioInteractionBuff`，游戏回调写压力、治疗时同样有 `game_listener_writes`；`InventoryReplacementEffectId` 看奇物的结果），**捡起战利品、让同一种物品叠起来**（`InventoryAddItem`、`InventoryPreMerge`、`InventoryPostMerge`、`LootDarknessBuff`）。
6. **打一场战斗**，带会治疗的英雄（`ProtoActorDamage`、`ProtoActorHeal`、`ProtoActorStress`、`ProtoConsumeHealthDamageBlock`、`ProtoActorPredicate`、`ProtoEffectApplyInternal`、`ProtoApplyHit`、`ProtoApplyMiss`、`TargetHit` 两条、`HitDataScalarSize`（至少一次造成伤害的命中：ApplyHit 前按 float 读的目标数据伤害要等于槽位 50 收到的伤害参数，`apply_hit_damage_arg`；伤害是 0 时不记）、两个技能 hook、`ProtoBattleAdvanceRound`、`BattleIntSize`、`ProtoCombatStartTurn`、`ProtoBuffRuleActive`；`probe_layout` 看怪物职业的技能表 `MonsterClassSkills`、`MonsterSkillSize`；怪物死亡 `MonsterDeath` 六项）。能做到的话（不强求，做不到的项检查工具会列成「没有记录」）：
   - 让一个英雄进入死门（`HeroReachedDeathsDoor` 四项）；
   - 压力到 100 触发苦难或美德（`HeroAfflictionVirtue`）、压力到 200 心脏病（`HeartAttack` 四项）；
   - 英雄死亡（`HeroDeath`）。
7. **中程以上的任务里扎营一次**（`CampingPointBuff`），短程任务没有扎营，这一项会是「没有记录」。
8. **完成或放弃任务，回到城镇，停 15 秒**（`RaidFinishResults`；进城的几项再触发一次）。
9. **退回主菜单，从菜单退出游戏**（`ProtoAppShutdown`）。rig 看到游戏退出后结束。

## 检查

```
python -B DD.ModLoader/tools/rig.py save-log <名字>
python -B DD.ModLoader/tools/candidate_check.py DD.ModLoader/build/rig_logs/<名字> --scope full --exe <新 exe 的 SHA1> --json DD.ModLoader/build/rig_logs/<名字>/candidate_check.json
```

`candidate_check.py` 逐条核对记录（运行标识等于 `DDCore.log` 开头的、exe SHA1、清单哈希等于当前清单的、值等于当前清单里的、检查名在覆盖表里），再按项汇总：有通过、没有不通过才算这一项在这次运行里通过。

| 退出码 | 含义 | 怎么办 |
| --- | --- | --- |
| 0 | 范围内的项全部通过 | 拿这份日志目录去填 accept 的确认清单（`method` 写 `run`、`evidence` 写这个目录，几项共用时写进 `batches`；accept 是用户的步骤，见 06 的「游戏更新后」第 9 步） |
| 1 | 有项不通过（`FAIL` 行写着观察到了什么） | 这一项多半真的变了：回到 `repair`，用 `dd_disasm` 看相关的函数，改清单，重新 `--apply`、构建、跑这个场景。有不通过记录的这份日志拿去 accept 时，这一项用什么方式（包括反汇编复核、人工声明）都不能确认 |
| 2 | 范围内有项没有记录（`MISS` 行写着在哪里能触发） | 补跑那一步（可以只跑缺的场合，`--scope` 选到那个场合），或者对这些项用反汇编复核 |
| 3 | 日志本身有问题（不是候选运行、记录的运行标识或清单哈希不对、格式坏了、测试插件没有加载或和 DDCore 不是同一份清单构建的） | 其余结论不可信：确认是 `rig.py run --candidate` 启动的、DDCore 和三个测试插件都是 `--apply` 之后重新构建的、`rig.py status` 里三个测试插件是「会加载」，重跑 |

覆盖表的强度按「把值换成邻近的错值时这条检查会不会不通过」标（ADR 0035「证据的强度」）：范围检查（整数在范围里、float 有限、bool 是 0/1）、字符串以 0 结尾、容量项、原型项的运行检查都是弱的，只说明读得到，不算要通过的项，所以菜单范围现在只有 8 项（7 项加 `ProtoStdFuncDoCall` 的 `do_call_payload_class`，FI 的候选运行 `u1fi-candidate` 上 8 项全部通过）。带 `also` 的检查（`StdVectorFirst`、`StdVectorLast` 要同一次运行里 `UserServicesInstalled`、`EntryHero` 通过，`InstStat` 要 6 张 sub_type 表通过）在 also 的项通过之前写「MISS … 通过了，但要同一次运行里 … 也通过才算」。另外几类项检查工具单列，不影响退出码：

- **只有弱检查的项**：分不出错值。accept 时要另用反汇编复核（`can` 里有 `disasm` 的；`ActorFloatSize`、`ActorIdSize`、`BattleIntSize`、`BuffGuidSize`、`EffectFlagSize` 这类宽度项按字段自己的依据指令核对宽度）、原型检查（原型项，`proto`）或人工声明（`DD_ATTEST`，现在 73 项，只读的事件和 Query 负载字段、`Skill*` 四项、只读的宽度和容量项等，等用户审定；同一个结构或组的可以成批声明）。`EffectNameCap` 现在三种都用不上（反汇编复核区分不出近邻错值，交主线，见 08）。
- **不能用运行记录确认的项**：`BuiltinStatus`、`EffectBlockMax`、`QyTownGoldInterestBuff_interest`（游戏没有这个 Query 的派发点，U1 第四轮修复续 FI 起只读）、`ProtoBuildNumberFormat`（加载器的版本号 detour，原型检查）。`EffectList*` 五项 FI 从清单删了（DDCore 不再依赖游戏读的项数）。
- `NativePayloadFields`、`QueryPayloadFields` 由检查工具推出：对应的 `Ev*`、`Qy*` 全部有记录（弱的也算）时算通过，`--scope full` 时算在要通过的项里。

检查工具自己的离线预演（不需要游戏，用模拟的日志核对各种情形的结论）：`python -B DD.ModLoader/tools/candidate_check.py --self-check`。

### U1 第四轮修复续加的检查（FI 写进 C++、`probe_layout`，FJ 接进覆盖表）

| 来源 / 检查 | 项 | 在哪一步触发 | 强度 | 能区分的错值 | 分不出、或者可能没有记录 |
| --- | --- | --- | --- | --- | --- |
| DDCore / `do_call_payload_class` | `ProtoStdFuncDoCall` | 第 1 步（事件），第 2 步起（Query） | strong | 少传参数、参数换位置、按隐藏指针返回 | 末尾多传、我们不用的参数（没有后果） |
| DDCore / `predicate_arg_in_table` | `ProtoStdFuncDoCall` | 第 2 步 `test_combat` 的 `buff_remove` | strong（只覆盖删除谓词这条路） | 同上 | 英雄的 buff 表是空的时不记 |
| DDCore / `apply_hit_damage_arg` | `HitDataScalarSize` | 第 6 步，造成伤害的命中 | strong | 伤害字段换成 double、int，偏移错 | 伤害是 0、技能不造成伤害时不记 |
| probe_layout / `buff_library_id_hash` | `InstId` | 第 2 步（进存档 3 秒后） | strong | 偏移错一个字节以上 | — |
| probe_layout / `buff_library_id_hash_field` | `InstIdHash` | 第 2 步 | strong | 邻近的字段 | — |
| probe_layout / `buff_library_sub_hash` | `InstSubType`、`InstSubHash` | 第 2 步 | strong | 任何一个偏移错 | Buff 库里 sub_type 全空时不通过 |
| probe_layout / `buff_library_matches_data` | `InstAmount`、`InstRemoveInactive`、`InstRemoveBattle`、`InstSubType` | 第 2 步 | strong | amount 挪到邻近的字段；两个标志落在填充上、互换 | Mod 覆盖本体 buff 的不符容许 2%；读不了 `shared/buffs` 时不记 |
| probe_layout / `buff_library_target_range` | `InstTarget` | 第 2 步 | weak | 只看 0/1 | `InstTarget` 用反汇编复核（`BuffInstanceSave` 里按键名读 target） |

位置型的 `Inst*` 平时有运行时依据，只有 Buff::Instance 组有变化（同组升级）时才要确认，这几条记录就是给那时用的。`InstScalarSize`、`InstFlagSize`、`GameTextCap` FI 改成了 RUNTIME，原来的 `buff_library_scalars`、`_flags`、`_keys` 留作附加检查（不算确认，不通过时版本不接受）。这些城镇、战斗里的检查还没在游戏里跑过（FI 只跑了主菜单），要这次场景产生第一份记录。

## 跑完以后

- `python -B DD.ModLoader/tools/rig.py deploy scenario4`（或者别的要用的方案），测试目录不要留在 `candidate` 方案。
- 测试存档里 `test_combat` 加的 buff 都有持续时间、会自己删掉；`test_events` 的减伤和取消压力只在这次运行里生效。
- 这次运行的存档备份在 `DD.ModLoader\build\rig_backup\<时间>\`，存档没问题时可以留着，`build/` 不进仓库。
