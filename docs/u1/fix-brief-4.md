# U1 第四轮修复简报（审核 D 之后）

阶段工作文件，用户验收后删除。审核汇总见 [review-d.md](review-d.md)，三路全文 [review-d1.md](review-d1.md)、[review-d2.md](review-d2.md)、[review-d3.md](review-d3.md)；前几轮的修复简报见 [fix-brief.md](fix-brief.md)、[fix-brief-2.md](fix-brief-2.md)、[fix-brief-3.md](fix-brief-3.md)，原简报见 [brief.md](brief.md)。审核 D 有 4 个阻断项，修完后再审核一轮。

改动叠在 HEAD `b0e1864` 上，**不 commit**。`b0e1864` 之前的三个加载器提交是用户自己做的，这一轮第一次把它们放进阶段流程；改用户的代码时只修审核指出的问题，不改功能和界面文字的设计。

分两个代理按顺序修：**FG** 负责 C++、加载器、`rig.py`、清单条目和游戏内验证，先做；**FH** 负责 Python 的确认机制、样本和文档，在 FG 之后接手。报告分别写到 `fg-report.md`、`fh-report.md`。

## 问题的根源

- 确认机制剩下的空洞（D1-B1、D1-S2、D1-S3、D1-S5、D2-B2）有同一个形状：**证据的强度按方式算，不按它能不能区分错值算**。反汇编复核只要有一条带着值的指令，运行检查只要值落在合理范围里，就算确认；而错值往往同样满足。这一轮的原则：一种证据只有在「把值换成邻近的错值时它会不通过」的情况下才能算确认；区分不出时就是 weak，只说明读得到。
- 候选验收做不成（D2-B1、D3-B1、D2-S3）是因为几处改动没有在 HEAD 上端到端跑过：用户的加载器改动改了插件的加载规则，C++ 加了检查名而覆盖表没跟上，游戏内的候选证据还是 FE 那一版构建的。这一轮结束时，HEAD 的构建要在测试目录里按候选模式实际跑一遍，检查工具在这份日志上通过。
- 用户的加载器改动引入了一个不在清单里的游戏布局依赖（D3-S1），正是 U1 要消除的那种。

## 主线的决定

### 确认机制（FH，清单条目由 FG 改）

1. **D1-B1**：候选运行里某一项有 FAIL 记录时，这一项不能用任何方式确认（不论 `run`、`disasm`、`attest`），accept 拒绝并提示回到第 3 步。「用到的目录」指确认清单里出现过的全部候选运行目录。audit 对用到的全部目录重查 FAIL。selftest 往返加这个反例。
2. **D1-S2 反汇编复核的类型检查**：照 D1 的修法收紧。OFFSET、SLOT 排除 `call`、`jmp`、`nop`、`lea`（OFFSET）和带索引寄存器的操作数，按 `DD_FIELDS` 的宽度核对操作数大小；SIZE、COUNT、ENUM 排除目的操作数在栈上的指令。值是 0、1、4、8 的项从 `can.disasm` 里拿掉。selftest 的正例换成确实读写这个字段的指令，并加 `call [reg+X]`、`nop`、栈写入的反例。
3. **D1-S3**：`kinds` 有 `group`、`unconfirmed` 的项和位置型项，disasm 引用的指令不能落在这一项任何依据的命中范围里，而且要在依据所在函数以外的关联函数里；做不到的只收候选运行的记录。
4. **D1-S5、D2-B2 的范围检查**：int、float、bool 的范围检查统一降为 weak。可写的字段（DDCore 按这个偏移写游戏内存，包括 Query 写回、combat 写操作）不能只靠范围检查确认，要有区分得出的检查（FG 设计：写回以后游戏的结果确实按写入的值变化、和同一负载里已确认字段的关系、哨兵等），或者反汇编复核。只读字段如果降为 weak 之后没有任何方式能确认，FH 列出来，在 ADR 0035 里写明后果（只读字段读错只影响脚本拿到的值），这批项交给用户决定是否加进 `DD_ATTEST`，这一轮不自行加。
5. **D2-B2 的原型项**：前缀参数的运行检查降为 weak（它看不到末尾新增的参数）。新增一种机器检查 `proto`：在 hook 的函数入口到第一个 `call`/`ret` 之间，不读超出原型的参数寄存器、不读 `[rsp+28h]` 以上的栈参数、不读原型以外的 xmm 参数寄存器，按清单的原型逐项核对；FG 在 `layout.inc` 里给每个 Proto 项写明原型（参数个数和种类），FH 实现检查并接进确认。这种检查做不到的原型项，在报告里列出来。
6. **D1-S4 `DD_ATTEST`**：去掉 `QyLootDarknessBuff_result`、`QyTownGoldInterestBuff_interest`、`ProtoSaveSlotBackup`、`ProtoAppShutdown`、`ProtoCreateAppSystems` 的人工声明（后三个改用第 5 条的 `proto` 检查）。剩下的人工声明逐项把理由改成和代码一致，表里注明会不会写游戏内存、调用游戏函数。整张表仍然等用户审定。
7. **D1-S6**：主清单不能 `--yes` 改成按解析后的绝对路径判断：特征码或布局文件等于仓库的主清单、或者基线目录等于仓库的 `tools/baseline`，一律拒绝。
8. **D1-S7**：插件 `--sigs` 的 accept 和 `baseline` 一样要求 `--out`。
9. **D2-B1**：`guid_counter_u32` 进覆盖表。再加一个双向的一致性检查：C++ 源码里每一处 `cand::Record`、插件里写记录的检查名都在覆盖表里，覆盖表里的每个检查名都在源码里出现，接进 `candidate_check --self-check` 和 selftest。`candidate_check` 在缺某个插件的日志时直接报出原因（哪个插件没加载、去看 `DDModLoader.cfg`），不只给 MISS。
10. **D2-S1**：`EffectApplyResultSize` 的关联函数加上 `4C5050`、`4CA390`（`DD_FUNC`，FG 改清单）；运行检查只覆盖走到的分支，强度降为 medium，并照第 4 条的原则重新判断它能不能单独确认。
11. **D2-N1、D2-N2**：检查强度标注按实际区分力改；插件写的记录带上插件自己编进去的清单哈希，和 DDCore 的不同时整条记录不算。
12. **D1-N1–N5**：都修。audit 在证据不在时给出不同的结论和退出码；核对 `accept_edit` 改的是这个 SHA1 的行；06 第 9 步照实写灌 `yes` 的情况；给「基址不能是 rsp、帧指针 rbp」加测试；disasm 证据文件里这一行要同时有这条指令的文本。
13. **D1-S1**：两个样本的预期按 FE 之后的组和 NONE 项改；`check_sample` 对不存在的组报问题，不抛异常。

