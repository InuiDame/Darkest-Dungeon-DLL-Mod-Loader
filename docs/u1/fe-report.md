# U1 第三轮修复 FE 报告

阶段工作文件，用户验收后删除。任务见 [fix-brief-3.md](fix-brief-3.md) 的「FE」一节，审核报告见 [review-c.md](review-c.md)。改动叠在 `a6bb4da`、`52e8e67` 上，没有 commit。guest 上的中间产物在 `DD.ModLoader/build/u1fe/`，游戏日志在 `DD.ModLoader/build/rig_logs/u1fe-*`。

清单现在有 285 项（RUNTIME 92、NONE 172、OFFLINE 21）、117 条依据、50 个组，清单哈希 `0dddc186eecd9c8d81c587b7ee4d8c7f77ea661e88db601af8598a9a91387f12`（编进 DDCore 的和 `confirm.py`、`records.py` 算的相同）。

## 1. 逐条处理

| 审核编号 | 处理 | 证据 |
| --- | --- | --- |
| 阻断 1（FE 的部分：候选模式的运行时一侧、结构化记录） | 候选开关 `DD_LAYOUT_CANDIDATE=<sha1>` 的三个条件、日志、`DD_CANDIDATE_BUILD`、`rig.py run --candidate`（第 2 节）；DDCore、`test_events`、新的 `probe_layout` 写 `LAYOUT-RECORD` 记录（第 3 节）；覆盖表（第 4 节、附录 A）；检查工具 `tools/candidate_check.py` 和给用户的场景脚本 `docs/11-candidate-scenario.md` | 单元测试 `TestCandidate`；改坏实验 5 项都抓住（第 7 节）；`u1fe-candidate` 运行：横幅、20 条记录、`candidate_check --scope menu` 18 项全部通过、退出码 0（第 6.3 节）；`candidate_check.py --self-check` 通过 |
| 阻断 2 `EffectApplyResultSize` | 退回 NONE（删掉推出来的依据，`DD_UNVERIFIED` 写明确认方式：候选运行的 `apply_result_extent` 记录或反汇编复核）。`G_ApplyEffect` 用 0x100 字节的缓冲：填 `0xA5`、末尾 16 字节哨兵，调用后算游戏写到的最高字节（`logic::WrittenExtent`），超过清单的大小或哨兵被改写时停用 `combat.effect_apply`、记错误 | `static_assert` 保证清单大小加哨兵放得下；`WrittenExtent` 有单元测试；排查表（第 5 节）；ADR 0036「局限」改写 |
| 阻断 2 的排查（其他推出来、判错会越界写的 RUNTIME 项） | 见第 5 节的表：`StdFunctionSize`（余量 0x40，被写时停用 `buff_remove`）、`StdFuncImplVtableSlots`（8 个陷阱槽）、`BuffInstanceSize`（余量加哨兵，被写时停用 `buff_add`）、伪造的 `Listener<T>`（`std::function` 之后 0x40 字节的 0）、表项步长（长度必须是步长的整数倍） | 第 5 节 |
| 应修 1 Listener 组跨 5 个结构 | 按结构拆成 `ListData`、`ListenerEntry`、`QueryListenerEntry`、`ListenerObj`、`EventBase`、`QueryClassTable`。Query 表项的 listener、active 拆成 `QueryListenerEntryListener`、`QueryListenerEntryActive`（只给 `events.query`），Query 类名表的步长拆成 `QueryClassNameStride`；`ListenerEntryListener`、`ListenerEntryActive`、`ClassNameStride` 只留 Event 那边的依据。ADR 0036「组按结构划分」写了结果和剩下的同组必需、可选（只剩 `ListenerObj`，可选的都是 NONE 项） | `cpp_compare`：`relocate_sched`、`query_entry_grow` 只停 `events.query`，`event_time_shift` 只停 `events.native`（这一轮的快速对照）；selftest 的对照 28 个 exe 全部一致；`gate_fd` 改写（第 8 节）；`TestGroups` 断言 `ListenerObj` 里的 RUNTIME 成员都是必需项、必需项的依据不锚在 Query 的特征码上 |
| 应修 2 组规则在未知版本上没有测试 | `cpp_compare.gate_covers_groups` 同时核对 `known`、`unknown`；`TestGroups` 加 `knownBuild=false`、组不成立的用例 | 改坏实验 K12：单元测试失败 5 项、`inst_swap_amt_dur` 对照报「未知版本，成员 GameTextCap 依赖的 combat.effect_get 没有停用」（第 7 节） |
| 应修 3（C++ 的部分） | K2：组里 Blocked 的成员要停用（`ActorBuffGroup` Blocked、`HeroId` Fail 时 `buff_read` 停）；K3：组里自己成立的特征码停用依赖表（断言停用原因写「特征码 AppliedUgcVector」，不只查日志文字）；K4：新函数 `check::UsableSignatures`，`game::Resolve` 和 `dd_layout_compare` 共用，JSON 输出 `withheld`，`cpp_compare.compare_withheld` 和 verify 推出的集合比较；组成员表：`cpp_compare.compare_members` 逐组逐项比较 | 改坏实验 K2、K3、K4 都抓住，K4 单元测试和 `vdtor_next_sse` 对照都抓住（第 7 节）；对照的输出多了「组成员表 50 个组逐项对照：一致」「被扣下的特征码」两行 |
| 备注 2 `GameTextCap` 在 BuffInstance 组里 | 没改。它是 `DD_FIELDS(BuffInstanceObj, …)` 里 Instance 文本字段的宽度，按「一个结构的字段要在同一个组」的检查必须在这个组；拆成 Instance 专用的宽度项要加一个 NONE 项、改 C++ 的读写，会改清单哈希、让这一轮的候选记录作废。方向安全（只会多停），留给用户决定 | — |
| 备注 5 主题表的数字没有这一轮的证据 | 未知版本自检这次导出了主题表（`u1fe-unknown/topics.json`，是这次运行写的，不在 `stale_not_this_run/` 里）：150 个主题、可用的只有 `app.tick`、`app.state`、`campaign.load`、`campaign.unload`。ADR 0036「后果」改用这次的证据 | 第 6.2 节 |
| 备注 7 `ClassNameStride` 锚在可选的 `QueryClassNames` 上 | 拆出 `QueryClassNameStride`（可选、只给 `events.query`、在 `QueryClassTable` 组），`ClassNameStride` 只留 `EventClassNames` 的依据。ADR 0036「局限」改写，现在只剩 `ListenerFunction` 锚在可选的 `MonsterBlockReturn` 上 | `TestGroups` 断言；`layout_golden` |
| 备注 8 旧式 DLL 的先后 | ADR 0036 改正：两边是竞争关系，「已知版本上全部组都成立」改成「没有旧式 DLL 改依据所在的代码时」，写了漏的方向 DDCore 发现不了。`08-handoff.md:17` 的同一句归 FF（第 9 节） | ADR 0036 第 27 行、「局限」 |
| 备注 9 「必需特征码被扣下」没有样本 | 单元测试覆盖 `UsableSignatures` 扣下组不成立的特征码、Resolve 因此返回失败的分支；ADR 0036 写明这条路只有单元测试 | K4 改坏实验 |
| 无法确认 1：未知版本上 `test_events` 能不能收到负载主题 | 从主题表看收不到：`u1fe-unknown/topics.json` 里 `native.*`、`query.*` 和映射来的语义主题都不可用。这正是候选模式要补的一步 | 第 6.2 节 |
| 无法确认 3：先后在不同机器上怎么分布 | 没有新数据；ADR 写成「取决于先后」 | — |

备注 1、3、4、6 和应修 3 里 Python 的部分归 FF，没动。

## 2. 候选模式

### 2.1 三个条件

实现在 `core/src/game/game.cpp`（`DecideCandidate`，纯函数）和 `core/src/core.cpp`（`CandidateBoot`，在「启动」那一行之后、发现插件和解析特征码之前）：

