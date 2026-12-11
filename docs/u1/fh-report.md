# U1 第四轮修复 FH 报告

阶段工作文件，用户验收后删除。简报见 [fix-brief-4.md](fix-brief-4.md)，审核见 [review-d.md](review-d.md)，FG 的报告见 [fg-report.md](fg-report.md)。FH 负责 Python 的确认机制、样本和文档；改动叠在 HEAD `b0e1864` 和 FG 的改动上，没有 commit。

没有改 `layout.inc`、`signatures.inc`、C++、`rig.py`：清单哈希仍是 FG 的 `93bd920ad867…`，基线 `steam.json` `46f7ee30…`、`nosteam.json` `53a60a4b…` 没变。中间产物在 guest 的 `DD.ModLoader/build/u1fh/`。

## 1. 逐条处理

每条都先复核过。复核后不成立、因此不修的：没有。另外发现一个 FG 引入的问题（第 1.6 节），在 Python 一侧修了。

### 1.1 阻断

**D1-B1 自己的 FAIL 被改写成 disasm、attest 绕过：已修。**
- 复核：成立。`confirm.check` 的规则 4 只查 `iid not in confirm`，audit 只重查 `method == "run"` 的项。
- 修法：
  - 确认清单里出现过的全部候选运行目录（`batches` 和逐项写的 `run`）先读进来。
  - 任何一项有 FAIL，这一项写 `run`、`disasm`、`proto`、`attest` 都不接受，提示回 06 第 3 步。确认清单之外的项有 FAIL 时整个版本照旧不接受。
  - 确认记录新增 `run_dirs`。audit 对这些目录逐项重查 FAIL，不管那一项是怎么确认的。
- 证据：
  - 往返新增三个反例，都被拒绝：自己有 FAIL、分别写成 disasm（`EffectNameCap`）、attest（`ActorFloatSize`）、proto（`ProtoActorDamage`）。
  - audit 在用到的目录里加一条 FAIL 时退出码 1。
  - 重放审核的 `TargetHit=0x18`（第 6.2 节）：accept 拒绝，副本不变。审核那份已经 accept 了错值的确认记录，用新的 audit 复查，退出码 1，报出 `TargetHit（disasm）` 的不通过记录。

**D2-B1 `guid_counter_u32` 不在覆盖表：已修。**
- 复核：成立。116 个写入点里只有这一处和覆盖表对不上。
- 修法：
  - 覆盖表登记 `BuffGuidSize/guid_counter_u32`。它按 uint32 读计数器，宽度变成 8 时低 32 位照样对得上，标 weak。
  - 原来挂在 `ProtoAddBuff` 上的 `BuffGuidSize/add_returns_next_guid` 从来不会写出来，删掉。
  - `candidate_check.source_consistency()` 双向核对覆盖表和源码：
    - 解析 EMITTERS 里每一处 `cand::Record`、`g_records.Record`、`Rec` 的项和检查名。字面量、两个字面量的三元式按（来源、项、检查）核对；运行时拼出的项名按（来源、检查）核对。
    - 覆盖表的每一条都要有源码写它。
    - `core/src` 里写 `cand::Record` 的文件都要在 EMITTERS 里。
  - 这个核对接进了 `--self-check` 和 selftest 的 confirm 一步。
  - 缺测试插件时直接报原因，见下面 D3-B1 的工具一侧。
- 证据：
  - 现在 0 个问题。去掉 `guid_counter_u32` 时报出；加一条没人写的检查时报出「没有源码写它」。
  - 重放 `sim_guid_counter.py`：加上这条记录后 `candidate_check` 退出码 0（原来是 3）。

**D2-B2 原型前缀检查、Query 可写字段的范围检查算确认：已修。**
- (a) 原型项：
  - 全部原型项的运行检查降为 weak，`how` 写明看不出末尾新增的参数。
  - 新增机器检查 `proto`（`tools/ddupdate/proto.py`），接进确认，规则见第 5 节和 ADR 0035。
  - 能找到函数的 36 个原型项在 Steam 版、离线版上按 `DD_PROTO` 都通过。
  - 重放：`ProtoStorageQueueWrite`、`ProtoEffectApplyInternal`、`ProtoActorDamage`、`ProtoListenerAdd` 在「游戏末尾多一个参数」（清单少一个）时 proto 都不通过，运行记录都是 weak。
- (b) Query 可写字段：
  - `int_range`、`float_range`、`bool_byte_0_or_1` 统一降为 weak。
  - 10 个可写字段加 FG 的 `game_listener_writes`。8 个标 strong；`QyCurioInteractionBuff_stress`、`_heal` 标 medium，两者同宽度、换序时分不出。
  - 重放 `QyCurioInteractionBuff_stress 0x18→0x20`：只有 float_range 的通过时拒绝（弱检查）；`game_listener_writes` 记不通过时拒绝。

**D3-B1（工具一侧）：已修。**
- `candidate_check` 按 DDCore.log 判断 `test_events`、`probe_layout`、`test_combat` 有没有「加载成功」。
  - 没加载时报出 DDCore.log 里怎么说（例如「跳过（未在 GUI 中启用）」），并指向 `DDModLoader\cfg\DDModLoader.cfg` 和 `rig.py status`，退出码 3。
  - 插件加载了、但和 DDCore 的清单哈希不同时也报。
