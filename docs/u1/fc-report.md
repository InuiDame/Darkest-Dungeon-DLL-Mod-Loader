# U1 第二轮修复 FC 报告：Python 工具、清单的依据模式、样本

阶段工作文件，用户验收后删除。修复简报见 [fix-brief-2.md](fix-brief-2.md)「FC」一节，审核报告见 [review-b.md](review-b.md)。改动叠在 `a6bb4da` 上，没有 commit（工作期间 HEAD 多了一个别人的提交 `52e8e67`，只加了「预制功能说明」文件，和 FC 的改动不重叠）；`evidence.py` 没改；没碰 `core/`（`layout.inc` 的依据条目除外）、`loader/`、`tests/`、`docs/adr/`、`06-workflow.md`、`08-handoff.md`；没碰真实安装和测试目录，没启动游戏，没遇到 360 拦截。

完整输出在 guest 的 `D:\workplace\DD.ModLoader\build\u1fc\`（下文的文件名都相对这个目录），一次性脚本的副本在 `scripts/`。审核 B 的每条发现都先在 guest 上用审核留下的 exe 复核（`cases1/`，结论和审核一致），再改。

## 1. 结论

| 审核编号 | 处理 | 证据 |
| --- | --- | --- |
| 阻断 1 虚表多一个同形状的 getter，HeroId、MonsterGuid 修成高可信度的错值 | 位置核对去掉「按定义不用核对」的 skip（第 2 节 P1–P3）：每条依据都给出对上 / 对不上 / 没法对照，没法对照一律不算对上（verify 记无法确认，repair 最多需要人工）。基线新加每张虚表每一槽的快照（`vtables`：有表项的函数存开头 96 条规范化指令，叶函数存掩掉 rip 位移和分支 rel 的机器码），槽里的函数和基线比：机器码相同才算同一个函数；只是形状相同时要整张虚表没有平移（槽数相同、每一槽都对得上）才算对上。由虚表槽读出的值变了时，repair 另外要求整张虚表没有平移才当作字段变化，否则记为位置无法确认、原因写明「槽里的函数可能换了」。按依据搜索槽号时要求槽里的函数对上（原来是「不是对不上」） | 样本 `getter5`（审核的 `mut_getter5.py`）：HeroId、MonsterGuid 需要人工（原来 FIX高 0x1380/0x1324），7 个槽号项按搜索修到 +1，修错 0；重放 `replay/b1_*`（第 6 节） |
| 阻断 2 amount / duration 换序，InstAmount 判通过、repair 把 InstDuration 修到同一个偏移 | 三层：① 字段重叠（新宏 `DD_STRUCT`、`DD_FIELDS`，只给 Python 用）：同一结构里字段按宽度项算区间，重叠或超出大小项记为 `overlap`（退出码 2），repair 的预演 verify 报重叠时两项都改成需要人工（一项本来需要人工、值可能是旧的时重叠记在它身上），accept 一律拒绝；② 组级结论：verify 照运行时的组规则给出 `groups`，组里有成员运行时不成立时其余成员记为 `group` 类失效（InstAmount 不再判通过）；③ 只有位置型依据的 RUNTIME 项（新宏 `DD_POSITIONAL`，17 项）纳入同组升级 | 样本 `inst_swap_amt_dur`（审核的 `gen.py`）：verify 里 InstAmount 是 `group` 类失效、BuffInstance 组不成立，repair 的 InstDuration 和 InstAmount 都需要人工（预演 verify 报重叠）、修错 0；规则自检：InstDuration 改成 0x48 时 verify 报重叠、accept 拒绝；重放 `replay/b2_*` |
| 阻断 3 EffectApplyResultGuids 的模式结尾没锚住 | 修这一条：模式带上清零之后的第一条别的指令 `C7 45 ?? 01 00 00 00`。新加锚定检查：清单检查（`align.tail_anchor`）要求读取位置所在的指令后面还有完整的指令，读的指令处在一串形状相同的指令里时模式要写到这一串结束、再带上形状不同的界标；verify 另按实际代码查一遍（`align.code_tail_anchor`，模式只带一对复制、看不出自己处在一串复制中间的情形，例如审核 A 时的宽松依据），不合格记为 `anchor`（退出码 2，accept 拒绝）。扫全部依据，补齐 48 条（第 3 节）。修复工具重新生成的模式照同样的规则。`EffectApplyResultSize` 从 NONE 改成 RUNTIME：读最后一条清零的位移再加 8（调用方都在栈上分配，没有 new，栈帧里看不出大小，见第 3 节） | 样本 `result_ptr8`：两项都不成立（退出码 1，原来 0），repair 两项需要人工，修错 0；规则自检：FA 时的模式、读最后一条指令的模式清单检查都报；宽松依据 verify 报 `anchor`；重放 `replay/b3_*` |
| 应修 1 未知 exe 自己的基线可以绕过 | 新的 `verify.usable_baselines`：只有已知版本（`DD_KNOWN_BUILD`）的基线能当参照，和被检 exe 同一 SHA1 的基线只有被检 exe 本身是已知版本时才用；`--baseline` 给的同样过滤（verify、repair、accept 都走它），报告列出不用的基线和原因。去掉 `or baselines` 的退路。未知 exe 没有能用的基线时记为 `nobaseline`、某条特征码在基线里没有记录（或 GLOBAL_ANY 没有命中函数代表）时记为 `noref`，都是退出码 2、accept 拒绝。`baseline` 命令遇到未知 exe 又没给 `--out` 时拒绝 | 规则自检：只给 inst44 自己的基线时 verify 退出码 2（`nobaseline`）、repair 拒绝；`baseline` 命令退出码 3、没写 `tools/baseline`；重放 `replay/s1_*` |
| 应修 2 确认清单可以空洞地通过 | 新模块 `confirm.py`（规则在它开头）：绑定 SHA1、清单哈希、项名和值（RUNTIME 项还有依据模式）；核实方式固定 5 种（`selfcheck`、`test_events`、`test_combat`、`probe`、`disasm`）；证据必须是存在的文件、记 sha256；运行日志要认得格式、同目录的 DDCore.log 要有这个 exe 的 SHA1、日志里要出现这一项对应的主题或能力；反汇编复核要列出指令 RVA，工具核对指令里带着这个值；同组升级和无法确认的项要写 `verified_value`；一份证据可以确认一组项（`batches`），逐项核对；记录写确认人（guest 的 git 身份）、时间、清单哈希、verify 的结论、每项的证据和 sha256 | 往返：9 种空洞、对不上的确认都被拒绝、副本不变，用夹具日志和一条反汇编复核填对后接受（第 4 节）；重放 `replay/s2_*` |
| 应修 3 accept 放行无法确认的项 | 照主线的决定维持「人工确认后可以 accept」，确认按应修 2 收紧；ADR 0035 的说明交给 FD | 同上 |
| 应修 4 相邻同形字段换序 | 写成局限（交给 FD 写进 ADR 0036、08）。缓解：组级结论（换序的一方运行时不成立时整组停用）、重叠检查、位置型项的同组升级 | `inst_swap_amt_dur`；source/sourcedata 换序（审核的 `inst_swap_src`）仍然发现不了，没做成样本（不变式会判它是漏报） |
| 应修 5 同组升级不看依据模式重新生成、不含位置型 RUNTIME 项 | 基线的依据记录存模式（`pattern`、`at`、`read`）；verify 的同组升级：RUNTIME 项的依据模式和基线不同（或基线里没有）也算变了，基线没有清单项快照时按变了处理；repair：RUNTIME 项只重新生成了模式（repaired、没有新值）也算变了；`DD_POSITIONAL` 的项纳入（没修的改成需要人工，修过的留在补丁里、accept 时要确认） | 规则自检第 6 项：基线里 InstRuleFloat 的模式改一个字节，Steam 版 verify 的「同组有变化」列出 Instance 组 15 项，repair 的同组升级同样 15 项；往返的确认模板里有位置型项 |
| 备注 1 hooked 标志没有单元测试 | C++，交给 FD | — |
| 备注 2 漏组 | 加了 `ActorClassStruct` 组（MonsterClassCanBeDamagedDirectly、ClassId、ClassIdCap、HeroClassSkills、HeroClassMoveSkills、MonsterClassSkills）；`layout.inc` 组那一节的说明改成「不编组的是 NONE 或 OFFLINE」；ADR 0035:14 交给 FD | `layout.inc` |
| 备注 3、4、5、8 | 文档，交给 FD（第 8 节） | — |
| 备注 6 accept 不查标签重复、`--out` 分开写 | 版本名已经属于别的 SHA1、不带 `--replace` 时拒绝；exe 已经是已知版本而 `--label` 不同时拒绝；主清单不能用 `--out` | `repair.cmd_accept` |
| 备注 7 `--confirm-template` 有一律拒绝的项时也返回 0 | 照样生成模板，但退出码 2，并列出要先处理的项 | 同上 |
| 备注 9 佐证依据不约束值 | verify 的「无法确认」和 repair 的佐证规则都要求佐证的依据约束这一项的值（read 不是 NONE、mul 不是 0）、值相同 | `verify.mark_unconfirmed`、`layoutfix.assess_item` |
| 备注 10 重新生成的模式把字段自己的目的偏移写成字面量 | `regen._grow` 的 `same`：同一个位移（store 的目的偏移和 load 读的是同一个字段）也写成 `??` | `regen.py` |
| 备注 11 HOOK 命中不在异常目录里时放行 | Python 判失效（类别 `static`，只有 verify 做，对照测试按 Python 独有单列）；C++ 照旧放行，ADR 交给 FD | 规则自检第 5 项 |
| 备注 12 selftest 不变式 1 的缺口 | repair 报需要人工的项，verify 也不能把错值判通过；预演 verify 剩下的失效按组级、重叠的规则核对 | `selftest.check_sample` |
| 备注 13 样本缺三种形状 | 加了 `getter5`、`inst_swap_amt_dur`、`result_ptr8`，类别「字段换序」「对象插入字段」进了必需类别 | 第 4 节 |
| 备注 14 | 只是提醒，没动 | — |

## 2. skip 路径清查表

「skip」指某个检查给不出结论（没做、没参照、对不齐、解码不了）。逐处查了 verify、repair、accept、位置核对、同一性检查和基线命令，下表列出每一处原来怎么处理、现在怎么处理。「保留」的几处是有意不改的，写明了理由。

| 编号 | 位置 | 原来 | 现在 |
| --- | --- | --- | --- |
| P1 | `position.check`：ENTRY 范围的依据（RaidPvpName、StorageProfileSlot、QueryClassCapacity 等） | 返回 skip，verify 丢掉这条记录，repair 当作「位置确认过」 | `entry_position`：起点所在的函数要是基线里这条依据所在函数的对应函数（已确认的对应关系，没有时按指纹相似度），再按指令对齐核对起点；起点是特征码的命中位置或解析结果、函数已确认时对齐给不出结果也算对上，其余给不出结果是没法对照 |
| P2 | 同上：起点依赖这一项的值（HIT_VALUE：MonsterBlockImmuneLeaDisp/Next） | skip | 同 P1，但对齐给不出结果就是没法对照（位置由值决定，不能靠特征码担保） |
| P3 | `position.slot_identity`：槽里是没有表项的叶函数（HeroId、MonsterGuid、HeroClass、MonsterClass、ActorHp、VtSlotDeathsDoor/Dead、EventTime，和两张虚表的同一性依据） | 给不出结论，ENTRY 范围的返回 skip | 用基线的虚表快照比机器码；只是形状相同时看整张虚表有没有平移；旧基线没有快照时没法对照（规则自检第 4 项：vslot.exe 配去掉快照的基线，6 条依据无法确认） |
| P4 | `position.slot_identity`：VSLOT_VALUE、VSLOT 加 FUNC，基线没有这个函数的指纹 | 没法对照（只在 FUNC 时生效） | 同 P3，用虚表快照；按依据搜索槽号时要求对上 |
| P5 | `verify._positions`：skip 的结论 | 丢掉，不进 positions，等于对上 | 只剩「没有唯一命中」会给 skip（调用方已经排除），万一出现也记为没法对照 |
| P6 | `verify.mark_unconfirmed`：佐证 | 同一项任何一条成立、对上的依据都算佐证（read=NONE、mul=0 也算） | 要约束值的依据（备注 9） |
| P7 | `verify.mark_unconfirmed`：已知版本用自己的基线 | 没法对照不计入 | 保留：已知版本的位置核对是和自己比，没法对照只可能是基线比清单旧，重新生成基线即可（B1 时定的例外）；P1–P4 之后 Steam、离线版上 118 条依据全部对上，这个例外实际不触发 |
| V1 | `verify._identity`、`pick_baseline`：排除自己以后没有基线 | 退回全部基线（`or baselines`），未知 exe 和自己比 | 去掉退路；基线先过 `usable_baselines`（只用已知版本的） |
| V2 | `verify_exe`：没有能用的基线 | 同一性全是「没有基线」，位置核对整节不做，都不算失效 | 未知 exe 记为 `nobaseline`（退出码 2）；已知 exe 只记一笔（插件作者对着当前版本校验自己的特征码文件、不带基线的用法照旧） |
| V3 | `verify._identity`：某条特征码在基线里没有记录 | `no_baseline`，不算失效 | 未知 exe 记为 `noref`（退出码 2、accept 拒绝）；已知版本用自己的基线时只记一笔（同 P7） |
| V4 | `verify._global_any`：基线没有命中函数代表（旧格式） | 只记一笔，判通过 | 同 V3，`noref` |
| V5 | `verify.group_flags`：基线没有清单项快照（旧格式） | 跳过，等于「没变」 | 按变了处理，整组升级 |
| V6 | `verify.group_flags`：RUNTIME 项值没变、依据模式重新生成过 | 不触发 | 触发（应修 5）；基线里没有这条依据的模式也算变了 |
| V7 | `sigs.check_hook`：HOOK 入口不在异常目录里 | 只记一笔，判通过（备注 11） | 判失效（`static`） |
| V8 | verify 的清单检查：模式结尾有没有锚 | 不查 | 清单检查查模式本身（`tail_anchor`），verify 在每个 exe 上查实际代码（`code_tail_anchor`） |
| V9 | verify：同一结构里字段重叠 | 不查 | `overlap`（退出码 2） |
| V10 | verify：组里有成员运行时不成立，别的成员 | 照常判通过 | `group` 类失效（退出码 1，运行时同样整组停用） |
| V11 | verify `--only`：只做其中几节 | 没做的节不影响退出码 | 保留：用户显式只要一部分（两个旧脚本的薄封装就是这样用的）；accept 和 repair 一律用全部三节 |
| V12 | verify：NONE 项 | 单列，不算失效 | 保留：本来就核对不了，accept 要求逐项确认（第 4 节） |
| R1 | `layoutfix.assess_evidence`：位置核对 skip | 当作「依据成立 / 模式命中，值变了」，可信度沿用锚点的「高」（阻断 1 的直接原因） | 只有对上算确认；skip、没法对照都按「位置无法确认」走佐证规则，没有佐证就需要人工 |
| R2 | 同上：由虚表槽读出的值变了 | 当作字段变化 | 要整张虚表没有平移（P3 的 table_status 是 same） |
| R3 | `layoutfix.search_value`：按依据搜索槽号 | 位置核对「不是对不上」就算（没法对照也行） | 要对上 |
| R4 | `layoutfix.assess_item`：佐证 | 不给值的依据也算佐证 | 同 P6 |
| R5 | `repair.run_repair`：`--baseline` 显式给的基线 | 直接用第一份，不过滤（应修 1） | 先过 `usable_baselines`；都不能用时 repair 不开始，写明原因 |
| R6 | `repair.reconcile`：原来就不成立、修复后的预演 verify 仍不成立的项 | 留着 ok（预演剩下的失效没有对应的需要人工） | 改成需要人工 |
| R7 | `repair.reconcile`：预演 verify 报重叠、模式结尾没有锚 | 没有这两种检查 | 改成需要人工（重叠按第 1 节的规则） |
| R8 | `repair.group_upgrade` | 只认「有新值的修复」和需要人工，只升级 NONE、OFFLINE | 只重新生成了模式也算变了；位置型 RUNTIME 项纳入 |
| R9 | `regen.gen_evidence`：重新生成的模式 | 不查锚，最短的唯一模式可能停在一串复制中间 | 生成时要求过 `tail_anchor` 和 `code_tail_anchor`，不够就继续往后加指令 |
| A1 | `accept`：清单检查 | 不做 | 先做清单检查，不过就拒绝 |
| A2 | `accept`：确认清单 | method 非空、路径存在（「.」也算）就接受 | 第 4 节 |
| A3 | `accept`：特征码的同一性依据位置无法确认 | 进确认清单（确认清单只能写清单项，生成模板会出错） | 一律拒绝（重新生成基线或改清单） |
| A4 | `accept`：新的失效类别 | — | `overlap`、`anchor`、`nobaseline`、`noref` 一律拒绝；`group` 和运行时会发现的失效一样要 `--allow-optional` |
| A5 | `accept --confirm-template` | 有一律拒绝的项时也退出码 0 | 退出码 2（备注 7） |
| B1 | `dd_update.py baseline`：未知 exe | 照写进 `tools/baseline/<sha1>.json` | 不带 `--out` 时拒绝 |

## 3. 清单的改动

### 3.1 锚定检查和补齐的依据

清单检查的规则写在 `layout.inc` 开头的「约定」和 `align.tail_anchor` 的说明里。用它扫全部依据，不合格 48 条（`anchor_scan_before.txt`，每条带原因和 Steam 版的反汇编）。补法（脚本 `scripts/anchor_fix.py`）：在 Steam 版的命中位置后面按指令往后加，加进去的指令里 rip 相对位移、分支 rel、像地址的值和结构 / 栈上的位移写成 `??`（锚只要形状），立即数照写；模式中间整条通配的指令（EffectOnHit 等那一串 lea 里原来是 `?? ?? ?? ??`）同样按形状补上；改完要在 Steam 版和离线版上都唯一命中、读到的值和命中位置不变才用。48 条的新旧模式见 `anchor_fix_dry.txt`。

其中 2 条第一遍补的锚太短，verify 的实际代码检查（`code_tail_anchor`）又报出来：读的指令处在两条一组的重复里，第一遍的模式在这一串中间结束。这 2 条按实际代码继续往后加，最终的模式是：

- `AttackPerformer[0]`（ApplyHit）：`4C 8B 62 ?? 4C 89 64 24 ?? 49 8B 30 41 80 78 ?? 00`（第一遍是 `4C 8B 62 ?? 4C 89 64 24 ??`）
- `ListenerEntryActive[2]`（QueryListenerAdd）：`48 89 42 ?? C6 42 ?? 01 48 83 43 08 ?? C6 43 ?? 01 48 8B 43 ??`（第一遍是 `… 48 83 43 08 18`）。补进去的立即数 0x18 是 QueryListenerEntrySize，改成 `??`，免得两项绑在一起。

`layout.inc` 里改了模式的依据一共 48 条（`git diff` 里 48 条 `DD_EVIDENCE` 被替换，含阻断 3 的 EffectApplyResultGuids），另外新加 1 条（EffectApplyResultSize）。

### 3.2 EffectApplyResult

- `EffectApplyResultGuids`：`89 11 48 89 51 ?? 48 89 51 10 48 89 51 18 C7 45 ?? 01 00 00 00`，界标是清零之后的 `mov dword ptr [rbp-60h],1`（函数自己的异常状态）。
- `EffectApplyResultSize`：NONE 改成 RUNTIME，`89 11 48 89 51 ?? 48 89 51 ?? 48 89 51 ?? C7 45 ?? 01 00 00 00` at=13、add=-8，期望值是对象大小减 8，也就是最后一条清零的位移。
- 绑到栈分配或 new 上的依据没做成：看了 ApplyEffect 的 26 个调用点（`scripts/callers.py`），调用方都是 `lea rcx,[rsp+X]` / `lea rcx,[rbp+X]` 把栈上的结果对象传进去，用完 `lea rcx,[X+8]; call FreeU32Vector`，没有 new，栈帧里看不出这个对象多大；调用点的偏移是各自栈帧的字面量，写进依据会在每次栈帧变化时失效、修复工具又改不了 add。所以把大小绑在被调用函数对整个对象的初始化上：ApplyEffect 开头把 +0 的 dword 和 +8..+0x20 的三个 qword 清零，清零到哪里对象就到哪里（最后一个成员是 8 字节，没有尾部填充）。这是推出来的关系，结构在清零之外还有别的初始化方式时会错，写进 ADR 0036 的局限（交给 FD）。
- 两项同组（`EffectApplyResult`），组里只剩 RUNTIME 项，所以组的清单检查放宽成「至少两个成员，其中有运行时能核对的」（组现在也是运行时的单位）。
- `layout.inc` 里原来「+8 起是 vector（EffectApplyResultGuids 有依据）」的说法已改。ADR 0036:57 的说法交给 FD。

### 3.3 结构和宽度（DD_STRUCT、DD_FIELDS）

28 个结构、91 个字段，宽度优先用 FA 登记的宽度项（`InstScalarSize`、`GameTextCap`、`StdVectorSize`……），指针写 8，没有登记大小的子对象写 1（只查起点不和别的字段重合）。派生类写基类（Hero、Monster 的基类是 Actor，HeroClass、MonsterClass 的基类是 ActorClass），一起查。结构的大小项：Buff::Instance、GroupEntry、Effect（用 effect_get 的读取前缀 `EffectReadSize`，读的字段都要在它里面）、ApplyEffect 结果对象、ListData、两种 listener 表项、std::function、std::vector。清单检查要求同一结构的字段都在同一个组里，组里有运行时核对的偏移时组里每个 OFFSET 项都要登记（Ugc 组没有运行时核对的偏移，没登记）。

为什么按结构而不是按组查重叠：组是「一起变」的单位，一个组里有几个结构（ActorStruct 里 Hero 的 HeroClass 和 Monster 的 MonsterGuid 都是 0x1320；Listener 组里 ListData、表项、Listener、Event 各有各的偏移），按组查会把这些都报成重叠。

### 3.4 位置型依据（DD_POSITIONAL）

17 项：复制构造逐字段复制里按次序取的 11 个 Instance 字段（InstSubType、InstSubHash、InstAmount、InstSource、InstSourceData、InstId、InstIdHash、InstTarget、InstRemoveInactive、InstRemoveBattle、InstRuleString），解析函数里按次序取、没核对键名的 6 个 Effect 字段（EffectDotBurn、EffectDotStress、EffectOnHit、EffectOnMiss、EffectApplyOnce、EffectQueue）。判断标准写在 `layout.inc` 开头。

### 3.5 计数

清单：62 条特征码；282 项（RUNTIME 90、NONE 171、OFFLINE 21），依据 118 条；组 45 个；结构 28 个；位置型 17 项。清单检查 0 个问题，重叠 0 处。

## 4. 样本和自测

### 4.1 新样本

| 样本 | 模拟的真实变化 | verify | repair |
| --- | --- | --- | --- |
| `getter5`（类别「虚表槽位变化」） | Actor 基类在第 5 个虚函数的位置加一个虚函数，Hero、Monster 的覆盖都是 `mov eax,[rcx+X]; ret`，两张虚表在第 5 槽插入、后面整体后移 | 退出码 2：按固定槽号取函数的 14 项和 7 个槽号项失效，VtSlotHeal 误绑定；ActorVtableSlots、ActorStruct、StdFunction 三个组不成立 | HeroId、MonsterGuid 需要人工（槽里是形状相同的叶函数，虚表平移了）；7 个槽号项按搜索修到 +1；其余按固定槽号的项和同组项需要人工 |
| `inst_swap_amt_dur`（类别「字段换序」） | amount（0x48）和 duration（0x4C）换序，复制构造字节不变，构造函数的 qword 清零拆成两个 dword | 退出码 1：InstDuration、InstDurationType（离线检查）、BuffEntryInstance 失效；BuffInstance、BuffGroupEntry 组不成立，InstAmount 是 group 类失效 | InstDuration 按语义依据修到 0x48，预演 verify 报和 InstAmount 重叠，两项都需要人工；Instance 组的位置型项和 NONE 项需要人工 |
| `result_ptr8`（类别「对象插入字段」） | ApplyEffect 的结果对象在 +8 插入一个指针，清零多一条 +0x20 | 退出码 1：两项不成立，组不成立 | 两项需要人工 |

每个样本断言 verify 的失效项（名字, 类别）、组级结论（`groups`：哪些组不成立、因为哪些成员，组里其余成员由 selftest 按组展开成 group 类）、repair 的逐项状态和退出码，都是精确相等；不变式：修复项的新值等于真值；verify 判通过的项（不在失效列表里、含 group）现有的值也要等于真值，repair 报需要人工的项也查（备注 12）；预演 verify 剩下的失效都要报了需要人工（组级的看引起它的成员，重叠的另一项需要人工时不算）。

### 4.2 旧样本断言的变化（逐项核实过）

- 全部样本多了 `groups`：组里有运行时不成立的成员时其余成员是 group 类失效。这是规则本身（第 1 节阻断 2 ②），每个样本的不成立成员都是样本原有的失效项，没有新的失效原因。
- `struct_shift`：没修的位置型项（InstSubType、InstSubHash、InstAmount、InstSource、InstSourceData、InstId、InstIdHash、InstTarget）从 ok 变成需要人工（同组升级，应修 5 / 阻断 2）。值都没变（真值不变），方向安全；InstRemoveInactive、InstRemoveBattle、InstRuleString 是按指令对齐修好的，留在补丁里，往返的 apply 之后 verify 照样退出码 0。
- `inst44`、`inst_remove44`：InstSubType 从 ok 变成需要人工（同上）。预演 verify 里修好的 InstDurationType（0x54）和需要人工、值还是旧的 InstSource（0x54）重叠，重叠记在 InstSource 上，InstDurationType 的修复保留（第一版两项一起拿掉，结果一路连锁把 InstDuration 也拿掉了，见第 7 节）。
- `evidence_misbind`：repair 的状态没变；预演 verify 里修好的 EffectBuffIds（0x3D0，宽 0x18）和需要人工的 EffectSwap（旧值 0x3E0）重叠，重叠记在 EffectSwap 上，预演 verify 的退出码从 1 变成 2（报出 EffectSwap 的旧值不对，是真阳性）。
- `vslot`、`hook_entry`、`relocate_sched`：只多了组级结论。
- 往返的确认模板：带同组原因的项多了 Instance 组的 11 个位置型项（18 项）。

### 4.3 规则自检（gate）新加的项

应修 1 的自己基线（verify `nobaseline`、repair 拒绝、`baseline` 命令拒绝）；阻断 3 的清单检查（FA 时的模式、读最后一条指令的模式）和宽松依据的 `anchor`；阻断 2 的重叠和 accept 拒绝；阻断 1 的旧基线（没有虚表快照）上叶函数槽无法确认；备注 11 的 HOOK 入口不在异常目录里；应修 5 的依据模式重新生成触发同组升级（verify 和 repair 两边）。

### 4.4 确认清单的往返（应修 2）

往返在源码副本里对 `struct_shift` 做 `repair --apply`、编译 DDCore、accept：先不带 `--confirm` 拒绝；`--confirm-template` 生成 182 项（NONE 171 项全在，同组升级 18 项，和预期集合相等）；再用测试夹具（`fixture_logs/`：DDCore.log 带样本 exe 的 SHA1，test_events.log 每个主题一行「首次收到 event」，test_combat.log 每个能力一行）按依赖表分成 test_events、test_combat 两批，InstAmount 用反汇编复核（复制构造里读 `[rdx+48h]` 的那条指令）。下面 9 种都被拒绝、副本没变，每种都要求输出里有对应的原因：

1. 每项 method=x、evidence=.（审核的空洞确认）
2. 证据路径是目录
3. 一项确认时的值和现在的不同
4. 清单在生成模板之后改过
5. 日志是别的 exe 跑出来的
6. 日志里没有出现对应的主题
7. 反汇编复核列出的指令里没有这个位移
8. 同组升级的项没写核实到的值
9. FB 的旧格式

填对以后接受，确认记录带确认人（guest 的 git 身份）、时间、清单哈希、182 项各自的证据文件和 sha256。

夹具日志说明工具检查的是什么，不说明工具能分辨伪造的日志：确认清单这一层只保证确认不能空洞地通过、事后能追溯到具体文件和具体指令（写进 ADR 0035 的局限，交给 FD）。

## 5. 改坏实验

在源码的临时副本（`brk/<名字>/DD.ModLoader`，旁边放一份 `knowledge/dd1/hooks.md`）里一次只改坏一处，跑对应的 selftest 步骤（脚本 `scripts/brk.py`，汇总 `brk/summary.txt`，每个实验的改动、命令、用时和全部「不通过」行都在里面；后两批的输出另见 `brk_b.txt`、`brk_c.txt`）。审核 B 是 4 处一起改坏再跑，这里拆开，每处单独看能不能抓住。

| 实验 | 改坏了什么 | 跑的步骤 | 结果 | 抓住它的断言 |
| --- | --- | --- | --- | --- |
| `b1_revert` | 审核 B 改坏 1：`mark_unconfirmed` 从不计入 | gate | 抓住 | 宽松依据在 inst44 上应当无法确认；另外两条（自己的基线、无快照的叶函数槽）也跟着不过 |
| `b2_revert` | 审核 B 改坏 2：带离线检查失败的 RUNTIME 项也算运行时会发现 | gate | 抓住 | accept inst44（带不带 `--allow-optional`）没有按预期拒绝 |
| `group_pattern` | 审核 B 改坏 3：同组升级去掉「特征码模式和基线不同」 | roundtrip | 抓住 | 确认模板的同组项缺 ProtoBuffGroupAdd |
| `evidence_path` | 审核 B 改坏 4（原来没抓住）：证据路径不查，不存在的路径和目录也当证据 | roundtrip | 抓住 | 确认清单（证据路径是目录）应当被拒绝 |
| `skip_as_agree` | 阻断 1：位置核对给不出结论时当作对上（`elif pos != AGREE` 改成永不成立） | mutants getter5 | 第一次没抓住，加断言后抓住 | 见下 |
| `no_table_check` | 阻断 1：不查虚表有没有平移 | mutants getter5 | 抓住 | HeroId、MonsterGuid 判 repaired-高，值 0x1380 / 0x1324，真值 0x137C / 0x1320 |
| `search_not_agree` | 阻断 1：按依据搜索槽号时只要求「不是对不上」 | mutants getter5、vslot | 没抓住 | 见下 |
| `no_overlap` | 阻断 2：不查字段重叠 | gate | 抓住 | 重叠应当判失效、accept 拒绝 |
| `no_overlap_swap` | 同上，看样本 | mutants inst_swap_amt_dur | 抓住 | InstDuration 是 repaired-中（预期需要人工），原因里没有「字段重叠」 |
| `no_group_verdict` | 阻断 2：verify 不给组级结论 | mutants inst_swap_amt_dur | 抓住 | 组级结论不同；给错结论：InstAmount verify 判通过，值 72，真值 76 |
| `no_positional` | 阻断 2 / 应修 5：同组升级不含位置型 RUNTIME 项 | mutants inst_swap_amt_dur | 抓住 | InstSubType、InstSource 等是 ok，预期需要人工 |
| `no_lint_anchor` | 阻断 3：清单检查不查模式结尾的锚 | gate | 抓住 | 捕获字节之后没有锚的依据应当被清单检查报出来 |
| `no_code_anchor` | 阻断 3：verify 不按实际代码查锚 | gate | 抓住 | 宽松依据停在一串复制中间，应当报 anchor |
| `own_baseline` | 应修 1：恢复「排除自己以后为空就用全部基线」、不按已知版本筛 | gate | 抓住 | 未知 exe 自己的基线应当不能当参照 |
| `pattern_trigger` | 应修 5：verify 的同组升级不看依据模式 | gate | 抓住 | 依据模式重新生成、值没变也要触发同组升级 |
| `repair_regen_trigger` | 应修 5：repair 的同组升级不把「只重新生成了模式」当作变了 | gate | 抓住 | 同上（repair 一侧） |
| `confirm_value` | 应修 2：确认不核对值 | roundtrip | 抓住 | 确认清单（确认时的值和现在的不同）应当被拒绝 |
| `confirm_hash` | 应修 2：不核对清单哈希 | roundtrip | 抓住 | 确认清单（清单在生成模板之后改过）应当被拒绝 |
| `confirm_exe` | 应修 2：运行日志不核对 exe 的 SHA1 | roundtrip | 抓住 | 确认清单（日志是别的 exe 跑出来的）应当被拒绝 |
| `confirm_topic` | 应修 2：运行日志不核对主题 | roundtrip | 抓住 | 确认清单（日志里没有出现对应的主题）应当被拒绝 |
| `confirm_disasm` | 应修 2：反汇编复核不核对指令里的值 | roundtrip | 抓住 | 确认清单（反汇编复核列出的指令里没有这个位移）应当被拒绝 |

几点说明：

- **确认清单的改坏实验有连锁**：被改坏的那种反例被接受以后，副本里的清单和补丁状态变了，排在它后面的反例和最后的接受也跟着不过（`summary.txt` 里能看到）。抓住它的是对应那一条，后面的是连锁，不是别的缺陷。
- **`skip_as_agree` 第一次没抓住**：改坏以后 repair 的状态没变，因为 repair 末尾的预演 verify 独立地报了「无法确认」，reconcile 照样把 HeroId、MonsterGuid 改成需要人工。也就是两层各自都能挡住，单拆一层时结果看不出差别。为了让 selftest 能分辨，样本加了逐项原因的断言（getter5：HeroId、MonsterGuid 的原因要有「同一项没有位置确认过的依据给出同样的值」，这是 `assess_evidence` 这一层给的；inst_swap_amt_dur：InstDuration 要有「字段重叠」、InstAmount 要有「只有位置型的运行时依据」）。加了以后再跑，抓住了（`brk_c.txt`）。
- **`search_not_agree` 没抓住**：现有样本里按依据搜索槽号的依据，槽里的函数都能在基线快照里对上，「对上」和「不是对不上」给出同样的结果。要分辨它得构造一个槽里是陌生函数、又刚好能按形状搜到的样本，没做（写进第 10 节）。
- **C++ 的改坏实验**（审核 B 的分支 1、3：去掉 .data 检查、去掉 HOOK 入口检查、persist 归类、hooked 标志）属于 FD，FC 没跑。

## 6. 收尾证据

命令都在 guest 的 `D:\workplace` 下、先 `source DD.ModLoader/tools/env.sh`，`T` 指 `python -B DD.ModLoader/tools/dd_update.py`。

### 6.1 基线

`T baseline --out DD.ModLoader/build/u1fc/bl_run1`，再跑一次到 `bl_run2`（`bl_run1.txt`、`bl_run2.txt`）。两次逐字节相同，也和 `tools/baseline/` 里的相同：

| 文件 | 大小 | sha256 |
| --- | --- | --- |
| `steam.json` | 444381 | `0fd83340718942d95271e3a94bddd07e5fa336c725b5ec1015b882ddcfe93f33` |
| `nosteam.json` | 441995 | `8c30eb2dff2879f434f502b178d5bfd286c1bb1094c3d239f9e17c53fa3b803f` |

### 6.2 verify

`T verify --json DD.ModLoader/build/u1fc/verify_final.json`（`verify_final.txt`）：Steam 版、离线版都是「OK（全部通过）」，总退出码 0。每个 exe：失效 0、重叠 0、锚 0、45 个组全部成立，依据位置对上 118、对不上 0、没法对照 0。两个旧脚本的薄封装 `check_sigs.py`、`check_actor_layout.py` 也是退出码 0（`check_sigs.txt`、`check_actor_layout.txt`）。

### 6.3 selftest

`T selftest --out DD.ModLoader/build/u1fc/selftest_final`（`selftest_final.txt`，汇总 `selftest_final/summary.txt`），用最终的代码跑：17:10:46 到 17:55:27，约 45 分钟，**退出码 0**（「结果：全部通过」）。逐步：

- 跨版本盲定位（89 秒）：steam 基线 → 离线版、离线版基线 → Steam 版都是特征码正确 62、需要人工 0、错误 0；函数级错误 0。
- 变异样本（1243 秒）：16 个样本全部通过（原来 13 个，加 getter5、inst_swap_amt_dur、result_ptr8），没有给错结论的项。
- 清单变异冒烟（116 秒）：改坏 18 处，修错 0。
- 往返（362 秒）：`repair --apply` 后 verify 退出码 0，副本里编译 DDCore 成功；模板 182 项；9 种反例全部拒绝；填对后 accept 退出码 0，确认记录带确认人和 182 项的证据 sha256；仓库里的清单和基线没有变化。
- 规则自检（337 秒）：原有各项和第 4.3 节新加的各项都通过。
- C++/Python 对照（533 秒）：28 个 exe 全部一致（含 3 个新样本）。

跑完后 `tools/baseline/` 的两份基线 sha256 不变，`git status` 和跑之前相同。

### 6.4 重放审核 B 的复现

脚本 `scripts/replay.sh`，用审核留下的 exe 和清单（`build/u1review2/`），输出在 `replay/`，每个文件第一行是命令、最后一行是退出码。

| 审核编号 | 命令（省略 `T`） | 退出码 | 结果 |
| --- | --- | --- | --- |
| 阻断 1 | `verify u1review2/self/getter5.exe` | 2 | 3 个组不成立（ActorVtableSlots、ActorStruct、StdFunction），VtSlotHeal 误绑定 |
| 阻断 1 | `repair --exe …/getter5.exe` | 1 | HeroId、MonsterGuid 是 `MANU`（原来 FIX高 0x1380 / 0x1324），预演 verify 指出读到 0x1380、期望 0x137C |
| 阻断 2 | `verify u1review2/mut/inst_swap_amt_dur.exe` | 1 | `GFAIL BuffInstance 不成立的成员 InstDuration`、`GFAIL BuffGroupEntry`；InstAmount 自己的依据照样成立，但 JSON 的 failures 里是 group 类失效「同组 BuffInstance 的 InstDuration 在运行时不成立，整组按不成立处理」（原来判通过） |
| 阻断 2 | `repair --exe … --tree replay/tree_swap --apply` | 1 | InstDuration（0x4C → 0x48）、InstAmount 都是 `MANU`，原因「修复后的预演 verify 字段重叠」；`b2_repair/layout.diff` 里没有这两项 |
| 阻断 2 | 再 `verify … --tree replay/tree_swap` | 1 | 失效行和修复前相同，BuffInstance 组仍不成立，没有判通过的错值 |
| 阻断 2 | 手工把 InstDuration 改成 0x48（审核的做法，`scripts/hand_swap.py`）再 verify | 2 | `OVLP 结构 BuffInstanceObj 里 InstAmount [0x48, 0x4c) 和 InstDuration [0x48, 0x4c) 重叠` |
| 阻断 2 | `accept … --allow-optional --confirm u1review2/mut/swap_confirm.json` | 2 | 重叠一律拒绝 |
| 阻断 3 | `verify u1review2/mut/result_ptr8.exe` | 1 | EffectApplyResultGuids、EffectApplyResultSize 不成立，EffectApplyResult 组不成立（原来退出码 0） |
| 阻断 3 | `repair --exe …/result_ptr8.exe` | 1 | 两项都是 `MANU` |
| 应修 1 | `verify u1review2/mut_snapshot/inst44.exe --tree u1review2/accept/loose --baseline …/own_bl/b53630dc42e4.json` | 3 | 审核留下的宽松清单副本是 FA 时期的清单，今天的清单检查直接拒绝（131 个问题，缺 DD_FIELDS 等） |
| 应修 1 | 同上，清单换成今天的清单加审核的宽松依据（`replay/loose`） | 2 | 「不用的基线 b53630dc42e4.json：是被检 exe 自己的基线，而被检 exe 不是已知版本」，`NOBL` |
| 应修 1 | 只给 `replay/loose/tools/baseline/` 里的自己基线 | 2 | 同上 |
| 应修 1 | `repair --exe …/inst44.exe --tree replay/loose --baseline …/b53630dc42e4.json` | 3 | 「repair 没有开始：没有可用的基线（只有已知版本的基线能当参照）」 |
| 应修 1 | `baseline u1review2/mut_snapshot/inst44.exe` | 3 | 「不是已知版本：不写进 tools/baseline」，`tools/baseline` 里仍只有 steam、nosteam |
| 应修 2 | `accept --exe u1d/mut/hook_entry.exe … --confirm u1review2/accept/hook_hollow.json`（审核的空洞确认） | 2 | 「确认清单的格式是 None，要 2」 |
| 应修 2 | `accept … --confirm-template replay/hook_tpl.json` | 2 | 模板 171 项；15 项要 `--allow-optional`，退出码 2（备注 7） |
| 应修 2 | 按新格式生成模板后全填 `method=x`、`evidence=.`（`scripts/hollow.py`）再 accept | 2 | 171 项逐项拒绝（「method 只能是 selfcheck、test_events、test_combat、probe、disasm（写的是 'x'）」），副本的 `signatures.inc` 的已知版本数和 `tools/baseline` 都没变 |

## 7. 设计上的取舍和失败的尝试

- **重叠和旧值**：第一版的规则是「预演 verify 报重叠时两项都改成需要人工」。inst44 上 InstDurationType 修到 0x54，和位置无法确认、没修的 InstSource（还是旧的 0x54）重叠，两项都拿掉以后 InstDurationType 回到 0x50，又和修好的 InstDuration 重叠，一路连锁把整串修复都拿掉了。改成：两项都不是需要人工才都拿掉；一项本来就需要人工（值可能是旧的）时重叠记在它身上，另一项的修复保留，apply 之后 verify 照样报重叠，人工改对那一项为止。swap 样本里 InstAmount 在预演时还不是需要人工（它的依据成立），所以照样两项都拿掉。
- **位置型项修过的留在补丁里**：一律拿掉的话 struct_shift 的 InstRuleString（按指令对齐修好的）apply 之后依据不成立，往返做不下去；留在补丁里、accept 时要求确认，和 NONE 项的处理一致。没修的（依据成立、值没变）改成需要人工，换序时正是这种情况。
- **组级结论在 Python 侧由 FC 先做了**：简报写的是 FD 做，但阻断 2 的样本要靠它才能不让 InstAmount 判通过（不变式会判漏报），所以 FC 按运行时的组规则先实现了 `verify.group_verdicts`，格式见第 8 节，FD 照它做 C++ 和对照。
- **锚补的是形状**：补进去的指令只保留操作码和立即数，位移写成 `??`。写成字面量会让依据在别的字段挪动时也失效（假阳性更多），而锚的作用只是确认那一串到这里结束。
- **虚表快照只存开头 96 条指令**：槽位核对只要分得清相邻的函数，存整个指纹要多 100 多 KB；基线从 401 KB 变成 444 KB。

## 8. 给 FD 的事项

### 8.1 组规则（C++）

- 组的定义就是 `layout.inc` 末尾的 `DD_GROUP`（45 个，含新加的 `ActorClassStruct`），格式没变，C++ 展开它即可。FC 没有加别的 C++ 要读的宏。
- 组不成立的条件（Python 参考实现 `verify.group_verdicts`）：组里有 RUNTIME 项的任何一条运行时依据不成立（fail 或 blocked）；或者组里的特征码按运行时也做的检查失效（类别 resolve、section、entry），或它的同一性依据不成立。离线检查、依据位置核对、同一性的指纹比较只在 Python 侧，不算。组里的 NONE、OFFLINE 项和原型项不会让组不成立，但组不成立时它们依赖的能力一起停用。
- 新的 Python 专用宏 `DD_STRUCT`、`DD_FIELDS`、`DD_POSITIONAL` 在 `layout.inc` 里有空的默认定义（同 `DD_GROUP`），C++ 照样能编译（往返已编译 DDCore、`dd_layout_compare` 已用新清单构建）。`layout.h` 末尾只 `#undef` 了 `DD_GROUP`，建议补上这三个的 `#undef`。