1. `DD_LAYOUT_CANDIDATE` 的值等于正在运行的 exe 的 SHA1（不区分大小写、要 40 位）；
2. exe 在测试目录里：`GetModuleFileNameW` 的路径和 `GetFinalPathNameByHandleW` 的实际路径都符合 `…\steamapps\common\DarkestDungeon_<[A-Za-z0-9_-]+>\_windows[nosteam]\win64\Darkest.exe`（`IsTestRigExe`：去掉 `\\?\`，拒绝 UNC，不区分大小写）；实际路径取不到也算不满足；
3. 构建里有这个 SHA1 的 `DD_CANDIDATE_BUILD`；`DD_LAYOUT_ASSUME_UNKNOWN=1` 时已知版本的 `DD_KNOWN_BUILD` 也算（只用来在已知版本上演示）。已知版本不带 `ASSUME_UNKNOWN` 时开关被忽略（本来就按已知版本运行）。

不全满足时每个不满足的条件写一条警告「候选开关 DD_LAYOUT_CANDIDATE 被忽略：…」，照原来的规则运行。满足时写横幅 `==================== 候选版本 <版本名>，仅限测试目录 ====================`，再写用到的记录、实际路径、清单哈希；布局核对按已知版本处理（停用开关和已知版本相同，汇总行写「候选版本」）；`game_info` 服务新增 `run_id()`、`manifest_sha256()`、`layout_mode()`（`known`、`unknown`、`candidate`）。

### 2.2 `DD_CANDIDATE_BUILD` 的格式（给 FF）

```
DD_CANDIDATE_BUILD("<exe 的 SHA1，40 位小写十六进制>", "<版本名，accept 时用的标签>")
```

- 写在 `core/src/game/signatures.inc` 最后一行 `DD_KNOWN_BUILD` 之后，每个 SHA1 至多一行；文件里已有 `#ifndef DD_CANDIDATE_BUILD` 的空默认定义和格式说明的注释（注释里的示例行不是记录）。
- accept 把它换成同参数的 `DD_KNOWN_BUILD("<SHA1>", "<版本名>")`；发布的清单里不能留候选记录。
- C++ 的展开在 `game.cpp` 的 `kCandidateBuilds`（末尾有空项，没有候选记录时也能编译）。
- `manifest.py` 的 `SIG_MACROS` 要认识这个宏（现在 Python 一侧没有解析它，仓库里也没有这一行，所以 verify 不受影响）。
- **清单哈希会变**：accept 把 `DD_CANDIDATE_BUILD` 换成 `DD_KNOWN_BUILD` 时 `signatures.inc` 变了，清单哈希跟着变。候选记录里的 `manifest_sha256` 是换之前的。accept 要在换之前核对记录；事后要能复查的话，要么确认记录里存换之前的哈希，要么改哈希的算法把这两个宏归一（算法在 `core/xmake.lua` 的 `on_load`、`confirm.py`、`records.py` 三处，要一起改）。

### 2.3 真实安装为什么不会误开

三个条件缺一不可，真实安装每一条都不满足：
- (1) 没人给 Steam 启动的游戏设这个变量，值还要正好是 exe 的 SHA1；
- (2) 真实安装的目录是 `steamapps\common\DarkestDungeon`，不是 `DarkestDungeon_<名字>`；从测试目录名经联接或符号链接指到真实安装时，由实际路径挡住；
- (3) 发布的 DDCore 在 accept 之后的清单上构建，里面没有 `DD_CANDIDATE_BUILD`；`ASSUME_UNKNOWN` 只对已知版本起作用。

万一发布的构建里留了候选记录，(1)、(2) 照样挡住。候选模式本身也不比已知版本宽：停用开关和已知版本相同。改坏实验里，去掉 (1)、(2)、(2) 的实际路径、(3) 的任何一条，或者放宽目录名的规则，单元测试都会失败（第 7 节）。

### 2.4 `rig.py`

- `run --candidate`：读测试目录里 `Darkest.exe` 的 SHA1，设 `DD_LAYOUT_CANDIDATE`。
- `run --assume-unknown`：设 `DD_LAYOUT_ASSUME_UNKNOWN=1`；不给开关时照旧继承外面的环境变量，并打印一行提醒。
- `run --no-kill`：等游戏自己退出（给用户的场景用）。
- `run` 写 `DDModLoader/log/.rig-run.json`（开始时间、开关）；`save-log` 把这次运行开始之前的旧文件移到 `stale_not_this_run/`，审核 C 备注 5 说的那种旧 `topics.json` 不再混进来。
- 新方案 `candidate`：DDCore、DDLua、`test_events`、`test_combat`（带 `test_combat.cfg`）、`probe_layout`，不带 Lua Mod。

## 3. 结构化核对记录

### 3.1 格式（给 FF）

每条一行，写在各自的日志里（`DDCore.log`、`test_events.log`、`probe_layout.log`）：

```
[时间] [INFO] LAYOUT-RECORD {"v":1,"run":"20261125-215343-19572","exe_sha1":"9db2d73b…","manifest_sha256":"0dddc186…","mode":"candidate","label":"steam","source":"DDCore","scene":"menu","item":"ProtoListenerAdd","value":null,"check":"…","observed":"…","verdict":"pass"}
```

- 字段：
  - `v`：格式版本，现在是 1；
  - `run`：运行标识，等于 `DDCore.log` 开头「运行标识 …」的值；
  - `exe_sha1`；
  - `manifest_sha256`：构建 DDCore 时的清单哈希，插件经 `game_info` 取；
  - `mode`：总是 `candidate`，只有候选模式写记录；
  - `label`；
  - `source`：`DDCore`、`test_events`、`probe_layout`；
  - `scene`：`menu`、`town`、`dungeon`、`battle`，由 DDCore 按 campaign、raid、battle 的状态给；
  - `item`：清单项名；
  - `value`：这个构建里这一项的值，原型、表之类没有单个值的项写 `null`；
  - `check`：覆盖表里的检查名；
  - `observed`：看到了什么，人读的；
  - `verdict`：`pass` 或 `fail`。
- 去重：同一项、同一检查的 pass 只写一次，fail 最多 3 条。
- 解析器只认消息正文以 `LAYOUT-RECORD {` 开头的行，行中间出现这个词的算格式坏了（`records.parse_dir`）。
- 写记录的代码：
  - DDCore：`core/src/candidate.cpp`（`cand::Record`、`cand::Format`）；
  - 插件：`tests/plugins/layout_record.h`（`layoutrec::Recorder`，只在 `layout_mode() == "candidate"` 时工作）。
- 解析、校验、覆盖表都在 `tools/ddupdate/records.py`，`confirm.py` 可以直接用 `parse_dir`、`validate`、`verdicts`、`derived_status`。

### 3.2 样本

guest 的 `DD.ModLoader/build/rig_logs/u1fe-candidate/`：
- 运行标识 `20261125-215343-19572`，Steam 版，`ASSUME_UNKNOWN` 加 `--candidate`；
- 共 20 条记录：`DDCore.log` 7 条，`probe_layout.log` 13 条；
- 检查工具的输出在 `candidate_check.txt`、`candidate_check.json`。

另有 `u1fe-candidate-pre1`，是修 `EntryCount` 之前的一次运行（第 6.3 节），留作反例：两条 listener 注册的 fail 记录。

### 3.3 菜单就能正向确认的项（给 FF）

`candidate_check --scope menu` 通过的 18 项：
- `ProtoListenerAdd`、`ProtoQueryListenerAdd`、`ProtoStdFuncDoCall`、`ProtoStorageReadFile`、`ProtoUpdateStateInternal`；
- RTTI 四项：`RttiTypeDescriptorName`、`RttiObjectLocatorSize`、`RttiClassHierarchySize`、`RttiBaseClassDescriptorSize`；
- `StdVectorFirst`、`StdVectorLast`；
- `UgcIdNameCap`、`UgcIdSource`、`UgcIdSourceCap`、`UgcObjectId`、`UgcPath`、`UgcPathCap`、`UserServicesInstalled`。

`ProtoCreateAppSystems` 只有弱检查（只看得到调用返回），不算确认。一份证据确认一组项时组里每一项都要有自己的记录，这 18 项每项都有。

## 4. 覆盖表

完整的表在附录 A，由 `python -B DD.ModLoader/tools/candidate_check.py --coverage --markdown` 生成，数据在 `records.COVERAGE`。离线预演检查了：
- 172 个 NONE 项每一项都有着落；
- 覆盖表里的项都在清单里；
- 每个检查名都出现在写它的源文件里。

