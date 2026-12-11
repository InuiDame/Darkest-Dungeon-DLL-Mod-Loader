# U1 第四轮对抗审核（审核 D）路线 1：Python 工具与确认机制

**审核对象**：`ea788bf..b0e1864` 里属于 U1 的 Python 一侧，重点是第三轮修复（FF，提交在 `e6dbeeb`）：`tools/dd_update.py`、`tools/ddupdate/`（`confirm.py`、`records.py`、`repair.py` 的 accept/audit/候选记录、`selftest.py`、`mutants.py`、`manifest.py`、`position.py`、`layoutfix.py`）、`tools/candidate_check.py`、`tools/baseline/`、`layout.inc` 末尾的 `DD_ATTEST`/`DD_FUNC`、06「游戏更新后」第 4、7、9 步。`e6dbeeb` 之后的两个提交没有改 `tools/` 和 `core/src/game/`。

**做了什么**：
- 读了 `confirm.py`、`records.py`、`candidate_check.py`、`patch.py`、`repair.py` 的 accept/audit/候选记录、`selftest.py` 的 confirm/roundtrip、`mutants.py` 的样本表，以及 C++ 一侧用到这些清单项的代码（`events/system.cpp`、`combat/logic.cpp`、`persist/persist.cpp`、`tests/plugins/test_events.cpp`、`probe_layout.cpp`，只为判断后果）。
- 完整跑了一次 `dd_update.py selftest`（52 分 35 秒，**退出码 1**）。
- 在源码副本里把一个错值 accept 进去（阻断 1）。另外做了 13 个改坏实验（进程内替换函数，磁盘上的源码没动），重放了审核 C 的空洞形状。
- 照 06 第 4、9 步在副本里走了一遍，第 7 步只跑了检查工具（不能启动游戏）。

**没做什么**：
- 没有启动游戏，第 7、8 步的候选运行没跑；涉及运行记录强弱的结论是读代码推出来的，单独标了。
- 没用 Ghidra，反汇编用 `dd_disasm.py`。没在主工程里跑 xmake，只有 selftest 往返在它自己的副本里编译了 DDCore。
- 没有改源码和文档，没有 commit。主仓库 `git status` 开始和结束时相同：只有主线改的 `docs/04-roadmap.md`、`docs/08-handoff.md` 两项。`layout.inc`、`signatures.inc`、`tools/baseline/*.json` 的 sha256 前后相同（`manifest_sha_start.txt`）。

**结论**：阻断 1 项，应修 7 项，备注 5 条。
- 审核 C 阻断 1 原来的形状全部挡住了：每种形状单独试，确认数都是 0。
- 确认机制还有一处机械的空洞：一项改用反汇编复核或人工声明后，候选运行里它自己的不通过记录不起作用。副本里用这个办法把 `TargetHit` 的错值 0x18 accept 了，DDCore 每次命中结算都会往游戏的目标数据里写这个偏移。
- 反汇编复核的类型检查很宽：值是 0 和小立即数的项基本等于没查；同组升级的 RUNTIME 项，用依据自己命中的那条指令就能确认。
- 完整 selftest 在 HEAD 上退出码 1：两个变异样本的预期还是 FE 之前的，验收标准「自测一条命令全部通过」不满足。

所有命令都在 guest 的 `D:\workplace` 下，先 `source DD.ModLoader/tools/env.sh`。下文的 `R` 指 `DD.ModLoader/build/u1review4/route1`。

## 审核 C 发现的复核（Python 一侧）

| 编号 | 结论 | 证据 |
| --- | --- | --- |
| 阻断 1 确认清单空洞通过 | 原形状全部挡住；新的空洞形状见阻断 1、应修 2、应修 3 | 见下 |
| 阻断 2 `EffectApplyResultSize` | Python 一侧已修：退回 NONE，进确认清单；`result_tail_flag` 进了 selftest 并通过，关联的 ApplyEffect 983 条指令里没有一条能给出 0x20。`result_ptr8` 的样本表没跟着改，见应修 1。C++ 缓冲归路线 2 | `R/selftest/summary.txt` 的 confirm 一节 |
| 应修 1 Listener 组 | C++ 归路线 2。Python 一侧 gate 的拆组断言通过；`relocate_sched` 的样本表还写着旧的 `Listener` 组，见应修 1 | 同上 |
| 应修 2 未知版本组规则的测试 | 归路线 2 | — |
| 应修 3 Python 部分 | 三处都补上了。另一条新规则没有测试，见备注 4 | 见下 |
| 备注 1 宽度登记 | 已修：数组、内嵌子对象、事件和 Query 负载、技能、UGC 都登记了，gate 的 8 条宽度断言通过 | `R/selftest/summary.txt` gate 一节 |
| 备注 3 `align.code_tail_anchor` 解码不到时当有锚 | 已修，`align.py:161` 改成报问题 | 读代码 |
| 备注 4 模板退出码 | 已修，`hook_entry.exe` 的模板退出码 1 | `R/e7/tpl.txt` |
| 备注 6 确认人和追溯 | 部分修复：记录里有 `confirmation.interactive`、`stdin_is_terminal`。灌进去的 `yes` 照样记成 interactive，见备注 3；证据仍在 `build/` 下，见备注 1 | `R/e4/2_accept_piped_yes.txt` |
| 备注 2、5、7、8、9 | 归路线 2、3 | — |

