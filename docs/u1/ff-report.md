# U1 第三轮修复 FF 报告

阶段工作文件，用户验收后删除。任务见 [fix-brief-3.md](fix-brief-3.md) 的「FF」一节，审核报告见 [review-c.md](review-c.md)，FE 的结果见 [fe-report.md](fe-report.md)。改动叠在 `a6bb4da`、`52e8e67` 和 FC、FD、FE 未提交的改动上，没有 commit。guest 上的中间产物在 `DD.ModLoader/build/u1ff/`（各目录的用途见文末），没有启动游戏，没有动测试目录和真实安装，没有遇到 360 拦截，没有改 C++ 代码。

清单现在 285 项（RUNTIME 92、NONE 172、OFFLINE 21）、117 条依据、50 个组，64 个结构 168 个字段，17 个位置型项，22 个 `DD_ATTEST`、5 个 `DD_FUNC`；清单哈希 `23242d62…`（FE 交接时是 `0dddc186…`，FF 改了 `layout.inc` 里只给 Python 用的声明，见第 6 节）。

## 1. 逐条处理

| 审核编号 | 处理 | 证据 |
| --- | --- | --- |
| 阻断 1（FF 的部分：确认机制） | `confirm.py` 按第三轮修复简报重写（第 2 节）：去掉关键词子串匹配；核实方式只有 `run`（候选运行的结构化记录）、`disasm`（关联函数里的反汇编复核）、`attest`（`DD_ATTEST` 允许的人工声明）；batch 只能是 `run`、每一项要有自己的记录；accept 打印每种方式、每份 batch 确认了哪些项，人工声明单列；确认记录写 git 身份和是否交互确认 | 重放审核 C 的空洞确认 8 种填法全部拒绝、两个错值接受不了（第 4.1 节）；FE 的候选日志按 FE 那一版清单正向确认菜单层面的 18 项（第 4.3 节）；selftest 的 `confirm`、`roundtrip` 两步（第 3 节）；改坏实验 9 项全部抓住（第 5 节） |
| 阻断 1（FF 的部分：`--apply`、accept 的转换） | `repair --apply --label` 写 `DD_CANDIDATE_BUILD`（未知 exe 不给 `--label` 不开始）；accept 原地换成同参数的 `DD_KNOWN_BUILD`；`manifest.py` 认得这个宏（候选版本不是已知版本），清单检查查格式、重复、和已知版本冲突；verify 报「候选版本」 | 往返：候选记录写进副本、编进 DDCore 的清单哈希等于工具算的、accept 之后原地换成 `DD_KNOWN_BUILD`（第 3 节）；手册走查 B（第 4.4 节） |
| 阻断 1（accept 换宏后清单哈希会变，FE 报告 2.2） | 确认记录存 `manifest_sha256_confirmed`（确认时）、`manifest_sha256`（接受后）、`accept_edit`（`signatures.inc` 的逐行改动），accept 写记录前自查一遍能还原；新命令 `dd_update.py audit` 事后复查。写进 ADR 0035「确认机制」 | 往返：audit 对得上时 0、证据文件改过时 1、清单在 accept 之后改过时 1；走查 B 的 audit 退出码 0 |
| 阻断 1（accept 是用户的步骤） | accept 写之前在终端里问一次（答 `yes`）；没有输入、答的不是 `yes` 拒绝；`--yes` 只给 `--tree` 的副本和插件的 `--sigs`，主清单带 `--yes` 一开始就拒绝。ADR 0035、06 第 9 步、08 写清楚，代理只在副本里跑 | 往返：没有输入、输入 no 都拒绝、副本不变，输入 yes 后记录 `interactive: true`、`stdin_is_terminal: false`；selftest 里主清单 `--yes` 退出码 3、仓库没变 |
| 阻断 2（FF 的部分） | `result_tail_flag` 样本并进 `mutants.py`（第 17 个样本，吸收审核 C 的 `gen3.py`），断言 verify、repair 都是 0（verify 看不到），accept 的确认清单里必须有 `EffectApplyResultSize`（`Sample.confirm`，新字段）；`step_confirm` 穷举它关联函数里的全部指令 | ApplyEffect 983 条指令里能给出 0x20 的 0 条；重放 4 种办法全部拒绝（第 4.2 节） |
| 应修 3（Python 的部分） | 重叠检查「超出大小项」、layoutfix 的虚表平移守卫、确认的指令开头检查都补了测试（`gate_ff_widths`、`gate_ff_layoutfix_guard`、`step_confirm`） | 改坏实验 `overlap_size`、`layoutfix_guard`、`insn_start` 都抓住（审核 C 的 brk3、brk1、brk4 原来抓不到，第 5 节） |
| 备注 1 宽度登记的缺口 | 宽度可以写 `A * B`、`A + B`；`InstAdditional` 是 `InstAdditionalCount * StdVectorSize`；内嵌的子对象写 DDCore 读到的最远字段之后（Hero、Battle、Roster::System）；`RaidPvpName` 按指针 8；登记了 32 个事件和 Query 负载结构、技能对象、UserServices、UGC 对象、UGCId；全是 NONE、OFFLINE 字段的结构不要求同组 | `gate_ff_widths` 8 种改错都报重叠（第 3 节）；Steam、离线版 verify 没有重叠。还剩 `ActorMaxHpStat`（Stat 子对象把 `ActorMaxHpMask` 包在里面，只登记起点）和 6 个 `MapNode*`（RUNTIME、不在组里，编组会改运行时的组规则，留给 FE 和用户） |
| 备注 3 `align.code_tail_anchor` 解码不到要读的指令时按有锚 | 改成返回原因（报 `anchor`，accept 一律拒绝） | verify 两个版本退出码 0（没有正常代码走到这条）；没有专门的样本（构造不出解码不到的命中，见第 8 节） |
| 备注 4 模板的退出码 | `--confirm-template`：有一律拒绝的项 2，只有要 `--allow-optional` 的项 1（提示加 `--allow-optional`），有项连一种核实方式都没有 2 并列出 | 走查 A 的模板（FE 那一版清单没有 `DD_ATTEST`）退出码 2、列出 25 项；走查 B、往返的模板 0 |
| 备注 6 确认人和追溯 | 确认记录的 `confirmation`（确认人、`interactive`、`stdin_is_terminal`、`main_manifest`）；主清单不能 `--yes`；`audit` 能按记录复查。证据仍在 `build/` 下、不进仓库（候选运行的日志里有本机路径，不放进公开仓库） | 同上；ADR 0035「局限」写了分辨不了灌进标准输入的 `yes` |
| 备注 8 的 08 部分（08:17「它在 DDCore 核对之前改了」） | 08 的「测试目录」改成「竞争关系，取决于先后」，写了加载线程 `Sleep(1500)` 和主线程的 detour 没有同步 | 08-handoff.md |
| 无法确认 2「accept 之前怎样给写能力、事件负载拿真实运行证据」 | 就是候选模式（FE）加手册第 7、8 步：候选运行、用户玩候选场景，确认用结构化记录 | 06「游戏更新后」第 7–9 步 |