### 8.2 对照测试要比较的组级结论

verify 的 JSON 里每个 exe 有 `groups`：

```json
"groups": {"BuffInstance": {"status": "fail", "triggers": ["InstDuration"]}, "Effect": {"status": "ok", "triggers": []}, ...}
```

键是全部 45 个组，`status` 是 `ok` / `fail`，`triggers` 是不成立的成员，按 `DD_GROUP` 里的顺序。C++ 的 JSON 给出同样的结构，`cpp_compare` 逐组比较 `status` 和 `triggers`。另外 verify 的 `failures` 里多了类别 `group`（组不成立时组里其余成员，各带原因），停用开关比较时可以按「组不成立 → 组里全部成员的依赖表」核对 C++ 停了什么。

### 8.3 C++ 侧会看到的变化

- 48 条依据的模式变长（补了锚），`EffectApplyResultSize` 从 NONE 改成 RUNTIME（多一条依据）：运行时依据 118 条，清单项 RUNTIME 90、NONE 171、OFFLINE 21。测试目录自检日志的「布局核对」计数会跟着变。`tests/` 里的计数断言是「不少于」，没有冲突；`layout_golden.cpp` 的 `kEffectApplyResultSize == 0x20` 不变。
- 对照测试已经在 FC 的环境里跑过（主 build 的 `dd_layout_compare` 用新清单重新构建，28 个 exe 一致，见第 6 节）。HOOK 入口不在异常目录里时 Python 判失效、C++ 放行（备注 11），对照测试按 Python 独有的 static 单列，C++ 要不要跟着改由 FD 定。