**阻断 1 的原形状重放**（`R/scripts/e6_replay.py`，输出 `R/e6/replay.txt`）：副本里删掉 Steam 版的 `DD_KNOWN_BUILD` 和 `steam.json`，写候选记录 `steam_new`，把 Steam 版当成候选版本。每种形状单独做一份确认清单，确认数都是 0：
- 真实的 `u1fd-unknown-noshield`、`u1fe-unknown` 日志：没有候选横幅，整个目录不算；
- 审核 C 的 `sim/forged`（sed 换了 SHA1）、`sim/mixed`（混进旧运行）：同样整个目录不算；
- FE 的真实候选运行 `u1fe-candidate`：清单哈希是 `0dddc186…`，和现在的不同，整个目录不算；
- 无关的指令 `42AB61`、`42AF2F`：不在关联函数里；
- `0x1000/1001/1002`：不在关联函数里；
- batch 写 disasm：batch 只收 run。

**应修 3 的改坏实验**（`R/scripts/brk.py`：进程里按源码替换一处判断，再跑 selftest 对应的步骤）：

| 改坏 | 结果 | 产物 |
| --- | --- | --- |
| `manifest.overlaps` 去掉「超出大小项」 | 抓到（gate） | `R/brk/gate_overlap_size.txt` |
| layoutfix 去掉虚表平移守卫 | 抓到（gate） | `R/brk/gate_vtable_guard.txt` |
| `check_disasm` 放宽「指令开头」 | 抓到（confirm） | `R/brk/insn_start.txt` |
| 去掉「指令要在关联函数里」 | 抓到（confirm） | `R/brk/assoc.txt` |
| SIZE 项认 `[基址+大小]` 的内存访问 | 抓到（confirm） | `R/brk/size_mem.txt` |
| records 不比运行标识 | 抓到（confirm） | `R/brk/run_id.txt` |
| 人工声明可以照抄理由 | 抓到（confirm） | `R/brk/attest_copy.txt` |
| 主清单 `--yes` 的拦截去掉 | 抓到（confirm）。这个实验里 selftest 对主清单跑了 accept，因为 exe 被一律拒绝而没有写，事后核对过仓库没变 | `R/brk/yes_guard.txt` |
| run 不看不通过的记录 | confirm 抓不到，往返抓到 | `R/brk/rt_run_fail.txt` |
| 去掉规则 4 | confirm 抓不到，往返抓到 | `R/brk/rt_rule4.txt` |
| `check_insn` 不排除 rsp、帧指针 rbp 作基址 | **confirm、往返都抓不到** | `R/brk/stack_base.txt`、`R/brk/rt_stack_base.txt` |

## 新发现

### 阻断

#### 阻断 1：一项改用反汇编复核或人工声明后，候选运行里它自己的不通过记录不起作用；副本里把 `TargetHit` 的错值 accept 了

**位置**：
- `tools/ddupdate/confirm.py:558-580`：每一项先试逐项写的 `method`。`check_source` 的 disasm、attest 分支（405-438 行）不看运行记录；
- `confirm.py:582-588`：规则 4 只查 `iid not in confirm`，确认清单里的项被跳过；
- `confirm.py:712-723`：audit 只重查 `method == "run"` 的项。

**问题**：
- 「这一项在用到的目录里没有不通过的记录」只在这一项用 `run` 确认时才查。
- 同一份确认清单里，这个候选运行目录被 batch 用来确认别的项（已经加载、核对过），里面有这一项的 FAIL 记录。只要这一项逐项写成 `disasm`，或者 `attest`（DD_ATTEST 的项），工具就接受，accept 和 audit 都不提那条 FAIL。
- 06 第 7 步说 `candidate_check` 报 FAIL 时「这一项多半真的变了，回第 3 步」，但工具不强制。

**触发条件**：候选运行（第 7、8 步）里某个 NONE 项不通过，确认人对这一项选了覆盖表 `can` 里另一种方式。