- 离线预演新增 `plugin_skipped` 一例。受管 cfg 本身是 FG 做的。

### 1.2 应修

**D1-S1 两个样本的预期：已修。**
- `relocate_sched` 的预期改成 FE 拆组以后的结论：组 `QueryListenerEntry`、`FnQueryListenerAdd`，退出码 1。
- `result_ptr8` 改成：`EffectApplyResultSize` 退回 NONE 以后是 group 类失效，组里不成立的只有 `EffectApplyResultGuids`。
- `check_sample` 遇到样本表里不存在的组时报问题，不再抛 KeyError。
- 另：`v_frame` 的预期按第 1.6 节改。
- 证据：完整 selftest 的变异样本 19 个全部通过。

**D1-S2 反汇编复核的类型检查太宽：已修，SIZE 的立即数仍有余量（写进 ADR 局限）。**
- 修法（`confirm.check_insn`）：
  - OFFSET、SLOT 不认 `call`、`jmp`、`nop*`、`lea`（OFFSET）和带索引寄存器的操作数。
  - OFFSET 按 `DD_FIELDS` 的宽度核对访问宽度：1、2、4、8 要相等，更宽的不能超出。SLOT 要 8 字节。
  - SIZE、COUNT、CONST、ENUM 不认目的操作数在栈上的指令。
  - 值是 0、1、4、8 的项从 `can.disasm` 拿掉。
- 自测：
  - 正例换成按新规则在关联函数里找到的真实读写。
  - 原来的正例 `47A620 movzx ecx, byte ptr [rax+rdx+0x48]`（和 'corpse' 比字符串的循环）现在被拒绝。
  - 反例：`call [reg+X]`、`nop`、`[rsp+X]`、帧指针 `[rbp+X]`、栈上的立即数写入、宽度 1 的访问当宽度 4 的字段。正控：同一条指令当宽度 1 的字段时通过。
  - 值 0、1、8 的四项不能反汇编复核。
- 重放 e1：
  - 能反汇编复核的确认项从审核时的 47 项降到 25 项。
  - `TargetHit` 的近邻错值不再可确认；`ForgedListenerVtableSlots`、`EffectList*`、`StdVectorFirst`、`BattleStateNone`、`EffectName` 不能再用反汇编复核。
  - 剩下的余量：`EffectNameCap` 换成 0x38、0x44、0x48，`ClassIdCap` 换成 0x48，关联函数里照样有寄存器里的立即数，这是「引用看着相关、其实无关的指令」那类局限。`ClassIdCap` 正确的 0x40 反而找不到合格指令，实际确认不了（见第 3 节）。

**D1-S3 同组升级的项用依据自己命中的指令确认：已修。**
- 范围：`kinds` 有 `group`、`unconfirmed` 的项和 `DD_POSITIONAL` 项（`confirm.disasm_scope`）。
- 规则：
  - 去掉这一项依据所在的函数（命中和起点的函数）。
  - 不认落在依据命中范围 `[命中, 命中+模式长度)` 里的指令。
  - 引用落在被去掉的函数里时，消息写明「在自己依据所在的函数里」。
  - 去掉以后没有函数时，`can.disasm` 不给，只能用候选运行的记录。
- 证据：
  - 重放 e5：依据命中范围里有合格指令的 50 项，按 group 确认时全部拒绝。
  - 往返的 `InstRuleString` 引用自己依据命中的 482562，被拒绝。
  - 自测里 `InstAmount` 引用依据所在函数 482480 的 `mov eax, dword ptr [rdx+0x48]` 被拒绝。
- 后果（交主线）：位置型的 RUNTIME 项在关联函数里找不到别的指令时，覆盖表里也没有它们的检查，就确认不了。往返样本 `struct_shift` 上 8 项是这样，见第 3.3 节。

**D1-S4 `DD_ATTEST`：FG 改了清单；FH 交更新后的表（第 2 节），自测跟着改。**
- `ProtoCreateAppSystems` 改用 proto，selftest 断言它不能人工声明。人工声明的正例换成 `EffectReadSize`。

**D1-S5 范围检查算确认：已修。** 同 D2-B2(b)，规则见 ADR 0035「证据的强度」。
- 可写字段的分类在 `records.WRITABLE`。
- 只读字段降为 weak 以后没有确认方式的，清单在第 3.1 节；后果写进 ADR 0035，交用户决定。

**D1-S6 主清单不能 `--yes` 只看命令写法：已修。**
- `Paths.main_manifest(out_dir)` 按解析后的绝对路径判断：特征码或布局文件就是仓库的，或者基线写进仓库的 `tools/baseline`，都拒绝 `--yes`。
- `--sigs` 指向主清单时不再当插件。
- 证据：
  - 自测和重放：`--tree DD.ModLoader`、`--sigs/--layout` 指向主清单、不带 `--tree` 三种都拒绝。
  - 前后核对仓库的清单和基线，sha256 相同。

**D1-S7 插件 `--sigs` 的 accept 不带 `--out`：已修。**
- 插件的 accept 要 `--out`，不带就拒绝。
- 重放：副本里拒绝，`steam.json` 没变。