### 8.4 文档要改的点

- ADR 0035：
  - 位置核对没有 skip（第 2 节 P1–P5），虚表快照和「整张虚表没有平移」的规则，由虚表槽读出的值变了的规则；
  - 只有已知版本的基线能当参照，`nobaseline`、`noref`；`baseline` 命令拒绝未知 exe；
  - 锚定检查（清单检查和实际代码两层），修复工具重新生成的模式照同样的规则；
  - 结构和宽度（`DD_STRUCT`、`DD_FIELDS`）、重叠的判定、repair 对重叠的处理（第 7 节第 1 条）；
  - 组级结论（verify 侧），`group` 类失效要 `--allow-optional`；
  - 位置型依据（`DD_POSITIONAL`）和同组升级的扩展（应修 5）；
  - accept 的确认机制（`confirm.py` 开头的 7 条），主线维持「人工确认后可以 accept」的决定和理由（同形字段串里插入、删除时位置永远对不齐，一律拒绝会让流水线卡死），确认清单不能分辨伪造日志的局限；
  - 第 14 行「不编组的项全部是 NONE」改成「NONE 或 OFFLINE」（备注 2）。
- ADR 0036：运行时的组规则和代价；局限补上「相邻同形字段换序」（应修 4）、「虚表里原地换成一个形状相同的 getter（槽数不变、别的槽都没动）分不出来」、「EffectApplyResultSize 绑在清零的结尾上，是推出来的关系」；第 57 行 EffectApplyResultGuids 的说法改成现在的模式和界标；备注 11 的缺口。
- `06-workflow.md` 的手册：
  - verify 的新标记：`NOBL`（没有能用的基线）、`NREF`、`ANCH`（模式结尾没有锚，清单要改）、`OVLP`（重叠）、`GFAIL`（组不成立，文本按组列一行，组里各成员的 group 类失效只在 JSON 的 failures 里；成员自己的依据成立时逐项那一行仍是 OK）、`GRP` 里的「（只有位置型依据）」，以及「不用的基线」一行；
  - 第 4 步：`--apply` 有需要人工的项时退出码是 1、apply 之后的 verify 是 0（备注 8）；apply 之后报重叠时要人工改那一项；
  - 第 7 步：确认清单的写法（methods、evidence、insns、verified_value、batches，一份 test_events 日志确认全部事件负载项的写法：`{"method": "test_events", "evidence": "…/test_events.log", "items": ["Ev*", "Qy*"]}`），模板有一律拒绝的项时退出码 2，确认记录里有什么；
  - `baseline` 命令遇到未知 exe 要 `--out`；主清单的 accept 不能用 `--out`；版本名重复要 `--replace`。
