# 候选版本的场景（游戏更新之后、accept 之前）

游戏更新后，`dd_update.py repair --apply` 把修复写进清单，同时写一行候选记录 `DD_CANDIDATE_BUILD("<新 exe 的 SHA1>", "<版本名>")`。重新构建 DDCore 之后、`accept` 之前，新 exe 是「候选版本」：在测试目录里按候选版本跑一次，DDCore 照已知版本运行（不因为「未知版本上不能核对」停用能力），DDCore、`test_events`、`probe_layout` 对清单里没有静态依据的项做合理性检查，每条结论写一行结构化核对记录（`LAYOUT-RECORD`）。accept 的确认清单拿这些记录确认对应的项（ADR 0035 的确认机制）。规则和安全性见 [ADR 0036](adr/0036-runtime-layout-check.md)「候选版本」。

主菜单能触发的项由自检就能产生记录（下面第 1 步）；其余的要进城镇、地牢、战斗，照 [ADR 0016](adr/0016-test-rig-and-manual-scenarios.md) 由用户来玩，就是这份脚本。

## 准备

- 在 guest 上构建：`source DD.ModLoader/tools/env.sh`，`dd_config`，`xmake build DDCore DDModLoader DDLua test_events test_combat probe_layout`。
- 先 `tasklist` 确认没有 `Darkest.exe` 在运行，`python -B DD.ModLoader/tools/rig.py deploy candidate`（DDCore、DDLua、`test_events`、`test_combat`、`probe_layout`，不带 Lua Mod），`rig.py status` 确认方案是 `candidate`、真实安装未被改动。
- 用一个测试存档，不要用正在玩的：`test_combat` 会给英雄临时加 buff（90 帧内删掉），`test_events` 会把英雄受到的伤害减半、交替取消压力效果。存档要满足：
  - 在城镇里，名册里有至少 4 个英雄，钱够招募、升级一次技能、治疗一次怪癖；
  - 存档的 Mod 列表里勾选了至少一个 Mod（启用列表的 `UgcIdSize` 要看到至少一项）；
  - 有一个能当天打完的短程地牢任务。
- 启动：`python -B DD.ModLoader/tools/rig.py run --candidate --no-kill`。不要用测试目录的 `start.bat`：候选开关是环境变量，只有 `rig.py run --candidate` 会设（值是测试目录里 `Darkest.exe` 的 SHA1）。`--no-kill` 让 rig 等游戏自己退出。
- 进主菜单后看 `DDModLoader\log\DDCore.log` 的开头：要有「==== 候选版本 <版本名>，仅限测试目录 ====」。没有横幅、而是「候选开关 DD_LAYOUT_CANDIDATE 被忽略：…」时，按原因处理（多半是 `--apply` 之后没有重新构建 DDCore），不要继续。

## 步骤

每一步停留的时间是下限，多停没关系。括号里是这一步触发的项（检查名见 `python -B DD.ModLoader/tools/candidate_check.py --coverage`）。

1. **主菜单停 15 秒**（listener 注册 `ProtoListenerAdd`、`ProtoQueryListenerAdd`；`_Do_call` 的参数 `ProtoStdFuncDoCall`；RTTI 四项；已安装的 UGC 列表 `UserServicesInstalled`、`UgcPath`、`UgcObjectId` 等七项和 `StdVectorFirst`、`StdVectorLast`；读文件 hook `ProtoStorageReadFile`；每帧 hook `ProtoUpdateStateInternal`）。
2. **读测试存档，在城镇里停 20 秒**（选存档槽复制 backup `ProtoSaveSlotBackup`；`probe_layout` 遍历启用列表、名册、英雄职业的技能表、Buff 库、effect map、英雄的 buff 表：`UgcListKeyOffset`、`UgcIdSize`、`EntryHero`、`ClassIdCap`、`HeroClassSkills` 等技能八项、`GameHashMul`、`GameTextCap`、`InstStat`、`SubStat*` 六张表、`LibraryAltMap`、`EffectName`、`EffectFlagSize` 等；`test_combat` 的城镇一轮：`buff_define`、`effect_define`、`buff_add`、`buff_remove` 触发 `ProtoBuffLibraryIndex`、`ProtoParseEffectFile`、`ProtoBuffInstanceCopy`、`ProtoAddBuff`、`ProtoVectorDtor64`、`ProtoEhVectorDtor`、`ProtoRemoveBuffs`、`ProtoBuffGroupAdd`、`ProtoBuffGroupErase`、`ProtoActorMaxStat`；进城的事件 `PreOnStartTownVisit`、`TownEventOnStartTownVisit`、`TownVisitIdleStressBuff`、`ActivityFinished`）。
3. **城镇里依次做**：
   - 驿站马车招募一个英雄（`HeroRecruited`、`FindNonRosterHeroes`、`EstateCurrencyChange`）；
   - 解雇一个英雄（`HeroDismissed`）；
   - 公会给一个英雄升一级技能（`HeroSkillUpgraded`）；
   - 疗养院治疗一个负面怪癖，或者让一个怪癖被锁定（`QuirkApplied`）；
   - 把一个英雄送进酒馆或修道院（`ActivityOpened`、`IsDisabled`）；
   - 升级任意一个建筑（`BuildingStateChanged`）；
   - 选任务、编队，在补给界面买几样东西、点开物品说明（`ProvisionIsItemTooltipsEnabled`、`ProvisionSupplyBuff`、`InventoryExtraStackingLimit`），出发。
