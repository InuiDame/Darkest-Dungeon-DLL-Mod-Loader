# U1 对抗审核报告 D（第四轮）汇总

阶段工作文件，用户验收后删除。审核对象是 HEAD `b0e1864`：第二、三轮修复（用户在 12-05 提交进 `e6dbeeb`），以及之后的加载器提交 `e6dbeeb` 的加载器部分、`92ae389`、`b0e1864`。2026-12-10 分三路并行审核，各自只拿简报、产物位置和 04 的审核重点，不看实现者的报告。全文：

- 路线 1，Python 工具与确认机制：[review-d1.md](review-d1.md)（阻断 1、应修 7、备注 5）
- 路线 2，C++ 运行时与候选模式：[review-d2.md](review-d2.md)（阻断 2、应修 3、备注 4）
- 路线 3，12 月的加载器提交与 U1 的配合：[review-d3.md](review-d3.md)（阻断 1、应修 5、备注 5）

产物在 guest 的 `DD.ModLoader/build/u1review4/route1`–`route3/`。三路都没改源码和文档，没启动游戏。路线 2 配置副本时漏了 `-P .`，在主工程上重建过一次 `DDModLoader.dll`（HEAD 源码，加载器构建计数器到了 `2026.12.10 2`），仓库文件没变。

## 审核 C 的复核

- 阻断 1（确认清单空洞通过）：原来的形状全部挡住，每种单独试确认数都是 0（D1）。新的空洞形状见 D1-B1、D1-S2、D1-S3、D2-B2。
- 阻断 2（`EffectApplyResultSize`）：运行时已修，`ApplyEffect` 的结果对象只写到 +0x1F，0x100 字节缓冲加哨兵够用（D2 读了 `4CB4D0`、`4C5050` 的反汇编）；确认的两条路仍有缺口，见 D2-S1。
- 应修 1（Listener 组）、应修 2（未知版本上的组规则测试）、应修 3（改坏抓不住的分支）：已修。Python 一侧「基址不能是 rsp、帧指针 rbp」这条规则仍没有测试（D1 备注 4）。
- 备注：1、3、4、7、8 已修，6、9 部分修复。

## 新发现

编号前缀是路线：D1 = 路线 1，D2 = 路线 2，D3 = 路线 3；B 阻断，S 应修，N 备注。

### 阻断

| 编号 | 问题 | 后果 |
| --- | --- | --- |
| D1-B1 | 一项改用反汇编复核或人工声明后，候选运行里它自己的 FAIL 记录不起作用；audit 也只重查 `run` 确认的项 | 副本里把 `TargetHit` 的错值 0x18 accept 了，accept、audit 退出码都是 0；DDCore 每次命中结算按这个偏移写 TargetData |
| D2-B1 | `combat.cpp:851` 写的 `BuffGuidSize/guid_counter_u32` 不在 `records.py` 的覆盖表里 | 候选场景第 2 步在城镇里 `buff_add` 就写出这条，之后 `candidate_check` 恒报退出码 3，`confirm.check_run` 整个目录不认，用户的候选验收做不成 |
| D2-B2 | 原型项的运行检查只看前缀参数；Query 可写字段的检查只要求「有限、绝对值小于 1e5」，medium 的通过算确认 | 原型末尾加参数、Query 字段挪到邻居上照样通过；原型项不能用反汇编复核，存档写入的原型只有运行记录这一条路 |
| D3-B1 | DLL 默认不加载的判定也套在 DDCore 的新协议插件发现上（`core/src/plugin/discovery.cpp:72-83`），`rig.py` 不写 `DDModLoader.cfg` | 测试目录里 `test_events`、`probe_layout`、`test_combat` 全被跳过，候选运行拿不到插件的记录；另外 9 个方案同样受影响；`candidate_check` 遇到缺插件日志只报一堆 MISS |

### 应修