### 测试目录和候选运行（FG）

1. **D3-B1**：`rig.py deploy` 按方案写一份受管的 `DDModLoader\cfg\DDModLoader.cfg`：方案部署的插件全部启用，方案以外的非 `DD Mod Lib` DLL（包括 `mods/DDShield/`）明确禁用；这个文件记进 `.rig.json`，像别的方案文件一样被 `deploy` 管理。各方案都要按新规则检查一遍，`status` 显示每个 DLL 实际会不会加载。**用户的设计「非 `DD Mod Lib` 的 DLL 默认不加载」不改**。
2. **D2-S2**：`rig.py run`（至少 `--candidate`）在启动游戏之前把这个游戏的 Steam 存档目录（`userdata\<id>\262060\remote`，以及它实际用到的其他存档位置，FG 先查清楚）复制到 `build/rig_backup/<时间>/`，打印备份位置，备份失败就不启动；写一个 `rig.py restore-saves <备份>`，恢复前要求终端确认。ADR 0036 里「测试目录保护存档」的说法改正。
3. **D2-N3**：`rig.py run` 不带 `--candidate` 时从子进程的环境里去掉 `DD_LAYOUT_CANDIDATE`。
4. **D3-S4**：`compare-log` 比较前去掉时间、级别前缀，按新旧两种格式都能比。
5. **D3-N4**：真实安装的 `dbghelp.dll` 是用户在 12-05 自己装的新构建。加一个重记真实安装基线的命令，要在终端里确认，**FG 不运行它**，在报告里写给用户。

### 加载器（FG）

1. **D3-S1**：版本显示依赖的游戏布局全部登记进清单：特征码进 `signatures.inc`（必要时 `DD_ENTRY`），call 在函数里的偏移、入口要偷取的字节、缓冲大小、原型、被识别的字符串进 `layout.inc`，带依据，并接进 verify 的依赖表（能力名例如 `loader.version_ui`）。加载器在安装之前做运行时核对：call 的目标确实是格式化函数、被引用的字符串确实是构建号那一条，不对就不装、写一条日志。D3 的两个变异样本（`v_frame`、`v_string`）verify 要报失效、运行时核对要拒绝，进 selftest 的样本或对照测试。基线重新生成。
2. **D3-S2**：gate 改成 `jmp`，原函数入口的栈对齐和直接调用时一样；写测试核对入口的 `rsp % 16`。
3. **D3-S3**：在过滤函数里复制异常码、地址和模块，处理块不再碰异常指针；三处（`version_ui.h`、`early_hook.h` 的三处）都改，写测试。
4. **D3-N1**：call 点到跳板的 rel32 加范围检查，超出就不装。
5. **D3-N2**：没有 `DDCore.dll` 时那一条改成 INFO。
6. **D3-N5**：给受管 cfg 的加载判定、gate、SEH 的修复补测试，尽量走真实路径。
7. **D2-N4**：给 `game::Resolve` 按 `UsableSignatures` 给地址补测试。