| 分类 | 数量 |
| --- | --- |
| 有运行记录检查的 NONE 项 | 163 |
| 由别的项推出（`NativePayloadFields`、`QueryPayloadFields`：对应的 `Ev*`、`Qy*` 全部通过才算） | 2 |
| 不能用运行记录确认（`BuiltinStatus`、`EffectBlockMax`、4 个 `EffectList*`、`QyTownGoldInterestBuff_interest`） | 7 |
| RUNTIME 项的附加检查（只说明 DDCore 留的余量没被碰到，不是确认用的） | 3（`BuffInstanceSize`、`StdFunctionSize`、`StdFuncImplVtableSlots`） |

检查行按场合和强度分：

| 场合 | 行数 | 强度 | 行数 |
| --- | --- | --- | --- |
| 主菜单 | 21 | strong | 72 |
| 城镇 | 90 | medium | 84 |
| 地牢 | 30 | weak | 19 |
| 战斗 | 33 | | |
| 任意 | 1 | | |

一项可以有多行。weak 是只看得到调用返回、内存可读的检查，检查工具单列，不算确认；`--allow-weak` 只用于看结果。

## 5. 排查表：推出来、判错就会越界写的项

这里按 DDCore 怎么用这一项分类，把全部 92 个 RUNTIME 项和退回 NONE 的 `EffectApplyResultSize` 都过了一遍。

| 项 | 值从哪里来 | DDCore 怎么用 | 判错的后果 | 处理 |
| --- | --- | --- | --- | --- |
| `EffectApplyResultSize` | 原来按 ApplyEffect 开头清零结尾推出来（FC），没有静态依据 | 栈缓冲交给游戏构造结果对象 | 栈越界写（审核 C 的阻断 2） | 退回 NONE；0x100 缓冲、填充加哨兵，超出就停用 `effect_apply`；候选记录 `apply_result_extent` |
| `StdFunctionSize` | 推出来：实现指针的偏移加 8（MSVC `std::function` 的布局） | 按值传给槽位 14 的 `std::function`；伪造的 `Listener<T>` 里的 `std::function` | 游戏析构、移动时写到对象外面 | 槽位 14 的那份后面多 0x40 字节的 0，被写时记错误、停用 `buff_remove`；`FakeListener` 后面多 0x40 字节的 0；候选记录 `function_slack_untouched` |
| `StdFuncImplVtableSlots` | 推出来：`_Delete_this` 是倒数第二个虚函数 | 伪造的实现虚表（listener 和删除谓词各一张） | 游戏调用表外的槽，跳到任意内存 | 两张表后面各补 8 个陷阱槽，被调用时返回 0、记一条 fail（`impl_vtable_trap_not_called`） |
| `BuffInstanceSize` | 有依据：绑在游戏 `new`、`memset` 的立即数上 | DDCore 的临时 Instance 给游戏复制构造写 | 越界写 | 依据不是推出来的，仍然加了余量：0x40 字节填 `0x5A`，复制、析构写到余量里时停用 `buff_add`；候选记录 `copy_within_size` |
| `ListenerEntrySize`、`QueryListenerEntrySize` | 有依据（`ListenerAdd` 里的步长） | 遍历 listener 列表、注销时写 active | 步长错了会越过 `last` 去写 | `EntryCount` 要求长度是步长的整数倍（空 vector 计 0），原来是 `!= last` 的循环；注销、排序日志都走它 |
| `ListenerFunction` | 由 `rel` 减出来（依据是另一个偏移减常数） | 伪造的 `Listener<T>` 给游戏读 | 游戏读错位置（不写） | `FakeListener` 的余量是 0，读错时读到空实现指针 |
| `InstAdditional`、`InstAdditionalCount`、`StdVectorSize`、`InstClearOnRule` | 有依据：游戏析构 Instance 时给 eh vector destructor iterator 的立即数参数 | DDCore 用同样的参数析构临时 Instance | 析构越界 | 依据是游戏自己的调用参数，不是推出来的；都在 Instance 里，由 Instance 的余量兜底 |
| `EffectApplyResultGuids` | 有依据：ApplyEffect 清零结果对象的指令 | 从结果缓冲读 vector、交给 `FreeU32Vector` 释放 | 释放错的指针 | 依据直接，不改；候选记录核对 vector 释放前后（`ProtoFreeU32Vector`） |
| `ListDataSize`、`ListDataDirty`、`ListenerEntryListener`、`ListenerEntryActive`、`QueryListenerEntry*` | 有依据（`ListenerAdd` 里的位移） | 写 dirty、active，写在对象内 | 写到对象里别的字段 | 不越出对象；组规则 |
| `Inst*` 的各字段（`InstSubType` … `InstRuleHash`、`InstTarget`） | 有依据（复制构造、规则函数里的位移） | `buff_define` 写库里的 Instance | 写到对象里别的字段 | 不越出对象（偏移都小于大小项，重叠检查有宽度登记）；组规则 |
| `SlotAddBuff`、`SlotRemoveBuffs`、`VtSlot*` | 有依据：按函数内容认槽 | 调用、hook 游戏的虚函数 | 调错函数（控制流，不是越界写） | 依据按内容区分，不改 |
| 其余只读的项：`Roster*`、`RaidHeroes`、`HeroId`、`MonsterGuid`、`HeroClass`、`MonsterClass`、`RaidBattle`、`BattleMonsters`、`BattleGuidCounter`、`Actor*`、`BuffEntry*`、`ActorBuffGroup`、`ActorNextGuid`、`Effect*` 的偏移、`MapNode*`、`Attack*`、`Target*`、`BattleRound`、`EventTime`、`ClassNameStride`、`QueryClass*`、`RaidPvpName`、`MonsterClassCanBeDamagedDirectly`、`MonsterBlockImmune*`、`DamageEpsilonBits`、`Storage*` | 有依据，其中几项是关系型的佐证（`InstDuration` 的第二条依据等） | 只读（在 SEH 里） | 读出错值 | 不会越界写；读能力的停用照 ADR 0036 |

## 6. 游戏内验证

都在测试目录 `DarkestDungeon_Dev` 里跑。
- 每次启动前 `tasklist` 确认没有 `Darkest.exe`，先看 `rig.py status`。
- 测试目录里别人放的 `mods/DDShield/`、`mods/DD Mod Lib/SpineFix.dll` 没动：
  - 照 FD 的做法，跑之前临时写 `DDModLoader.cfg` 禁用 DDShield，跑完删掉；
  - 跑完后 `SpineFix.dll` 的 SHA1 `884a2503…`、DDShield 的 `3196465b…`、`SpineFix.cfg` 的 `8f48bb4e…` 都和开始时相同；
  - `deploy` 没有碰它们（前后 SHA1 相同）。
- 真实安装没被改动（`rig.py status` 的核对）。
- 最后测试目录是 `scenario4`：`dbghelp.dll` 的 SHA1 现在是 `09ffb796…`，因为 `signatures.inc` 改了、加载器重新构建过。
- 没有遇到 360 拦截。

### 6.1 已知版本自检（`u1fe-selfcheck`）

- 已知版本。
- 62 条特征码扫描 66 ms（含函数表 3 ms），117 条依据求值 10 ms，117/117 成立，50 个组全部成立，没有停用任何能力。
- DDCore、DDLua 的日志里没有 WARN、ERROR。
- `rig_textdiff.py`（`textdiff_known.txt`）：21 段改动，和 FD 的相同：DDCore 5 段、加载器 1、`buff_icon` 5、私有页 5、数据 4、SpineFix 1。

### 6.2 未知版本自检（`u1fe-unknown`）

- `deploy topics` 加 `run --assume-unknown`。
- 停用的 10 个能力和 FA、FD 时相同，「按主题停用 31 个」，只停写主题的规则 73 条。
- 这次运行写了 `topics.json`：150 个主题，可用的只有 `app.tick`、`app.state`、`campaign.load`、`campaign.unload`。

### 6.3 候选模式自检（`u1fe-candidate`）