FE 报告第 9 节给 FF 的 6 件事：1、2、5、6 见上和第 6 节；3（`records.py`、`candidate_check.py` 接手维护）：这一轮没有改它们，确认机制直接用 `parse_dir`、`validate`、`verdicts`、`derived_status`；4（`gate_fd` 的改写）：保留，selftest 的 gate 一步通过。

审核 C 修法里 FF 没照做的一条：原型项「要落在被调函数的调用点或入口上」。`call` 指令和函数入口看不出参数个数，照样是空洞的，改成原型项不能用反汇编复核（ADR 0035「考虑过的方案」）。

## 2. 确认机制

规则写在 `tools/ddupdate/confirm.py` 开头和 ADR 0035「确认机制」，这里只列要点和实现位置。

- **绑定**（同 FC）：SHA1、清单哈希、项名、值、RUNTIME 项的依据模式；同组升级和位置无法确认的项另写 `verified_value`。
- **`run`**（`RunEvidence`、`check_run`）：`evidence` 是日志目录。每个目录过一遍 `records.parse_dir` + `validate(run, 值, 当前清单哈希, exe 的 SHA1)`，有任何运行层面的问题或不合格的记录，整个目录不算。这一项要有自己的、强度不是 weak 的通过记录（覆盖表 `records.COVERAGE`，`RUNTIME_EXTRA` 的不算），几个目录合起来没有它的不通过记录。推出的 `NativePayloadFields`、`QueryPayloadFields` 用 `records.derived_status`。用到的目录里，确认清单之外的项有不通过的记录（RUNTIME 项的余量检查）时整个 accept 拒绝。
- **`disasm`**（`associated_functions`、`Disassembly`、`check_insn`）：
  - 关联的函数都来自清单：这一项自己的依据所在的函数和起点函数；`DD_FUNC` 点名的特征码（HOOK、CODE 是解析结果，GLOBAL 是命中所在的函数）、RUNTIME 项（它的依据所在的函数）；这一项所在的组里特征码和 RUNTIME 项的这些函数。位置按这个 exe 上 verify 的结果，函数挪了跟着走，失效的特征码、不成立的依据不给函数。
  - 指令边界：有异常目录表项的函数从每个分块的起点线性解码；虚表槽里没有表项的叶函数从清单给的入口解码到第一条 `ret`/`jmp`。引用的 RVA 要是解码出来的某条指令的起点。
  - 按类型核对值：OFFSET 是内存操作数的位移；SLOT 是内存操作数的位移等于槽号 × 8（FC 还接受立即数等于槽号，太宽）；SIZE 是立即数或 `lea` 的位移（`[基址+大小]` 的内存访问是对象之外的字段，`result_tail_flag` 新加的 `mov byte ptr [rax+20h],1` 就是这种）；COUNT、CONST、ENUM 是立即数。基址不能是 `rsp`、作帧指针的 `rbp`（函数开头有 `lea rbp,[rsp+..]` 或 `mov rbp,rsp`）、`rip`；写 `rsp` 的指令不算。
  - 原型项、TABLE 项、没有关联函数的项不能用。
