# U1 对抗审核报告 C（第三轮）

审核对象是第二轮修复（FC、FD）：`a6bb4da` 到工作区的改动，以及它和 U1 全部改动（`ea788bf` 到工作区）的配合。没有读 `docs/u1/` 下的 u1a–u1d、fa–fd 报告，结论都来自读代码和在 guest 上跑的命令。审核期间没有改源码和文档（本文件除外），没有 commit，没有启动游戏，测试目录只读过 `mods/DDShield`。结束时 `git status` 和开始时相同（38 项），仓库里没有 `tools/baseline/confirm/`。

审核分三路：主线看 Python 工具、变异样本和 selftest；分支 A 看 C++ 组规则、游戏内证据和单元测试；分支 B 看确认机制、手册走查和文档。产物都在 guest 的 `DD.ModLoader/build/u1review3/`，各目录的用途见文末。

**结论**：阻断 2 项，应修 3 项，备注 9 条。

- 审核 B 的三个阻断都修了。原样本重放和自己构造的变体都挡住了，C++ 和 Python 的组级结论在 34 个 exe 上逐组一致。
- 两个新阻断都出在 accept 这一关，都会让错值被记成已知版本：
  - 确认机制换了一种形状仍能空洞通过。照手册拿到的未知版本自检日志，加上任意一条位移相同的指令，就能确认全部 171 个 NONE 项。分支 B 在副本里用这个办法把两个错值 accept 了。
  - `EffectApplyResultSize` 从 NONE 改成「按清零结尾推出来」的 RUNTIME 项以后，不再进确认清单。结果对象尾部加一个不清零的成员时，verify 退出码 0，accept 不问这一项。之后 `G_ApplyEffect` 会写越界栈缓冲。
- 应修有三项：
  - Listener 组跨了 5 个结构，可选的 `EventTime`、`QueryListenerEntrySize` 一变，DDCore 就整体停用，相对 `a6bb4da` 是回退；
  - 组规则在未知版本上的路径没有测试；
  - 新规则里有几处分支，改坏以后自测抓不住。

## 第二轮发现的复核

| 编号 | 结论 | 证据 |
| --- | --- | --- |
| 阻断 1 | 已修复 | 见下 |
| 阻断 2 | 已修复 | 见下 |
| 阻断 3 | 点名的形状已修复；同一轮的改动引入了新阻断 2 | 见下 |
| 应修 1 | 已修复 | 见下 |
| 应修 2 | 部分修复，剩下的问题见新阻断 1 | 见下 |
| 应修 3 | 按主线决定维持；要求的收紧没起作用，见新阻断 1 | 见下 |
| 应修 4 | 修不了，已写进局限 | ADR 0036:66、ADR 0035:121 |
| 应修 5 | 已修复 | 见下 |
| 备注 1–14 | 1、2、3、4、6、8、9、12、13 已修复；5 部分修复；7 已修复，但留一处不一致；10、11 按设计保留；14 如实记录了 | 见下 |

### 阻断 1：已修复

**重放**：审核 B 原来的 `build/u1review2/self/getter5.exe`，verify 退出码 2。repair 对 HeroId、MonsterGuid、HeroClass、MonsterClass 都报 MANU，没有给出 0x1380 这类值（`replay/rb_getter5.*`）。selftest 吸收的 getter5 样本也通过。

**skip 清查**（读代码，逐个调用方看）：
- `position.check` 只在没有唯一命中时返回 skip（`position.py:258`）。verify 的 `_positions` 在这之前已经排除了这种情况，万一走到也改成 unknown。
- layoutfix 把不是 agree 的一律当作没对上（`layoutfix.py:256`）。
- `mark_unconfirmed` 把 unknown 计入无法确认。
- 按依据搜索槽号时要求 agree，unknown 不算（`layoutfix.py:337`）。
- verify 的同一性检查：基线里没有记录、GLOBAL_ANY 没有命中函数的代表时记 `noref`，未知版本上退出码 2。
- 同组升级：旧基线没有清单项快照时按「变了」处理。
- 还剩两处「给不出结论就当通过」：
  - `align.code_tail_anchor` 解码不到要读的指令时返回 None（`align.py:159`），见备注 3；
  - `confirm._insn_at` 在没有异常目录表项的地方从 RVA 本身开始解码，「是不是一条指令的开头」永远成立，见新阻断 1。

**虚表平移检查**：
- 实现和 ADR 0035:54 一致：
  - 槽数相同；
  - 有表项的函数比开头 96 条规范化指令，相似度不低于阈值；
  - 叶函数比掩掉位移的机器码；
  - 形状相同的叶函数，机器码不能等于基线里别的槽。
- 在 Steam 版的 Hero、Monster、ListenerEntry 三张虚表里，没有两个不同的有表项函数开头相似度达到阈值。所以「有表项的函数被判成同一个、其实是别的函数」这条路，在现在的表上走不到。
- 审核 B 的 `vt_swap_36_37`、`vt_swap_50_51`、`vt_insert_30` 重放后，槽号都修对了，没有错值（`replay/check_truth.py`）。
- 没有虚表快照的旧基线上，槽里是叶函数的依据报无法确认（selftest gate 第 4 条）。
- 改坏实验：
  - `position.table_status` 一律返回 same（`brk/brk2_table_same`）：getter5 抓到了，HeroId、MonsterGuid 被修成高可信度的错值；
  - 去掉 layoutfix 里「值变了要整表没有平移」那一道（`brk1`）：getter5、vslot 都抓不到。这一道只对「有表项、开头又相似」的函数起作用，在现在的表上是冗余的兜底，见应修 3。