**D2-S1 `EffectApplyResultSize`：已修。**
- FG 加了 `DD_FUNC`：关联函数现在是 4CB4D0、4C5050、4CA390，5749 条指令。
- `apply_result_extent` 降为 medium，`how` 写明只覆盖走到的分支。
- 判断它能单独确认：分支盲区由运行时兜住。DDCore 每次调用都查填充和哨兵，超出就停用 `effect_apply`，缓冲 0x100 远大于 0x20。
- `result_tail_flag` 上三个关联函数仍给不出 0x20，自测照旧断言。

### 1.3 备注

**D2-N1 强度标注：已修。**
- 容量项、`ActorIdSize`、`ActorFloatSize` 降为 weak。
- 另按同一原则重标了一批，改动表在第 4 节：字符串以 0 结尾、`Skill*` 的范围、`UgcIdSource`、宽度项。
- 需要别的项一起作证的两处加了 `also`：
  - `InstStat` 要 6 张 sub_type 表通过；
  - `StdVectorFirst/Last` 要 `UserServicesInstalled`、`EntryHero` 通过。

**D2-N2 插件记录的清单哈希：已修（FG 做了 C++ 一侧）。**
- `records.validate` 要求插件记录带 `plugin_manifest_sha256`、等于记录的清单哈希，否则整条记录不算。
- FE 的旧日志 `u1fe-candidate` 因此一项也不确认，selftest 断言。

**D1-N1 audit 证据不在时报对得上：已修。** 有证据文件或候选运行目录不在、别的都对得上时，结论是「记录本身对得上，但有 N 份证据不在」，退出码 3。往返断言了。

**D1-N2 audit 不核对 `accept_edit` 改的是哪一行：已修。**
- 加的行只能是 `DD_KNOWN_BUILD("<记录的 SHA1>", "<版本名>")`。
- 去掉的行只能是同参数的 `DD_CANDIDATE_BUILD`，或者 `--replace` 去掉的同名旧版本。
- 往返用审核的形状伪造了一次（加一行别的 SHA1，补进 `accept_edit`，改掉哈希），退出码 1。

**D1-N3 06 第 9 步的说法：已修。**
- 06 第 9 步和 `confirm.ask` 的注释照实写：重定向到空时拒绝；灌入的 `yes` 分辨不出，只是 `stdin_is_terminal` 为假。

**D1-N4 基址 rsp、帧指针 rbp 没有测试：已修。** confirm 一步加了 `[rsp+X]`、帧指针 `[rbp+X]` 的反例。

**D1-N5 证据文件只要有 RVA 的子串：已修。**
- 每条引用的指令要有一行同时写着 RVA（按整个十六进制词匹配）和指令文本（空格不算，按 capstone 的写法）。
- 自测、往返各一个反例。

### 1.4 FG 留给 FH 的事项

1. 覆盖表：
   - `game_listener_writes` 覆盖 10 个可写 Query 字段，强度按 FG 的建议。
   - `guid_counter_u32` 已登记。
   - 两项都在双向一致性检查里。
   - `QyTownGoldInterestBuff_interest` 仍不可查，见第 3.2 节。
2. 插件记录：已做，见 D2-N2。
3. `proto` 检查：已做，见第 5 节。`ProtoStdFuncDoCall` 不适用。
4. `DD_ATTEST` 17 条：selftest 的 confirm、往返按现在的清单改了，第 2 节的表从 `layout.inc` 末尾读。
5. `EffectApplyResultSize`：见 D2-S1。
6. 注释里「`core/xmake.lua` 的 on_load」：`records.py`、`confirm.py`、`selftest._ddcore_hash`、ADR 0035 都改成了 `xmake/native.lua` 的 `dd.manifest_hash`。
7. 文档：06、11、README、ADR 0035、08、04 已改，见第 7 节。
8. 复查用的日志：`selftest.step_confirm` 改用 `u1fg-candidate`，按现在的清单正向确认菜单范围的 7 项；同一份日志按 FE 的清单副本一项也不确认。

### 1.5 D3-S5 文档不一致（FH 范围内的部分）

- `README.md`（中英两处）：「不修改 `Darkest.exe`」改成「不修改磁盘上的 `Darkest.exe`」，写明加载器在内存里改的两处和各自的核对。版本标识写明清单核对不过时不显示。
- 06、11：受管的 cfg、插件要启用、`rig.py status` 核对插件会加载。
- 用户的设计「非 `DD Mod Lib` 的 DLL 默认不加载」没有改。

### 1.6 新发现：FG 的 `BuildNumberCall` 让任何未知版本的 accept 一律拒绝（已在 Python 一侧修）

**问题：**
- 完整 selftest 第一次跑时，`relocate_sched`、`result_ptr8` 都多出 `('BuildNumberCall', 'unconfirmed')`，verify 退出码从 1 变成 2。`struct_shift` 上同样是 `UNKN BuildNumberCall[0] 起点不在异常目录记录的函数里`。
- 原因：FG 给 `BuildNumberCall` 写的同一性依据在 TARGET（`.rdata` 里的 `str_build_number`）上按 ENTRY 匹配。位置核对要求起点在函数里，`.rdata` 不在任何函数里，所以在任何未知 exe 上都是「依据位置无法确认」。
- `accept_gate` 对特征码的这种结论一律拒绝，等于 accept 对任何新版本都接受不了。FG 只跑了 `v_frame`、`v_string` 两个样本，没碰到。