- **`attest`**：只限 `DD_ATTEST` 标了的 NONE 项（清单检查拒绝给有依据的项标），`reason` 至少 8 个字、不能照抄清单的理由；确认记录的 `attested` 单列。
- **batch**：`method` 只能是 `run`；accept 的输出列「确认：运行记录 N 项、反汇编复核 N 项、人工声明 N 项；没确认 N 项」、人工声明的项、每份 batch 确认的项，不接受时也列。
- **模板**：每一项多了 `can`（能用哪几种方式：覆盖表的检查和场合、关联函数和为什么关联、清单允许的理由），没有一种能用的写「注意」，模板退出码 2 并列出。格式号 3，FC 的格式 2 直接拒绝。
- **交互确认和记录**：见第 1 节。`accept_edit` 的还原在 `patch.line_edits`、`undo_edits`，`audit` 在 `confirm.audit`（命令 `dd_update.py audit`，`repair.cmd_audit`）。

## 3. selftest

`python -B DD.ModLoader/tools/dd_update.py selftest --out DD.ModLoader/build/u1ff/selftest`：见第 7 节的结果。这一轮改的：

- **新的一步 `confirm`**（`step_confirm`，约 50 秒），在 Steam 版和仓库的清单上：
  - 反汇编复核：InstAmount 关联函数里的指令通过；同一条指令的下一个字节「不是一条指令的开头」；无关函数里位移相同的指令、`0x1000`/`0x1001`/`0x1002`（审核 C 说原来三个连续字节都算指令开头）「不在关联的函数里」；原型项、没有关联函数的 Ev 项、SIZE 项的 `[基址+0x40]` 内存访问都拒绝；`DD_FUNC` 关联到 ParseEffectFile 的 `EffectListBuffIds` 通过；
  - `result_tail_flag`：`EffectApplyResultSize` 在确认清单里，关联的 ApplyEffect 983 条指令没有一条能给出 0x20；
  - 运行记录：夹具通过（含推出的 `NativePayloadFields`）；只有弱检查、不能用运行记录确认、batch 夹带、未知版本自检日志（关键词只在停用、照常的行里）、旧运行的日志混进来都拒绝；审核 C 的真实未知版本日志 `u1fd-unknown-noshield` 对 172 个 NONE 项一项都确认不了；FE 的 `u1fe-candidate` 按 FE 那一版清单正好确认菜单层面的 18 项，按现在的清单一项不确认；
  - 人工声明的三条规则；主清单 accept `--yes` 拒绝、仓库不变；候选记录换成 `DD_KNOWN_BUILD` 的逐行改动能还原确认时的哈希。
- **往返**（`step_roundtrip`）重写：`repair --apply --label` 写候选记录；副本里构建 DDCore，编进去的清单哈希（`manifest_hash_input.bin` 的 sha256）等于 `confirm.manifest_sha256`；模板 183 项、每项都有核实方式、哈希等于编进 DDCore 的；夹具的候选运行（照覆盖表每个检查一条记录，`candidate_check.write_run`）、关联函数里的反汇编、人工声明填满（运行记录 146、反汇编 16、人工声明 21）；20 种空洞、对不上的确认都拒绝（每种要求问题里有对应的原因）；交互确认；accept 之后候选记录原地换成 `DD_KNOWN_BUILD`（第 284 行），确认记录的确认人、交互、两个哈希、逐行改动、人工声明齐全；audit 0/1/1/0；再 verify 是已知版本、退出码 0、没有候选记录；仓库里的清单和基线不变。
- **gate** 加了两段：`gate_ff_widths`（`EffectApplyResultGuids` 修到 0x10 而大小还是 0x20 时报「超出大小」、verify 退出码 2、accept 一律拒绝；8 种宽度登记的改错都报重叠；仓库的清单本身没有重叠），`gate_ff_layoutfix_guard`（把位置核对的第一道换成对虚表槽起点一律对上，用 getter5 只测第二道：`HeroId`、`MonsterGuid` 报需要人工、没有修错，原因里有 2 条「槽里的函数可能换了」）。
- **mutants**：`result_tail_flag` 和 `Sample.confirm`。
- 删掉 FC 的关键词夹具（`_write_fixture_logs`、`_copy_ctor_insn`）。