### 阻断 2：已修复

**重放**：审核 B 的 `inst_swap_amt_dur.exe`：
- verify 退出码 1，`GFAIL BuffInstance`（触发成员 InstDuration），InstAmount 是 group 类失效；
- repair 对 InstAmount、InstDuration 都报 MANU，原因写明「字段重叠」；
- 预演 verify 不是 0（`replay/rb_inst_swap_amt_dur.*`）。

**gate 第 3 条**：清单里 InstDuration 改成 0x48，verify 报 overlap，退出码 2，accept 一律拒绝。

**运行时组规则**（分支 A）：
- C++ 和 Python 的组级结论逐组一致，触发成员也一样。覆盖的样本：
  - 6 个新构造的变异：`vdtor_next_sse`、`hero_ashero_adj`、`mclass_flag_f98`、`query_entry_grow`、`event_time_shift`、`qla_frame`；
  - selftest 的样本；
  - 默认的 28 个 exe。
- 覆盖的边界：组里一条特征码失效、另一条成立；同一性失效经锚点拖下三个组；跨组成员在两个组里同时触发；组里有 OFFLINE 项和必需项；可选锚点失效。
- 45 个组、213 个成员，两边的展开逐组相同。
- 停用覆盖完整：组里每个成员（Fail、Blocked、OFFLINE、NONE）的依赖表都停；主题整条停；组里自己成立的特征码也停，并扣下地址。
- 改坏 C++ 让组规则不算 Blocked 成员（K1），单元测试和对照测试都抓到。

**宽度登记**（`main/structs.py`）：28 个结构、91 个字段的宽度和 C++ 的读写宽度一致。缺口见备注 1。

**应修 4 的局限**：两个字段都只有位置型依据时（例如 InstSource 和 InstSourceData 换序），仍然发现不了。已写进 ADR 0036:66 和 0035:121。

### 阻断 3：点名的形状已修复

- **重放**：审核 B 的 `result_ptr8.exe`：
  - verify 退出码 1（原来是 0），两条依据都不成立，EffectApplyResult 组 GFAIL；
  - repair 两项都报 MANU；
  - C++ 结论相同（`replay/rb_result_ptr8.*`）。
- **锚定扫描**（`main/anchor_scan.py`）：
  - 清单检查和 verify 只认周期 1、2 的同形状串，这里另看周期 3–6。
  - Steam 版上唯一命中、读值的依据里，只有 EffectDotBurn、EffectDotStress 落在周期 4 的解析调用串里（`lea r8 / lea rdx / lea rcx / call`）。
  - 这两条模式前后都带着邻居字段的字面量偏移，串里插入、删除字段时依据不成立，不算漏网。
- **新问题**：这一轮同时把 `EffectApplyResultSize` 改成了按清零结尾推出来的 RUNTIME 项，引入新阻断 2。

### 应修 1：已修复

用当前工具给审核 B 的 inst44 生成它自己的基线（`sf1/ownbl`），然后试几条绕过路径：
- `verify --baseline <自己的>`：退出码 2，报 `NOBL` 和「不用的基线……自己和自己比等于没查」；
- 副本里只留这一份基线（`sf1/only`）：结论相同；
- `repair --baseline <自己的>`：拒绝开始；
- 源码副本里跑不带 `--out` 的 `baseline`：退出码 3，不写进 `tools/baseline`。

插件作者那一路（`templates/native/README.md` 第 3、6 步）由分支 B 实际跑过，结论一样。

### 应修 2、3：部分修复

分支 B 的复核。

**已修好的**：
- `method="x"`、`evidence="."`、拿 README 当日志或反汇编证据，都被拒绝；
- accept 之后拿同一份确认清单再 accept，因为清单哈希变了被拒绝（`confirm/bind/`）；
- 确认记录里有确认人、时间、清单哈希、verify 的结论、每份证据的 sha256。

**没修好的**：空洞通过换了形状，照手册老实做就会发生，见新阻断 1。具体：
- `verified_value` 只要求等于现在的值，抄一遍模板里的 `value` 就行；
- `unconfirmed` 一类和别的项用的是同一个 `check_disasm`，不要求指令在这一项依据所在的函数里。

**应修 3**：「无法确认的项可以人工确认后放行」按主线决定维持，ADR 0035 和 08 待定事项第 4 条都写了。

### 应修 5：已修复

- verify 的 `group_flags` 比较基线里存的依据模式。RUNTIME 项只是模式重新生成、值没变，也算同组有变化；DD_POSITIONAL 的项和 NONE、OFFLINE 项一样列进来。
- repair 的 `group_upgrade` 同样处理。
- selftest gate 第 6 条：把基线里 InstRuleFloat 的模式改掉，verify 列出 15 项，repair 升级 15 项。
- 审核 B 的 `copy_merge` 重放：同组升级的原因里有「InstSubType 的依据模式重新生成」。

