# U1 第四轮对抗审核（审核 D）路线 2：C++ 运行时核对与候选模式

## 概况

**审核对象**：HEAD `b0e1864` 里属于 U1 的 C++ 部分，重点是第三轮修复（在 `e6dbeeb` 里）。范围：
- `core/src/game/layout.inc`、`layout_check.*`、`game.cpp` 的 `DecideCandidate`、`IsTestRigExe`、`Resolve`；
- `core/src/candidate.*`、`core.cpp` 的 `CandidateBoot`；
- `combat.cpp` 的 `G_ApplyEffect`、`CheckApplyResult`；
- `tests/plugins/layout_record.h`、`probe_layout.cpp`、`test_events.cpp`；
- `tests/layout_compare/`、`tools/ddupdate/cpp_compare.py`、`tests/unit/` 里 U1 的测试；
- `tools/rig.py` 的 `candidate` 方案和 `run --candidate`；
- 和这些直接相关的 `records.py`、`candidate_check.py`、`confirm.py` 的接口。

**做了什么**：
- 读了 `ApplyEffect`（4CB4D0）、`EffectApplyInternal`（4C5050）的反汇编，产物在 `disasm/`；
- 在副本里构建了全部目标，统计了警告，跑了 `dd_core_tests`；
- `cpp_compare.py` 跑了默认的 29 个 exe，另外跑了审核 C 的 8 个变异样本；
- 做了 3 个改坏实验：K12、K4、K3；
- 把运行记录的写入点和覆盖表逐条对照；
- 模拟候选运行的日志，看 `candidate_check`、`confirm.check_run` 的结论；
- 核对清单哈希两边是否一致；
- 核对加载器版本号补丁、测试目录里第三方 DLL 的补丁点和特征码、依据有没有重叠。

**没做什么**：
- 没有启动游戏，没有碰真实安装和测试目录；
- 没有跑完整的 `selftest`；
- 没有读实现者报告和 `08-handoff.md`。

**结论**：阻断 2 项，应修 3 项，备注 4 条，另有无法确认 3 条。

**操作事故，请主线知悉**：第一次在副本里配置和构建时没带 `-P .`，xmake 落到了主工程上。
- 后果：
  - 主工程里重跑了一次 `xmake f -p windows -a x64 -m releasedbg -y`，参数和原来相同；
  - 重新编译、链接了主工程的 `DDModLoader.dll`（19:50:54）；
  - `build/loader_build_counter.txt` 变成 `2026.12.10 2`。
- 源码是 HEAD 的，没有改动。原来的计数值我没有记录，所以没有回改。
- 主仓库 `git status` 只有主线改的 `docs/04-roadmap.md`、`docs/08-handoff.md` 两项，和开始时一致。
- 之后的构建都在 `build/u1review4/route2/tree*` 里，并且都带了 `-P .`。

## 审核 C 发现的复核（本路线相关）

| 编号 | 结论 | 证据 |
| --- | --- | --- |
| 阻断 2（`EffectApplyResultSize` 和结果缓冲） | 运行时的越界已修好；确认这一项的两条路都有缺口，见新应修 1 | 详见表后 |
| 应修 1（Listener 组跨结构） | 已修复 | 详见表后 |
| 应修 2（组规则在未知版本上没测试） | 已修复 | 详见表后 |
| 应修 3（C++ 部分：K4 扣下地址、K3 组里特征码停用） | 已修复 | 详见表后 |
| 备注 7（`ClassNameStride` 锚在可选特征码上） | 已修复 | `layout.inc:737-741` 拆出了 `QueryClassNameStride`；`relocate_sched`、`qla_frame` 现在只停 `events.query` |
| 备注 8（ADR 里旧式 DLL 先后的说法） | 已修复 | ADR 0036「局限」改成了竞争关系 |
| 备注 9（必需特征码被扣下的路径没有样本） | 部分修复 | `UsableSignatures` 有单元测试和对照测试；`Resolve` 是否真的按它给地址没有直接测试，见备注 4 |