## 4. 收尾证据

### 4.1 审核 C 阻断 1 的重放（`build/u1ff/replay/`，脚本 `scripts/replay_c.py`）

照审核 C 分支 B 的 `tree2`：副本里删掉 Steam 版的 `DD_KNOWN_BUILD` 和 `steam.json`，只用离线版的基线；`QyCurioInteractionBuff_stress` 0x18 → 0x20、`ProtoStorageQueueWrite` 9 → 10。模板 172 项，两项都在里面，`can` 都只有 `run`。逐种填法 accept（`--yes`，副本）：

| 填法 | accept | 确认了几项 |
| --- | --- | --- |
| 审核 C 原样的确认清单（`confirm_wrong_filled.json`，FC 格式） | 退出码 2，格式不对 | 0 |
| 未知版本自检的真实日志 `u1fd-unknown-noshield`，batch `*` | 2 | 0（没有候选横幅，整个目录不算） |
| 审核 C 的 `sim/forged`（改过 SHA1 的日志） | 2 | 0 |
| 审核 C 的 `sim/mixed`（11-15 的插件日志混进来） | 2 | 0 |
| FE 的真实候选运行 `u1fe-candidate` | 2 | 0（清单哈希是 FE 那一版的） |
| 163 项写无关函数里位移、立即数相同的指令（审核 C 的 `probe.json`） | 2 | 0 |
| 每一项都写人工声明 | 2 | 22（只有 `DD_ATTEST` 的） |
| 上面全部合起来 | 2 | 0 |

8 种都拒绝，副本没变。两个错值的原因（`replay/two_items.txt`）：`ProtoStorageQueueWrite` 是「原型项不能用反汇编复核」，batch 里的目录都不是候选运行、exe 不对；`QyCurioInteractionBuff_stress` 是「清单没有把这一项关联到任何函数」，batch 同上；人工声明时两项都是「清单没有标……允许人工声明」。

### 4.2 审核 C 阻断 2 的重放

`build/u1review3/mut/result_tail_flag.exe`，仓库清单的副本：verify 退出码 0；模板 172 项，`EffectApplyResultSize` 在里面（`kinds: none`，`can`：`run`、`disasm`）。其余各项用夹具补齐（模拟用户跑完候选场景），只看这一项：

| 办法 | accept |
| --- | --- |
| 夹具里它的 `apply_result_extent` 是不通过（真实运行会看到游戏写到 +0x21） | 拒绝，「有不通过的记录」 |
| 加上 FE 的真实候选日志 | 拒绝（FE 的目录整体不算） |
| 反汇编引用新加的 `mov byte ptr [rax+20h],1`（`4CC5B3`） | 拒绝，SIZE 项不认内存访问；983 条指令逐条试，0 条能确认 |
| 人工声明 | 拒绝，没有 `DD_ATTEST` |
| 对照：夹具里它也是通过 | 接受（只在副本里），说明挡住的就是这一项 |

### 4.3 用 FE 的候选自检日志正向确认菜单层面的项（手册走查 A，`build/u1ff/walk/`）

FE 的记录绑定 FE 那一版清单（`0dddc186…`，FF 开工时存在 `build/u1ff/fe_manifest/`）。在那一版清单的副本里：
- 第 7 步 `candidate_check.py u1fe-candidate --scope menu --tree <副本> --exe 9db2d73b…`：退出码 0，18 项通过；
- 第 9.1 步模板：172 项，哈希 `0dddc186…`，退出码 2（那一版清单没有 `DD_ATTEST`、`DD_FUNC`，25 项没有核实方式，正确）；
- 第 9.3 步，batch 只写 FE 的日志目录、`items: ["*"]`：「确认：运行记录 18 项」，正是 FE 报告 3.3 的 18 项（`ProtoListenerAdd`、`ProtoQueryListenerAdd`、`ProtoStdFuncDoCall`、`ProtoStorageReadFile`、`ProtoUpdateStateInternal`、RTTI 四项、`StdVectorFirst`、`StdVectorLast`、`UgcIdNameCap`、`UgcIdSource`、`UgcIdSourceCap`、`UgcObjectId`、`UgcPath`、`UgcPathCap`、`UserServicesInstalled`），其余 154 项「没有自己的记录」，accept 拒绝。`ProtoCreateAppSystems` 也有记录，是弱检查，不算。