### 备注 1–14

| 编号 | 结论 | 证据 |
| --- | --- | --- |
| 1 hooked 的单元测试 | 已修复 | 分支 A：`GatedAsWrite` 去掉 hooked，单元测试报 30 处失败；`buff.tick` 不标 hooked，报 3 处；`test_main.cpp` 里 `stress.post` 的注释已改正 |
| 2 漏组 | 已修复 | 加了 ActorClassStruct；layout.inc:989 的说法改成「没有运行时能核对的成员的结构不编组」，和实际一致（剩下不编组的 OFFLINE 项是 SkillEffects 和 5 张枚举表） |
| 3 02-architecture | 已修复 | 分支 B：三处都改了，和 ADR 0036 一致 |
| 4 08 里 hook_entry 的后果 | 已修复 | 08:30 按含组规则的已知版本开关重写 |
| 5 topics.json 不是那次运行的 | 部分修复 | u1fd-* 里早于运行的 8 个文件在 19:00 被手工移进 `stale_not_this_run/`；`rig.py save-log` 仍原样复制整个日志目录；这一轮四次运行都没导出主题表，见备注 5 |
| 6 标签重复、`--out` | 已修复 | 分支 B：`confirm/bind/2_label_clash.txt`、`3_out.txt` |
| 7 模板的退出码 | 已修复，留一处不一致 | 见备注 4 |
| 8 手册第 4 步的退出码 | 已修复 | 分支 B 在 inst44 上实际走了一遍：`--apply` 退出码 1，apply 之后的 verify 报 OVLP、退出码 2，和手册写法一致 |
| 9 佐证要约束值 | 已修复 | `verify.py` 的 `constrains`；`layoutfix.py` 要求佐证给出值、而且值相同 |
| 10 FA 收紧的依据会误报 | 误报按设计保留（方向安全）；「字段自己的目的偏移写成字面量」已修 | `regen._same_disp` 把同一个位移写成 `??`；审核 B 的 `inst_bool_ae`、`copy_merge`、`effect_shift_150` 重放没有错值 |
| 11 HOOK 命中不在 .pdata 里 | Python 已修（gate 第 5 条判失效）；C++ 按设计不改 | ADR 0036:69 写明；两边的组级结论一致，因为 static 失效在两边都不算成员不成立 |
| 12 selftest 不变式的缺口 | 已修复 | `selftest.py:184-191`：repair 报需要人工的项，verify 也不能把错值判通过 |
| 13 样本缺三种形状 | 已修复 | getter5、inst_swap_amt_dur、result_ptr8 进了 selftest。getter5 的虚表去掉了最后一槽、槽数不变，样本的 unreal 里写了 |
| 14 工作区状态 | 如实记录 | 08 写的 `a6bb4da`、`52e8e67`、第二轮没 commit，和 git 一致；未提交文件的清单漏了 `templates/native/README.md` |

## 新发现

### 阻断

#### 阻断 1：确认清单照手册拿到的证据就能空洞通过，错值的版本被 accept

由分支 B 发现并复现，主线核对过复现产物。

**位置**（都在 `tools/ddupdate/confirm.py`）：
- `check_run_log`（136 行起）和 `DEP_KEYWORDS`（59 行）：按依赖表推出关键词，在日志的任意一行做子串匹配。`core` 对应「布局核对」，`game.actor` 对应「actor」，`combat.rule` 对应「rule」，`persist` 对应「persist」。
- `check_disasm`（175 行起）：只查指令里有没有这个位移或立即数。
- `_insn_at`（167–172 行）：没有异常目录表项的地方从这个 RVA 起解码，「是不是一条指令的开头」永远成立。

**问题**：
- accept 之前，新 exe 一定是未知版本。要确认的写能力和主题，DDCore 都已经停用了。手册第 6 步拿到的真实 `DDCore.log` 里，这些能力只出现在「停用 X」「只读能力 X 照常，依赖的布局项不能核对」这类行里，工具把它们当成「出现了对应的主题」。
- 反汇编复核不管指令是不是在读写这个字段：任何函数里位移相同的指令都算，栈槽也算；原型项任何一个函数入口、任何一条 call 都算。

**证据**（分支 B，`confirm/sim/`）。做法：在副本 `tree2` 里删掉 Steam 版的 `DD_KNOWN_BUILD` 和 `steam.json`，把它当成新版本，只用离线版的基线当参照。
- **只用一份真实日志**：`build/rig_logs/u1fd-unknown-noshield/DDCore.log`，batch 写 `items ["*"]`，171 个 NONE 项确认了 111 个。
  - 其中 109 个的关键词全部来自停用、不能核对或照常的行；
  - `ProtoStorageQueueWrite` 靠「停用 persist」那一行；
  - `ProtoUpdateStateInternal` 靠 `DD_LAYOUT_ASSUME_UNKNOWN` 的警告行。
- **引用无关的指令**：从 .text 中段取 4000 个函数，在每个函数里取第一条位移相等的指令，非 TABLE 的 163 项全部通过。
  - `ActorFloatSize` = 4 靠 `42AB61 movups xmm0,[rdx+4]`；
  - `ClassIdCap` = 0x40 靠 `42AF2F mov [rsp+40h],rbp`。