**证据**（`R/e2/`）：
```
python -B R/scripts/e2_setup.py R/e2/tree TargetHit=0x18      # Steam 版当候选版本，TargetHit 0x10 → 0x18（不和别的字段重叠）
python -B DD.ModLoader/tools/dd_update.py accept --exe <Steam 版> --tree R/e2/tree --label steam_new --confirm-template R/e2/tpl.json   # 退出码 0
python -B R/scripts/e2_fill.py R/e2/tree R/e2/tpl.json R/e2/filled.json R/e2/work --fail TargetHit --disasm TargetHit
python -B DD.ModLoader/tools/dd_update.py accept --exe <Steam 版> --tree R/e2/tree --label steam_new --confirm R/e2/filled.json --yes
  → 退出码 0，DD_CANDIDATE_BUILD 换成 DD_KNOWN_BUILD("9db2…", "steam_new")，基线、确认记录都写了（R/e2/2_accept.txt）
python -B DD.ModLoader/tools/dd_update.py audit R/e2/tree/tools/baseline/confirm/steam_new.json --tree R/e2/tree   → 退出码 0（R/e2/3_audit.txt）
```
- 夹具 `R/e2/work/candidate_run/DDCore.log:45-46` 里 `TargetHit` 的两条记录（`hit_flag_on_apply_hit`、`hit_flag_on_apply_miss`）是 `verdict: fail`，同一个目录被 batch 用来确认 146 项。
- 夹具是 selftest 的 `write_candidate_run`，代表「诚实的候选运行」。错的那一项没有伪造通过记录，它的 FAIL 是照实写的。
- 确认记录里 `TargetHit` 的证据是 `5BAC61 call qword ptr [rax + 0x18]`，在关联函数 ApplyHit（5BA3F0）里，是一次虚函数调用，见应修 2。

**后果**：
- `core/src/events/system.cpp:1182` 在每次 `hit.pre` 派发后执行 `td[kTargetHit] = hit ? 1 : 0`，往游戏的 TargetData 写一个字节。值错了，就每次命中结算都写到目标数据的另一个字段上。
- 换成指针、计数类字段，会破坏战斗状态，进存档。
- 已知版本上运行时不再核对 NONE 项，这一步是唯一的关。

**修法**：
- 规则 4 改成：用到的目录里任何一项（包括确认清单里的项）有不通过的记录，就不接受，或者至少这一项不能用别的方式确认；
- audit 对用到的全部目录重查一遍不通过的记录；
- selftest 往返加这个反例：同一个目录 batch 确认别的项，这一项 FAIL、改写 disasm 或 attest。

### 应修

#### 应修 1：完整 selftest 在 HEAD 上退出码 1，两个变异样本的预期是 FE 之前的

**位置**：
- `tools/ddupdate/mutants.py:687-692`：`relocate_sched` 的 `groups` 还写着 `Listener`，FE 已经按审核 C 的应修 1 把它拆成 `ListenerEntry`、`QueryListenerEntry`、`ListenerObj` 等组；
- `mutants.py:928-932`：`result_ptr8` 预期 `EffectApplyResultSize` 是 optional 失效，FE 已经把它退回 NONE；
- `selftest.py:136`：`manifest.groups[gid]` 遇到不存在的组直接 KeyError，整个样本记成「出错」，后半段的不变式（不能修错、预演 verify）都没跑。

**证据**：
- `R/selftest.txt`、`R/selftest/summary.txt`：盲定位、清单变异、确认、往返、规则自检、对照都通过；变异样本不通过：
  - `relocate_sched：出错：KeyError: 'Listener'`；
  - `result_ptr8：组级结论和预期不同 … 多出 [('EffectApplyResultSize', 'group')]，缺少 [('EffectApplyResultSize', 'optional')]`。
- 把两个样本的 verify 预期换成现在的结论再跑 `check_sample`（`R/scripts/one_sample2.py`，样本生成在 `R/samples/`，不碰 `build/u1d/mut`）：两个样本 problems 都是空的。也就是说工具的行为和 FE 的设计一致，只是样本表没更新。
  - `relocate_sched` 现在 verify 退出码 1，组 `FnQueryListenerAdd`、`QueryListenerEntry` 不成立；repair 结果是 `QueryListenerAdd` repaired-中、`ProtoQueryListenerAdd` manual。
  - `result_ptr8` 现在 verify 退出码 1。

**后果**：
- 04 的 U1 验收标准第一条「自测一条命令全部通过」现在不满足。
- `relocate_sched` 的不变式在提交的状态下没有被检查过。

**修法**：
- 两个样本的预期按 FE 之后的组和 NONE 项改；
- `check_sample` 对样本表里不存在的组报 problem，不抛异常；
- 改完重跑完整 selftest。

#### 应修 2：反汇编复核的「按类型带着值」太宽，值是 0、小立即数的项基本等于没查

**位置**：`confirm.py:241-277` 的 `check_insn`。