**修法：**
- `position.entry_position` 认一种情形：起点是 HIT/TARGET、起点不在 `.text`、基线里也没有函数。这时位置就是特征码的解析结果，算对上（规则 5「位置由特征码决定」，特征码本身另有同一性检查）。
- 没改清单。

**影响和证据：**
- `v_frame` 上 repair 现在按调用序列重新生成了 `BuildNumberCall`（高可信度）。命中和解析结果等于真值，`check_sample` 的不变式核对过。样本预期从 manual 改成 repaired。
- `v_string` 照旧是误绑定（同一性依据本身不成立，走不到位置核对）。
- 完整 selftest 的变异样本、对照都通过。

## 2. 更新后的人工声明表（`DD_ATTEST`，17 项，等用户审定）

理由原文在 `layout.inc` 末尾。除 `EffectReadSize` 外，这些项都只能人工声明：覆盖表里没有强检查，反汇编复核、原型检查也用不上。下表最后一列是 FH 复核时看到的情况。

| 项 | 会不会写游戏内存、调用游戏函数 | 还有没有别的确认方式 |
| --- | --- | --- |
| `BuiltinStatus` | 影响写：`combat.rule` 注册规则时的护栏，表错时内置状态的判定会被插件接管 | TABLE，不能反汇编复核；覆盖表写明不能用运行记录 |
| `EffectTargets` | 影响调用：`effect_define` 调 `ParseEffectFile` 前的护栏 | TABLE；运行检查只核对项数（weak） |
| `EffectBlockMax` | 影响调用：同上，值偏大时超长的块会让 CRT 终止游戏 | 值 0x3FF，但没有关联函数 |
| `EffectReadSize` | 只读：`effect_get` 复制的前缀 | 运行检查只看可读（weak）；**在 Effect 组里，可以反汇编复核**：Steam 版 `ParseEffectFile`（4F02D0）里有 `4F287A lea rcx, [rsi + 0x438]`，按 SIZE 的规则合格。所以它其实不需要人工声明，用户可以收回这一条 |
| `EvActivityOpened_activity` 等 13 个指针负载字段（10 个 Ev、3 个只读 Qy） | 只读：读出指针值交给脚本 | 运行检查只看可读、对齐（weak）；负载不编组，没有关联函数 |

13 个指针字段：`EvActivityOpened_activity`、`EvInventoryAddItem_inventory`、`EvInventoryAddItem_item`、`EvInventoryPreMerge_inventory`、`EvInventoryPreMerge_other`、`EvInventoryPostMerge_inventory`、`EvInventoryPostMerge_other`、`EvRaidFinishResults_results`、`EvRaidStart_raid`、`EvTownEventOnStartTownVisit_event`、`QyCurioInteractionBuff_curio`、`QyFindNonRosterHeroes_container`、`QyProvisionSupplyBuff_items_first`。

FG 去掉的 5 项：
- `QyLootDarknessBuff_result`：可写，改用 `game_listener_writes`。
- `QyTownGoldInterestBuff_interest`：可写，现在没有确认方式，见第 3.2 节。
- `ProtoSaveSlotBackup`、`ProtoAppShutdown`、`ProtoCreateAppSystems`：改用 `proto`，三项都通过。

## 3. 降为 weak 以后没有确认方式的项

在 Steam 版上用 `accept --tree <副本> --confirm-template` 生成的模板统计（`build/u1fh/tpl_steam.json`、`no_method_steam.txt`）。173 项要确认，各方式的项数：

| 能用的方式 | 项数 |
| --- | --- |
| 只有 run | 33 |
| run 或 disasm | 15 |
| 只有 disasm | 9 |
| 只有 proto | 36 |
| 只有 attest | 16 |
| attest 或 disasm | 1 |
| 一种都没有 | 63 |

「只有 disasm」的 9 项里，8 项在 Steam 版的关联函数里找不到合格的指令。

### 3.1 只读字段（交用户决定是否加 `DD_ATTEST`）：60 项

后果写进了 ADR 0035「证据的强度」：读错时脚本拿到邻居字段或填充的值，不写游戏内存、不调用游戏函数。

一种确认方式都没有的 53 项：
- 事件负载 36 项：
  - `EvActivityFinished_activity_id`、`EvActivityOpened_flag`
  - `EvBuildingStateChanged_flag`、`_name`、`_name_cap`、`_value`
  - `EvEstateCurrencyChange_currency`、`_delta`
  - `EvHeartAttack_flag0`、`_flag1`、`_flag2`、`_heart_attacks`
  - `EvHeroDeath_hero_id`、`EvHeroDismissed_hero_id`
  - `EvHeroReachedDeathsDoor_damage_type`、`_source_id`、`_source_type`
  - `EvHeroRecruited_hero_id`
  - `EvHeroSkillUpgraded_hero_id`、`_skill_index`
  - `EvInventoryAddItem_value`
  - `EvMonsterDeath_attacker_id`、`_class_field_cc`、`_class_field_d0`、`_damage_type`、`_flag`、`_monster_guid`
  - `EvPreOnStartTownVisit_flag`
  - `EvQuirkApplied_hero_id`、`_kind`、`_quirk`、`_quirk_cap`
  - `EvTorchModified_delta`、`_flag`、`_torch_after`、`_torch_before`