- 前两种合起来，171 项全部确认。
- **batch 夹带**：一份只写了一个 RVA（`42AB20`，某个函数的入口 `mov [rsp+8],rcx`）的证据，配 `items ["*"]`，确认了 52 项：全部 36 个原型项，加上所有值是 8 的项。accept 的输出不列每份 batch 确认了哪些项。
- **指令开头的检查**：0x1000、0x1001、0x1002 连续三个字节都被当成「一条指令的开头」。
- **伪造成本**：
  - 用 sed 把真实日志里的 SHA1 换掉，就能确认 111 项（`sim/forged/`）；
  - selftest 自己的 3 行夹具日志（`selftest.py:290-303`）也能通过；
  - 插件日志的运行标识不和同目录 `DDCore.log` 的比：11-25 的 `DDCore.log` 配 11-15 旧运行的 `test_combat.log`，确认了 32 项（`sim/mixed/`）。

**错值被 accept 的复现**（`confirm/sim/3_accept_wrong.txt`）：
1. 在 `tree2` 里把两项改错：`QyCurioInteractionBuff_stress` 0x18 → 0x20（Query 可写的负载字段），`ProtoStorageQueueWrite` 9 → 10。
2. `accept --confirm-template` 生成模板。
3. 用 `confirm/scripts/fill_hollow.py` 填写：163 项写无关的指令，其余进一份 batch，证据用上面那份日志。
4. `accept --confirm` 退出码 0。`DD_KNOWN_BUILD("9db2…","steam_new")`、基线、确认记录都写了。主线核对了 `tree2/tools/baseline/confirm/steam_new.json`：两项的 `observed` 分别是 `query.CurioInteractionBuffQuery`（来自「主题 query.CurioInteractionBuffQuery 停用」那一行）和 `persist`。确认人记的是用户本人的 git 身份。

**后果**：
- verify 按设计看不到 NONE 项，确认清单是它们唯一的一道关。游戏更新改了某个 NONE 项（Query 负载后移、存档函数多一个参数），清单还是旧值，照上面的办法就能确认掉。
- accept 之后，运行时不再停用 NONE 项：Query 回写写错位置，persist 的 hook 按旧的参数个数转发，直接影响存档写入。
- 被推翻的说法：第二轮简报要求「不能空洞地通过」；ADR 0035:123 说「保证确认不能空洞地通过」；08 待定事项第 3 条说「仍然要有真实的证据」。

**手册本身的矛盾**：
- 手册第 7 步举的分组确认例子是用 `test_events` 日志确认 `Ev*`、`Qy*`。但未知版本上 `events.native`、`events.query` 是停用的，`test_events` 收不到这些主题。这是按停用表推出来的，没实测，见「无法确认」。
- `test_combat` 的写操作也会被拒，只留下失败的行，而失败的行又会被子串匹配当成确认。
- 所以老实照做：事件和 Query 负载的 60 项拿不到真实证据；另外 111 项，照做本身就产生空洞确认。

**修法**：
- 运行日志：
  - 只认这个能力或主题真的执行过的行，排除停用、不能核对、照常、失败的行；
  - 插件日志的运行标识要和同目录 `DDCore.log` 的一致；
  - 证据不能来自把这个能力停用了的那次运行。
- 反汇编复核：
  - 指令要在这一项相关的函数里：依据的锚点函数、同组特征码的函数、`DD_UNVERIFIED` 点名的地址；
  - 基址不能是 rsp、rbp；
  - 没有异常目录表项的地方不接受；
  - 原型项要落在被调函数的调用点或入口上。
- batch：accept 时打印每份 batch 确认了哪些项。
- 手册：写清楚 accept 之前怎样给写能力、事件负载拿真实证据。例如先在副本里临时记为已知版本，构建、部署、跑场景，再在仓库里正式 accept。如果做不到，应修 3 的决定要重新考虑。
- selftest 的往返补三种反例：关键词只出现在停用行里、无关函数里的指令、运行标识不一致的混合日志。

#### 阻断 2：`EffectApplyResultSize` 改成推出来的 RUNTIME 项以后不再进确认清单；结果对象尾部加一个不清零的成员时 verify 通过，accept 之后写越界栈缓冲

**位置**：
- `layout.inc:434-435`：`EffectApplyResultSize` 的依据读 ApplyEffect 开头清零那一段最后一条 `mov [rcx+X],rdx` 的位移，再加 8。
- `a6bb4da` 里它是 NONE（`DD_UNVERIFIED`：「P4-0C 探针的运行核对」），每次 accept 都要确认。这一轮只有这一项改了核对方式（主线比对了两版清单的全部项）。
- `repair.accept_gate`：确认清单只收 NONE 项、同组升级的项、无法确认的项。EffectApplyResult 组只有这两个 RUNTIME 项，没有会被升级的成员；`EffectApplyResultSize` 也不是 DD_POSITIONAL。
- `combat.cpp:205`：`alignas(16) std::uint8_t res[kEffectApplyResultSize]`，作为输出参数传给游戏的 ApplyEffect。
- ADR 0036:68 写了「结构在清零之外还有别的初始化方式……时它会错」，但没写错了以后 accept 不再问、后果是写越界。08:26 把它列为待定。