- 计数：`08-handoff.md:8` 的「282 项、117 条依据、44 个组」改成 118 条依据、45 个组（另有 28 个结构、17 个位置型项）；ADR 0036:7 的「117 条依据求值」是 FA 时的实测，新的计数要等测试目录重跑自检。
- `08-handoff.md`：当前状态（已提交 `a6bb4da`，之后 FC、FD 的改动没提交）；需要用户决定的事里加上「位置型项每次同组变化都要人工确认」的成本、组规则在已知版本上的影响（已知版本全部成立，不受影响）；备注 4 的 hook_entry 那一句。
- `templates/native/README.md`：插件作者的基线要对着已知版本生成（未知 exe 的基线不能当参照），对未知 exe 校验又没有能用的基线时 verify 退出码 2（`nobaseline`）。现在 README 的流程本来就是这样，只要补一句说明。
- `02-architecture.md`（备注 3）、`04-roadmap.md`、`knowledge/README.md` 的「维护」：改了清单要重新生成基线这一条不变，基线多了虚表快照和依据模式。

### 8.5 其他

- 备注 1 的单元测试（hooked 标志）。
- 全量回归时 selftest 的对照一步要用新清单重新构建的 `dd_layout_compare`（FC 已在主 build 里构建过一次）。

## 9. 改动文件