- Query 负载里不可写的 7 项：
  - `QyInventoryExtraStackingLimit_arg`、`_item_id`
  - `QyInventoryReplacementEffectId_arg`、`_item_id`
  - `QyIsDisabled_hero_id`
  - `QyLootDarknessBuff_arg`、`_light`
- 技能对象 4 项：`SkillFriendly`、`SkillLevel`、`SkillScalarSize`、`SkillType`。
- 只读的宽度项 6 项：`ActorFloatSize`、`ActorIdSize`、`BattleIntSize`、`BuffGuidSize`、`EffectFlagSize`、`EffectScalarSize`。

只能反汇编复核、Steam 版关联函数里没有合格指令的 7 项：
- `ClassIdCap`、`StorageDeviceNameCap`
- `UgcIdNameCap`、`UgcIdSource`、`UgcIdSourceCap`、`UgcListKeyCap`、`UgcPathCap`

### 3.2 DDCore 写游戏内存或决定调用的项（交主线，按简报不进人工声明）：10 项

- `InstScalarSize`、`InstFlagSize`：`buff_define` 写 Instance 的宽度。范围检查是 weak，值 4、1 不能反汇编复核。
  - 可选的办法：宽度改由相邻两个 RUNTIME 偏移的差推出（要改清单），或者补区分得出的运行检查。
- `HitDataScalarSize`：`hit.pre` 写回伤害的宽度，同上。
- `GameTextCap`：`buff_define` 写字符串的上限。可以反汇编复核，但 Steam 版关联函数里一条合格的指令都没有。
- `EffectListKillEnemyTypes`、`EffectListBuffIds`、`EffectListSummonMonsters`、`EffectListSummonRanks`、`EffectListSetMonsterClassIds`：`effect_define` 调 `ParseEffectFile` 前的列表长度护栏，值 4、8，反汇编复核不认小值。
  - 可以照 `EffectBlockMax` 进人工声明（要主线定，简报说写字段不进），或者给 `ParseEffectFile` 里读上限的那条 `cmp` 写依据，改成 RUNTIME。
- `QyTownGoldInterestBuff_interest`：可写，游戏没有派发点，没有记录，负载没有关联函数。
  - 可以给它 `DD_FUNC` 关联构造这个 Query 的函数（要先找到），或者 DDCore 不再把它当可写。

### 3.3 同组升级的位置型 RUNTIME 项（交主线）

D1-S3 之后，依据所在函数里的指令不算。往返样本 `struct_shift`（Buff::Instance 组变了）上有 8 项在别的关联函数里找不到合格的指令：`InstAmount`、`InstId`、`InstIdHash`、`InstRemoveBattle`、`InstRemoveInactive`、`InstSubHash`、`InstSubType`、`InstTarget`。覆盖表里也没有它们的运行检查，`DD_ATTEST` 又只给 NONE 项，所以确认不了：Instance 组一变，accept 就接受不了。

可选的办法：
- `probe_layout` 按这些偏移写区分得出的记录，例如 `InstId` 的哈希等于 map 的键、`InstSubType` 在 sub_type 表里；
- 给它们 `DD_FUNC` 关联读写 Instance 的别的函数；
- 放开 `DD_ATTEST` 给位置型项。

往返在进程里给这 8 项加了一条模拟的运行检查，把 accept、audit 走完，先断言了不模拟时 accept 拒绝它们。

### 3.4 原型检查不适用

`ProtoStdFuncDoCall`：游戏经实现虚表调用我们的 `_Do_call`，没有游戏函数可查。运行检查是 weak，没有确认方式（只读的意义上：我们少读一个参数没有后果）。

## 4. 强度标注的改动表

覆盖表 182 条检查（不含 RUNTIME 项的附加检查），改后 strong 41、medium 12、weak 129。下表是改了强度、新增、删掉、加了 `also` 的条目。完整的强度和说明见 `python -B DD.ModLoader/tools/candidate_check.py --coverage --markdown`。