- `deploy candidate` 加 `run --assume-unknown --candidate`。
- `DDCore.log` 开头有横幅，记录是「按 DD_LAYOUT_ASSUME_UNKNOWN=1 当作候选记录」的 `DD_KNOWN_BUILD`。
- 布局核对按已知版本处理，没有停用能力。
- 主菜单写了 20 条记录；`candidate_check.py <目录> --scope menu` 18 项全部通过，退出码 0。

第一次候选运行（`u1fe-candidate-pre1`）发现了一个真问题：
- 现象：`ProtoListenerAdd`、`ProtoQueryListenerAdd` 是 fail。
- 原因：新的 `EntryCount` 把还没有表项的空 vector（`first`、`last` 都是空）当成坏的。
- 修好后重跑的才是上面的结果。
- 同一次还发现检查工具把只是提到 LAYOUT-RECORD 的日志行当成坏记录，解析改成只认正文开头，并加了自检用例。

这几次运行用的 DDCore 是第 8 节最后一处改动（`buff_remove` 的停用）之前构建的。那一处在主菜单走不到，测试目录里的 DDCore 下次 deploy 时更新。

## 7. 改坏实验

脚本 `build/u1fe/scripts/brk_fe.py`，在源码副本里一次改坏一处，汇总在 `build/u1fe/brk/summary.txt`。9 项全部抓住，恢复后的对照组 1819 项、失败 0。

| 实验 | 改坏 | 结果 |
| --- | --- | --- |
| K2 | 组不成立时组里 Blocked 的成员不停用 | 单元测试失败 1 |
| K3 | 组里自己成立的特征码不停用依赖表 | 单元测试失败 2 |
| K4 | `UsableSignatures` 不扣下组不成立的特征码 | 单元测试失败 1；`vdtor_next_sse` 对照：Python 应扣下 `VectorDtor64`，C++ 没扣 |
| K12 | 组规则只在已知版本上跑 | 单元测试失败 5；`inst_swap_amt_dur` 对照：未知版本没停 `effect_get`、`skill` |
| `cand_no_rig_check` | 不查测试目录 | 单元测试失败 1 |
| `cand_no_final_path` | 不查实际路径 | 单元测试失败 1 |
| `cand_no_sha_check` | 不查 SHA1 | 单元测试失败 2 |
| `cand_known_without_assume` | 已知版本不带 `ASSUME_UNKNOWN` 也当候选记录 | 单元测试失败 1 |
| `cand_rig_name_loose` | 目录名只要以 DarkestDungeon 开头 | 单元测试失败 5 |

## 8. 收尾检查

| 检查 | 结果 | 产物（`build/u1fe/`） |
| --- | --- | --- |
| `xmake build -r -a -v`（`dd_config` 之后，全部目标） | 退出码 0，0 个警告，0 个错误 | `build_all.log` |
| `dd_core_tests` | 1819 项检查，失败 0 | `dd_core_tests.txt` |
| `dd_lua_tests` | Lua 5.4.9，1291 项检查，失败 0（P4c2 场景预演 347 行通过） | `dd_lua_tests.txt` |
| `cpp_compare.py --self-check` | 通过 | `cpp_compare_selfcheck.txt` |
| `candidate_check.py --self-check` | 通过 | `candidate_selfcheck.txt` |
| verify（Steam 版、离线版） | 都是「OK（全部通过）」，退出码 0；依据位置对上 117、对不上 0 | `verify_final.txt`、`.json` |
| 基线 | 清单改了，重新生成；两次生成字节一致。`steam.json` `b34be476…`、`nosteam.json` `308c76e5…` | `bl1/`、`bl2/` |
| selftest `--only compare` | 28 个 exe 全部一致，退出码 0（581 秒） | `selftest_gc.txt` |
| selftest `--only gate` | 通过（399 秒），退出码 0；`gate_fd` 两个用例：`QueryListenerEntrySize` 改错只有 `QueryListenerEntry` 组不成立、verify 退出码 1、没有必需项被拖下；`ListenerEntryListener` 改错时 `ListenerEntrySize`、`ListenerEntryActive` 带 required、verify 退出码 2、accept 一律拒绝 | `selftest_gate.txt` |

改写的 `gate_fd` 第 2 个用例第一次跑没通过。原因是用例本身：`ListenerEntryListener` 加 8 正好落在 `ListenerEntryActive`（+0x10）上，`ListenerEntryActive` 按重叠失效，不是被组拖下，「带 required」的只有 `ListenerEntrySize`。改成加 0x10（到 +0x18，不和别的字段重叠），重跑通过（上表）。第一次的输出留在 `selftest_gc.txt`。

最后还改了一处 C++：`StdFunctionSize` 的余量被写时，原来只记错误，现在同时停用 `buff_remove`，和 `buff_add`、`effect_apply` 一致。改完后全部目标重新构建（`build_all.log`，0 个警告），`dd_core_tests`、`dd_lua_tests` 重跑，结果同上表；跑完 selftest 后两份基线的 sha256 没变。

## 9. 给 FF 的事项

1. `manifest.py` 的 `SIG_MACROS` 认识 `DD_CANDIDATE_BUILD`；`--apply` 写入、accept 转换，格式见 2.2。注意 2.2 最后一条，清单哈希会在 accept 时变。
2. `confirm.py` 的运行证据改用 `records.py`：
   - `parse_dir`、`validate`（运行标识、SHA1、清单哈希、值、检查名）；
   - `verdicts`（weak 单列）、`derived_status`。
   菜单层面能正向确认的 18 项见 3.3，样本在 `build/rig_logs/u1fe-candidate/`。
3. `records.py`、`candidate_check.py` 是 FE 新写的，放在 `tools/` 下，FF 接手维护。
4. `selftest.py` 的 `gate_fd` 被 FE 按拆开的组改写了（第 8 节）。
5. 文档：
   - `06-workflow.md`「游戏更新后」插入候选运行（`rig.py deploy candidate`、`run --candidate`、`candidate_check`）和候选场景（`docs/11-candidate-scenario.md`）两步；
   - `docs/README.md` 链接 `11-candidate-scenario.md`；
   - `02-architecture.md` 加：
     - `core/src/candidate.*`；
     - `game_info` 的三个新服务；
     - `probe_layout`、`layout_record.h`；
   - `08-handoff.md` 要改的地方：
     - 第 17 行「它在 DDCore 核对之前改了…」改成「取决于先后」（审核 C 备注 8）；
     - 第 26 行的 `EffectApplyResultSize` 已经退回 NONE；
     - Listener 组已经按结构拆开；
     - 计数改成 285 项、117 条依据、50 个组。
6. 人工声明候选表里可以考虑「不能用运行记录确认」的 7 项和只有弱检查的项（覆盖表 weak 那些）。

## 10. 改动文件

FE 这一轮改的（FC、FD 未提交的改动也在工作区里，这里不列）：

- C++：
  - `core/src/candidate.h`、`candidate.cpp`（新）；
  - `core/src/core.cpp`、`core/xmake.lua`；
  - `core/src/game/`：`game.h`、`game.cpp`、`layout_check.h`、`layout_check.cpp`、`layout.inc`、`signatures.inc`、`actors.cpp`；
  - `core/src/events/system.cpp`；
  - `core/src/combat/`：`combat.cpp`、`logic.h`、`logic.cpp`；
  - `core/src/persist/persist.cpp`；
  - `sdk/include/dd/dd_api.h`（`DDGameInfoService` 末尾加 `run_id`、`manifest_sha256`、`layout_mode`）。
- 测试：
  - `tests/plugins/layout_record.h`、`probe_layout.cpp`（新）；
  - `tests/plugins/test_events.cpp`、`tests/xmake.lua`；
  - `tests/unit/test_main.cpp`、`layout_golden.cpp`；
  - `tests/layout_compare/main.cpp`。
- 工具：
  - `tools/rig.py`；
  - `tools/candidate_check.py`、`tools/ddupdate/records.py`（新）；
  - `tools/ddupdate/cpp_compare.py`、`selftest.py`（`gate_fd`）；
  - `tools/baseline/steam.json`、`nosteam.json`（重新生成）。
- 文档：
  - `docs/adr/0036-runtime-layout-check.md`；
  - `docs/11-candidate-scenario.md`（新）；
  - 本报告。

## 11. 没做到的事