**阻断 2 的证据**：
- **清单**：`EffectApplyResultSize` 已退回 NONE（`layout.inc:457`）。
- **缓冲**：`G_ApplyEffect` 用 0x100 字节的缓冲：前面填 `0xA5`，末尾 16 字节放哨兵，并且有 `static_assert`。`CheckApplyResult` 在非候选模式下也会检查，超出时停用 `effect_apply`。
- **游戏实际写多少**（反汇编，见 `disasm/applyeffect.txt`、`effectapplyinternal.txt`）：
  - 4CB4D0 开头清零 +0..+0x1F（`4CB554`–`4CB55E`），之后只把结果指针当第 11 个参数传给 4C5050（`4CB87C`/`4CBA9A`/`4CBC2B`）；
  - 4C5050 用 `r13=[rbp+23D0h]`（第 11 个参数）写 `[r13]`、`[r13+1]`、`[r13+2]`、`[r13+3]`（`4C5352`、`4C56D6`、`4C54C3`、`4C62C4` 等）；
  - vector 经 `[rbp+300h]=r13` 交给 4CA390（`4C6083`）；
  - 所有写入都在结果指针的非负偏移上，没有写在缓冲之前的，也不碰别的栈局部变量。
- **哨兵能不能漏检**：
  - 只要结果对象不超过 0xF0，大小判错不会越界；
  - 只写不连续的位置，由填充检查取「最高的非填充字节」处理；
  - 超过 0x100 的稀疏写会跳过哨兵，但这要大小翻 8 倍，不现实，ADR 已经写了。
- **越界之后才停用会不会太晚**：在 0xF0 以内不晚。第一次调用写进的是缓冲里的余量，之后才停用，没有内存破坏。

**应修 1 的证据**：
- `event_time_shift`：已知版本只停 `events.native` 和 7 条 native/语义主题；
- `query_entry_grow`：只停 `events.query`；
- 都见 `compare_r3.txt`。

**应修 2 的证据**：
- 改坏实验 K12：组规则只在已知版本上跑（`tree_k12`）；
- `dd_core_tests` 失败 5 项（`k12_core_tests.txt`，`test_main.cpp:3306-3313`）；
- `cpp_compare` 在 `inst_swap_amt_dur` 上报不一致（`compare_k12.txt`）。

**应修 3（C++ 部分）的证据**：
- K4（`UsableSignatures` 不扣下组里的特征码，`tree_k4`）：单元测试失败 1 项；`cpp_compare` 在 `vdtor_next_sse` 上报「扣下的特征码：Python 应为 ['VectorDtor64']，C++ []」（`compare_k4.txt`）；
- K3（组里的特征码成员不停用，`tree_k3`）：单元测试失败 2 项（`k3_core_tests.txt`）。

## 新发现

### 阻断

#### 阻断 1：`BuffGuidSize` 的记录用了覆盖表里没有的检查名，完整的候选场景永远判「日志本身有问题」，整份日志不能用于确认

**位置**：
- `core/src/combat/combat.cpp:851`：`cand::Record("BuffGuidSize", "guid_counter_u32", …)`；
- `tools/ddupdate/records.py:124`：覆盖表登记的是 `("ProtoAddBuff BuffGuidSize", "DDCore", "add_returns_next_guid")`；
- `tools/candidate_check.py:198-201`：离线预演只查覆盖表到源码一个方向。

**问题**：
- 候选模式下 `buff_add` 每成功一次，DDCore 都写一条 `BuffGuidSize/guid_counter_u32` 记录。这个检查名不在覆盖表里，`records.validate` 把它判为不合格的记录。
- 后果有三处：
  - `candidate_check` 有不合格记录时退出码是 3（`candidate_check.py:97`）；
  - `confirm.check_run` 只要目录里有一条不合格记录，就整个目录不认（`confirm.py:366-367`）；
  - 反过来，覆盖表里 `DDCore/add_returns_next_guid` 对 `BuffGuidSize` 的检查从来不会写出来。
- 我把记录写入点和覆盖表逐条对照（`scripts/rec_vs_cov.py`），116 个写入点里只有这一处不一致。

**触发条件**：照 `docs/11-candidate-scenario.md` 第 2 步，在城镇里 `test_combat` 跑一轮 `buff_add`。这是候选场景的必经步骤。

**证据**：`scripts/sim_guid_counter.py` → `sim_guid.txt`。按覆盖表模拟一份全部通过的候选日志：
- 不加这条记录：`candidate_check` 退出码 0，`confirm.check_run` 对 `ProtoListenerAdd`、`EffectApplyResultSize`、`ProtoStorageQueueWrite` 都通过；
- 只加上 `combat.cpp:851` 在 `buff_add` 时真实会写的这一条：`candidate_check` 退出码 3，三项全部被拒绝，原因是「日志目录…有问题，整个目录不算：DDCore.log:66 BuffGuidSize/guid_counter_u32：检查 DDCore/guid_counter_u32 不在覆盖表里」。
- FE 的游戏内候选运行只在主菜单，没有走到 `buff_add`，所以没暴露。