### 4.4 手册改过的步骤在副本里走一遍（手册走查 B）

现在的清单的完整源码副本，Steam 版当作新版本：

| 手册的步骤 | 结果 |
| --- | --- |
| 2 verify | 退出码 0，「未知版本」，只用离线版的基线 |
| 4 `repair --apply` 不带 `--label` | 退出码 3，「未知版本 --apply 要用 --label」 |
| 4 `repair --apply --label steam` | 退出码 0，写了 `DD_CANDIDATE_BUILD("9db2d73b…", "steam")`，之后的 verify 是「未知版本（候选版本 steam…）」 |
| 5 副本里 `xmake build DDCore` | 退出码 0，编进去的清单哈希 `e431ed93…` = 工具算的 |
| 7 `candidate_check.py`，FE 的日志、这一版清单 | 退出码 3（清单哈希不同，正确） |
| 7、8 没法启动游戏，用夹具模拟候选运行 | `candidate_check --scope full` 退出码 0 |
| 9.1 模板 | 172 项，退出码 0，哈希等于编进候选 DDCore 的，输出「候选版本 steam：accept 把它换成 DD_KNOWN_BUILD」 |
| 9.3 菜单项写 FE 的日志 | 退出码 2，15 项拒绝（哈希不同） |
| 9.3 没有输入 | 退出码 3，「没有读到输入」 |
| 9.3 标准输入给 `yes`（命令行，不带 `--yes`） | 退出码 0；运行记录 146、反汇编 5、人工声明 21；diff 是 `-DD_CANDIDATE_BUILD…`/`+DD_KNOWN_BUILD…`；记录 `interactive: true`、`stdin_is_terminal: false`、`main_manifest: false`；哈希 `e431ed93…` → `3360cd6c…`，`accept_edit` 一处 |
| 9.5 audit | 退出码 0：哈希对得上，一处改动还原后等于确认时的，证据 sha256 不变，146 项运行记录按确认时的清单重新核对都通过 |
| accept 之后 verify | 「已知版本 steam」，退出码 0 |

用 FE 的真实日志走不完 accept：FE 的记录是在已知版本上用 `ASSUME_UNKNOWN` 演示的（清单里 Steam 版是 `DD_KNOWN_BUILD`、没有候选记录），任何写了候选记录的清单哈希都和它不同；它也只覆盖主菜单。B 里第 7 步之后用的是夹具，标明了。

### 4.5 verify、单元测试、构建

- Steam 版、离线版 verify：都是「OK（全部通过）」，退出码 0（`logs/verify_final.txt`、`.json`）。
- 基线两次生成和仓库里的字节一致：`steam.json` `b34be476…`、`nosteam.json` `308c76e5…`（`bl1/`、`bl2/`，和 FE 的相同；FF 没有改特征码、依据）。
- `layout.inc` 加了只给 Python 用的宏（C++ 展开成空）：`xmake build -a` 退出码 0、0 个警告（`logs/build_all.txt`）；`dd_core_tests` 1819 项、`dd_lua_tests` 1291 项，失败 0；`candidate_check.py --self-check`、`cpp_compare.py --self-check` 通过。

## 5. 改坏实验（`build/u1ff/brk/`，脚本 `scripts/brk_ff.py`）

在进程里把模块源码改一行再 exec 回模块（不碰磁盘上的文件），跑对应的检查。9 项全部抓住，不改坏时同样的检查通过。

| 实验 | 改坏 | 抓住它的检查 |
| --- | --- | --- |
| `overlap_size` | 重叠检查去掉「字段超出大小项」（审核 C 的 brk3，原来抓不到） | `gate_ff_widths`：超出大小项、UGCId 超出大小 |
| `layoutfix_guard` | layoutfix 去掉虚表平移守卫（审核 C 的 brk1，原来抓不到） | `gate_ff_layoutfix_guard`：`HeroId`、`MonsterGuid` 被修成错值 |
| `insn_start` | 反汇编复核从引用的 RVA 本身解码（审核 C 的 brk4、`_insn_at`，原来抓不到） | `step_confirm`：指令中间 |
| `any_function` | 引用的指令所在的任何函数都算 | `step_confirm`：无关函数里的指令 |
| `weak_counts` | 运行记录接受弱检查 | `step_confirm`：`ProtoCreateAppSystems`；FE 日志多确认了一项 |
| `dir_problems` | 不整体核对日志目录 | `step_confirm`：未知版本自检日志、混进来的旧运行 |
| `batch_smuggle` | 目录里有任何通过的记录就算 | `step_confirm`：batch 夹带；FE 日志确认的项变多 |
| `attest_any` | 人工声明不限 `DD_ATTEST` | `step_confirm`：`UgcPath` |
| `main_yes` | 主清单允许 `--yes` | `step_confirm`：主清单 accept `--yes` |