**问题**：
- OFFSET 只看「有一个内存操作数的位移等于值、基址不是 rsp/帧指针 rbp/rip」。下面这些都算：
  - `call`、`jmp` 的内存操作数（虚表调用）；
  - `nop word ptr [rax+rax]`；
  - 带索引寄存器的访问；
  - 宽度和字段不符的访问。
- SIZE、COUNT、ENUM 只看「有一个立即数等于值」。`cmp byte ptr [r14+42Ch], 0`、`add rax, 4`、`mov byte ptr [rsp+71h], 1` 都算。`_writes_rsp` 只排除目的寄存器是 rsp 的指令，栈上的内存写不排除。
- 值是 0 的项（`BuffEntryGuid`、`EffectName`、`InstStat`、`StdVectorFirst` 是 OFFSET 0，`BattleStateNone` 是 ENUM 0）：任何一次 `[reg]` 解引用、任何和 0 的比较都能确认。
- 同一个检查对 SIZE 项排除了 `call qword ptr [rax+0x40]`（selftest 的反例就是它），对 OFFSET 项却接受同形状的 `call qword ptr [rax+0x18]`，两种类型的处理不一致。

**证据**：
- `R/e1_passing_counts.txt`：关联函数里 check_insn 认的指令数。例如：
  - `EffectName`：7547 条里 423 条；
  - `StdVectorFirst`：认 `5C5026 nop word ptr [rax + rax]`；
  - `BattleStateNone`：认 `cmp byte ptr [r14 + 0x42c], 0`；
  - `EffectFlagSize`：认 `mov byte ptr [rsp + 0x71], 1`。
- `R/e1_disasm_breadth.json`（`R/scripts/e1_disasm_breadth.py`）：把值换成邻近的错值，关联函数里照样有指令能「确认」。例如：
  - `TargetHit` 0x10 换成 0x0/4/8/0x18/0x20；
  - `ClassIdCap` 0x40 换成 0x48；
  - `EffectNameCap` 0x40 换成 0x38/0x44/0x48；
  - `ForgedListenerVtableSlots` 1 换成 3/5；
  - 4 个 `EffectList*` 换成 2..0x10 里的大部分值。
- 阻断 1 里 `TargetHit` 的确认用的就是 `call qword ptr [rax + 0x18]`。
- **自测样本迁就实现**：
  - `selftest.py:753` 的正例写的是「InstAmount 在复制构造里读 +0x48 的指令」，`find_insn` 实际取的是 `47A620 movzx ecx, byte ptr [rax + rdx + 0x48]`，在 479CD0（BuffRuleActive）里。
  - `dd_disasm.py d 479CD0`：这是一个把虚函数返回对象 +0x48 处的字符串逐字节和 `'corpse'` 比较的循环，和 InstAmount 无关。
  - 第 4 步的走查（`R/walk/work/disasm.txt`）里，同组升级的 InstAmount 也是用这条指令确认的。

**和 ADR 的关系**：ADR 0035「局限」承认「挡不住确认人引用一条看着相关、其实无关的指令」。这里的问题是工具自己的类型检查和 06 第 9.2 步写的「按类型带着这一项的值」不符，而且对一批项来说检查是空的。

**修法**：
- OFFSET、SLOT 排除 `call`、`jmp`、`nop`、`lea`（OFFSET）、带索引寄存器的操作数；按 DD_FIELDS 的宽度核对操作数的大小；
- SIZE、COUNT、ENUM 的立即数排除内存目的操作数是栈的指令；
- 值是 0、1、4、8 的项从 `can.disasm` 里拿掉（候选运行或人工声明）；
- selftest 的正例换成真的读写这个字段的指令（例如复制构造 482480 里的那条），并加 `call [reg+X]`、`nop` 当 OFFSET 证据的反例。

#### 应修 3：同组升级、依据位置无法确认的 RUNTIME 项，可以用依据自己命中的那条指令确认

**位置**：
- `confirm.py:135-158`：`_evidence_functions` 把这一项自己依据的命中函数放进关联函数；
- `check_disasm` 不排除依据命中范围里的指令。

**问题**：
- 同组升级（含 DD_POSITIONAL 的位置型项）和 `unconfirmed` 存在的理由，是 verify 的依据在这里不可信：同组有成员变了，或者依据按位置取、可能是邻居字段。
- 确认时用依据自己命中的那条指令（它的位移就是清单的值），检查必然通过，确认变成循环论证。
- 06 第 3 步要求「位置型项对照构造函数、读写它的函数确认字段的次序」，工具不要求引用的指令和依据不同。