| 来源/检查 | 项 | 原来 | 现在 |
| --- | --- | --- | --- |
| probe_layout/`buff_library_stat` | `InstStat` | medium | medium，also 6 张 SubStat 表 |
| probe_layout/`vector_first_last` | `StdVectorFirst`、`StdVectorLast` | medium | medium，also `UserServicesInstalled`、`EntryHero` |
| DDCore/`apply_result_extent` | `EffectApplyResultSize` | strong | medium（运行时哨兵兜住分支盲区） |
| test_events/`int_range` | 30 个整数负载字段 | medium | weak |
| test_events/`float_range` | 7 个浮点负载字段 | medium | weak |
| DDCore/`bool_byte_0_or_1` | 11 个 bool 负载字段 | medium | weak |
| test_events/`string_terminated` | `EvBuildingStateChanged_name`、`_name_cap`、`EvQuirkApplied_quirk`、`_quirk_cap` | strong | weak |
| probe_layout/`roster_hero_values` | `ActorIdSize`、`ActorFloatSize` | medium | weak |
| probe_layout/`buff_library_scalars`、`_flags` | `InstScalarSize`、`InstFlagSize` | medium | weak |
| probe_layout/`effect_flags`、`effect_scalars`、`effect_buff_ids_count` | `EffectFlagSize`、`EffectScalarSize`、`EffectListBuffIds` | medium | weak |
| probe_layout/`hero_buff_guids` | `BuffGuidSize` | medium | weak（`BuffEntryGuid` 仍是 medium） |
| DDCore/`round_small_int`、`target_damage_finite` | `BattleIntSize`、`HitDataScalarSize` | medium | weak |
| probe_layout/`hero_class_skills` | `SkillFriendly`、`SkillLevel`、`SkillScalarSize`、`SkillType` | strong | weak（同一条记录对 `HeroClassSkills`、`HeroClassMoveSkills`、`HeroSkillSize`、`SkillId` 仍是 strong） |
| 容量项：`class_id_terminated`、`buff_library_keys`、`effect_map_keys`、`installed_ugc_paths`、`installed_ugc_ids`、`applied_list_key`、`device_name_terminated` | `ClassIdCap`、`GameTextCap`、`EffectNameCap`、`UgcPathCap`、`UgcIdNameCap`、`UgcIdSourceCap`、`UgcListKeyCap`、`StorageDeviceNameCap` | strong | weak |
| probe_layout/`installed_ugc_ids` | `UgcIdSource` | strong | weak（偏移挪进同一个字符串时照样通过） |
| 原型项的运行检查（25 种检查、37 条） | 全部 `Proto*` | strong 17 条、medium 17 条（另 3 条原来就是 weak） | weak（原型用 `proto`） |
| DDCore/`add_returns_next_guid` | `BuffGuidSize` | strong | 删掉（源码从来不写这一条） |
| DDCore/`guid_counter_u32` | `BuffGuidSize` | — | 新增，weak |
| DDCore/`game_listener_writes` | 8 个可写 Query 字段 | — | 新增，strong |
| DDCore/`game_listener_writes` | `QyCurioInteractionBuff_stress`、`_heal` | — | 新增，medium |

没改、仍算确认的：
- strong：`listener_td_names_found`、`forged_listener_dispatched`、`installed_ugc_paths`（`UserServicesInstalled`、`UgcPath`）、`installed_ugc_ids`（`UgcObjectId`）、`applied_list_key`（`UgcListKeyOffset`）、`applied_list_entries`、`roster_entry_hero`、`hero_class_skills`（上面 4 项）、`buff_library_keys`/`effect_map_keys`（`GameHashMul`、`EffectName`）、`buff_library_sub_types`、`entry_guid_matches`、`no_battle_state_zero`、`hit_flag_on_apply_hit/miss`、`monster_class_skills`、`ptr_is_roster_hero`。
- medium：`vtable_col_walk`、`alt_map_header`、`hero_buff_guids`（`BuffEntryGuid`）。

## 5. 原型检查（`proto`）

**规则**（`tools/ddupdate/proto.py`，ADR 0035）：
- 从函数入口沿控制流走：条件跳转两边都走，直接 `jmp` 跟过去，间接跳转、`ret`、`int3` 停下。
- 参数寄存器：第一个 `call` 之前读了原型以外的参数寄存器就不通过（`__chkstk` 认得出，不算 call）。
  - 原型以外包括：个数以外的 `rcx/rdx/r8/r9`、`xmm0-3`；整数参数位置的 xmm；浮点参数位置的整数寄存器。
  - 置零的写法（`xor r,r`）、只写低位的标量 SSE 指令不算读。
- 栈参数：整个函数里读了 `[入口 rsp + 8+8n]` 及以上（至少 `+28h`）就不通过。
  - rsp 按 push/pop/sub/add/lea 跟踪，`mov rax,rsp`、`mov r11,rsp`、`lea rbp,[…]` 这几种帧寄存器也跟踪；纯存储指令的目的内存不算读。
  - capstone 5 把 `movups` 存储的目的操作数也标成读，这里自己判断。
- 变参只核对固定参数的种类。

**Steam 版、离线版逐项结果**（`build/u1fh/proto_steam.txt`、`proto_nosteam.txt`）：

| 结果 | 原型项 |
| --- | --- |
| 按 `DD_PROTO` 通过、去掉最后一个参数后不通过（检查看得到最后一个参数） | 32 项：`ProtoActorDamage`、`ProtoActorHeal`、`ProtoActorStress`、`ProtoActorPredicate`（两张虚表、两个槽）、`ProtoAddBuff`、`ProtoRemoveBuffs`、`ProtoActorMaxStat`、`ProtoActorDoAttackSkill`、`ProtoActorDoSkillFriendly`、`ProtoApplyEffect`、`ProtoApplyHit`、`ProtoApplyMiss`、`ProtoBattleAdvanceRound`、`ProtoBuffDurationUpkeep`、`ProtoBuffGroupAdd`、`ProtoBuffGroupErase`、`ProtoBuffInstanceCopy`、`ProtoBuffLibraryIndex`、`ProtoBuffRuleActive`、`ProtoCombatStartTurn`、`ProtoConsumeHealthDamageBlock`、`ProtoCreateAppSystems`、`ProtoEffectApplyInternal`、`ProtoEhVectorDtor`、`ProtoFreeU32Vector`、`ProtoListenerAdd`、`ProtoQueryListenerAdd`、`ProtoParseEffectFile`、`ProtoPrngFloat`、`ProtoStorageQueueWrite`、`ProtoStorageReadFile`、`ProtoVectorDtor64`（两个函数） |
| 通过，没有参数（原型空，看得到多出来又被用到的参数） | `ProtoSaveSlotBackup`、`ProtoAppShutdown` |
| 通过，但看不到最后一个参数 | `ProtoUpdateStateInternal`：函数开头就覆盖了 ecx，根本不读 App*；多出来的参数同样用不到。`ProtoBuildNumberFormat`：变参，固定参数之后本来就可以读；调用点由 `BuildNumberCall` 的特征码固定 |
| 不适用 | `ProtoStdFuncDoCall` |