**问题**：这条依据只看构造时清零的那一段。结构尾部加一个没有默认成员初始化的成员时，MSVC 不生成清零，那一段一个字节都不变，依据照样成立，值还是 0x20。

**触发条件**：
- 结果对象变成 `{int 计数; vector<uint32> guids; bool 新字段;}`，大小 0x28；
- 新字段在 ApplyEffect 返回前写入：`mov byte ptr [rax+20h],1`，紧跟在最后那条 `mov rax,[rbp-68h]` 之后；
- 开头的清零不变。

这是真实的源码改动形状：新成员不写默认值，由函数在算出结果时赋值。

**证据**（样本 `build/u1review3/mut/result_tail_flag.exe`，生成脚本 `main/gen3.py`，原地重排 ApplyEffect，下一个函数之前的填充放得下）：

```
python -B DD.ModLoader/build/u1review3/main/gen3.py result_tail_flag
python -B DD.ModLoader/tools/dd_update.py verify …/result_tail_flag.exe
  OK   EffectApplyResultSize        = 0x20  运行时 1/1          ← 真值 0x28
  结论：OK（全部通过）（退出码 0）
repair：退出码 0，replay/check_truth.py：EffectApplyResultSize ok 0x20 ≠ 真值 0x28
dd_layout_compare（第三轮 tree 的构建）：依据 118/118 成立，45 个组都成立，已知版本开关什么都不停
accept --confirm-template（副本 main/tree_acc）：171 项，全是 NONE，没有 EffectApplyResultSize
```

输出在 `mut/result_tail_flag.verify.txt`、`.tpl.txt`、`.confirm.json`，以及 `replay/r3_result_tail_flag.*`。

**后果**：
- 诚实的确认人照样看不到这一项，所以这个问题和新阻断 1 无关，就算确认机制修好了也拦不住。
- accept 之后，`combat.effect_apply` 照常可用。`G_ApplyEffect` 拿 0x20 字节的栈缓冲调 ApplyEffect，游戏写到 +0x20，越界。被 /GS 检出时进程直接终止，检不出时破坏 DDCore 的栈数据。

**修法**：
- DDCore 一侧（最省事、和清单无关）：`res` 换成足够大的清零缓冲，例如 0x100 字节；`kEffectApplyResultSize` 只用来检查上限，`static_assert` 不超过缓冲。这样大小算错也不会越界。
- 清单一侧，二选一：
  - 用户决定之前退回 NONE；
  - 保留运行时依据，另外标成「推出来的」，accept 一律要求确认。和 DD_POSITIONAL 类似进确认清单，但不依赖同组有变化。
- ADR 0036:68 补上「accept 不再要求确认、错了是写越界」。
- selftest 加这个样本。
- 08:26 列的另外两条推出来的项（`StdFunctionSize`、`StdFuncImplVtableSlots`）在 `a6bb4da` 就已经是 RUNTIME，不是这一轮的回退，但它们决定 DDCore 往游戏写的 `std::function` 的布局，用户决定时一起看。

### 应修

#### 应修 1：Listener 组跨了 5 个结构，可选的 `EventTime`、`QueryListenerEntrySize` 一变，DDCore 就整体停用

由分支 A 发现，主线核对过。

**位置**：
- `layout.inc:1019-1022` 的 Listener 组；
- 组的定义见 `layout.inc:65-71`：同一张虚表、同一个结构、同一个函数和它的原型；
- ADR 0036:29（代价）、ADR 0036:90（考虑过的取舍）。

**问题**：
- 这个组里有 ListData、ListenerEntryObj、QueryListenerEntryObj、ListenerObj、EventObj 的字段，还有 RTTI 和伪造虚表的假设，超出了组的定义。
- 必需项（`ListDataSize`、`ListenerEntry*` 等 7 项）和只影响一个桥的可选项（`EventTime` 只用于 `events.native`，`QueryListenerEntrySize` 只用于 `events.query`）在同一个组里。可选项一不成立，组规则就把必需项拖下，DDCore 整体停用。

**证据**：用 `a6bb4da` 的源码另编了 `dd_layout_compare`，和现在的对比（`cpp/old_vs_new.txt`）：

| 样本 | 改动 | a6bb4da 的已知版本开关 | 现在 |
| --- | --- | --- | --- |
| `event_time_shift` | Event 基类的时间戳从 +8 挪到 +0x10 | 只停 `events.native` | 停 `core`（DDCore 整体） |
| `query_entry_grow` | Query 的 listener 容器从 0x18 长到 0x20 | 只停 `events.query` | 停 `core` |

verify 两边一致，退出码 2。selftest 的 gate_fd 把这种结果当成预期断言。

**取舍**：
- ADR 0036 写了这个代价，也写了「组里的必需项不跟着拖下」这个没选的方案。
- 没写的是按结构拆组：Event 的时间戳、Query 的容器各自成组，或者和对应的原型、桥放在一起。这样不违背组规则的前提（同一个结构里依据成立的项也可能是错的），也不会因为一个桥的布局变化拖下 DDCore。