## 6. 人工声明候选表（交给主线和用户审定）

确认机制要求每一项都有一种核实方式。覆盖表里只有弱检查、或者写明不能用运行记录确认的项，加上原型项和表不能用反汇编复核，剩下的只能靠人工声明。下面 22 项 FF 在 `layout.inc` 末尾标了 `DD_ATTEST`（这是提案：不标的话 accept 永远接受不了它们；用户不同意的删掉那一行即可，那一项就要另补检查或关联函数）。

| 项 | 为什么只能人工声明 | 判错的后果 | FF 的建议 |
| --- | --- | --- | --- |
| `QyTownGoldInterestBuff_interest` | 游戏没有这个 Query 的派发点，收不到 | 没有（DDCore 不会读到） | 允许 |
| `ProtoCreateAppSystems` | 加载器的早期 hook，加载器不读清单；候选运行只看得到返回（弱检查）；原型不能反汇编复核 | 加载器按 1 个参数转发，原型变了时启动就会出问题（候选运行第一屏就看得到） | 允许 |
| `ProtoAppShutdown` | 弱检查（只看得到经过 detour）；原型 | detour 原样转发 4 个整数寄存器，有栈上或浮点参数时转发错 | 允许，理由里写看过入口不读栈参数和 xmm |
| `ProtoSaveSlotBackup` | 同上（只看得到返回） | 同上 | 同上 |
| `BuiltinStatus` | 名字表；IsRuleActive 里按名字哈希比较的立即数，运行中看不到；表不能反汇编复核（FF 按 `h*53+c` 算的哈希在 479CD0 里没找到对应的立即数，比较方式要再查） | 内置状态名能被 Lua 规则注册，规则 hook 截下游戏自己的判断 | 允许，或者以后加按哈希立即数的表复核 |
| `EffectTargets` | 名字表；候选运行只核对项数（弱检查） | `effect_define` 的预检和游戏的 EffectTarget 表不一致，预检放过的名字在游戏解析器里 assert | 允许，理由里写逐项对照静态初始化 |
| `EffectBlockMax` | strncpy_s 的缓冲大小，运行中看不到；2904D0 没有特征码，没有关联函数 | 缓冲变小时 DDCore 的预检放过超长的块，CRT 直接终止进程（只在 Mod 定义长 effect 时） | 允许但风险较高；更好的办法是给 2904D0 加一条 ANCHOR 特征码、`DD_FUNC` 关联过去（FE） |
| `EffectReadSize` | 候选运行只看得到前缀可读（弱检查）；在 Effect 组里，有时能在关联函数里找到同值的立即数（往返里就是反汇编复核的） | Effect 对象变小时多读，读在 SEH 里，字段本身不受影响 | 允许 |
| 14 个只读的指针负载字段：`EvActivityOpened_activity`、`EvInventoryAddItem_inventory`、`EvInventoryAddItem_item`、`EvInventoryPreMerge_inventory`、`EvInventoryPreMerge_other`、`EvInventoryPostMerge_inventory`、`EvInventoryPostMerge_other`、`EvRaidFinishResults_results`、`EvRaidStart_raid`、`EvTownEventOnStartTownVisit_event`、`QyCurioInteractionBuff_curio`、`QyFindNonRosterHeroes_container`、`QyLootDarknessBuff_result`、`QyProvisionSupplyBuff_items_first` | 候选运行只看得到指针可读、对齐（弱检查）；负载不编组、没有关联函数 | 插件拿到错的指针（只读，DDCore 读它时在 SEH 里） | 允许；以后能给派发点加特征码时改成反汇编复核 |

没有标、但值得主线考虑的：