**局限**：
- 看不出参数的含义换了（两个整数参数互换）。
- 跳转表后面的分支看不到。
- 分析超过 60000 步时不算确认（现有的最多 2981 步）。
- 误报靠这两个版本估计：没有一个真的改了原型的 exe。

## 6. 收尾验证

### 6.1 完整 selftest

`python -B DD.ModLoader/tools/dd_update.py selftest`：**退出码 0，3377 秒（56 分 17 秒）**。之前先 `xmake build dd_layout_compare`。输出在 `build/u1fh/selftest_full_keep.txt`、`selftest_summary.txt`。

| 步骤 | 结果 | 用时 |
| --- | --- | --- |
| 盲定位 | 通过 | 96 秒 |
| 变异样本 19 个 | 全部通过 | 1612 秒 |
| 清单变异冒烟 | 通过 | 125 秒 |
| 确认机制的单元检查 | 通过 | 40 秒 |
| 往返 | 通过（26 种反例按预期拒绝） | 333 秒 |
| 规则自检 | 通过 | 495 秒 |
| C++/Python 对照 31 个 exe | 一致 | 676 秒 |

往返的细节：
- `struct_shift` 的模板 184 项。
- 没有任何方式的 64 项，加上只能反汇编复核、找不到指令的 15 项，在副本里加 `DD_ATTEST` 模拟用户审定：NONE 项 71 个。
- 8 个位置型 RUNTIME 项在进程里加模拟的运行检查，先断言了 accept 拒绝它们。
- 最终确认：运行记录 56 项、反汇编复核 5 项、原型检查 36 项、人工声明 87 项。
- 编进 DDCore 的清单哈希等于工具算的。
- accept 在交互输入 yes 后写了记录。
- audit：对得上 0、证据改过 1、清单改过 1、证据目录不在 3、用到的目录里有 FAIL 1、`accept_edit` 加了别的 SHA1 1。
- 仓库的清单和基线不变。

### 6.2 重放审核 D 的复现

`build/u1fh/scripts/replay.py` → `build/u1fh/replay.txt`、`build/u1fh/replay/`。只在副本和 `build/u1fh/replay` 下写，审核的产物没动。D1-S6 对主清单的几种写法在开头就被拦下，前后核对过仓库的清单和基线。

重放 21 条：20 条被拒绝或修好，1 条是 SIZE 立即数的余量（下表 D1-S2 的第三行）。

| 复现 | 结果 |
| --- | --- |
| D1-B1 `TargetHit=0x18`，自己 FAIL、改写 disasm（审核用的 `5BAC61 call [rax+0x18]`） | 拒绝：「有不通过的记录时这一项不能用任何方式确认」；那条 call 单独看也被 `check_insn` 拒绝；副本不变 |
| D1-B1 审核那份已经 accept 了 0x18 的确认记录（`route1/e2/tree`） | audit 退出码 1，报出 `TargetHit（disasm）` 的不通过记录 |
| D1-S2 值是 0、1、4、8 的项 | 都不能再反汇编复核 |
| D1-S2 `TargetHit` 的近邻错值 | 关联函数里没有可确认的近邻了 |
| D1-S2 `EffectNameCap` 0x38/0x44/0x48、`ClassIdCap` 0x48 | **仍有寄存器里的立即数**（SIZE 的局限，ADR 0035）。`ClassIdCap` 正确值反而没有合格指令，实际确认不了，列在第 3.1 节 |
| D1-S3 依据自己命中的指令（e5 的形状） | 50 项全部拒绝 |
| D1-S6 三种写法 `--yes` | 都拒绝，仓库不变 |
| D1-S7 插件不带 `--out` | 拒绝，副本的 `steam.json` 不变 |
| D2-B1 `sim_guid` | `candidate_check` 退出码 0（原来 3）；双向核对 0 个问题 |
| D2-B2(a) 四个原型项末尾多一个参数 | 运行记录 weak，`proto` 不通过 |
| D2-B2(b) Curio stress 挪到 0x20 | 只有 float_range 时拒绝（弱检查）；`game_listener_writes` 不通过时拒绝 |

### 6.3 `candidate_check --scope menu`（FG 的 `u1fg-candidate`）

- FG 在 FH 之前查过一次：18 项全部通过，退出码 0。
- FH 之后：**退出码 0**，要通过的项 7 个，通过 7 个（`build/u1fh/cc_u1fg_menu_postFH.txt`）。
  - 7 项：`RttiTypeDescriptorName`、`RttiObjectLocatorSize`、`RttiClassHierarchySize`、`RttiBaseClassDescriptorSize`、`UserServicesInstalled`、`UgcPath`、`UgcObjectId`。
  - 原来的 18 项里，原型项、容量项、`UgcIdSource` 降为 weak；`StdVectorFirst/Last` 要城镇里的 `EntryHero`。