**后果**：
- 未知版本上，只是 Query 或 Event 基类的布局变了，DDCore、DDLua 和全部插件都停。
- 已知版本上，有别的 DLL 改了这两处代码时也一样。

**修法**：
- 按结构拆 Listener 组；
- 在 08「需要用户决定」里补上这个选项；
- gate_fd 跟着改。

#### 应修 2：组规则在未知版本上的路径没有测试

由分支 A 发现。

**位置**：
- `cpp_compare.py` 的 `gate_covers_groups` 只核对 `gate["known"]`；
- `test_main.cpp` 的 TestGroups、TestPolicy 里，组不成立的用例全部是 `knownBuild=true`。

**复现**（改坏实验 K12，`cpp/brk_summary_K12.txt`）：
1. 在副本里把 BuildGate 组规则那一段改成只在已知版本上跑；
2. `dd_core_tests` 1676 项，失败 0；10 个 exe 的 `cpp_compare` 全部一致；
3. 用 `inst_swap_amt_dur` 在这个构建上看未知版本开关：`effect_get`、`skill` 没停（`cpp/k12_swap.cpp.json`）。

**后果**：
- 组规则就是为未知版本加的：玩家被 Steam 自动更新、我们还没跑工具的那段时间。现在这段实现是对的，但以后改坏了不会有测试报。
- 方案 A 下，留下的主要是读能力读出错的值。如果用户选方案 B，它就是未知版本上唯一的防线。

**修法**：
- `gate_covers_groups` 同样核对 `gate["unknown"]`；
- TestGroups 补一条 `knownBuild=false`、组不成立的用例。

#### 应修 3：新规则里有几处分支，改坏以后自测抓不住

主线和分支 A 在源码副本里各改坏一处，跑对应的 selftest 步骤或 `dd_core_tests`、`cpp_compare`。

| 改坏（副本） | 结果 | 产物 |
| --- | --- | --- |
| `position.table_status` 一律返回 same | 抓到：getter5 修成高可信度的错值 | `brk/brk2_table_same.txt` |
| `confirm.check_run_log` 不查日志里的 SHA1 | 抓到：往返的反例被接受 | `brk/brk8_log_sha1.txt` |
| layoutfix 去掉「读到的值变了要整表没有平移」 | **抓不到**（getter5、vslot 都过） | `brk/brk1_layoutfix_table.txt` |
| `manifest.overlaps` 去掉「字段超出大小项」 | **抓不到**（gate、result_ptr8、inst_swap_amt_dur 都过） | `brk/brk3_overlap_size.txt` |
| `confirm._insn_at` 放宽「是一条指令的开头」 | **抓不到**（往返全过） | `brk/brk4_disasm_insn_start.txt` |
| C++ 组里 Blocked 的成员不停用（K2） | 单元测试抓不到，对照在默认 28 个 exe 里抓到 | `cpp/brk_K2*` |
| C++ 组里的特征码成员不停用（K3） | 只有一条查日志文字的断言抓到 | `cpp/brk_K3*` |
| `game::Resolve` 不扣下组不成立的特征码地址（K4） | **都抓不到** | `cpp/brk_K4*` |
| 组成员表两边不逐项对照 | `cpp_compare` 只比 status 和 triggers，TestGroups 只查成员总数和两个组 | 分支 A 读代码 |

另外，K1（组规则不算 Blocked）、K5 和 K6（hooked 归类改坏）、K7（不排除 external 的特征码）、K8（不算同一性失效）、K11（成员表丢掉每组最后一个成员）都被抓到。

**「组不成立时不给特征码地址」**：分支 A 用 `cpp/tree_res/res_probe` 把 exe 按节映射（只当数据），直接调用 `game::Resolve` 和 BuildGate，手工验证过实现是对的。样本 `vdtor_next_sse`：
- 改动：VectorDtor64b 后面的 vector 默认构造换成 SSE 清零。
- 结果：
  - VectorDtor64b 失效，VectorDtor64 本身成立；
  - Resolve 返回的 `vectorDtor64` 是空的，note 写明「同组 FnVectorDtor64 不成立」；
  - 已知版本停用 `combat.buff_add`；
  - 消费方 `combat.cpp:706` 要求两个地址都在。
- 证据在 `cpp/res_probe.txt`。

**修法**：
- 重叠检查加一个「修了 Guids、没修 Size」的样本：EffectApplyResult 的 Guids 修到 0x10、Size 还是 0x20，应当报超出大小项；
- 给 Resolve 加一个映射映像的测试（res_probe 的做法），或者让 `dd_layout_compare` 输出被扣下的地址；
- `cpp_compare` 比较组成员表；
- confirm 的单元级反例：非指令开头的 RVA、无关函数里的指令；
- layoutfix 那一道虚表守卫在现在的表上是冗余的兜底，可以只写进注释，不强求样本。

### 备注