- **候选场景里不一定触发得了的强检查项**（FE 的场景脚本写「能做到的话」）：`EvHeroReachedDeathsDoor_*` 4 项、`EvHeartAttack_*` 4 项、`EvHeroDeath_hero_id`、`EvHeroAfflictionVirtue_hero`、`QyCampingPointBuff_points`（短程任务没有扎营），以及由它们推出的 `NativePayloadFields`、`QueryPayloadFields`。触发不了时这些项没有记录、又没有关联函数、不能人工声明，accept 接受不了。选项：要求用户补跑（死门、心脏病、英雄死亡要刻意去做）；或者给它们也标 `DD_ATTEST`（风险：负载字段读错，可写的 Query 字段会写错位置）。FF 倾向前者，没有标。
- **考虑过、不标的**：`EffectList*` 四项（`DD_FUNC` 关联到 ParseEffectFile，可以反汇编复核）；`EffectApplyResultSize`（判错是写越界，只认候选运行的 `apply_result_extent`）；有强检查的原型项（判错会按错的参数个数转发或调用游戏函数）。

## 7. 验收清单 A1–A8（截至 FF）

| 编号 | 要求 | 状态 | 证据 |
| --- | --- | --- | --- |
| A1 | 清单覆盖全部游戏布局常量、C++ 不再有散落的定义、每项有依据或写明怎么核实、有依赖表 | 完成 | 285 项、117 条依据、50 个组；FE 把 `EffectApplyResultSize` 退回 NONE、拆了 Listener 组；FF 补了宽度登记（64 个结构 168 个字段）、`DD_FUNC`、`DD_ATTEST`；清单检查 0 个问题 |
| A2 | verify 在 Steam 版和离线版上全部通过；原两个脚本的检查全部覆盖；JSON 和退出码 | 完成 | 第 4.5 节；JSON 多了 `candidate` |
| A3 | 基线可复现，相似度阈值有数据支撑 | 完成（阈值的区分力仍只有同源两个构建的数据，ADR 0035「局限」） | 第 4.5 节，两次生成和仓库字节一致 |
| A4 | repair、`--apply`、accept、RVA 对照表 | 完成 | `--apply --label` 写候选记录、accept 原地转换、`audit`（第 3、4.4 节）；确认机制的反例（第 3、4.1、4.2、5 节） |
| A5 | 运行时核对和停用、C++/Python 对照一致、ADR | 完成（ADR 0036 的未知版本默认值、组规则的代价待用户决定） | FE 报告第 2–8 节；selftest 的 compare 一步（第 7 节下面的 selftest 结果） |
| A6 | selftest 一条命令全部通过：盲定位错误为 0、变异样本每类都有断言、往返通过 | 见下 | 完整 selftest：`build/u1ff/selftest/summary.txt` |
| A7 | 构建、单元测试；测试目录自检到主菜单、运行时核对全部通过、没有新错误；`rig_textdiff.py` 没有多余补丁 | 完成（游戏内部分是 FE 的） | FF：全部目标构建 0 警告、两个单元测试失败 0（第 4.5 节）；FE：已知版本、未知版本、候选模式三次自检和 textdiff（FE 报告第 6 节）。测试目录里的 DDCore 是 FE 的旧构建，清单哈希和现在的不同 |
| A8 | 文档；手册里的命令实际跑过 | 完成，第 8 步（候选场景）没有人玩过 | 第 4.4 节：改过的第 2、4、5、7、9 步在副本里实际跑过（第 7 步用了夹具） |

（A6 的状态等完整 selftest 跑完填在第 7.1 节。）

### 7.1 完整 selftest

（见下文「完整 selftest 的结果」，跑完后补。）

## 8. 没做到的事

- 用 FE 的真实候选日志走不完 accept（第 4.4 节最后一段）。城镇、地牢、战斗里的检查和确认机制配合只用夹具验证过；真实的候选场景要用户玩，之前要做一轮场景就绪审核。
- 测试目录里的 DDCore 是 FE 的旧构建（清单哈希 `0dddc186…`）。FF 改了 `layout.inc` 之后哈希变了，下一次候选运行前要重新构建、`rig.py deploy candidate`。按约束没有动测试目录。
- `align.code_tail_anchor` 的新分支（解码不到要读的指令）没有样本：构造不出命中位置的解码和模式对不上、又让 verify 继续走到这一步的 exe。
- 反汇编复核核对的是「关联函数里有一条按类型带着值的指令」，不核对它确实在读写这个字段（ADR 0035「局限」）。往返的夹具就是自动在关联函数里找一条这样的指令填上的，能过。
- `verified_value` 仍然只要求等于现在的值（审核 C 指出抄模板里的 `value` 就行）。现在它只是附加的一道，真正的约束在证据；没有改。
- 宽度登记还剩 `ActorMaxHpStat`、6 个 `MapNode*`（第 1 节）。
- `CLAUDE.md` 的「文档」一节没有列 `docs/11-candidate-scenario.md`（配置文件，FF 不改，建议主线加一行）。
- 功能清单（Inno Setup 的 `功能清单 Feature List.txt`）没更新，照简报留到 P7。