- `tools/ddupdate/position.py`：重写（没有 skip、虚表快照、entry_position、table_status）
- `tools/ddupdate/layoutfix.py`：只有对上算确认、由虚表槽读出的值变了的规则、搜索要对上、佐证要约束值、原因去重
- `tools/ddupdate/verify.py`：`usable_baselines`、`nobaseline`/`noref`、组级结论、`group`/`overlap`/`anchor` 类失效、同组升级的扩展、佐证、报告的新标记
- `tools/ddupdate/repair.py`：基线过滤、reconcile（重叠、仍不成立的项、锚）、group_upgrade、accept（清单检查、标签、`--out`、模板退出码、新的失效类别、确认清单改用 `confirm.py`）
- `tools/ddupdate/confirm.py`：新文件，确认清单的模板和核对
- `tools/ddupdate/manifest.py`：`DD_STRUCT`、`DD_FIELDS`、`DD_POSITIONAL` 的解析和检查，锚定的清单检查，`overlaps`，组检查放宽
- `tools/ddupdate/align.py`：`tail_anchor`、`run_end`、`code_tail_anchor`
- `tools/ddupdate/regen.py`：重新生成的依据模式要过锚定检查，字段自己的位移写成 `??`
- `tools/ddupdate/baseline.py`：虚表快照、依据记录存模式
- `tools/ddupdate/sigs.py`：HOOK 入口不在异常目录里判失效
- `tools/ddupdate/mutants.py`：三个新样本，旧样本的组级结论和状态
- `tools/ddupdate/selftest.py`：不变式、组级结论的断言、往返的确认清单和 9 种反例、规则自检的新项
- `tools/dd_update.py`：`baseline` 命令拒绝未知 exe
- `tools/baseline/steam.json`、`nosteam.json`：重新生成
- `core/src/game/layout.inc`：48 条依据补锚、EffectApplyResult 两项、新宏的说明和默认定义、28 个结构、17 个位置型项、`ActorClassStruct` 组、组那一节的说明
- `docs/u1/fc-report.md`（本文件）