1. **重叠检查的宽度登记有缺口**（`layout.inc:1074、1092、1096、1102、1117`）。现在都还没有会被修错的情形，但重叠检查管不到下面这些：
   - `InstAdditional` 是 25 个 vector 的数组，只登记了第一个（0x18）。`InstClearOnRule` 被修进数组范围里、`InstAdditionalCount` 和 `InstClearOnRule` 不一致，都查不出来。
   - 内嵌的子对象写成宽度 1：`ActorMaxHpStat`、`RosterAlt`、`EntryHero`、`RaidBattle`、`RaidPvpName`。
   - 没进任何 DD_FIELDS 的 OFFSET 项：6 个 `MapNode*`（RUNTIME、不在组里）、`Skill*`、`Ev*`/`Qy*`、`Ugc*`。
   - 修法：宽度允许写成「项 × 项」（`InstAdditionalCount * StdVectorSize`），子对象登记大小或写保守值。
2. **`GameTextCap` 在 BuffInstance 组里**：它是 Effect、技能也用的公共宽度项。Instance 组不成立时，`combat.effect_get`、`combat.skill` 跟着停：DDShield 那次的已知版本自检就是这样。方向安全，但停的范围比结构本身宽。
3. **`align.code_tail_anchor` 解码不到要读的指令时按「有锚」处理**（`align.py:159`）。正常代码走不到，算 skip 当通过的一处残留。
4. **模板的退出码和提示不一致**（分支 B，`repair.cmd_accept`）：只有要 `--allow-optional` 的项、没有一律拒绝的项时，模板也返回 2，并提示「填好确认清单也接受不了」。实际上 `--allow-optional --confirm` 能接受，例如 `hook_entry.exe`（`confirm/bind/4_hook_template.txt`）。ADR 0035:72 和手册第 7.1 步写的是「有一律拒绝的项时」才返回 2。
5. **主题表的数字没有这一轮的证据**（分支 A、B）：
   - ADR 0036:96–98 和 08 待定事项第 1 条说「150 个主题只剩 4 个可用」，并说 FD 的 `u1fd-unknown-noshield` 和 FA 时相同。
   - FD 的四次运行都没导出主题表。各目录 `stale_not_this_run/topics.json` 是 11-19 19:24 的旧文件，和 `u1fa-unknown/topics.json` 逐字节相同。
   - 「停用 10 个能力」有 FD 的日志为证，主题数只有 FA 时的证据。
6. **确认人和追溯**（分支 B）：
   - 确认人取 guest 的 git 身份，代理跑 accept 时记录里写的也是用户本人（selftest 往返的确认记录里就是 `InuiDame <…>`）；
   - 证据文件和确认清单都在 `build/` 下，不进仓库，记录里只有 sha256。`build/` 清掉以后，手册第 7 步第 4 条说的事后核对做不到。
7. **可选特征码当必需项的锚点，ADR 0036:74 和 08 只列了两条**（分支 A）：漏了 `ClassNameStride`（必需，不在任何组里）。它的依据 1 锚在可选的 `QueryClassNames` 上，那条特征码失效时 DDCore 整体停用。这是静态推断，没构造样本；已列的两条（`qla_frame`、`mclass_flag_f98`）实测过，`a6bb4da` 和现在都是 DDCore 整体停用。
8. **ADR 0036:70「DDCore 在加载器加载完旧式 DLL 之后才核对」不成立**（分支 A）：
   - 代码：`loader/dllmain.cpp` 的 ModLoaderThread 先 `Sleep(1500)` 再在自己的线程里加载 DLL，DDCore 由主线程上的 `CreateAppSystems` detour 启动，两边没有同步。
   - 日志：u1fd-selfcheck 里「DDShield 加载成功」在「CreateAppSystems 命中」之前，-noshield 里顺序相反。
   - 同一个测试目录每次运行的停用结果可能不同，之后才打的补丁 DDCore 看不见。08:17「它在 DDCore 核对之前改了……」和 ADR 0036:27「已知版本上全部组都成立」也要改成「取决于先后」。按 ADR 0017，这不算共存问题。
9. **「组不成立时不给特征码地址」在现在的清单下走不到「必需特征码被扣下」这条路**（分支 A）：没有必需特征码会被组里别的成员拖下，所以 Resolve 因此返回 false 的分支只有代码，没有样本。和应修 3 的 K4 一起补测试即可。

## 无法确认的问题

- **未知版本上 `test_events` 能不能收到事件负载主题**：按 ADR 0036 的停用表和 FD 日志里的「停用 events.native / events.query」推出来是不能，没启动游戏实测。缺一次未知版本下跑 `deploy events` 场景的 `test_events.log`。这决定新阻断 1 里「事件和 Query 负载拿不到真实证据」是否成立。
- **accept 之前怎样给写能力、事件负载拿真实运行证据**：手册里没写，两个分支和主线都没找到不靠伪造的办法。
- **旧式 DLL 打补丁和 DDCore 核对的先后**：只有两次运行的日志，不知道在不同机器上怎么分布。
- **真实更新里这些形状出现的概率**：结果对象尾部加不清零的成员、Event 基类或 Query 容器的布局变化，都缺真实的新旧 exe。
- **两份新构建互相当参照**（审核 B 遗留）：仍然没有同一份新代码的两个构建。按代码，accept 了一份之后另一份会拿它当参照；这时参照本身是 accept 过的，风险落在新阻断 1 上。
- **`EventTime`（ListenerEntryVtable 槽 1）的同形状替换**：没构造样本。那个槽里的函数形状复杂（cmp、je、两次 mov），出现同形状新函数的可能小。HeroClass、MonsterClass 由 getter5 覆盖：槽 6 变成原来的 GetId，判对不上，报 MANU。