**后果**：用户照手册玩完候选场景，检查工具只会报 3，并提示「重跑」，重跑结果还是一样。在城镇、地牢、战斗里才能确认的项都确认不了。这让验收里候选运行这一步失效。

**修法**：
- `combat.cpp:851` 的检查名改成 `add_returns_next_guid`，或者在覆盖表里登记 `guid_counter_u32`；
- `candidate_check --self-check` 补反方向的检查：源码里每个 `Record("<项>", "<检查>")` 都要在覆盖表里，做法同 `scripts/rec_vs_cov.py`；
- 用 HEAD 的构建重跑一次候选自检，见应修 3。

#### 阻断 2：写路径上几类 NONE 项的运行检查分不出错值，却算作确认，审核 C 阻断 1 的两个例子换个形状仍能被 accept

**位置**：
- 原型的检查：
  - `core/src/persist/persist.cpp:881-886`（`ProtoStorageQueueWrite`，strong）；
  - `core/src/events/system.cpp:1052-1060`（`ProtoEffectApplyInternal`，strong）；
  - `system.cpp:740-757`（`ProtoActorDamage`，strong）；
  - `system.cpp:2068-2081`（`ProtoListenerAdd`，strong）。
- Query 负载的检查：`tests/plugins/test_events.cpp:64-90、119-133`（`int_range`、`float_range`，medium）。
- 覆盖表：`tools/ddupdate/records.py` 的 `COVERAGE` 和 `_payload_checks`（强度标注）。
- 确认：`tools/ddupdate/confirm.py:378`（非 weak 的通过就算确认）、`confirm.py:284-285`（原型项不能用反汇编复核）。

**问题**：

(a) **原型项只检查参数的前缀**：
- `QueueWriteDetour` 只看第 3–6 个参数（设备名、文件名、缓冲、大小），第 7–9 个和可能新增的第 10 个都不看。
- `EffectApplyDetour` 看第 3、4、6、8、9 个，第 10–13 个（含 `EffectApplyResult&`）不看。
- `CandDamageArgs` 看第 1、3、4、6 个。
- 游戏在这些参数之后加一个参数时：detour 按旧个数转发，新参数在原函数里是垃圾值；已检查的那几个照样合理，记录是 pass。
- 原型项不能用反汇编复核，`ProtoStorageQueueWrite` 又没有 `DD_ATTEST`（`assoc.txt`：它只有 `run` 一种方式），所以这条 pass 是唯一的确认，确认是空洞的。
- ADR 0036:98 只写了「多的那个没被用到时检查照样通过」，实际情况更宽：用不用都通过。

(b) **Query 可写的负载字段**：
- `QyCurioInteractionBuff_stress` 的检查是 `float_range`（有限、绝对值小于 1e5），整数字段是绝对值小于 1e7。
- 负载在新版本里后移，旧偏移上是相邻的 `heal`、填充的 0 或别的数时，都满足。
- 这些 Qy 项不在任何有 RUNTIME 成员的组里，没有邻居兜底。
- 强度是 medium，`check_run` 把它算作确认（`sim_guid.txt`）。

**触发条件**：未知版本上：
- 存档写入函数在第 6 个参数之后多一个参数，或者 EffectApplyInternal 在第 9 个参数之后多一个参数；
- 或者 `CurioInteractionBuffQuery` 的负载里 stress 挪了位置，清单还是旧值。

这两个正是审核 C 阻断 1 里错值被 accept 的例子：`ProtoStorageQueueWrite` 9 → 10、`QyCurioInteractionBuff_stress` 0x18 → 0x20。

**证据**：
- 代码见上；
- `assoc.txt`：用 `confirm.associated_functions` / `allowed_methods` 在 Steam 版上看可用的确认方式；
- `sim_guid.txt` 末尾：`check_run` 对这些项的非 weak 通过记录一律接受。

**后果**：候选运行之后 accept 时，这些项照常被确认。之后：
- persist 的 hook 按旧参数个数转发，直接影响存档写入；
- Query 回写写到别的字段；
- `effect.*` 的 hook 少转发结果引用之后的参数。

**修法**：
- 只检查前缀的原型记录降为 weak，在 `how` 里写明「看不出末尾新增的参数」。
- 原型项另给一种能分出个数的确认，二选一：
  - 允许一种限定的反汇编复核：被调函数里读栈参数的最高 `[rsp+X]`，或者全部调用点在 call 之前设置的栈参数槽，推出参数个数；
  - 给这些项加 `DD_ATTEST`，理由里写清要核对什么。