**证据**：
- `R/e5_runtime_selfconfirm.json`（`R/scripts/e5_runtime_selfconfirm.py`）：92 个能用 disasm 的 RUNTIME 项里，73 个在依据命中范围 `[hit, hit+模式长度)` 里就有一条 check_insn 认的指令，11 个 DD_POSITIONAL 项全在其中。例如：
  - `InstRemoveInactive`：`48252E movzx eax, byte ptr [rdx + 0xac]`；
  - `EffectOnHit`：`4F231A lea r14, [rsi + 0x345]`。
- 第 4、9 步走查（`R/walk/`，`struct_shift.exe` 当新版本）：确认清单 183 项，同组升级的 18 项里 12 项只能用 disasm（`can` 只有 disasm）。

**后果**：
- 同组升级在 accept 这一关等于没有。
- 两个同形状字段换序、组里又有别的成员变了时（ADR 0036 局限里「一方有语义依据」以外的情形），错值能照样确认。
- 涉及 `combat.buff_define`、`combat.buff_add` 写 Instance。

**修法**：`kinds` 有 `group`、`unconfirmed` 的项，disasm 引用的指令不能落在这一项任何依据的命中范围里，最好要求在依据所在函数以外的关联函数里（例如构造函数对复制构造）；做不到时只收候选运行的记录。

#### 应修 4：`DD_ATTEST` 的 22 项里有可写字段和 hook 原型，理由和代码不符

**位置**：`core/src/game/layout.inc:1327-1348`。

**逐项看**（对照 `core/src/events/system.cpp:199-223` 的 `QueryDefs`、`combat/logic.cpp`、`persist/persist.cpp`）：
- **`QyLootDarknessBuff_result`**：理由写「只读的指针字段」，实际是 `{ "result", Raw::Ptr, kQyLootDarknessBuff_result }, true`（`system.cpp:215`，writable）。`system.cpp:2700-2705` 在 Query 派发后按这个偏移 `WriteRaw` 写回 8 字节，知识库 `events.md:133` 也标了 (W)。值错了，DDCore 往游戏的 Query 对象里写错位置。
- **`QyTownGoldInterestBuff_interest`**：writable（`system.cpp:219`）。理由是「游戏没有这个 Query 的派发点」，这是旧版本的事实，更新后有了派发点，同样是写错位置。
- **`ProtoSaveSlotBackup`、`ProtoAppShutdown`、`ProtoCreateAppSystems`**：都是 hook 的 detour，转发调用游戏函数，属于 ADR 0036 说的「写」。
  - `ProtoSaveSlotBackup` 是选存档槽时复制 backup 的函数，参数变了时原函数拿到的是垃圾参数，可能碰到存档备份。
  - 理由里的「入口不读栈参数和 xmm」是能机器检查的（入口到第一个 call 之前有没有读 `[rsp+28h+]`、xmm0-3），不必只靠人工声明。
- `EffectBlockMax`、`BuiltinStatus`、`EffectTargets`：DDCore 调用 `ParseEffectFile` 之前的护栏（`logic.cpp:551、875、957`）。值错了会让游戏弹 assert 或被 CRT 终止，属于「后果有限」。`EffectReadSize` 只读。其余 12 个只读指针字段只交给脚本当指针值，后果有限。
- **攻击面**：人工声明只查 `len(reason) >= 8` 且不等于清单原文，selftest 夹具的「selftest 夹具：模拟确认人核实过 X」也能过（`R/e2/3_audit.txt` 列出 21 项）。

**修法**：
- `QyLootDarknessBuff_result`、`QyTownGoldInterestBuff_interest` 去掉 `DD_ATTEST`，或者改成写回之前在运行时核对；
- 三个原型项用机器检查（入口参数用法）代替人工声明，至少 `ProtoSaveSlotBackup` 不应只靠声明；
- 理由改成和代码一致，交给用户审定的表里注明哪些会写游戏内存或调用游戏函数。

#### 应修 5：覆盖表里 medium 强度的检查当作确认，相当一部分分不出旧偏移读到的邻居字段（静态推断）

**位置**：
- `records.py:212-231` 的 `_payload_checks`：int 是 `int_range`，float 是 `float_range`，bool 是 `bool_byte_0_or_1`，都标 medium；
- `confirm.py:378`：非 weak 的都算确认；
- 判定在 `tests/plugins/test_events.cpp:64-91`：int 的绝对值小于 1e7（id 是 0..1e7），float 是有限值、绝对值小于 1e5（火把是 0..200），bool 的原始字节是 0 或 1。