| 编号 | 问题 |
| --- | --- |
| D1-S1 | 完整 selftest 在 HEAD 上退出码 1：`relocate_sched` 的预期还写着旧的 `Listener` 组（`KeyError`，后半段不变式没跑），`result_ptr8` 预期是 FE 之前的；验收「自测一条命令全部通过」不满足 |
| D1-S2 | 反汇编复核的类型检查太宽：OFFSET 接受 `call [rax+18h]`、`nop`、带索引的操作数，SIZE/COUNT/ENUM 接受栈上的立即数写入；值是 0、1、4、8 的项基本等于没查；selftest 的正例（「InstAmount 在复制构造里读 +0x48」）实际是 `479CD0` 里和 `'corpse'` 比字符串的循环 |
| D1-S3 | 同组升级、依据位置无法确认、位置型的 RUNTIME 项，可以用依据自己命中的那条指令确认（92 项里 73 项，11 个位置型项全在其中），同组升级在 accept 这一关等于没有 |
| D1-S4 | `DD_ATTEST`：`QyLootDarknessBuff_result` 理由写「只读」实际可写，`QyTownGoldInterestBuff_interest` 也可写；三个 Proto 项是 hook 原型，detour 会转发调用游戏函数，其中 `ProtoSaveSlotBackup` 碰存档备份 |
| D1-S5 | medium 的 int、float、bool 合理性检查（48 项）当作确认，旧偏移读到邻居字段或填充也通过，其中有可写的 Query 字段（和 D2-B2 同源） |
| D1-S6 | 主清单不能 `--yes` 的拦截只看命令写法，`--tree DD.ModLoader`、`--sigs/--layout` 指向主清单都放行 |
| D1-S7 | 插件 `--sigs` 的 accept 不带 `--out` 时基线写进仓库的 `tools/baseline`，版本名沿用主清单的，副本里 `steam.json` 被覆盖成 5625 字节 |
| D2-S1 | `EffectApplyResultSize` 的反汇编复核只关联到 `4CB4D0`，成员实际在 `4C5050`、`4CA390` 里写；运行检查只覆盖走到的分支，却标 strong |
| D2-S2 | 候选运行用的 Steam 存档（`userdata\…\262060\remote`）和真实安装共用，`rig.py run --candidate` 不备份；ADR 0036:101 把测试目录当成了存档的保护 |
| D2-S3 | 游戏内的候选证据来自 FE 的构建（清单哈希 `0dddc186…`），HEAD（`23242d62…`）没在候选模式下跑过，ADR 0036:131 的 [运行] 说法过时 |
| D3-S1 | 主菜单版本显示 hook 依赖的游戏布局（特征码、call 偏移 46、入口 14 字节、0x100 缓冲、变参原型、`str_build_number`）不在清单里；两个变异样本上 verify 都报 OK，`v_string` 上照样装到别的文本上（失败关闭，不越界） |
| D3-S2 | 版本 hook 的 gate 用 `call`+`ret`，原函数入口 `rsp%16` 差 8，下游调 ucrtbase 的 `__stdio_common_vsnprintf_s`；guest 上没崩，别的系统没保证 |
| D3-S3 | SEH 处理块里读已失效的异常指针（`version_ui.h:133`、`early_hook.h:157/194/206`），日志记成异常码 0；处理块里可能二次崩溃（推断） |
| D3-S4 | `rig.py compare-log` 在新的时间戳格式下失效，diff 列出全部行 |
| D3-S5 | 文档和代码不符：`02-architecture.md:60`（已删掉的入口 hook）、`:98`（SEH）；ADR 0036 的 loader 依赖、用 cfg 禁用 DDShield 的说法；06、11 没写插件要在 cfg 里启用；`hooks.md` 没有版本 hook；README 写「不修改 Darkest.exe」 |

### 备注