- 用它正向确认：`step_confirm` 按现在的清单用这份日志确认了正好这 7 项，按 FE 的清单副本 0 项。06 的走查用它 batch 确认了同样的 7 项。
- `--self-check` 通过（`cc_selfcheck.txt`）。

### 6.4 06 改过的步骤在临时副本里走一遍

`build/u1fh/walk/`：`selftest.copy_tree` 复制的副本，Steam 版加 FG 的 `u1fg-candidate`。

1. 第 7 步：`candidate_check --scope menu --exe <SHA1> --tree <副本>`，退出码 0。
2. 第 9.1 步：`accept --tree <副本> --confirm-template`，173 项，退出码 2，提示 63 项没有能用的方式。
3. 第 9.2 步：填了一份 `batches`（`u1fg-candidate`，`items ["*"]`）和 36 个 `proto`。
4. 第 9.3 步：`accept --confirm`，标准输入 `/dev/null`。输出「确认：运行记录 7 项、反汇编复核 0 项、原型检查 36 项、人工声明 0 项；没确认 130 项」和 batch 确认的 7 项，拒绝，列出原因（只有主菜单的记录，城镇、地牢、战斗的项没有记录，弱检查不算，没有方式的项）。带 `--yes` 同样拒绝。

这是预期的：只有菜单层面的日志，accept 走不到问 yes、转换、audit。这几段由 selftest 往返覆盖。

第 6、7 步的 `rig.py deploy`、`run`（受管 cfg、存档备份）要启动游戏，FH 没跑，由 FG 在游戏内验证里跑过（fg-report 第 6 节）。

### 6.5 其他

- `verify`（Steam 版、离线版）退出码 0。
- 清单哈希 `93bd920a…`、两份基线的 sha256 和 FG 报告的相同。

## 7. 改动文件

- 工具：
  - `tools/ddupdate/confirm.py`：确认规则、`check_insn`、`disasm_scope`、`proto` 方式、规则 4、audit
  - `tools/ddupdate/records.py`：覆盖表、强度、`also`、`WRITABLE`、插件哈希
  - `tools/ddupdate/proto.py`（新）
  - `tools/ddupdate/repair.py`：主清单按路径判断、插件要 `--out`、帮助
  - `tools/ddupdate/position.py`：数据段上的 ENTRY 依据
  - `tools/ddupdate/selftest.py`：check_sample、step_confirm 重写、往返的反例和模拟、audit
  - `tools/ddupdate/mutants.py`：`relocate_sched`、`result_ptr8`、`v_frame` 的预期
  - `tools/candidate_check.py`：插件加载诊断、双向核对、also、derived 的范围、离线预演
  - `tools/dd_update.py`：帮助
- 文档：
  - `docs/adr/0035-update-pipeline.md`
  - `docs/06-workflow.md`
  - `docs/11-candidate-scenario.md`
  - `docs/08-handoff.md`
  - `docs/04-roadmap.md`
  - `README.md`
  - `docs/adr/0036-runtime-layout-check.md`：只改两处 FH 改动带来的事实，「三档」的定义、菜单范围 7 项。ADR 0036 是 FG 的，提醒主线知悉。
  - 工作区的 `knowledge/README.md`
  - 本报告

## 8. 没做到的事

- 只读字段（第 3.1 节）、写字段（第 3.2 节）、位置型项（第 3.3 节）没有确认方式：要改清单、C++，或者用户审定 `DD_ATTEST`，不在 FH 的范围。在这之前 **accept 对任何新版本都接受不了**。
- SIZE、COUNT 的立即数挡不住近邻错值（D1-S2 的余量）：按简报收紧了栈上的写入和小值，没有更进一步的规则，写进 ADR 0035「局限」。
- 原型检查只在两个已知版本上验证过。
- 06 第 9 步的 accept、audit 在菜单层面的日志上走不到底（第 6.4 节）。
- 没有启动游戏；FG 的候选日志里还没有 `game_listener_writes` 的记录（主菜单不派发 Query）。

## 9. 交给主线、用户的事项

**主线：**
1. 第 3.2 节的 10 项写字段、第 3.3 节的位置型项怎么确认（改清单或 C++，清单哈希会变，FG 的游戏内记录要重跑）。
2. FG 的 `BuildNumberCall` 同一性依据在 `.rdata` 上，FH 在 `position.py` 里放行了这种形状（第 1.6 节）。主线也可以选择改清单的写法。
3. `ProtoStdFuncDoCall` 没有确认方式（第 3.4 节）。
4. ADR 0036 里 FH 改了两句。

**用户：**
1. 第 2 节的 17 项人工声明审定（`EffectReadSize` 可以改用反汇编复核，人工声明可以收回）。
2. 第 3.1 节的 60 项只读字段要不要加 `DD_ATTEST`。
3. FG 报告「需要用户做的事」：
   - `rig.py rebaseline-real`；
   - 候选场景里看主菜单版本号、读一次档不闪退；
   - `rig.py refresh` 删测试目录 DDShield 的行为要不要改。

已写进 08 的「U1 需要用户决定的事」「U1 要主线决定的事」。

**下一个代理（第五轮审核）：**
- 重点看 `proto.py` 的漏看和误报、覆盖表每条 strong/medium 的区分力、`also` 的两处、`position.py` 新放行的形状。
- 重放脚本在 `build/u1fh/scripts/replay.py`，可以直接复用。