**问题**：
- medium 的检查共 84 项，其中 48 项是这三种。游戏更新在负载里插了字段、清单还是旧偏移时，旧偏移读到的是邻居字段或填充。
- 填充 0 对这三种检查都通过；指针的高 32 位（0x00007FF7）也在 int 的范围里；任意 4 字节当 float，绝大多数是有限值。
- 其中有可写的 Query 字段：`QyCurioInteractionBuff_stress/heal`、`QyCampingPointBuff_points`、`QyInventoryExtraStackingLimit_limit`、`QyInventoryReplacementEffectId_effect_id`、`QyIsDisabled_disabled`、`QyProvisionIsItemTooltipsEnabled_enabled`、`QyTownVisitIdleStressBuff_stress_relief/flag`。DDCore 按这个偏移写回。
- 这批负载现在登记了宽度，重叠检查能挡住「改成和邻居同一个偏移」，挡不住「旧偏移落在新插入的字段上」。

**证据**：
- 读代码：`R/` 下没有游戏运行的证据。
- 覆盖表统计：`python -B` 导入 `records.COVERAGE`，medium 84 项，`int_range` 30、`bool_byte_0_or_1` 11、`float_range` 7（输出见本报告「无法确认」一节的命令）。

**修法**：
- 这三种检查降为 weak（只说明读得到），可写字段另加区分得出的检查，例如 Query 写回之后游戏的结果确实按写入的值变化，或者与同一负载里已确认字段的关系；
- 或者在 ADR 里写明 medium 不能区分相邻字段，accept 对可写字段要求再加一种方式。

#### 应修 6：主清单不能 `--yes` 的拦截只看命令的写法

**位置**：`tools/ddupdate/repair.py:931`：`if args.yes and paths.tree is None and not paths.plugin: 拒绝`。

**问题**：
- `--tree DD.ModLoader`（仓库本身），或者 `--sigs DD.ModLoader/core/src/game/signatures.inc --layout …/layout.inc`，写的都是主清单，`--yes` 照样放行。
- 第二种写法同时把 `--sigs` 当成插件，`lint(require_deps=False)` 少查依赖，基线目录仍是仓库的 `tools/baseline`。
- ADR 0035 写「仓库里的主清单带 `--yes` 一开始就拒绝」。

**证据**：`R/e4/yes_guard_paths.txt`。直接构造 `repair.Paths` 求值这条判断，没有真的对主清单跑 accept：
- 不带 `--tree` 被拒；
- `--tree DD.ModLoader`：不拒，写的就是主清单，基线目录是仓库的；
- `--sigs/--layout` 指向主清单：不拒，`plugin=True`。

**修法**：按解析后的绝对路径比较：`paths.sigs` 等于 `manifest_mod.SIGS_FILE`，或者基线目录等于 `BASELINE_DIR` 时一律不许 `--yes`。

#### 应修 7：插件 `--sigs` 的 accept 不带 `--out` 时，基线写进仓库的 `tools/baseline`，版本名取主清单的，会覆盖 `steam.json`

**位置**：
- `repair.py:1074`：`out_dir = args.out or paths.baseline_dir`，不带 `--tree` 时就是仓库的 `tools/baseline`；
- `repair.py:945` 只拦主清单的 `--out`；
- `manifest.py:431-434`：插件的特征码文件没有 `DD_KNOWN_BUILD` 时沿用主清单的版本名；
- `baseline` 命令对 `--sigs` 要求 `--out`（`dd_update.py` 的 `cmd_baseline`），accept 没有这条。

**证据**（副本，`R/e3/`）：
```
python -B DD.ModLoader/tools/dd_update.py accept --exe <Steam 版> --sigs R/e3/plugin.inc --tree R/e3/tree --yes   # plugin.inc 是 templates/native/sigs.example.inc
  → 退出码 0，「已经是已知版本 steam」，「基线：R/e3/tree/tools/baseline/steam.json（5625 字节）」
```
- 副本里的 `steam.json` 从 441799 字节、sha256 `b34be476…` 变成只有插件 3 条特征码的 5625 字节文件（`R/e3/steam_before.txt` 和 `plugin_accept.txt`）。
- 这里用 `--tree` 只是为了把基线目录换到副本。不带 `--tree` 时 `paths.baseline_dir` 就是仓库的 `tools/baseline`（应修 6 的 `R/e4/yes_guard_paths.txt` 第 3 行）。
- `--yes` 对插件是允许的，所以插件作者照 `--yes` 的帮助（「只用于 --tree 的副本和插件的 --sigs」）跑一次就会覆盖。

**后果**：仓库的 Steam 基线被换成插件的。之后主清单的 verify 对 Steam 版的同一性、依据位置都没有参照，未知版本的 repair 少了一份参照。不损坏存档，git 里看得到。

**修法**：插件的 accept 和 `baseline` 一样要求 `--out`（或默认写到插件文件旁边）。

### 备注