### 游戏内验证（FG，最后做）

在 HEAD 加上这一轮的改动构建全部目标以后：

- 启动前确认 guest 上没有 `Darkest.exe` 在运行；测试目录里的 `mods/DDShield/`、`mods/DD Mod Lib/SpineFix.dll` 不要删也不要改，靠受管 cfg 禁用 DDShield。
- 已知版本自检、未知版本自检（导出主题表，ADR 里「只剩几个主题」的数字按这次更新）、候选模式自检（`DD_LAYOUT_ASSUME_UNKNOWN=1` 加 `--candidate`，产出 HEAD 构建的结构化记录，D2-S3），`rig_textdiff.py`。日志存成 `u1fg-*`。
- 确认 `test_events`、`probe_layout` 真的加载了、写了记录。
- 用 FH 改之前的 `candidate_check.py --scope menu` 先查一遍，报告里写结果；FH 改完后再查一遍。
- 主菜单版本号正常显示，读一次档不闪退（自检能走到的话；走不到就写清楚，交给用户在候选场景里看）。
- 跑完后测试目录保持 `scenario4`（或者改为候选场景要用的方案，写清楚）。

## 分工

### FG：C++、加载器、`rig.py`、清单条目、游戏内验证（`core/`、`loader/`、`common/`、`tests/`、`tools/rig.py`、`layout.inc` 和 `signatures.inc`、ADR 0036、`02-architecture.md`、`knowledge/dd1/hooks.md`）

上面「测试目录和候选运行」「加载器」「游戏内验证」全部，「确认机制」里标了 FG 的清单条目（第 5 条的原型、第 6 条去掉 `DD_ATTEST`、第 10 条的 `DD_FUNC`），第 4 条里可写字段的区分检查的 C++ 一侧（`test_events`、探针、DDCore 的记录）。**清单的改动全部由 FG 做完再跑游戏内验证**，FH 不改 `layout.inc`、`signatures.inc`，需要改时写进报告交主线，避免游戏内记录的清单哈希再次作废。

收尾：全部目标 0 警告，`dd_core_tests`、`dd_lua_tests`、`cpp_compare` 通过；verify 在 Steam 版和离线版上退出码 0；基线重新生成、两次生成字节一致。

### FH：Python 确认机制、样本、文档（`tools/` 除 `rig.py`、`docs/`、`knowledge/README.md`、`templates/`）

上面「确认机制」除了标了 FG 的部分。selftest 的正向样本改用 FG 的候选运行日志（`selftest.step_confirm` 现在用的是 `u1fe-candidate`）。

文档：ADR 0035（确认机制的新规则、weak 的定义、只读字段的后果）、06（第 4、7、9 步，cfg、存档备份、`restore-saves`）、11（候选场景：受管 cfg、存档备份、版本号和读档的观察点）、README.md 和 D3-S5 列的其余不一致（FG 已改的除外）、`08-handoff.md`、`04-roadmap.md`；「只读字段降为 weak 后没有确认方式」的清单和更新后的人工声明表，交主线。

收尾：
- 完整 selftest 退出码 0；
- 重放审核 D 的复现（D1-B1 的 `TargetHit`、D1-S2/S3 的数据脚本、D1-S6/S7、D2-B1 的 `sim_guid`、D2-B2 的原型和 Query 形状），全部被拒绝或修好；
- `candidate_check --scope menu` 在 FG 的候选日志上通过，用它正向确认菜单层面的项；
- 06 改过的步骤在临时副本里用 FG 的候选日志走一遍。

## 共同约束

- 在 guest 上构建和运行工具，用 ToolSearch 加载 `mcp__duet__worker_*` 工具；命令开头 `source DD.ModLoader/tools/env.sh`。
- 不 commit，不碰真实安装，遇到 360 拦截就停下。
- accept 只在 `--tree` 副本里跑，不对主清单跑 accept。
- 在没有 `xmake.lua` 的子目录里运行 xmake 要带 `-P .`；在副本里构建前先确认当前目录，别落到主工程上。
- 中间产物放 guest 的 `build/u1fg/`、`build/u1fh/`。

审核报告是要处理的问题清单，里面的每条发现都要先自己复核，再动手修。复核后认为不成立的，写明理由，不修。

## 报告

写到 `fg-report.md` 或 `fh-report.md`：
- 逐条写审核编号、处理结果、证据；
- FG 附受管 cfg 的方案表、Proto 项的原型表、可写字段的区分检查表、版本显示的清单条目；
- FH 附更新后的人工声明表、「只读字段降为 weak 后没有确认方式」的清单、强度标注的改动表；
- 改动文件；
- 没做到的事；
- 留给下一个代理的事项。