- 城镇、地牢、战斗里的项没有在游戏里跑，按简报只写了场景脚本、离线预演。这些项的检查（附录 A 里场合不是「主菜单」的行）只有模拟日志验证过，没见过真实的记录。第一次真实运行很可能像 `u1fe-candidate-pre1` 那样暴露检查本身的问题，要先当成对检查的测试来看。
- 真正的未知 exe 走 `DD_CANDIDATE_BUILD` 的那条路只有单元测试。这一轮没有新 exe，也没有 FF 的 `--apply` 写入。
- 备注 2（`GameTextCap`）没改，理由见第 1 节。
- 功能清单（Inno Setup 的 `功能清单 Feature List.txt`）没更新，照简报留到 P7。

## 12. 留给下一个代理的事项

- 用户跑候选场景之前，建议先做一轮场景就绪审核：看 `docs/11-candidate-scenario.md` 的步骤能不能触发覆盖表写的项、存档要求是不是够。
- `GameTextCap` 要不要拆成 Instance 专用的宽度项，交用户决定。拆的话要改清单哈希，这一轮的候选记录随之作废，要重跑候选自检。
- 清单哈希在 accept 转换时会变，要在 ADR 0035 定下记录怎么复查（2.2）。
- `ListenerFunction` 仍然锚在可选的 `MonsterBlockReturn` 上，那条特征码失效时 DDCore 整体停用。
- 旧式 DLL 和核对的先后仍然只有两次运行的样本。

## 附录 A：覆盖表

由 `python -B DD.ModLoader/tools/candidate_check.py --coverage --markdown` 生成。