## 10. 没做到的事

- 写操作用到的字段没有补「绑定语义」的依据（审核 B 阻断 2 修法第 3 条：amount 被 movss 读的地方、source 被比较的地方）。主线的修法是重叠、组规则加局限，没有要求；InstSource / InstSourceData 换序仍然发现不了（应修 4）。
- EffectApplyResultSize 没能绑到栈分配或 new 上（第 3.2 节）。
- HeroClass、EventTime 没有单独构造样本（审核 B 的「同类」）。它们走的是同一套规则（槽里是叶函数），getter5 里 HeroClass 也在需要人工之列。
- 确认清单不能分辨伪造的日志。
- 备注 9 的佐证规则没有专门的样本或改坏实验（当前清单里没有被利用的例子，构造一个要人为造清单）。
- 改坏实验 `search_not_agree`（按依据搜索槽号时退回「不是对不上」）没被 selftest 抓住（第 5 节）：缺一个槽里是陌生函数、又能按形状搜到的样本。
- `skip_as_agree` 单拆时 repair 的状态不变（预演 verify 那一层照样挡住），selftest 靠逐项原因的断言才分辨出来；以后改原因的措辞要同步改 `mutants.py` 里的 `reasons`。

## 11. 留给下一个代理的事项

- FD：第 8 节全部（C++ 组规则照 `verify.group_verdicts`、`layout.h` 补 `#undef`、对照测试比较 `groups`、ADR 0035 / 0036、06、08、模板 README 的改动、备注 1 的单元测试）。
- 全量回归：selftest 的对照一步要用新清单重新构建的 `dd_layout_compare`；清单再改要重新生成基线（基线现在带虚表快照和依据模式，旧基线会让叶函数槽无法确认、整组升级）。
- 测试目录的自检日志的「布局核对」计数会从 117 变成 118（EffectApplyResultSize 变成 RUNTIME），P3/P4 场景检查里如有精确计数要跟着改（FC 没跑游戏，没核对）。
- 一次性脚本在 guest 的 `build/u1fc/scripts/`（路径已改成从那里运行），主机上的临时目录已删。