4. **进地牢后停 15 秒，再走五六步**（`RaidStart`、`TorchModified`；排队写存档 `ProtoStorageQueueWrite`、设备名 `StorageDeviceNameCap`；`test_combat` 的走廊一轮：`effect_apply` 触发 `EffectApplyResultSize`、`ProtoApplyEffect`、`ProtoPrngFloat`、`ProtoFreeU32Vector`；`probe_layout` 看到不在战斗里的 Battle 状态 `BattleStateNone`；buff 到期 `ProtoBuffDurationUpkeep`）。
5. **开一个奇物**（`CurioInteractionBuff`，`InventoryReplacementEffectId` 看奇物的结果），**捡起战利品、让同一种物品叠起来**（`InventoryAddItem`、`InventoryPreMerge`、`InventoryPostMerge`、`LootDarknessBuff`）。
6. **打一场战斗**，带会治疗的英雄（`ProtoActorDamage`、`ProtoActorHeal`、`ProtoActorStress`、`ProtoConsumeHealthDamageBlock`、`ProtoActorPredicate`、`ProtoEffectApplyInternal`、`ProtoApplyHit`、`ProtoApplyMiss`、`TargetHit` 两条、`HitDataScalarSize`、两个技能 hook、`ProtoBattleAdvanceRound`、`BattleIntSize`、`ProtoCombatStartTurn`、`ProtoBuffRuleActive`；`probe_layout` 看怪物职业的技能表 `MonsterClassSkills`、`MonsterSkillSize`；怪物死亡 `MonsterDeath` 六项）。能做到的话（不强求，做不到的项检查工具会列成「没有记录」）：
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
| 1 | 有项不通过（`FAIL` 行写着观察到了什么） | 这一项多半真的变了：回到 `repair`，用 `dd_disasm` 看相关的函数，改清单，重新 `--apply`、构建、跑这个场景 |
| 2 | 范围内有项没有记录（`MISS` 行写着在哪里能触发） | 补跑那一步（可以只跑缺的场合，`--scope` 选到那个场合），或者对这些项用反汇编复核 |
| 3 | 日志本身有问题（不是候选运行、记录的运行标识或清单哈希不对、格式坏了） | 其余结论不可信：确认是 `rig.py run --candidate` 启动的、DDCore 是 `--apply` 之后重新构建的，重跑 |

另外两类项检查工具单列，不影响退出码：

- **只有弱检查的项**：只看得到调用返回或内存可读，分不出错值（`ProtoCreateAppSystems`、`ProtoSaveSlotBackup`、`ProtoAppShutdown`、`EffectReadSize`、`EffectTargets`，事件和 Query 负载里不是英雄的指针字段）。accept 时要另用反汇编复核或人工声明：原型项和表不能用反汇编复核，这几项现在都在 `layout.inc` 的 `DD_ATTEST` 里（FF 的提案，用户审定）；确认清单模板的 `can` 列出每一项能用哪几种方式（ADR 0035「确认机制」）。
- **不能用运行记录确认的项**：`BuiltinStatus`、`EffectBlockMax`、`EffectList*`（`EffectListBuffIds` 除外）、`QyTownGoldInterestBuff_interest`（游戏没有这个 Query 的派发点）。`EffectList*` 由 `DD_FUNC` 关联到解析函数 `ParseEffectFile`，可以反汇编复核；其余三项是人工声明。
- `NativePayloadFields`、`QueryPayloadFields` 由检查工具推出：对应的 `Ev*`、`Qy*` 全部有通过的记录时算通过。

检查工具自己的离线预演（不需要游戏，用模拟的日志核对各种情形的结论）：`python -B DD.ModLoader/tools/candidate_check.py --self-check`。

## 跑完以后

- `python -B DD.ModLoader/tools/rig.py deploy scenario4`（或者别的要用的方案），测试目录不要留在 `candidate` 方案。
- 测试存档里 `test_combat` 加的 buff 都有持续时间、会自己删掉；`test_events` 的减伤和取消压力只在这次运行里生效。