- Query 可写字段要有能区分邻居的检查。例如 test_events 把 stress 写成一个特征值，再看英雄的压力变化是否对应；或者和 `ActorStress` 这类有运行时依据的值交叉核对。做不到时降为 weak。
- ADR 0036:98 按实际情况改写。

### 应修

#### 应修 1：`EffectApplyResultSize` 的两条确认路都看不到结果对象成员真正的写入点

**位置**：
- `layout.inc:458` 的 `DD_UNVERIFIED`：「或者反汇编复核 ApplyEffect（4CB4D0）的全部出口前写结果对象的指令」；
- 组 `EffectApplyResult`（`layout.inc:1046`），这一项没有 `DD_FUNC`；
- 覆盖表里 `apply_result_extent` 标的是 strong。

**问题**：
- **反汇编复核**：4CB4D0 只清零，再把指针传下去。成员写在 4C5050（`[r13]..[r13+3]`）和 4CA390（vector）里，见阻断 2 的复核。`confirm.associated_functions` 只把 4CB4D0 关联给这一项（`assoc.txt`）。所以照说明去做反汇编复核，看不到新成员。在 4CB4D0 里也找不到值为 0x20 的立即数或 `lea` 位移，这条路实际上用不了，或者要等新版本里碰巧出现一条才「通过」。
- **运行检查**：Steam 版上开头的清零保证写到的最高字节恰好是 0x20。新成员只在某些分支里写时（现有的 +1、+2、+3 三个 bool 就都是条件写），候选运行没走到那个分支，就会写 pass。这只比「从清零推出来」多一点信息，标 strong 偏高。
- 运行时的安全不受影响：每次调用都检查，超出就停用。

**修法**：
- `DD_FUNC(EffectApplyResultSize, EffectApplyInternal)`，必要时给 4CA390 加特征码；
- `DD_UNVERIFIED` 改成「4CB4D0 的清零加上 4C5050、4CA390 里经结果引用的全部写入」；
- `apply_result_extent` 降为 medium，并在 `how` 里写明「只覆盖这次调用走到的分支」。

#### 应修 2：候选运行用的是和真实安装共用的 Steam 存档，ADR 把「测试目录」当成了保护

**位置**：
- ADR 0036:101：「所以只在测试目录、用测试存档跑（三个条件里的第 2 条）」；
- `docs/11-candidate-scenario.md`「准备」；
- `tools/rig.py` 的 `cmd_run`。

**问题**：
- Steam 版的存档在 `<Steam>\userdata\<账号>\262060\remote`（`knowledge/dd1/campaign.md:86`），测试目录和真实安装共用；`steam_storage` 的 `global.json` 等全局文件也在那里。`rig.py` 只隔离了 `DDModLoader\save`。
- 候选模式会在没确认的布局上启用全部写能力。方案里的 `test_events` 会把伤害减半、取消压力，`test_combat` 会加 buff，存档 hook 也照常转发。
- 一旦某个 NONE 项真的变了（例如阻断 2 里的存档写入原型），写坏的是用户真实的存档，包括所有存档槽共用的全局文件，并且会被 Steam 云同步。
- 「测试目录」这个条件只挡住了「在真实安装里误开」，不隔离存档。

**修法**：
- `rig.py run --candidate` 启动前按当前 SteamID 备份 `262060\remote`（或者整个 `userdata\*\262060`），给出恢复命令；
- 手册写明这一步和 Steam 云同步的影响；
- ADR 0036:101 改写。

#### 应修 3：候选模式的游戏内证据来自 FE 时的构建，不是 HEAD；HEAD 的 DDCore 没有在候选模式下跑过

**位置**：ADR 0036:131（[运行]「`candidate_check.py --scope menu` 的 18 项全部通过」）。

**问题**：
- `build/rig_logs/u1fe-candidate` 里记录的清单哈希是 `0dddc186…`，HEAD 的清单哈希是 `23242d62…`（FF 之后 `layout.inc` 又改过）。
- 现在用这份日志跑 `candidate_check --scope menu`，退出码是 3，全部记录因为哈希不同被判不合格（`cc_u1fe_candidate_menu.txt`）。
- 这次运行只到主菜单。`buff_add`、`effect_apply` 这些路径（包括阻断 1 的那条记录）从来没在游戏里跑过。
- 按 06 的要求，发布的产物本身要实际运行过。