1. **audit 在证据全部不在时退出码 0**（`confirm.py:685-723`）。`R/e2/audit/d_evidence_deleted.txt`：「证据文件：核对 0 份 … 已经不在 4 份；运行记录：重新核对 0 项，目录已经不在 145 项；结论：对得上（退出码 0）」。06 第 9.5 步写了「`build/` 清掉以后只能核对记录本身」，但退出码 0 加「对得上」容易被理解成核对过。建议结论分「对得上」和「记录本身对得上、证据没法核对」，后者退出码不同。
2. **audit 不核对 `accept_edit` 的内容是否就是「这个 SHA1 的候选行换成同参数的已知行」**（`confirm.py:667-671` 只要求每行是 `DD_(KNOWN|CANDIDATE)_BUILD(...)`）。在副本里往 `signatures.inc` 加一行别的 SHA1 的 `DD_KNOWN_BUILD`，同时把这一行补进记录的 `accept_edit`、改掉记录里的 `manifest_sha256`，audit 退出码 0（`R/e2/audit/e_record_and_sig_tampered.txt`）。这要同时改记录，git 的 diff 看得见，所以只是备注。建议核对每处改动的 SHA1 等于 `rec["sha1"]`（`--replace` 去掉的同名旧行除外）。
   - 其余 audit 形状都按预期：清单在 accept 之后改过 → 1（`a_layout_changed.txt`）；改了又改回 → 0（`b_changed_back.txt`，内容相同，合理）；证据文件换过 → 1（`c_evidence_replaced.txt`）。
3. **06 第 9 步「没有输入（代理、脚本）…都拒绝」和实际不符**：
   - 脚本往标准输入灌 `yes` 能通过，记录写 `interactive: true, stdin_is_terminal: false`（`R/e4/2_accept_piped_yes.txt` 之后的记录；selftest 往返自己也是这样：「交互 True，终端 False」）。
   - ADR 0035:145 承认了这一点，06 第 9 步和 `confirm.ask` 的注释没写。
   - 建议 06 改成「重定向到空时拒绝；灌入的 yes 分辨不出，记录里 stdin_is_terminal 为假」。
4. **「基址不能是 rsp、帧指针 rbp」这条规则没有测试**：改坏后 confirm 和往返都通过（`R/brk/stack_base.txt`、`rt_stack_base.txt`）。审核 C 的 `ClassIdCap` 靠 `mov [rsp+40h],rbp` 就是这个形状，现在因为关联函数的限制挡住，规则本身被删也不会有测试报。建议在 confirm 一步加一条关联函数里 `[rsp+X]`、`[rbp+X]`（帧指针）带着值的反例。
5. **disasm 的 `evidence` 只要文本里有这个 RVA 的十六进制子串**（`confirm.py:298-306`），任何含这串字符的文件都算（例如别的哈希里碰巧有）。真正的检查在 exe 上做，影响只是记录里的证据文件可能和指令无关。可以要求文件里这一行同时有指令文本。

## 无法确认的问题

- **medium 检查在真实候选运行里的区分力**（应修 5）：缺一份「负载里插了字段、清单是旧偏移」的 exe 的候选运行。现有的唯一真实候选运行 `u1fe-candidate` 只到主菜单（20 条记录，`test_events.log` 0 条），清单哈希也已经不是现在的。统计命令：`python -B -c "import sys; sys.path.insert(0,'DD.ModLoader/tools'); from ddupdate import records as r; ..."`（见 `R/` 下本次运行的终端记录，结果 medium 84 项，int_range 30、bool 11、float 7）。
- **`ProtoSaveSlotBackup` 参数变了的实际后果**（应修 4）：没有参数变化的样本，只能按「detour 按 4 个整数寄存器转发」推断。
- **灌 yes 在用户的 mintty 终端下怎么记**：ADR 说 Git Bash 的 mintty 下原生 Python 看到的也是管道，那样真人输入也记成 `stdin_is_terminal: false`，没在用户终端上验证。
- **C++ 一侧写的记录是否和覆盖表一致**（检查名、场合）：`candidate_check.py --self-check` 只核对检查名出现在源文件里（通过，`R/walk/7_cc_selfcheck.txt`），记录内容的正确性归路线 2。

## 查过没有发现问题的范围

- **完整 selftest**（`R/selftest.txt`、`R/selftest/summary.*`，52 分 35 秒，退出码 1）：
  - 盲定位两个方向通过；
  - 变异样本 17 个里 15 个通过，2 个见应修 1；
  - 清单变异、确认（单元）、往返、规则自检通过；
  - C++/Python 对照 29 个 exe 全部一致；
  - 往返在 `R/selftest/roundtrip/tree` 里编译了 DDCore，编进去的清单哈希 `e0a4c0a56818…` 等于工具算的；
  - 仓库里的清单和基线没有变化。