| 项 | 来源 | 检查 | 场合 | 强度 | 检查的内容 |
| --- | --- | --- | --- | --- | --- |
| `ActorFloatSize` | probe_layout | `roster_hero_values` | 城镇 | medium | 名册英雄的 hero id 互不相同、生命和压力是合理的 float |
| `ActorIdSize` | probe_layout | `roster_hero_values` | 城镇 | medium | 名册英雄的 hero id 互不相同、生命和压力是合理的 float |
| `BattleIntSize` | DDCore | `round_small_int` | 战斗 | medium | 回合数按 int 读是 1..999 |
| `BattleStateNone` | probe_layout | `no_battle_state_zero` | 地牢 | strong | 地牢里没有怪物时 Battle+0x288 是 0 |
| `BuffEntryGuid` | probe_layout | `hero_buff_guids` | 城镇 | medium | 英雄 buff 表里的组 guid 都小于下一个 guid、互不相同 |
| `BuffEntryGuid` | DDCore | `entry_guid_matches` | 城镇 | strong | buff.add 的 hook：push_back 之后最后一个元素的组 guid 等于第 2 个参数 |
| `BuffGuidSize` | probe_layout | `hero_buff_guids` | 城镇 | medium | 英雄 buff 表里的组 guid 都小于下一个 guid、互不相同 |
| `BuffGuidSize` | DDCore | `add_returns_next_guid` | 城镇 | strong | 槽位 13 返回的组 guid 等于调用前 Actor+0x478，调用后它加一 |
| `BuffInstanceSize` | DDCore | `copy_within_size` | 城镇 | strong | buff_add 时复制构造、析构都没有写到 Instance 之后的余量里 |
| `ClassIdCap` | probe_layout | `class_id_terminated` | 城镇 | strong | 英雄职业 +8 的职业 id 在 0x40 字节里以 0 结尾 |
| `EffectApplyResultSize` | DDCore | `apply_result_extent` | 地牢 | strong | ApplyEffect 的结果缓冲填 0xA5、末尾放哨兵：游戏写到的最高字节正好是清单的大小，哨兵完好 |
| `EffectFlagSize` | probe_layout | `effect_flags` | 城镇 | medium | on_hit、on_miss、apply_once、queue、swap 都是 0/1 |
| `EffectListBuffIds` | probe_layout | `effect_buff_ids_count` | 城镇 | medium | 全部 effect 的 .buff_ids 不超过 8 个 |
| `EffectName` | probe_layout | `effect_map_keys` | 城镇 | strong | effect 名字在 0x40 字节里以 0 结尾，哈希等于键 |
| `EffectNameCap` | probe_layout | `effect_map_keys` | 城镇 | strong | effect 名字在 0x40 字节里以 0 结尾，哈希等于键 |
| `EffectReadSize` | probe_layout | `effect_prefix_readable` | 城镇 | weak | 每个 Effect 的前 0x438 字节可读（看不出对象实际多大） |
| `EffectScalarSize` | probe_layout | `effect_scalars` | 城镇 | medium | .chance 是 -10..10 的有限 float |
| `EffectTargets` | probe_layout | `effect_target_range` | 城镇 | weak | 全部 effect 的 .target 小于名字表的项数（只核对项数，不核对名字） |
| `EntryHero` | probe_layout | `roster_entry_hero` | 城镇 | strong | 名册每个 Roster::Entry +8 的对象虚表是 HeroVtable |
| `EvActivityFinished_activity_id` | test_events | `int_range` | 城镇 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvActivityOpened_activity` | test_events | `ptr_readable` | 城镇 | weak | 指针可读、按 8 字节对齐（看不出对象类型） |
| `EvActivityOpened_flag` | DDCore | `bool_byte_0_or_1` | 城镇 | medium | 负载里 bool 字段的原始字节是 0 或 1 |
| `EvBuildingStateChanged_flag` | DDCore | `bool_byte_0_or_1` | 城镇 | medium | 负载里 bool 字段的原始字节是 0 或 1 |
| `EvBuildingStateChanged_name` | test_events | `string_terminated` | 城镇 | strong | 字符串在容量（*_cap）里以 0 结尾、可打印、非空 |
| `EvBuildingStateChanged_name_cap` | test_events | `string_terminated` | 城镇 | strong | 字符串在容量（*_cap）里以 0 结尾、可打印、非空 |
| `EvBuildingStateChanged_value` | test_events | `int_range` | 城镇 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvEstateCurrencyChange_currency` | test_events | `int_range` | 城镇 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvEstateCurrencyChange_delta` | test_events | `int_range` | 城镇 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvHeartAttack_flag0` | DDCore | `bool_byte_0_or_1` | 战斗 | medium | 负载里 bool 字段的原始字节是 0 或 1 |
| `EvHeartAttack_flag1` | DDCore | `bool_byte_0_or_1` | 战斗 | medium | 负载里 bool 字段的原始字节是 0 或 1 |
| `EvHeartAttack_flag2` | DDCore | `bool_byte_0_or_1` | 战斗 | medium | 负载里 bool 字段的原始字节是 0 或 1 |
| `EvHeartAttack_heart_attacks` | test_events | `int_range` | 战斗 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvHeroAfflictionVirtue_hero` | test_events | `ptr_is_roster_hero` | 地牢 | strong | 英雄指针能转成名册里的英雄句柄（虚表是 HeroVtable） |
| `EvHeroDeath_hero_id` | test_events | `int_range` | 战斗 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvHeroDismissed_hero_id` | test_events | `int_range` | 城镇 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvHeroReachedDeathsDoor_damage_type` | test_events | `int_range` | 战斗 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvHeroReachedDeathsDoor_hero` | test_events | `ptr_is_roster_hero` | 战斗 | strong | 英雄指针能转成名册里的英雄句柄（虚表是 HeroVtable） |
| `EvHeroReachedDeathsDoor_source_id` | test_events | `int_range` | 战斗 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvHeroReachedDeathsDoor_source_type` | test_events | `int_range` | 战斗 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvHeroRecruited_hero_id` | test_events | `int_range` | 城镇 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvHeroSkillUpgraded_hero_id` | test_events | `int_range` | 城镇 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvHeroSkillUpgraded_skill_index` | test_events | `int_range` | 城镇 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvInventoryAddItem_inventory` | test_events | `ptr_readable` | 地牢 | weak | 指针可读、按 8 字节对齐（看不出对象类型） |
| `EvInventoryAddItem_item` | test_events | `ptr_readable` | 地牢 | weak | 指针可读、按 8 字节对齐（看不出对象类型） |
| `EvInventoryAddItem_value` | test_events | `int_range` | 地牢 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvInventoryPostMerge_inventory` | test_events | `ptr_readable` | 地牢 | weak | 指针可读、按 8 字节对齐（看不出对象类型） |
| `EvInventoryPostMerge_other` | test_events | `ptr_readable` | 地牢 | weak | 指针可读、按 8 字节对齐（看不出对象类型） |
| `EvInventoryPreMerge_inventory` | test_events | `ptr_readable` | 地牢 | weak | 指针可读、按 8 字节对齐（看不出对象类型） |
| `EvInventoryPreMerge_other` | test_events | `ptr_readable` | 地牢 | weak | 指针可读、按 8 字节对齐（看不出对象类型） |
| `EvMonsterDeath_attacker_id` | test_events | `int_range` | 战斗 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvMonsterDeath_class_field_cc` | test_events | `int_range` | 战斗 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvMonsterDeath_class_field_d0` | test_events | `int_range` | 战斗 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvMonsterDeath_damage_type` | test_events | `int_range` | 战斗 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvMonsterDeath_flag` | DDCore | `bool_byte_0_or_1` | 战斗 | medium | 负载里 bool 字段的原始字节是 0 或 1 |
| `EvMonsterDeath_monster_guid` | test_events | `int_range` | 战斗 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvPreOnStartTownVisit_flag` | DDCore | `bool_byte_0_or_1` | 城镇 | medium | 负载里 bool 字段的原始字节是 0 或 1 |
| `EvQuirkApplied_hero_id` | test_events | `int_range` | 城镇 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvQuirkApplied_kind` | test_events | `int_range` | 城镇 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `EvQuirkApplied_quirk` | test_events | `string_terminated` | 城镇 | strong | 字符串在容量（*_cap）里以 0 结尾、可打印、非空 |
| `EvQuirkApplied_quirk_cap` | test_events | `string_terminated` | 城镇 | strong | 字符串在容量（*_cap）里以 0 结尾、可打印、非空 |
| `EvRaidFinishResults_results` | test_events | `ptr_readable` | 城镇 | weak | 指针可读、按 8 字节对齐（看不出对象类型） |
| `EvRaidStart_raid` | test_events | `ptr_readable` | 地牢 | weak | 指针可读、按 8 字节对齐（看不出对象类型） |
| `EvTorchModified_delta` | test_events | `float_range` | 地牢 | medium | 有限的 float（火把亮度在 0..200） |
| `EvTorchModified_flag` | DDCore | `bool_byte_0_or_1` | 地牢 | medium | 负载里 bool 字段的原始字节是 0 或 1 |
| `EvTorchModified_torch_after` | test_events | `float_range` | 地牢 | medium | 有限的 float（火把亮度在 0..200） |
| `EvTorchModified_torch_before` | test_events | `float_range` | 地牢 | medium | 有限的 float（火把亮度在 0..200） |
| `EvTownEventOnStartTownVisit_event` | test_events | `ptr_readable` | 城镇 | weak | 指针可读、按 8 字节对齐（看不出对象类型） |
| `ForgedListenerVtableSlots` | DDCore | `forged_listener_dispatched` | 城镇 | strong | 伪造虚表的 listener 收到 _Do_call（游戏经虚表 -1 处我们写的 COL/CHD/BCD 做 __RTDynamicCast 成功） |
| `GameHashMul` | probe_layout | `buff_library_keys` | 城镇 | strong | Buff 库每个节点的键等于 Instance+0x61 的 id 按 h*53+c 算的哈希 |
| `GameHashMul` | probe_layout | `effect_map_keys` | 城镇 | strong | effect map 每个节点的键等于 Effect+0 的名字的哈希 |
| `GameTextCap` | probe_layout | `buff_library_keys` | 城镇 | strong | Buff 库每个节点的键等于 Instance+0x61 的 id 按 h*53+c 算的哈希 |
| `HeroClassMoveSkills` | probe_layout | `hero_class_skills` | 城镇 | strong | 英雄职业的技能表按 0x510 的步长走，每个技能的 id、类型是字符串、等级 0..10、friendly 是 0/1 |
| `HeroClassSkills` | probe_layout | `hero_class_skills` | 城镇 | strong | 英雄职业的技能表按 0x510 的步长走，每个技能的 id、类型是字符串、等级 0..10、friendly 是 0/1 |
| `HeroSkillSize` | probe_layout | `hero_class_skills` | 城镇 | strong | 英雄职业的技能表按 0x510 的步长走，每个技能的 id、类型是字符串、等级 0..10、friendly 是 0/1 |
| `HitDataScalarSize` | DDCore | `target_damage_finite` | 战斗 | medium | 目标数据的伤害是有限 float、暴击是 0/1 |
| `InstFlagSize` | probe_layout | `buff_library_flags` | 城镇 | medium | false_rule、remove_if_not_active、remove_on_battle_complete 都是 0/1 |
| `InstScalarSize` | probe_layout | `buff_library_scalars` | 城镇 | medium | amount 是有限的 float、duration 是合理的 int32 |
| `InstStat` | probe_layout | `buff_library_stat` | 城镇 | medium | Buff 库每条的 stat_type 在 EnumStat 的范围里 |
| `LibraryAltMap` | probe_layout | `alt_map_header` | 城镇 | medium | Library+0x10 的 map 走得通、节点数等于 size 字段 |
| `MonsterClassSkills` | probe_layout | `monster_class_skills` | 战斗 | strong | 战斗中怪物职业的技能表按 0x500 的步长走，id 是字符串 |
| `MonsterSkillSize` | probe_layout | `monster_class_skills` | 战斗 | strong | 战斗中怪物职业的技能表按 0x500 的步长走，id 是字符串 |
| `ProtoActorDamage` | DDCore | `detour_args_plausible` | 战斗 | strong | 槽位 50：actor、有限的伤害、伤害类型指针可读且在 0..63 |
| `ProtoActorDoAttackSkill` | DDCore | `detour_args_plausible` | 战斗 | strong | 执行者是 actor、技能可读、目标 vector 合法且元素都是 actor |
| `ProtoActorDoSkillFriendly` | DDCore | `detour_args_plausible` | 战斗 | strong | 执行者是 actor、技能可读、目标 vector 合法且元素都是 actor |
| `ProtoActorHeal` | DDCore | `detour_args_plausible` | 战斗 | medium | 槽位 51：actor、有限的治疗量 |
| `ProtoActorMaxStat` | DDCore | `max_hp_plausible` | 城镇 | medium | actor_info 调 ActorMaxStat：最大生命是正的有限值、不小于当前生命 |
| `ProtoActorPredicate` | DDCore | `predicate_matches_hp` | 战斗 | medium | 槽位 40/43 按 bool(Actor*) 调用后返回，英雄在死门上时 HP == 0 |
| `ProtoActorStress` | DDCore | `detour_args_plausible` | 地牢 | medium | 槽位 36：第 1 个参数是 actor，压力是有限值 |
| `ProtoAddBuff` | DDCore | `add_returns_next_guid` | 城镇 | strong | 槽位 13 返回的组 guid 等于调用前 Actor+0x478，调用后它加一 |
| `ProtoAppShutdown` | DDCore | `entered_on_exit` | 主菜单 | weak | 从菜单退出时经过 detour（之后进程退出） |
| `ProtoApplyEffect` | DDCore | `apply_returns_out` | 地牢 | medium | 按 12 个参数调用，返回值就是传入的结果缓冲 |
| `ProtoApplyHit` | DDCore | `detour_args_plausible` | 战斗 | medium | 攻击数据、目标数据可读，目标是 actor |
| `ProtoApplyMiss` | DDCore | `detour_args_plausible` | 战斗 | medium | 攻击数据、目标数据可读，目标是 actor |
| `ProtoBattleAdvanceRound` | DDCore | `round_increments` | 战斗 | strong | rcx 是 Raid 内嵌的 Battle，原函数把回合数加一 |
| `ProtoBuffDurationUpkeep` | DDCore | `detour_args_plausible` | 城镇 | medium | 第 1 个参数是 actor，第 3 个是持续时间类型 |
| `ProtoBuffGroupAdd` | DDCore | `group_add_returns_entry` | 城镇 | strong | Group::Add 按 3 个参数转发后最后一个元素的组 guid 等于传入的 guid |
| `ProtoBuffGroupErase` | DDCore | `erase_entry_in_group` | 城镇 | strong | Group::erase 的第 3 个参数是 group 的 vector 里的元素 |
| `ProtoBuffInstanceCopy` | DDCore | `copy_returns_this` | 城镇 | medium | buff_add 时复制构造返回 this |
| `ProtoBuffLibraryIndex` | DDCore | `index_returns_inserted_value` | 城镇 | strong | map operator[] 的返回值等于插入后按键找到的节点的值 |
| `ProtoBuffRuleActive` | DDCore | `detour_args_plausible` | 战斗 | medium | self 是 actor、Instance 可读、规则类型在 EnumRule 的范围、目标为空或 actor |
| `ProtoCombatStartTurn` | DDCore | `detour_args_plausible` | 战斗 | medium | 第 3 个参数是 actor |
| `ProtoConsumeHealthDamageBlock` | DDCore | `detour_args_plausible` | 战斗 | medium | actor、伤害类型 0..63、有限的最终伤害 |
| `ProtoCreateAppSystems` | DDCore | `early_hook_returns` | 主菜单 | weak | 加载器的 detour 转发后 CreateAppSystems 返回、AppReady 在主线程 |
| `ProtoEffectApplyInternal` | DDCore | `detour_args_plausible` | 战斗 | strong | 13 个参数：目标是 actor、effect 可读、两个 float 有限、来源在枚举范围 |
| `ProtoEhVectorDtor` | DDCore | `dtor_clears_vectors` | 城镇 | medium | 25 个附加效果 vector 释放后 first 都为空 |
| `ProtoFreeU32Vector` | DDCore | `free_clears_vector` | 地牢 | medium | 结果里的 vector 有元素时，释放后 first/last/end 都为空 |
| `ProtoListenerAdd` | DDCore | `listener_add_appends` | 主菜单 | strong | 按 2 个参数调用 Add 之后列表正好多一个表项，它指向我们的 listener、active=1 |
| `ProtoParseEffectFile` | DDCore | `parse_defines_names` | 城镇 | strong | 解析临时 effect 文件后每个名字都在 effect map 里 |
| `ProtoPrngFloat` | DDCore | `prng_in_unit_interval` | 地牢 | medium | PrngFloat 返回 [0, 1) 里的 float |
| `ProtoQueryListenerAdd` | DDCore | `listener_add_appends` | 主菜单 | strong | 按 2 个参数调用 Add 之后列表正好多一个表项，它指向我们的 listener、active=1 |
| `ProtoRemoveBuffs` | DDCore | `remove_matches_predicate` | 城镇 | strong | 槽位 14 删掉的条数等于谓词匹配的条数，返回值一致 |
| `ProtoSaveSlotBackup` | DDCore | `returned_on_main_thread` | 城镇 | weak | 选存档槽复制 backup 的函数经 detour 返回（看不出参数） |
| `ProtoStdFuncDoCall` | DDCore | `do_call_event_args` | 主菜单 | strong | 游戏经我们的实现调用 _Do_call：this 是我们的实现，*参数 是可读对象、虚表在 exe 映像里（native.LocalizationAvailableEvent 在主菜单就派发） |
| `ProtoStdFuncDoCall` | DDCore | `do_call_query_args` | 城镇 | strong | 同上，Query 的派发 |
| `ProtoStorageQueueWrite` | DDCore | `write_args_plausible` | 城镇 | strong | 排队写文件的 detour：设备名、文件名是字符串，缓冲非空、大小合理 |
| `ProtoStorageReadFile` | DDCore | `read_returns_within_capacity` | 主菜单 | strong | 读文件的 detour：设备名、路径是字符串，返回的字节数不超过容量（主菜单读字体、global.json） |
| `ProtoUpdateStateInternal` | DDCore | `frame_hook_forwards` | 主菜单 | medium | 每帧 hook 按 1 个参数转发 600 次后，rcx 一直是同一个 App，状态机的 last/next 在状态名表范围内 |
| `ProtoVectorDtor64` | DDCore | `dtor_clears_vector` | 城镇 | medium | +0x3B0 的 vector 释放后 first 为空 |
| `QyCampingPointBuff_points` | test_events | `int_range` | 地牢 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `QyCurioInteractionBuff_curio` | test_events | `ptr_readable` | 地牢 | weak | 指针可读、按 8 字节对齐（看不出对象类型） |
| `QyCurioInteractionBuff_heal` | test_events | `float_range` | 地牢 | medium | 有限的 float（火把亮度在 0..200） |
| `QyCurioInteractionBuff_hero` | test_events | `ptr_is_roster_hero` | 地牢 | strong | 英雄指针能转成名册里的英雄句柄（虚表是 HeroVtable） |
| `QyCurioInteractionBuff_stress` | test_events | `float_range` | 地牢 | medium | 有限的 float（火把亮度在 0..200） |
| `QyFindNonRosterHeroes_container` | test_events | `ptr_readable` | 城镇 | weak | 指针可读、按 8 字节对齐（看不出对象类型） |
| `QyInventoryExtraStackingLimit_arg` | test_events | `int_range` | 城镇 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `QyInventoryExtraStackingLimit_item_id` | test_events | `int_range` | 城镇 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `QyInventoryExtraStackingLimit_limit` | test_events | `int_range` | 城镇 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `QyInventoryReplacementEffectId_arg` | test_events | `int_range` | 地牢 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `QyInventoryReplacementEffectId_effect_id` | test_events | `int_range` | 地牢 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `QyInventoryReplacementEffectId_item_id` | test_events | `int_range` | 地牢 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `QyIsDisabled_disabled` | DDCore | `bool_byte_0_or_1` | 城镇 | medium | 负载里 bool 字段的原始字节是 0 或 1 |
| `QyIsDisabled_hero_id` | test_events | `int_range` | 城镇 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `QyLootDarknessBuff_arg` | test_events | `int_range` | 地牢 | medium | 整数在按字段含义定的范围里（id 非负、类型是小的枚举值） |
| `QyLootDarknessBuff_light` | test_events | `float_range` | 地牢 | medium | 有限的 float（火把亮度在 0..200） |
| `QyLootDarknessBuff_result` | test_events | `ptr_readable` | 地牢 | weak | 指针可读、按 8 字节对齐（看不出对象类型） |
| `QyProvisionIsItemTooltipsEnabled_enabled` | DDCore | `bool_byte_0_or_1` | 城镇 | medium | 负载里 bool 字段的原始字节是 0 或 1 |
| `QyProvisionSupplyBuff_items_first` | test_events | `ptr_readable` | 城镇 | weak | 指针可读、按 8 字节对齐（看不出对象类型） |
| `QyTownVisitIdleStressBuff_flag` | DDCore | `bool_byte_0_or_1` | 城镇 | medium | 负载里 bool 字段的原始字节是 0 或 1 |
| `QyTownVisitIdleStressBuff_stress_relief` | test_events | `float_range` | 城镇 | medium | 有限的 float（火把亮度在 0..200） |
| `RttiBaseClassDescriptorSize` | DDCore | `forged_listener_dispatched` | 城镇 | strong | 伪造虚表的 listener 收到 _Do_call（游戏经虚表 -1 处我们写的 COL/CHD/BCD 做 __RTDynamicCast 成功） |
| `RttiBaseClassDescriptorSize` | probe_layout | `vtable_col_walk` | 主菜单 | medium | Hero/Monster 虚表 -1 处的 COL：pSelf 在 +0x14、类型名在 TD+0x10，CHD 的基类数组在 +0xC、BCD 的 pClassDescriptor 在 +0x18 都指向合法结构 |
| `RttiClassHierarchySize` | DDCore | `forged_listener_dispatched` | 城镇 | strong | 伪造虚表的 listener 收到 _Do_call（游戏经虚表 -1 处我们写的 COL/CHD/BCD 做 __RTDynamicCast 成功） |
| `RttiClassHierarchySize` | probe_layout | `vtable_col_walk` | 主菜单 | medium | Hero/Monster 虚表 -1 处的 COL：pSelf 在 +0x14、类型名在 TD+0x10，CHD 的基类数组在 +0xC、BCD 的 pClassDescriptor 在 +0x18 都指向合法结构 |
| `RttiObjectLocatorSize` | DDCore | `forged_listener_dispatched` | 城镇 | strong | 伪造虚表的 listener 收到 _Do_call（游戏经虚表 -1 处我们写的 COL/CHD/BCD 做 __RTDynamicCast 成功） |
| `RttiObjectLocatorSize` | probe_layout | `vtable_col_walk` | 主菜单 | medium | Hero/Monster 虚表 -1 处的 COL：pSelf 在 +0x14、类型名在 TD+0x10，CHD 的基类数组在 +0xC、BCD 的 pClassDescriptor 在 +0x18 都指向合法结构 |
| `RttiTypeDescriptorName` | DDCore | `listener_td_names_found` | 主菜单 | strong | 按 TypeDescriptor +0x10 的修饰名找到游戏自己的 Event/Query Listener 虚表 |
| `RttiTypeDescriptorName` | probe_layout | `vtable_col_walk` | 主菜单 | medium | Hero/Monster 虚表 -1 处的 COL：pSelf 在 +0x14、类型名在 TD+0x10，CHD 的基类数组在 +0xC、BCD 的 pClassDescriptor 在 +0x18 都指向合法结构 |
| `SkillFriendly` | probe_layout | `hero_class_skills` | 城镇 | strong | 英雄职业的技能表按 0x510 的步长走，每个技能的 id、类型是字符串、等级 0..10、friendly 是 0/1 |
| `SkillId` | probe_layout | `hero_class_skills` | 城镇 | strong | 英雄职业的技能表按 0x510 的步长走，每个技能的 id、类型是字符串、等级 0..10、friendly 是 0/1 |
| `SkillLevel` | probe_layout | `hero_class_skills` | 城镇 | strong | 英雄职业的技能表按 0x510 的步长走，每个技能的 id、类型是字符串、等级 0..10、friendly 是 0/1 |
| `SkillScalarSize` | probe_layout | `hero_class_skills` | 城镇 | strong | 英雄职业的技能表按 0x510 的步长走，每个技能的 id、类型是字符串、等级 0..10、friendly 是 0/1 |
| `SkillType` | probe_layout | `hero_class_skills` | 城镇 | strong | 英雄职业的技能表按 0x510 的步长走，每个技能的 id、类型是字符串、等级 0..10、friendly 是 0/1 |
| `StdFuncImplVtableSlots` | DDCore | `impl_vtable_trap_not_called` | 任意 | strong | 游戏调用了实现虚表之外的陷阱槽（只会有 fail） |
| `StdFunctionSize` | DDCore | `function_slack_untouched` | 城镇 | strong | buff_remove 按值传的 std::function 之后的余量没有被写 |
| `StdVectorFirst` | probe_layout | `vector_first_last` | 主菜单 | medium | 已安装 UGC 的 vector：first <= last，长度是 8 的整数倍，元素都是合法的 UGC 对象 |
| `StdVectorLast` | probe_layout | `vector_first_last` | 主菜单 | medium | 已安装 UGC 的 vector：first <= last，长度是 8 的整数倍，元素都是合法的 UGC 对象 |
| `StorageDeviceNameCap` | DDCore | `device_name_terminated` | 城镇 | strong | 当前 profile 的设备名在 0x80 字节里以 0 结尾、可打印 |
| `SubStatCombat` | probe_layout | `buff_library_sub_types` | 城镇 | strong | 按 stat 取 sub_type，游戏数据里出现的都在对应的名字表里 |
| `SubStatHealSource` | probe_layout | `buff_library_sub_types` | 城镇 | strong | 按 stat 取 sub_type，游戏数据里出现的都在对应的名字表里 |
| `SubStatResistance` | probe_layout | `buff_library_sub_types` | 城镇 | strong | 按 stat 取 sub_type，游戏数据里出现的都在对应的名字表里 |
| `SubStatSideEffect` | probe_layout | `buff_library_sub_types` | 城镇 | strong | 按 stat 取 sub_type，游戏数据里出现的都在对应的名字表里 |
| `SubStatSkillAttribute` | probe_layout | `buff_library_sub_types` | 城镇 | strong | 按 stat 取 sub_type，游戏数据里出现的都在对应的名字表里 |
| `SubStatStressSource` | probe_layout | `buff_library_sub_types` | 城镇 | strong | 按 stat 取 sub_type，游戏数据里出现的都在对应的名字表里 |
| `TargetHit` | DDCore | `hit_flag_on_apply_hit` | 战斗 | strong | ApplyHit 时目标数据 +0x10 是 1 |
| `TargetHit` | DDCore | `hit_flag_on_apply_miss` | 战斗 | strong | ApplyMiss 时目标数据 +0x10 是 0 |
| `UgcIdNameCap` | probe_layout | `installed_ugc_ids` | 主菜单 | strong | 每个 UGC +0x620 的 UGCId：名字在 0x80、来源在 +0x80 的 0x40 字节里以 0 结尾、可打印 |
| `UgcIdSize` | probe_layout | `applied_list_entries` | 城镇 | strong | 启用列表的长度是 0xC0 的整数倍，每项的名字、来源合格（存档要勾选至少一个 Mod） |
| `UgcIdSource` | probe_layout | `installed_ugc_ids` | 主菜单 | strong | 每个 UGC +0x620 的 UGCId：名字在 0x80、来源在 +0x80 的 0x40 字节里以 0 结尾、可打印 |
| `UgcIdSourceCap` | probe_layout | `installed_ugc_ids` | 主菜单 | strong | 每个 UGC +0x620 的 UGCId：名字在 0x80、来源在 +0x80 的 0x40 字节里以 0 结尾、可打印 |
| `UgcListKeyCap` | probe_layout | `applied_list_key` | 城镇 | strong | 启用列表 vector 之前 0x200 字节的键名是 applied_ugcs_1_0 |
| `UgcListKeyOffset` | probe_layout | `applied_list_key` | 城镇 | strong | 启用列表 vector 之前 0x200 字节的键名是 applied_ugcs_1_0 |
| `UgcObjectId` | probe_layout | `installed_ugc_ids` | 主菜单 | strong | 每个 UGC +0x620 的 UGCId：名字在 0x80、来源在 +0x80 的 0x40 字节里以 0 结尾、可打印 |
| `UgcPath` | probe_layout | `installed_ugc_paths` | 主菜单 | strong | UserServices +0x20 的 vector<UGC*>：每个 UGC +0x20 的目录在 0x200 字节里以 0 结尾、磁盘上存在 |
| `UgcPathCap` | probe_layout | `installed_ugc_paths` | 主菜单 | strong | UserServices +0x20 的 vector<UGC*>：每个 UGC +0x20 的目录在 0x200 字节里以 0 结尾、磁盘上存在 |
| `UserServicesInstalled` | probe_layout | `installed_ugc_paths` | 主菜单 | strong | UserServices +0x20 的 vector<UGC*>：每个 UGC +0x20 的目录在 0x200 字节里以 0 结尾、磁盘上存在 |
| `BuiltinStatus` | — | — | — | — | 不能用运行记录确认：479CD0 里按名字的哈希比较的立即数，运行中看不到；反汇编复核 |
| `EffectListKillEnemyTypes` | — | — | — | — | 不能用运行记录确认：4F02D0 读列表字段的项数，effect 对象里这几个列表的偏移没有登记；反汇编复核 |
| `EffectListSummonMonsters` | — | — | — | — | 不能用运行记录确认：同上 |
| `EffectListSummonRanks` | — | — | — | — | 不能用运行记录确认：同上 |
| `EffectListSetMonsterClassIds` | — | — | — | — | 不能用运行记录确认：同上 |
| `EffectBlockMax` | — | — | — | — | 不能用运行记录确认：2904D0 的 strncpy_s 缓冲大小，运行中看不到；反汇编复核 |
| `QyTownGoldInterestBuff_interest` | — | — | — | — | 不能用运行记录确认：游戏没有这个 Query 的派发点（docs/07-event-coverage.md），test_events 收不到 |
| `NativePayloadFields` | 检查工具 | — | — | — | 由 EvHeroReachedDeathsDoor_… 等项推出：它们全部通过才算通过 |
| `QueryPayloadFields` | 检查工具 | — | — | — | 由 Qy… 等项推出：它们全部通过才算通过 |