**修法**：修完阻断 1 后用 HEAD 的构建重跑候选自检，更新 ADR 里的数字和产物目录；或者在 ADR 里把这条 [运行] 限定为「FE 构建、旧清单」。

### 备注

1. **几条检查的强度标注高于它的实际区分力**（`records.py`）：
   - 容量项（`ClassIdCap`、`UgcPathCap`、`EffectNameCap`、`GameTextCap` 等，strong）：只能说明字符串短于容量，容量变小看不出来；
   - `ActorIdSize`、`ActorFloatSize`（medium）：宽度变成 8 字节时，读低 4 字节照样合理（double 的低 32 位多半是 0，读成 0.0f）；
   - 这几项有 RUNTIME 邻居字段的依据和 `DD_FIELDS` 重叠检查兜底，风险低；
   - 建议按「能不能分出错值」重新标注，和阻断 2 一起处理。
2. **插件记录的清单哈希取自 DDCore，值和常量却来自插件自己编进去的 `layout.inc`**（`tests/plugins/layout_record.h:59-61、107-111`）：
   - 插件是旧构建、DDCore 是新构建时，哈希对得上；只有这一项自己的值变了才会被拒；
   - 用的是别的项的旧常量时（例如 `UgcIdSize` 的检查用到 `UgcIdSource`），记录仍然有效；
   - 修法：插件也编进 `DD_MANIFEST_SHA256`，`Recorder::Init` 发现和 DDCore 的不同时不写记录，并写一条错误。
3. **`rig.py run` 不带 `--candidate` 时会原样继承环境里的 `DD_LAYOUT_CANDIDATE`**（`rig.py:725`，只打印一行说明）。DDCore 的三个条件照样挡着，没有危害；建议不带 `--candidate` 时从子进程环境里删掉它，避免意外进入候选模式。
4. **`game::Resolve` 本身没有测试**：它是否真的按 `UsableSignatures` 给地址（`game.cpp:287-307`），没有测试覆盖。单元测试和 `cpp_compare` 测的是 `UsableSignatures` 本身和 `dd_layout_compare` 的输出；`Resolve` 里这段被改坏时都抓不到（审核 C 备注 9 的剩余部分）。

## 无法确认的问题

- **阻断 2(b) 的旧偏移上实际是什么**：负载后移以后旧偏移上是不是有限的浮点数，要看将来的真实布局。现在只有代码推理：检查条件接受任何有限、绝对值小于 1e5 的数，包括 0 和相邻的 `heal`。缺真实的新旧 exe，或者能派发 `CurioInteractionBuffQuery` 的变异 exe 加一次游戏内运行。
- **HEAD 构建在候选模式下的真实行为**：不能启动游戏。阻断 1 的结论来自代码和模拟日志；`combat.cpp:845-851` 在候选模式下每次 `buff_add` 成功都会走到，没有别的条件。
- **测试目录里第三方 DLL 对候选记录的影响**：`DD Mod Lib` 里的 `buff_icon`、`DarkestCrashFix`、`DeathBlowCapMod`、`ProtectionCapMod`、`FmodCrashFix`、`SpineFix` 在候选运行里都会加载。按 `knowledge/dd1/hooks.md` 记的补丁点，它们和特征码、依据都不重叠（`thirdparty_overlap.txt`）。但 `DeathBlowCapMod`、`ProtectionCapMod` 改的是战斗数值常量，`buff_icon` 挂在 `QueryBuffs` 上，战斗中的记录（伤害、治疗的合理性）反映的是装了它们的游戏。要定量判断，需要去掉这些 DLL 再跑一次战斗场景做对照。

## 查过没有发现问题的范围