- D1-N1 证据全部不在时 audit 仍报「对得上」、退出码 0。
- D1-N2 audit 不核对 `accept_edit` 改的是不是这个 SHA1 的那一行。
- D1-N3 06 第 9 步「没有输入就拒绝」和实际不符，灌进去的 `yes` 记成 interactive。
- D1-N4 「基址不能是 rsp、帧指针 rbp」没有测试。
- D1-N5 disasm 的证据文件只要含这个 RVA 的十六进制子串就算。
- D2-N1 容量项、`ActorIdSize`、`ActorFloatSize` 的检查强度标注高于实际区分力（有可运行时核对的邻居兜底）。
- D2-N2 插件写的记录里清单哈希取自 DDCore，值和常量来自插件自己编进去的清单，插件比 DDCore 旧时发现不了。
- D2-N3 `rig.py run` 不带 `--candidate` 时原样传 `DD_LAYOUT_CANDIDATE`（DDCore 的三个条件照样挡着）。
- D2-N4 `game::Resolve` 是否按 `UsableSignatures` 给地址没有测试。
- D3-N1 近跳板页以格式化函数为中心分配，call 点到跳板的 rel32 没有范围检查。
- D3-N2 没有 DDCore 的安装每次启动写一条 ERROR「未加载 DDCore.dll」。
- D3-N3 测试目录里的 DDShield 现在因为没有 cfg 而不加载，要由受管的 cfg 固定下来；测试目录的 `DD Mod Lib` 比真实安装少 6 个 DLL。
- D3-N4 真实安装的 `dbghelp.dll` 已换成 2026.12.5.17，`rig.py` 的真实安装保护一直报警，没有重记基线的命令。
- D3-N5 新单元测试只测了纯函数，D3-B1、S2、S3 都没测到。

### 无法确认

- medium 检查在真实候选运行里的区分力、Query 负载挪动后旧偏移上的值能否通过：缺「负载里插了字段」的真实新旧 exe（D1、D2）。
- `ProtoSaveSlotBackup` 参数变了的实际后果（D1）。
- 灌 `yes` 在用户的 mintty 终端下怎么记（D1）。
- HEAD 构建在游戏里的候选运行（D2，没启动游戏）。
- 测试目录里第三方 DLL 对战斗中记录的影响（D2，补丁点不和特征码、依据重叠，定量要去掉它们再跑一次对照）。
- D3-S2 在别的 Windows 版本上会不会真崩；D3-S3 在真实的 DllMain 和 detour 里是记错还是二次崩溃；英文界面下「加载器版本：」有没有字形；加载器日志退回 `%LOCALAPPDATA%` 时 DDCore 汇聚的行写到另一个文件（D3）。

## 查过没有发现问题的范围（摘要）

- 候选开关在真实安装上误开：联接、符号链接、短文件名、大小写、`\\?\`、相对路径、目录名变体、硬链接、`subst` 都没骗过三个条件（D2）。
- 清单哈希：C++、Python 两边一致；accept 换宏、`line_edits`/`undo_edits` 能还原；audit 对「accept 之后改过」「证据换过」报 1（D1、D2）。
- `cpp_compare`：29 个默认 exe 加 8 个变异样本两边一致；副本构建 123 个编译单元，`-W3` 警告 0（D2）。
- 运行记录的解析和校验：别的运行标识、exe、清单哈希、截断的行、没有候选横幅都整个目录不算（D1）。
- 读档闪退修复：Steam 版和离线版定位到同一处 call（`FrontEndDisplay::PrePanelShowInternal`，Steam `416DBB`、离线 `4065F1`），格式化函数的另外两百多个调用点没被改；补丁不落在特征码和依据上；`env.sh` 清 `DDPATH` 有效；`LAYOUT-RECORD` 是 INFO 级，不被汇聚、不受 200 条上限影响，新格式下 `candidate_check` 的输出不变（D3）。
- 06 第 4、9 步在副本里走通（除了 D1-B1、D1-N3 两处）；`candidate_check --scope` 的期望项数和覆盖表一致（D1）。