## 9. 留给下一个代理的事项

- 审核 D 可以重点看：确认机制里还有没有空洞通过的形状（关联函数取自组，组大时关联的函数多；SIZE、COUNT 的立即数很常见）；`DD_ATTEST` 的 22 项要不要全部保留；accept 的交互确认在 Git Bash（mintty）里的实际表现（原生 Python 看到的是管道，`input` 照样能读，`stdin_is_terminal` 为假）。
- 用户跑候选场景之前：重新构建、`rig.py deploy candidate`；场景就绪审核；场景里触发不了的强检查项怎么办（第 6 节「没有标、但值得主线考虑的」）。
- `GameTextCap` 要不要拆（FE 报告、08 待定事项）：拆的话清单哈希变，候选运行要重跑。
- `MapNode*` 编组、`EffectBlockMax` 加特征码，都会改运行时行为或清单，归 FE。
- selftest 的 `step_confirm` 用了 `build/rig_logs/u1fd-unknown-noshield`、`u1fe-candidate` 和 `build/u1ff/fe_manifest/`（没有时跳过那两条），清理 `build/` 前先改它。

## 10. 改动文件

FF 这一轮改的（FC、FD、FE 未提交的改动也在工作区里，这里不列）：

- 工具：
  - `tools/ddupdate/confirm.py`（重写）、`manifest.py`（`DD_CANDIDATE_BUILD`、`DD_FUNC`、`DD_ATTEST`、宽度表达式、清单检查）、`patch.py`（候选记录的写入和转换、逐行改动和还原）、`repair.py`（`--apply --label`、accept 的转换、交互确认、记录、`audit`、模板的退出码）、`verify.py`（候选版本的显示、清单里有候选记录的提醒）、`align.py`（备注 3）、`selftest.py`（`confirm` 一步、往返重写、`gate_ff_widths`、`gate_ff_layoutfix_guard`、样本的 `confirm` 断言）、`mutants.py`（`result_tail_flag`、`Sample.confirm`）；
  - `tools/dd_update.py`（`audit` 命令、说明）。
- 清单：`core/src/game/layout.inc`，只改只给 Python 用的部分：开头的格式说明（`DD_FIELDS` 的表达式、`DD_FUNC`、`DD_ATTEST`）、两个宏的空默认定义、宽度登记的修正和新登记的 36 个结构、末尾的 `DD_FUNC`（5 行）和 `DD_ATTEST`（22 行）。C++ 展开成空，项、值、依据、组都没变。
- 文档：
  - `docs/adr/0035-update-pipeline.md`（结构和宽度、确认机制的声明、候选记录、`--apply` 写候选记录、accept 是用户的步骤、确认机制、清单哈希的变化和复查、自测、考虑过的方案、局限、后果）；
  - `docs/06-workflow.md`（工具表的修复、确认新版本、候选运行、复查确认记录、自测；「游戏更新后」第 4–9 步，插入候选运行、候选场景两步，后面顺延成第 10、11 步）；
  - `docs/08-handoff.md`（U1 的当前状态、测试目录、待定事项、仍未验证、遗留整理）；
  - `docs/04-roadmap.md`、`docs/02-architecture.md`、`docs/README.md`（链接 `11-candidate-scenario.md`）、`docs/11-candidate-scenario.md`（检查一节的两类单列项怎么确认）；
  - 工作区的 `knowledge/README.md`（「维护」）；
  - `templates/native/README.md`（`--sigs` 不写候选记录、已知版本要经过 accept）；
  - 本报告。

## 附录：`build/u1ff/` 的目录

- `fe_manifest/`：FF 开工时 FE 那一版的 `signatures.inc`、`layout.inc`（哈希 `0dddc186…`，selftest 和走查 A 用）；
- `scripts/`：`walk.py`（手册走查）、`replay_c.py`（审核 C 两个阻断的重放）、`two_items.py`、`brk_ff.py`（改坏实验）、`walk_a.py`、`scan1.py`（开工时的探查）；
- `walk/`、`replay/`、`brk/`：对应的输出（`summary.txt`）；
- `st_confirm/`、`st_roundtrip/`、`st_gate/`：开发中单独跑的 selftest 步骤；`selftest/`：完整 selftest；
- `bl1/`、`bl2/`：两次生成的基线；`logs/`：verify、构建、单元测试、selftest 的输出。