- **候选模式在真实安装上误开**（`game.cpp:121-214`、`core.cpp:2181-2265`、单元测试 `TestCandidate`）：逐条试过下面这些变体，都挡住了，或者只会往「不开」的方向错：
  - 大小写；
  - `\\?\` 和 `\\?\UNC\` 前缀；
  - `.`、`..`；
  - 目录名带点、空格、`~`（短文件名）；
  - 相对路径（少于 7 级就拒绝）；
  - 联接或符号链接从测试目录名指向真实安装：实际路径挡住；
  - 测试目录里经 `sync_links` 联接到真实安装的 `_windowsnosteam`：实际路径挡住；
  - 硬链接：进程仍在测试目录里，不算误开；
  - `subst` 盘符。
  
  真实安装的 `DarkestDungeon` 不符合 `DarkestDungeon_<名字>`。环境变量的值要等于正在运行的 exe 的 SHA1，构建里还要有候选记录。`DD_LAYOUT_ASSUME_UNKNOWN` 在发布版里只会更严；和候选开关一起用、并且在测试目录里时，停用开关和已知版本相同。
- **清单哈希**：副本构建时传给 DDCore 的 `DD_MANIFEST_SHA256` 等于 Python `records.manifest_sha256`（`23242d627ac0…`）。xmake 和 Python 都先把 CRLF 换成 LF 再算。
- **记录的身份字段**：
  - 运行标识由 DDCore 启动时生成，插件经 `game_info` 取；
  - SHA1 是磁盘上 exe 的哈希；
  - 一行记录的长度在 `CoreLogV` 的 2048 字节以内（现有日志最长 554 字节）。
- **按组停用的范围**：`cpp_compare` 的 29 个默认 exe 和审核 C 的 8 个变异样本两边全部一致（`compare_default.txt`、`compare_r3.txt`），涵盖下面几类形状：
  - 字段偏移：`F_vslot`、`struct_shift`、`event_time_shift`；
  - 虚表槽：`vslot`、`getter5`、`hero_ashero_adj`；
  - hook 入口：`hook_entry`、`J_entry_hooked`；
  - 组成员不成立：`inst_swap_amt_dur`、`vdtor_next_sse`、`ddshield_479f49`。
  
  抽查了 `kInst*`、`kTarget*`、`kVtSlot*`、`kRaidBattle`、`kBattleState` 的使用点，没有找到依赖表漏掉、又会写失效项的调用路径。`kInst*` 只在 `combat.cpp` 里用；`HitData` 组只供 `hit.*`；`kBattleState` 在 `phase_tracker` 里是只读。
- **`StdFunctionSize`、`StdFuncImplVtableSlots` 的余量**：
  - `FakeListener` 和槽位 14 的 `std::function` 后面各留 0x40 字节的 0；
  - 实现虚表之后有 8 个陷阱槽，被调用时返回 0 并记 fail；
  - 有 `static_assert` 绑定。
  
  `hero_ashero_adj` 让 StdFunction 组不成立时，`events.native`、`events.query`、`buff_remove` 都停了。
- **`core`、`loader` 两个例外**：带 `core` 依赖的 NONE 项只有 `ProtoUpdateStateInternal`，带 `loader` 依赖的只有 `ProtoCreateAppSystems`。实际后果是未知版本上每帧 hook 和加载器的早期 hook 照样按 1 个参数转发，ADR 0036「局限」写了。
- **加载器版本号补丁**（`b0e1864`，路线 3 的范围，这里只查和核对的冲突）：补丁字节是 Steam 版 `416DBB..416DBF`、离线版 `4065F1..4065F5`，和全部特征码、依据的命中区间都不重叠（`version_overlap.txt`）。
- **构建**：副本 `xmake build -P . -a`，29 个 exe/dll 全部成功。123 个编译单元，`-W3`，警告 0 条（`build_all.log`）。`dd_core_tests` 1855 项，失败 0（`core_tests.txt`）。

## 产物（guest `DD.ModLoader/build/u1review4/route2/`）

- `report.md`：本报告。
- `tree/`：HEAD 的干净副本（`git archive`）和全部构建产物；`build_all.log`、`config2.log`（`config.log` 是那次落到主工程上的配置）；`core_tests.txt`。
- `tree_k12/`、`tree_k4/`、`tree_k3/`：三个改坏实验的副本。对应的 `k*_core_tests.txt`、`k*_build.log`，以及 `compare_k12*`、`compare_k4*`。
- `compare_default/`、`compare_default.txt`：29 个默认 exe 的对照；`compare_r3/`、`compare_r3.txt`：审核 C 的 8 个样本。
- `disasm/`：4CB4D0、4C5050 的反汇编。
- `scripts/`：
  - `rec_vs_cov.py`：记录写入点和覆盖表的双向对照；
  - `sim_guid_counter.py`：阻断 1 的模拟；
  - `assoc.py`：确认方式和关联的函数；
  - `version_overlap.py`。
- `sim_guid/`、`sim_guid.txt`：模拟日志和结论，含阻断 2 的 `check_run` 结果。
- `assoc.txt`、`cc_u1fe_candidate_menu.txt`、`version_overlap.txt`、`thirdparty_overlap.txt`。