## 查过没有发现问题的范围

- **完整 selftest**：`dd_update.py selftest --out build/u1review3/selftest` 全部通过，退出码 0，3157 秒。
  - 盲定位两个方向错误都是 0；
  - 16 个样本断言全过；
  - 往返在副本里编译了 DDCore，accept 往返和 9 种确认反例都按预期；
  - gate 全过；
  - 对照 28 个 exe 全部一致，含组级结论；
  - 仓库里的清单和基线没有变化。
- **已知版本**：
  - Steam 版、离线版 verify 退出码 0；
  - 基线两次生成和仓库里的 `steam.json`、`nosteam.json` 的 sha256 都相同（`main/bl1`、`bl2`）。
- **审核 B 全部变异 exe 的重放**：共 11 个：getter5、inst_swap_amt_dur、result_ptr8、copy_merge、effect_shift_150、hook_prologue、inst_bool_ae、inst_int_4c、vt_insert_30、vt_swap_36_37、vt_swap_50_51。verify、repair、C++ 都跑了，按审核 B 的真值逐项核对，没有修错，也没有把错值判通过（`replay/check_truth.py`）。
- **游戏内证据**（分支 A）：
  - DDShield 确实改了依据所在的字节：u1fd-selfcheck 的 textdiff 记录 `479F49 len=7 old=418b87f4000000`，正是 InstRuleHash 依据的命中位置。把这 7 字节写进 Steam 版副本离线复现，已知版本停 7 个能力加 `buff.*`，未知版本停 13 个能力，和两次日志逐项相同（`cpp/res_probe_shield.txt`）。
  - 两次 -noshield 运行：已知版本 118/118 成立、45 个组全部成立、不停用；未知版本和 u1fa-unknown 相同。
  - 日志里的计数（62 条特征码、118 条依据、282 项、45 个组）和当前源码一致。
  - 部署的 DDCore.dll、DDLua.dll、dbghelp.dll 的 SHA1 和主 build 18:28 的产物相同，之后没有更新的源码。
- **C++ 一侧**（分支 A）：
  - `EvaluateGroups` 和 `group_verdicts` 逐条语义一致：Blocked、rel 或 sig 是同一性失效的特征码、external、LOADER；
  - BuildGate 对跨组成员重复停用没有副作用；
  - `ApplyTopicGate` 在 CreateCombat、CreatePersist 之后、LoadPlugins 之前；
  - 干净副本 `xmake build -a` 全部目标通过，`dd_core_tests` 1676 项失败 0。
- **锚定**：
  - 全部依据在 Steam 版上过清单检查和 `code_tail_anchor`；
  - 周期 3–6 的串只有 EffectDotBurn、EffectDotStress，有字面量邻居兜底；
  - repair 重新生成的模式也过这两道检查（`regen.anchored`），accept 先做清单检查。
- **手册走查**（分支 B）：
  - inst44 在副本里走了第 2 到 7.1 步，Steam 版冒充新版本走了第 7.1 到 7.3 步；
  - 行的写法（`OVLP`、`GFAIL`、`GRP`、`NOBL`、`UNKN`）和退出码都和手册一致。
- **`templates/native/README.md`**（分支 B）：第 2 到 6 步全部实际跑过（`confirm/sdk/`），frame.exe 上的输出和说明一致。
- **文档**（分支 B）：
  - ADR 0035 的计数（28 个结构、91 个字段、17 个位置型项、45 个组）和清单一致；
  - ADR 0036 里 EffectApplyResultGuids 的说法和 `layout.inc:434-437` 一致；
  - `02-architecture.md`、`knowledge/README.md` 的「维护」和实现一致；
  - 08 的提交状态、测试目录的部署方案和 `dbghelp` 哈希和 git、rig 日志一致；
  - 不一致的已列在上面。

## 审核产物（guest `DD.ModLoader/build/u1review3/`）

- `selftest/`、`selftest.txt`：完整 selftest。
- `tree/`、`build_tree.log`：当前源码的干净副本和全部构建产物（没改过）。
- `main/`：
  - 主线的脚本：`gen3.py`（新变异样本）、`anchor_scan.py`、`structs.py`；
  - accept 用的副本 `tree_acc/`；
  - 已知版本的 verify 和两次基线（`bl1/`、`bl2/`）。
- `mut/`：`result_tail_flag.exe` 和它的 verify、确认模板（新阻断 2）。
- `replay/`：审核 B 全部变异 exe 的重放（verify、C++、repair）和 `check_truth.py`。
- `sf1/`：应修 1 的重放。
- `brk/`：主线的 5 个改坏实验（每个一个副本加 selftest 输出）。
- `cpp/`：分支 A 的变异样本、改坏实验 K1–K12、`a6bb4da` 的对照构建（`tree_old/`、`old_vs_new.txt`）、`res_probe`。
- `confirm/`：分支 B 的副本（`tree1` 手册走查、`tree2` 带错值已 accept、`tree3` 干净）、脚本和输出（`walk/`、`sim/`、`bind/`、`sdk/`、`wrap/`）。