- **运行记录的解析和校验**（`records.parse_dir`、`validate`）。下面这些都整个目录不算：
  - 别的运行标识、别的 exe、别的清单哈希；
  - 来源和文件对不上；
  - 记录在一行中间、JSON 坏了；
  - 没有候选横幅；
  - 值不等于当前清单。
  - batch 里每一项要有自己的记录，记录只带一个项名，不能被几项共用。
  - 日志截断在一行中间时 JSON 解析失败，整个目录不算（方向安全）。
  - 真实 DDCore.log 的开头（`u1fe-candidate`）里，第一行带 `Darkest.exe` 和 `SHA1 ` 的就是 exe 那一行，解析不会取错。
- **清单哈希**：
  - `records.manifest_sha256`（字节，CRLF→LF）和 `core/xmake.lua` 的 on_load（同样两个文件、同样分隔、`gsub("\r\n","\n")`）一致，往返的编译结果也一致；
  - `DD_ATTEST`、`DD_FUNC` 在 `layout.inc` 里，改了会让候选记录作废，和 ADR 写的一致。
- **accept 换宏**：
  - `convert_candidate_build` 只换这个 SHA1 的那一行；
  - `line_edits`/`undo_edits` 能还原，accept 自查；
  - audit 对「accept 之后清单又改过」「证据文件换过」都报 1。
- **`repair --apply --label`**：
  - 未知 exe 不给 `--label` 时退出码 3、不开始（`R/walk/4a_apply_nolabel.txt`）；
  - 给了以后在最后一个 `DD_KNOWN_BUILD` 之后写一行候选记录，之后的 verify 开头写「未知版本（候选版本 shift…）」；
  - `--apply` 的进程退出码 1、apply 之后的 verify 退出码 0，和 06 第 4 步一致（`R/walk/4_apply.txt`）；
  - 版本名只允许 `[A-Za-z0-9_.-]`；accept 的 `--label` 和候选记录不同时拒绝。
- **06 第 9 步走查**（`R/walk/`，`struct_shift.exe` 当新版本）：
  - 不给 `--label` 时版本名取候选记录的；模板 183 项，退出码 0；
  - accept 输出「确认：运行记录 146 项、反汇编复核 16 项、人工声明 21 项」、人工声明的项和 batch 确认的项；
  - 候选记录原地换成 `DD_KNOWN_BUILD`，基线和确认记录都写了；audit 0；之后 verify 是已知版本 shift、退出码 0。
  - 和文档一致，除了备注 3 和阻断 1 说的两处。
- **第 7 步**：
  - `candidate_check.py --self-check` 通过；
  - `--scope` 的期望项数 menu 18、town 91、dungeon 112、battle/full 144，和覆盖表一致，menu 的 18 和 06 写的一致；
  - FE 的真实日志对现在的清单退出码 3（清单哈希不同），符合「重跑」的说明；
  - accept 之后再拿候选运行对副本跑 `candidate_check` 退出码 3（哈希变了），audit 按还原的清单重查，不受影响。
- **审核 C 备注 4**：`hook_entry.exe` 的模板退出码 1（`R/e7/tpl.txt`）。

## 产物目录（guest `DD.ModLoader/build/u1review4/route1/`）

- `report.md`：本报告。
- `git_status_start.txt`、`manifest_sha_start.txt`：开始时的仓库状态和清单、基线的 sha256。
- `selftest.txt`、`selftest/`：完整 selftest 的输出和 summary；`selftest/roundtrip/tree` 是往返的副本和它的 DDCore 构建。
- `scripts/`：
  - `e1_disasm_breadth.py`：反汇编复核的宽度；
  - `e2_setup.py`：Steam 版当候选版本的副本，可以改一项的值；
  - `e2_fill.py`：按 selftest 的夹具填确认清单，可以让一项 FAIL、改用 disasm；
  - `e5_runtime_selfconfirm.py`、`e6_replay.py`；
  - `brk.py`：进程内改坏再跑 selftest 的某一步；
  - `one_sample.py`、`one_sample2.py`：单独跑变异样本。
- `e1_disasm_breadth.json`、`e1_passing_counts.txt`：应修 2 的数据。
- `e2/`：阻断 1。`tree/` 是已经 accept 了错值的副本，`work/` 是夹具和反汇编文本，`audit/` 是备注 1、2 的 audit 形状。
- `e3/`：应修 7（插件 accept 覆盖 steam.json 的副本）。
- `e4/`：应修 6 的路径判断、灌 yes 的 accept 副本。
- `e5_runtime_selfconfirm.json`：应修 3。
- `e6/`：审核 C 阻断 1 原形状的重放。
- `e7/`：hook_entry 的模板（审核 C 备注 4）。
- `walk/`：06 第 2、4、7、9 步的走查（`struct_shift.exe` 当新版本，副本 `tree/` 已 accept 为 `shift`）。
- `brk/`：改坏实验，每个一份输出和工作目录。
- `samples/`：应修 1 单独生成的两个样本。
