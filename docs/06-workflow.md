# 工作流

## 阶段流程

1. 主线整理阶段简报：范围、验收清单（来自 [04-roadmap.md](04-roadmap.md)）、需要读的知识库条目。
2. 派 Opus 代理实现。结束条件：验收清单逐项有证据，或写明做不到的原因。工程量大时拆成小阶段，每个小阶段派一个新的代理，报告追加到阶段的工作文件（如 `p<N>-progress.md`），下一个代理从那里接手，避免上下文被压缩。
3. 派另一个 Opus 代理做对抗审核，只给简报和产物位置，不给实现者的结论。
4. 处理审核结果。有阻断项时修完回到第 3 步；只有应修项时修完并验证即可。
5. 跑验收清单，证据（日志、测试输出）汇报给用户。
6. 更新文档，新的设计取舍写成 [ADR](adr/)；涉及加载器集成的，同步更新功能清单和 Mod 作者指南。整理知识库和工具。阶段的工作文件（简报、进度、审核报告、修复简报）在用户验收后删除，代码和测试里引用的审核编号整理成 `history/` 下的索引。
7. 停下来等用户手动验收，通过后才启动下一阶段。

## 验收分级

依据见 [ADR 0016](adr/0016-test-rig-and-manual-scenarios.md)。

- **离线**：xmake 单元测试（事件中枢、沙箱、调度不依赖游戏），特征码离线校验。
- **自检**：在 guest 上启动测试目录里的游戏，自检后退出，停留在主菜单，不进存档。
- **场景**：真实走到城镇、地牢、战斗的流程，由用户操作，日志作证据。

## 工具

所有命令都在 guest 上运行，工作目录是 `D:\workplace`。

| 要做的事 | 命令 |
| --- | --- |
| 配置环境 | `source DD.ModLoader/tools/env.sh`，默认不部署进真实安装 |
| 配置并构建 | `dd_config`，然后 `xmake build <目标>` |
| 测试目录 | `python -B DD.ModLoader/tools/rig.py <命令>`，`status`、`deploy`、`run`、`save-log`、`compare-log`、`verify-real` 等，见 `--help`。`deploy <方案>` 同时写一份受管的 `DDModLoader\cfg\DDModLoader.cfg`：方案部署的插件启用，测试目录里其余不在 `DD Mod Lib` 的 DLL（`mods\DDShield`、`hero_level_cap`、`BeaconDLL` 等）显式禁用（加载器和 DDCore 对 cfg 里没列出的 DLL 一律不加载）；`status` 列出每个 DLL 实际会不会加载，`check-cfg [方案...]` 离线模拟各方案（不写文件） |
| 存档备份 | `rig.py run` 每次启动游戏之前把存档（全部账号的 `<Steam>\userdata\<账号>\262060`、文档目录的 `Darkest`、测试目录的 `DDModLoader\save`）复制到 `build/rig_backup/<时间>/`，打印备份位置，备份失败就不启动（测试目录不隔离存档，Steam 存档和真实安装共用、还会云同步，ADR 0036）。游戏没运行时单独备份：`rig.py backup-saves`；恢复：`rig.py restore-saves build/rig_backup/<时间>`，要在终端里输入 `yes`，游戏在运行、清单对不上、标准输入不是终端时拒绝，被覆盖的目录改名保留 |
| 真实安装的基线 | `rig.py rebaseline-real`：打印真实安装基线文件（`dbghelp.dll` 等）的新旧指纹，在终端里输入 `yes` 才重记 `.rig.json` 的 baseline。用户自己往真实安装里装了新构建以后用，代理不运行 |
| 保存一次运行的日志 | `python -B DD.ModLoader/tools/rig.py save-log <名字>`，复制到 `build/rig_logs/<名字>/`，保留修改时间并记下方案和部署时间，同名拒绝 |
| 特征码和布局校验 | `python -B DD.ModLoader/tools/dd_update.py verify [exe...]`，默认 Steam 版和离线版：`signatures.inc` 的全部检查（含 HOOK 命中位置必须是函数入口、偷取不少于 5 字节）、命中的函数和基线（`tools/baseline/`）是不是同一个、依据唯一命中的位置是不是基线里那条指令（依据位置核对：对不上是误绑定，没法对照又没有别的依据佐证是「无法确认」）、`layout.inc` 每条依据求值、依据模式的结尾有没有锚、同一结构里字段有没有重叠、组级结论（和运行时的组规则同义）、同组（`DD_GROUP`）有成员变了时列出组里要人工核实的项，报出受影响的服务和主题；只有已知版本的基线能当参照；`--json <文件>` 写机器可读的报告，`--only sigs,identity,layout` 只做其中几项，`--tree <源码副本>` 用副本里的清单和基线，`--sigs <文件>` 校验插件自己的特征码文件；退出码 0 通过、1 只有可选项失效、2 必需项失效（含组规则拖下的必需项）、有误绑定、无法确认、重叠、模式结尾没有锚或没有参照、3 清单或参数有错。`check_sigs.py`、`check_actor_layout.py` 是它的薄封装（`--only sigs,identity`、`--only layout`，两个都含依据位置核对），新文档不再用这两个名字 |
| 修复 | `python -B DD.ModLoader/tools/dd_update.py repair --exe <新 exe> [--apply --label <版本名>] [--tree <源码副本>] [--old-exe <旧 exe>] [--out <目录>]`：对 verify 失败的项在新 exe 里定位，重新生成特征码、偏移、依据模式，预演 verify；输出 `report.txt`、`report.json`、`signatures.diff`、`layout.diff`、`rva_map.tsv`（默认 `build/repair/<SHA1 前 12 位>/`）。`--apply` 只改清单（`--tree` 时改副本）并再 verify，未知 exe 同时写候选记录 `DD_CANDIDATE_BUILD`（要 `--label`），不记为已知版本。退出码 0 没有需要人工的项、1 只有可选项需要人工、2 有必需项需要人工 |
| 确认新版本（用户） | `python -B DD.ModLoader/tools/dd_update.py accept --exe <新 exe> [--label <版本名>] [--replace] [--tree <源码副本>] [--confirm <清单>] [--confirm-template <文件>] [--allow-optional] [--yes] [--sigs <插件特征码> --out <目录>]`：把候选记录 `DD_CANDIDATE_BUILD` 原地换成 `DD_KNOWN_BUILD`（没有候选记录时直接加）、生成 `tools/baseline/<版本名>.json`、把确认记录存成 `tools/baseline/confirm/<版本名>.json`。**accept 是用户的步骤**：写之前在终端里问一次，答 `yes` 才写，标准输入重定向到空或答的不是 `yes` 拒绝；`--yes` 只给 `--tree` 的副本和插件，写的是仓库主清单（按解析后的绝对路径：特征码、布局文件就是仓库的，或者基线写进仓库的 `tools/baseline`）时带它就拒绝，代理只在副本里跑；插件的 `--sigs` 要 `--out`。规则见 [ADR 0035](adr/0035-update-pipeline.md)「确认新版本」「确认机制」：必需项失效（含组规则拖下的必需项）、误绑定、只有 verify 做的静态检查不过、离线依据不过、重叠、模式结尾没有锚、没有参照一律拒绝；`--allow-optional` 只放行运行时自己会发现的失效（含 `group` 类）；全部 NONE 项、同组升级的项、依据位置无法确认的项要在 `--confirm` 的清单里确认，核实方式是候选运行的结构化记录（`run`）、关联函数里的反汇编复核（`disasm`）、原型项的原型检查（`proto`）、清单 `DD_ATTEST` 允许的人工声明（`attest`），写法见下面第 9 步；确认清单用到的候选运行目录里有一项不通过的记录，这一项用什么方式都不能确认；`--confirm-template` 生成要填的清单（不接受，有一律拒绝的项时退出码 2、只有要 `--allow-optional` 的项时 1）；`--replace` 去掉同名的旧版本行，版本名已经属于别的 SHA1 时不带它就拒绝；主清单不能用 `--out` |
| 候选运行 | `python -B DD.ModLoader/tools/rig.py deploy candidate`，`rig.py run --candidate [--no-kill]`，`rig.py save-log <名字>`，再 `python -B DD.ModLoader/tools/candidate_check.py <日志目录> --scope menu\|town\|dungeon\|battle\|full --exe <SHA1>`：repair --apply 写了候选记录、重新构建以后，新 exe 在测试目录里按候选版本运行，DDCore、`test_events`、`probe_layout` 对没有静态依据的项写结构化核对记录（`LAYOUT-RECORD`），检查工具逐条核对、按项汇总；测试插件没有加载、和 DDCore 不是同一份清单构建的时候直接报出原因（退出码 3）；`--coverage` 打印覆盖表（含强度），`--self-check` 离线预演，另做覆盖表和源码的双向核对（源码里写的每个检查名都在覆盖表里，覆盖表里每一条都有源码写它）。用户的场景见 [11-candidate-scenario.md](11-candidate-scenario.md) |
| 复查确认记录 | `python -B DD.ModLoader/tools/dd_update.py audit tools/baseline/confirm/<版本名>.json [--tree <accept 那次的副本>]`：清单哈希等于接受后的、accept 的逐行改动只是把这个 SHA1 的候选记录换成同参数的 `DD_KNOWN_BUILD`（`--replace` 另去掉同名的旧行）且还原出来等于确认时的、证据文件的 sha256、还在的运行记录按确认时的清单重新核对、用到的全部候选运行目录里没有不通过的记录。退出码 0 全部对得上，1 有对不上的，2 记录读不了，3 记录本身对得上、但有证据已经不在、没法核对 |
| 基线快照 | `python -B DD.ModLoader/tools/dd_update.py baseline`，重新生成 `tools/baseline/steam.json`、`nosteam.json`（format 2，同一个 exe 两次生成字节一致，带虚表快照和依据模式）；改了 `signatures.inc` 的特征码、`layout.inc` 的依据，或者改了 `tools/ddupdate/baseline.py`，都要重新生成。未知 exe 只能带 `--out` 写到别处（不能当参照，只有已知版本的基线能当参照） |
| 自测 | `python -B DD.ModLoader/tools/dd_update.py selftest`：跨版本盲定位、变异样本（`tools/ddupdate/mutants.py`，生成到 `build/u1d/mut/`，19 个，含审核 B 的三个阻断形状、审核 C 的 `result_tail_flag`、审核 D 的加载器版本显示 `v_frame`、`v_string`）、清单变异冒烟、确认机制的单元检查（反汇编复核的关联函数、指令边界和按类型的收紧、运行记录和强度、原型检查、人工声明、主清单不能 `--yes`、覆盖表和源码的双向核对）、`repair --apply --label`/候选记录/编译/`accept`/`audit` 的往返（含确认清单的 26 种反例、交互确认和 audit 的退出码）、规则自检（对照测试的分类、加载器 GLOBAL、偷取字节、accept 的拦截、审核 A 的 B1 原始反例、审核 B 的应修 1、阻断 1–3、应修 5、备注 11，组规则拖下必需项，重叠检查的超出大小项和宽度登记、layoutfix 的虚表平移守卫）、C++/Python 对照（含组级结论），退出码 0 才算通过，约 50 分钟；`--only`、`--samples` 只跑一部分。要先 `xmake build dd_layout_compare`。只跑盲定位：`dd_update.py blind` |
| C++/Python 对照 | `xmake build dd_layout_compare`，然后 `python -B DD.ModLoader/tools/ddupdate/cpp_compare.py [exe...]`：DDCore 的运行时核对（按节映射 exe，不执行）和 verify 逐项比较特征码、依据和组级结论（每个组的 `status`、`triggers`），再核对 C++ 的停用开关覆盖了不成立的组里全部成员的依赖表，退出码 0 全部一致；Python 独有的检查（失效原因全是类别 `static` 的 HOOK 静态检查和 `DD_ENTRY`、依据位置核对）单列，原因里有运行时也做的检查而 C++ 判成立的算不一致；`--self-check` 只跑分类规则的自检。U1b 的失败路径样本用 `python -B DD.ModLoader/tests/layout_compare/make_mutants.py` 生成 |
| 写布局依据 | `python -B DD.ModLoader/tools/dd_update.py suggest <清单项> --sig <特征码> [--origin HIT\|TARGET\|VSLOT --slot N] [--rel 项 --mul N]`，在函数里找等于常量的字段，给出两个版本都通过的 `DD_EVIDENCE` 候选；格式见 `core/src/game/layout.inc` 开头 |
| 相似度数据 | `python -B DD.ModLoader/tools/dd_update.py simstats --json <文件>`，同一函数跨版本、最近冒充者、随机函数对的相似度分布（同一性阈值的依据） |
| Lua 类型声明 | `python -B DD.ModLoader/tools/gen_lua_types.py`，从 `sdk/lua/topics.json`（`rig.py deploy topics` 运行一次导出）生成 `sdk/lua/dd_topics.lua`，`--check` 只核对 |
| Lua 离线测试 | `xmake build dd_lua_tests && xmake run dd_lua_tests`（`-v` 打印日志），沙箱、预算、生命周期、事件、调度、句柄 |
| P3 场景检查 | `python -B DD.ModLoader/tools/p3_scenario_check.py`，逐项判断场景日志通过、失败或没有触发；`--selftest DD.ModLoader/build/p3d_rehearsal` 用 `dd_lua_tests` 生成的预演日志自测；用法见 [09-lua-scenario.md](09-lua-scenario.md) |
| P4 场景检查 | `python -B DD.ModLoader/tools/p4_scenario_check.py --log-dir <scenario4 的日志> --combat-log-dir <combat 的日志>`，`--selftest` 用 `dd_lua_tests` 生成的 `build/p4c_rehearsal` 自测；构造旁路不一致用 `rig.py tamper-persist`，重跑前清旁路用 `rig.py reset-persist`；用法见 [10-p4-scenario.md](10-p4-scenario.md) |
| 探针日志分析 | `python -B DD.ModLoader/tools/p4_probe_report.py --log-dir <目录>`，逐项判定 P4 探针（`probe_p4`，方案 `probe4`）的待核实清单 |
| 运行中比对 .text | `python -B DD.ModLoader/tools/rig_textdiff.py`，列出被改动的区间，确认没有多余的 hook |
| 更新事件覆盖表 | `python -B DD.ModLoader/tools/event_coverage.py`，读 `test_events.log`，重新生成 `docs/07-event-coverage.md` |
| 看函数 | `bash knowledge/tools/ghidra/decompile.sh <RVA>...`，或 `python -B knowledge/tools/dd_disasm.py` |
| 游戏更新后 | 见下面「游戏更新后」的操作手册 |

测试目录是 `steamapps\common\DarkestDungeon_Dev`，数据目录联接到真实安装，`dbghelp.dll`、配置和日志都是自己的。任何阶段都用它测试，真实安装里的文件不动。新增的产物要加进 `rig.py` 的 `PROFILES`。和框架冲突的 Mod 加进 `rig.py` 的 `UNINSTALLED_MODS`，再运行 `refresh`，它只从测试目录卸载。换测试目录用环境变量 `DD_RIG_NAME`，只接受 `steamapps\common` 下 `DarkestDungeon_` 开头的一层目录名；会写、会删或会启动游戏的命令都先检查测试目录本身（不是联接或符号链接，实际位置不是真实安装、也不和它互相包含），有问题时什么都不动；`refresh`、`deploy`、`run` 还检查要写的子目录不是联接。文件这一层：`deploy` 只删 `.rig.json` 里记录的、某个方案确实会部署的相对路径，记录不对时整个拒绝；覆盖写入的目标是符号链接、联接或硬链接时先移除测试目录里的这个名字再写新文件，`status` 会列出这样的文件；`verify-real` 在真实安装的基线文件缺失、是链接或有多个硬链接时报出来，不抛异常。检查和写入之间仍有很短的窗口，并发的外部进程在这段时间里把目录或文件换成链接时察觉不到：`rig.py` 防误操作和遗留状态，不防并发的恶意进程。

## 游戏更新后

流水线的取舍见 [ADR 0035](adr/0035-update-pipeline.md)，运行时怎么处理未知版本见 [ADR 0036](adr/0036-runtime-layout-check.md)。在玩家那边，DDCore 遇到新版本会自己核对布局、停用不能核对的写能力；这里是我们这边把新版本变成已知版本的步骤。命令都在 guest 的 `D:\workplace` 下运行，先 `source DD.ModLoader/tools/env.sh`。想先在源码副本里试一遍时，把仓库复制一份（`selftest` 的往返就是这样做的），`verify`、`repair`、`accept` 都加 `--tree <副本>`，构建加 `-P <副本>`，`cpp_compare.py` 加 `--tree <副本> --bin <副本>/build/windows/x64/releasedbg/dd_layout_compare.exe`（用仓库里的工具，副本里的工具找不到工作区根目录的 `knowledge/`）。

1. **拿到新 exe**。Steam 更新后真实安装里的 `_windows\win64\Darkest.exe`（离线版是 `_windowsnosteam\win64\Darkest.exe`），工具只读它。想要完整的旧→新 RVA 对照表，更新前把旧 exe 复制一份到 `DD.ModLoader/build/` 下，后面加 `--old-exe`；没有旧 exe 时修复只靠基线，对照表只有清单涉及的函数。
2. **校验**：`python -B DD.ModLoader/tools/dd_update.py verify "<新 exe>" --json DD.ModLoader/build/update/verify.json`。开头打印新 exe 的 SHA1 和「未知版本」，下面是用的基线；「不用的基线 …」一行写明哪份基线没用、为什么（只有已知版本的基线能当参照，未知 exe 自己的基线不算）。退出码 0：布局没变，跳到第 4 步（只写候选记录）；1：只有可选项失效；2：必需项失效（含组规则拖下的必需项）、有误绑定、无法确认、重叠、模式结尾没有锚或没有参照（必需项失效时 DDCore 在玩家那边会整体停用）；3：清单或参数错。「失效影响」一节列出受影响的服务和主题。要处理的行：
   - `NOBL`：没有能用的基线，同一性检查和依据位置核对都没做。把已知版本的基线放进 `tools/baseline/`（或 `--baseline` 指过去），不要拿新 exe 自己生成的基线。
   - `NREF`：这条特征码在基线里没有记录（或 GLOBAL_ANY 没有命中函数的代表），多半是基线比清单旧，用已知版本的 exe 重新生成基线。
   - 「依据位置」一节里的 `BIND`：依据误绑定（依据照样成立，命中的却不是原来那条指令）。
   - `UNKN`：无法确认。依据成立、唯一命中，但命中位置没法和基线对照，同一项又没有别的位置对得上、约束这一项的值的依据。最常见的原因是一串形状相同的字段复制里多了或少了一个字段，按指令分不出多的是哪一个；槽里是叶函数、虚表平移了也会这样。它和 `BIND` 一样不算通过：值可能是邻居字段的（审核 A 的 B1、审核 B 的阻断 1）。
   - `--`：没法对照，但不计入（依据本身不成立，已经按失效处理；或者同一项有别的依据佐证，行尾写明）。
   - `ANCH`：依据模式的结尾没有锚，这个 exe 里要读的指令所在的那一串在模式之后还在继续（清单要改：模式写到这一串结束，再带上后面第一条形状不同的指令）。
   - `OVLP`：同一结构里两个字段重叠或超出大小项，至少一项的值是错的（字段换序、修复工具把两个字段修到同一个偏移）。
   - `GFAIL`：组不成立，按组列一行（组里有成员运行时不成立，DDCore 整组停用；行尾写了组里有必需项被一起拖下时 DDCore 整体停用）。组里其余成员的 group 类失效只在 JSON 的 `failures` 里，成员自己的依据成立时，「布局」一节里它那一行仍是 `OK`。
   「同组有变化」一节（`GRP`）列出和变了的项同组、自己又没有运行时依据（或者只有位置型依据，行里写「（只有位置型依据）」）的项，第 9 步要逐项确认。
3. **修复（只读）**：`python -B DD.ModLoader/tools/dd_update.py repair --exe "<新 exe>" [--old-exe <旧 exe 副本>] --out DD.ModLoader/build/update/repair`。看 `report.txt`：
   - `FIX高`：结构上有支持（放宽的特征码命中、调用图约束全部满足、唯一的锚点），可以直接接受。
   - `FIX中`：只靠指纹、靠调用者区分了模板孪生、指令对齐或按依据搜索得到的。逐条核对：报告里有新地址和手段，用 `python -B knowledge/tools/dd_disasm.py`（`d <新 RVA>`）看新位置的反汇编，和知识库里这个函数的说明、基线里的旧函数对照。
   - `MANU`：需要人工，按原因处理。生成不了唯一的特征码：手写更长的模式；hook 入口不安全：换偷取字节数或换 hook 点；只有离线依据的项（枚举表、Effect 字段）：按离线检查的输出对照反汇编改值；值写在依据模式字面量里、起点对不上、多条依据不一致：读那条依据的注释和指令，手改 `layout.inc`。人工改的项直接编辑 `signatures.inc`、`layout.inc`。
   - `MANU` 里的「位置无法确认」（B1）：报告写了放宽的模式命中在哪条指令、读到什么值，但这个位置没有指令对齐的确认，可能正好错开一个字段。用 `dd_disasm.py` 的 `d <函数 RVA>` 看整串复制，数清新字段插在哪里（对照构造函数、其他读这个结构的函数），确定每个字段的新偏移，再改值和依据模式里的字面量。改完 verify 多半还是 `UNKN`（按指令本来就对不齐），这是预期的：把核实过程和证据写进第 9 步的确认清单。
   - `MANU` 里的「同组 … 变了」（S4）：组里有成员的值变了或被重新定位，这一项没有运行时依据（或者只有位置型依据：两个同形状的相邻字段换序时依据照样成立、值是错的）。按它的 `DD_UNVERIFIED` 写的办法核实（原型项看调用点和入口的参数用法，宽度项看读写它的指令，位置型项对照构造函数、读写它的函数确认字段的次序），第 9 步写进确认清单。
   - `MANU` 里的「槽里的函数可能换了」：由虚表槽读出的值变了，整张虚表有没有平移确认不了。用 `dd_disasm.py` 对照新旧虚表逐槽看，确认是字段挪了还是槽里换了函数。
   - `MANU` 里的「字段重叠」：修复后两项落到同一个偏移上（例如两个字段换序，一项按语义依据修好了，另一项只有位置型依据、值没动），两项都要人工定。
   - 「更新后要人工核实」一节是没有静态依据的项（`DD_UNVERIFIED`），按每组写的办法核实，主要是第 7、8 步的候选运行（结构化核对记录），其余的第 9 步反汇编复核或人工声明。
   - `signatures.diff`、`layout.diff` 是要写进清单的补丁，`rva_map.tsv` 是旧→新地址。退出码 0 没有需要人工的项，1 只有可选项，2 有必需项（必需项不修好 DDCore 会整体停用）。
4. **应用，写候选记录**：`python -B DD.ModLoader/tools/dd_update.py repair --exe "<新 exe>" --apply --label <版本名> --out DD.ModLoader/build/update/repair`，写进清单后自动再 verify。`--label` 是 accept 时用的版本名（新版本取代旧版本时用原来的，例如 `steam`），未知 exe 不给就不开始。`--apply` 同时在 `signatures.inc` 最后一个 `DD_KNOWN_BUILD` 之后写一行候选记录 `DD_CANDIDATE_BUILD("<新 exe 的 SHA1>", "<版本名>")`（ADR 0036「候选版本」）；之后的 verify 开头写「未知版本（候选版本 <版本名>…）」，候选版本在 accept 之前仍按未知版本校验。有需要人工的项时 `--apply` 的进程退出码是 1（2 是有必需项需要人工），看的是之后那次 verify 的结论：要求退出码 0；不是 0 时回第 3 步处理剩下的项，人工改完再跑 `verify`。apply 之后报 `OVLP` 时，补丁里保留了一项的修复、另一项是需要人工的旧值，人工改对那一项为止。可以留下的只有两种：人工核实过的 `UNKN`（无法确认，退出码 2），靠第 9 步的确认清单放行；确实要带着发版的、运行时自己会发现的可选项失效（含 `group` 类，退出码 1），第 9 步加 `--allow-optional`。别的失效都要修掉。值改了的清单项要同步改 `tests/unit/layout_golden.cpp` 里对应的断言（它是 U1a 时的旧值快照，防止无意中改值；每改一行注明原因）。第 7 步之后清单再改（哪怕只是一行注释）都要重新构建、重新跑候选运行：候选记录绑定清单哈希。
5. **构建和单元测试**：`cd DD.ModLoader`（xmake 要在有 `xmake.lua` 的目录里跑），`dd_config`，然后 `xmake build DDCore`、`DDModLoader`、`DDLua`、`dd_core_tests`、`dd_lua_tests`、`dd_layout_compare`、`test_events`、`test_combat`、`probe_layout`，`xmake run dd_core_tests` 和 `xmake run dd_lua_tests` 失败 0；回到 `D:\workplace` 再跑 `python -B DD.ModLoader/tools/ddupdate/cpp_compare.py "<新 exe>"` 退出码 0（C++ 的运行时核对和 verify 结论一致）。
6. **测试目录自检（未知版本）**：真实安装已经是新版本，测试目录的数据联接过去。先 `tasklist` 确认没有 `Darkest.exe` 在运行，再 `python -B DD.ModLoader/tools/rig.py deploy scenario4`、`rig.py run --seconds 150`（启动前自动备份存档，打印备份位置）、`rig.py save-log <名字>`，运行中另开一个命令跑 `python -B DD.ModLoader/tools/rig_textdiff.py`。看 `DDCore.log` 第一屏的「布局核对」：运行时依据全部成立（`不成立 0、没法求值 0`），组全部成立（`组 50 个（不成立 0）`）。只有测试目录里有依据不成立、磁盘上的 exe 用 verify 又全部通过时，多半是别的旧式 DLL 改了那段代码（它和 DDCore 的核对是竞争关系，先后不定，ADR 0036；`rig_textdiff.py` 能看到补丁落在哪里；U1 修复 FD 时的 `DDShield.dll` 就是这样），先确认它在受管的 `DDModLoader.cfg` 里是禁用的（`rig.py status`），或者从测试目录卸载它（`rig.py` 的 `UNINSTALLED_MODS`），再自检。这次不带候选开关，是未知版本，按 ADR 0036 会停用不能核对的写能力，日志列出停用了什么，这是预期的；DDLua.log、DDCore.log 没有新的 WARN/ERROR，`rig_textdiff.py` 没有多余的补丁。**这份日志不能拿去确认**：未知版本上依赖 NONE 项的能力都停用了，日志里出现的只是「停用」「不能核对」（审核 C 的阻断 1），确认要第 7、8 步的候选运行。
7. **候选运行（菜单层面）**：`python -B DD.ModLoader/tools/rig.py deploy candidate`（DDCore、DDLua、`test_events`、`test_combat`、`probe_layout`），先 `rig.py status` 看三个测试插件是「会加载」、`DDShield` 等别人的 DLL 是「配置已禁用」（`deploy` 写的受管 `DDModLoader.cfg` 启用方案里的插件、禁用其余的；加载器和 DDCore 对 cfg 里没列出的 DLL 一律不加载，没有这份 cfg 时三个测试插件都会被跳过）。再 `rig.py run --candidate --seconds 90`（启动前备份存档，打印 `build/rig_backup/<时间>/`；候选模式会在没确认的布局上照常写游戏内存，存档写坏了用 `rig.py restore-saves <备份>` 恢复），`rig.py save-log <名字>`。`--candidate` 把环境变量 `DD_LAYOUT_CANDIDATE` 设成测试目录里 `Darkest.exe` 的 SHA1，DDCore 在三个条件同时满足时按候选版本运行（值等于正在运行的 exe 的 SHA1、exe 在测试目录里、构建里有这个 SHA1 的候选记录，ADR 0036「候选版本」）：照已知版本运行、不因「未知版本上不能核对」停用，对没有静态依据的项写结构化核对记录（`LAYOUT-RECORD`）；不带 `--candidate` 时 `run` 从子进程的环境里去掉这个变量。`DDCore.log` 开头要有「==== 候选版本 <版本名>，仅限测试目录 ====」；是「候选开关 DD_LAYOUT_CANDIDATE 被忽略：…」时按原因处理（多半是第 4 步之后没有重新构建 DDCore）。`DDCore.log` 里要有「插件 test_events 加载成功」「插件 probe_layout 加载成功」「插件 test_combat 加载成功」。检查：`python -B DD.ModLoader/tools/candidate_check.py DD.ModLoader/build/rig_logs/<名字> --scope menu --exe <新 exe 的 SHA1>`，退出码 0 是主菜单能触发、能区分错值的项全部通过（U1 第四轮修复续 FJ 起是 8 项：`RttiTypeDescriptorName` 和三个 RTTI 大小、`UserServicesInstalled`、`UgcPath`、`UgcObjectId`，以及 `ProtoStdFuncDoCall` 的 `do_call_payload_class`（`_Do_call` 护栏核对过参数的 RTTI 类型，主菜单派发 `LocalizationAvailableEvent` 时记）；原型项的运行检查、范围检查、容量项按区分力降为弱检查，不再算在里面，原型项改用第 9 步的原型检查）；1 有项不通过（这一项多半真的变了，回第 3 步；它在 accept 时用什么方式都不能确认）；2 有项没有记录；3 日志本身有问题（不是候选运行、清单哈希不对、测试插件没有加载或和 DDCore 不是同一份清单构建的，输出写明是哪个插件、`DDCore.log` 里怎么说，去看 `DDModLoader.cfg`），重跑。
8. **候选场景（用户）**：城镇、地牢、战斗里的项要进存档玩，照 [ADR 0016](adr/0016-test-rig-and-manual-scenarios.md) 由用户来做，步骤和每一步触发的项在 [11-candidate-scenario.md](11-candidate-scenario.md)（`rig.py run --candidate --no-kill`，跑完 `save-log`，`candidate_check.py <目录> --scope full --exe <SHA1>`）。交给用户之前先做一轮场景就绪审核（步骤能不能触发覆盖表写的项、存档要求够不够，见 08 的待定事项）。跑完以后 `rig.py deploy scenario4`，测试目录不要留在 `candidate` 方案。`candidate_check.py` 单列的两类项不靠这次运行：只有弱检查的项、不能用运行记录确认的项，第 9 步用反汇编复核（宽度项按字段自己的依据指令核对宽度）、原型检查或人工声明（只读字段，可以成批）。U1 第四轮修复续 FI 起城镇、战斗里多了几条区分得出的检查：进存档以后 `probe_layout` 对照 Buff 库和本体数据（位置型 `Inst*`），战斗里一次造成伤害的命中（`HitDataScalarSize`），`test_combat` 的 `buff_remove`（删除谓词）。
9. **确认新版本（用户的步骤）**：已知版本上 DDCore 不再停用只能离线核对、没有静态依据的项，所以 accept 要求运行时核对不了的项都确认过（[ADR 0035](adr/0035-update-pipeline.md)「确认机制」）。**accept 由用户在 guest 的终端里运行**：工具打印要接受的内容、读一行输入，答 `yes` 才写；标准输入重定向到空（`< /dev/null`、代理没给输入）或者答的不是 `yes` 都拒绝。脚本往标准输入里灌的 `yes` 工具分辨不出来，照样接受，只是确认记录的 `stdin_is_terminal` 写 `false`（Git Bash 的 mintty 下真人输入也是 `false`，ADR 0035「局限」），所以这一条靠的是「由用户运行」的约定，不是工具。写的是仓库主清单时不能用 `--yes`（按解析后的绝对路径判断，`--tree` 指向仓库本身、`--sigs`/`--layout` 指向主清单也算）。代理只在副本里跑（`--tree <副本> --yes`）。
   1. 生成确认清单：`python -B DD.ModLoader/tools/dd_update.py accept --exe "<新 exe>" --confirm-template DD.ModLoader/build/update/confirm.json`（版本名取候选记录的，给 `--label` 时要和它相同）。清单开头是这个 exe 的 `sha1`、清单哈希 `manifest_sha256`（等于候选运行的记录里写的、编进候选 DDCore 的那个）、verify 的结论和四种核实方式 `methods`；`items` 列出全部 NONE 项、同组升级的项（含只有位置型依据的 RUNTIME 项）和依据位置无法确认的项，每项带 `why`、`kinds`（`none`、`group`、`unconfirmed`）、`value`（RUNTIME 项另有 `patterns`），以及 **`can`：这一项能用哪几种方式**（`run` 列出覆盖表里强度不是 weak 的检查、场合和要同时通过的项（`also`），`disasm` 列出关联的函数和为什么关联（宽度项列出能用的依据指令），`proto` 列出原型检查要查的函数，`attest` 是清单 `DD_ATTEST` 写的理由；一种都没有时是「注意」；按立即数核对的项在近邻错值上也有合格指令时不列 `disasm`，另写一行「不能反汇编复核」说明是哪些近邻）。清单末尾的 `attest_groups` 是人工声明按结构、组分好的建议（第 2 步的成批声明照它写）。这一步不接受；有一律拒绝的项时退出码 2 并列出它们，只有要 `--allow-optional` 的项时退出码 1，有项连一种核实方式都没有时退出码 2 并列出（要先补检查或改清单）。`sha1`、`manifest_sha256`、`value`、`patterns` 不要改。
   2. 填确认。每项写一种：
      - `run`：`evidence` 写候选运行的日志目录（第 7、8 步 `save-log` 存下的，分号分隔可以写几个）。工具读目录里的 `LAYOUT-RECORD`：目录整体要是这个 exe、这一版清单的候选运行（横幅、运行标识、SHA1、清单哈希、值都对得上，插件的记录带着插件自己编进去的清单哈希，一条不合格整个目录不算），这一项要有自己的、不是弱检查的通过记录（检查带 `also` 时同一次运行里那几项也要通过，例如 `InstStat` 要 6 张 sub_type 表对得上）。弱检查是区分不出错值的那种（范围检查、字符串以 0 结尾、容量、原型项的前缀参数检查，ADR 0035「证据的强度」），`--coverage` 的强度一列写着；
      - `disasm`：`insns` 列出读写这一项的指令 RVA（十六进制），`evidence` 是反汇编文本（`dd_disasm.py` 的输出存成文件，每条引用的指令要有一行同时写着它的 RVA 和指令，只写 RVA 不算）。指令要在 `can.disasm` 列出的关联函数里、是从函数入口线性反汇编得到的一条指令的开头，并且按类型带着这一项的值：OFFSET 是内存操作数的位移，访问宽度等于 `DD_FIELDS` 登记的宽度，`call`、`jmp`、`nop`、`lea` 和带索引寄存器的操作数不算；SLOT 是 8 字节的内存读写、位移等于槽号 × 8；SIZE 是立即数或 `lea` 的位移，COUNT、CONST、ENUM 是立即数，目的操作数在栈上的不算；基址不能是 `rsp`、作帧指针的 `rbp`。按立即数核对的这几种，近邻错值（±1、±2、±4、±8、两倍、一半）在同样的函数里也找得到合格指令时区分不出，不算（U1 第四轮修复续 FJ）。值是 0、1、4、8 的项、原型项、TABLE 项、没有关联函数的项不能用，宽度项例外：`ActorFloatSize`、`ActorIdSize`、`BattleIntSize`、`BuffGuidSize` 这类（`DD_FIELDS` 里是字段宽度的 SIZE 项）只认 `can.disasm` 列出的那几条指令（用这个宽度登记的字段自己的运行时依据读偏移的指令），访问宽度要等于值。`kinds` 有 `group`、`unconfirmed` 的项和位置型项（`DD_POSITIONAL`）只认依据所在函数以外的关联函数里的指令，依据命中的那条不算（`can.disasm` 第一行写着要避开哪些函数）；
      - `proto`：只给原型项（`Proto*`），不用写 `evidence`。工具在新 exe 上按 `DD_PROTO` 核对函数入口起用到的参数：没有读原型以外的参数寄存器、`[rsp+28h]` 起原型以外的栈参数、原型以外的 xmm 参数寄存器（规则在 `tools/ddupdate/proto.py`）。游戏在末尾加了参数而函数用到它时不通过，这时改 `DD_PROTO`、COUNT 和 C++ 的声明，回第 4 步。`ProtoStdFuncDoCall`（游戏调用我们）不能用；
      - `attest`：只限 `can` 里有 `attest` 的项，`reason` 写你核实了什么（不能照抄清单的理由）；同一个结构或组的几项可以成批写（见下）；
      - `verified_value`：`kinds` 里有 `group` 或 `unconfirmed` 的项必须写出核实到的值，要等于现在的值。

      **分组确认**：几项共用候选运行的日志、或者同一个结构（组）的几项共用一段人工声明时写进 `batches`：
      ```json
      "batches": [
        {"method": "run", "evidence": "DD.ModLoader/build/rig_logs/<菜单的名字>;DD.ModLoader/build/rig_logs/<场景的名字>", "items": ["*"]},
        {"method": "attest", "items": ["EvMonsterDeath_attacker_id", "EvMonsterDeath_monster_guid", "..."],
         "reason": "对照 MonsterDeathEvent 的构造（<RVA>）核实了这几个字段的偏移、类型；只读，交给 actor.death 的负载"}
      ]
      ```
      `run` 的 `items` 可以用 `*` 通配，工具照样逐项核对，组里每一项都要在这些目录里有自己的记录，没有的不算确认。`attest` 的 `items` 要逐项写名字（不认通配），全部是 `can` 里有 `attest` 的项，而且在同一个结构（`DD_STRUCT`）或同一个组（`DD_GROUP`）里，`reason` 不能照抄任何一项清单的理由；模板的 `attest_groups` 已经按结构、组分好（Steam 版 73 项人工声明分成 36 份）。逐项写了的以逐项的为准，逐项没核对上再试 `batches`。
   3. `python -B DD.ModLoader/tools/dd_update.py accept --exe "<新 exe>" --confirm DD.ModLoader/build/update/confirm.json [--replace]`。输出先列出「确认：运行记录 N 项、反汇编复核 N 项、原型检查 N 项、人工声明 N 项；没确认 N 项」、人工声明的项（和声明的条数）、每份 batch 确认了哪些项（成批的人工声明写明结构或组和理由的开头），再在终端里问一次，答 `yes`。拒绝时看原因：必需项失效（含组规则拖下的必需项）、误绑定、静态检查或离线依据不过、重叠、模式结尾没有锚、没有参照要回前面的步骤修，`--allow-optional` 和 `--confirm` 都不管用；只剩运行时自己会发现的失效时，确实要带着它们发版才加 `--allow-optional`（玩家那边对应的能力停用）。确认清单里任何一项不符都整个拒绝，清单不变。确认清单里出现过的任何一个候选运行目录（`batches` 和逐项写的 `run`）里有一项的不通过记录时，这一项不管写的是哪种方式都不接受（审核 D 的 D1-B1：原来改写成 `disasm`、`attest` 就绕过了），回第 3 步核对它；确认清单之外的项（RUNTIME 项的余量检查）不通过时整个版本不接受。
   4. 接受时 `signatures.inc` 里的候选记录原地换成同参数的 `DD_KNOWN_BUILD`（带 `--replace` 时去掉同名的旧 `DD_KNOWN_BUILD`），生成 `tools/baseline/<版本名>.json` 和确认记录 `tools/baseline/confirm/<版本名>.json`，三样一起提交。确认记录里有确认人（guest 的 git 身份，取不到时拒绝）和是否交互确认、时间、verify 的结论、每一项的核实方式和证据（日志文件的 sha256、用到的记录、指令、人工声明的理由）、人工声明的项单列（每项记来自哪份 batch，另记声明的条数 `attest_declarations`）。清单哈希在这一步变了（候选记录换成了 `DD_KNOWN_BUILD`）：记录同时存确认时的 `manifest_sha256_confirmed`、接受后的 `manifest_sha256` 和 `signatures.inc` 的逐行改动。
   5. 复查：`python -B DD.ModLoader/tools/dd_update.py audit DD.ModLoader/tools/baseline/confirm/<版本名>.json`，退出码 0。它核对现在的清单哈希等于接受后的、逐行改动只动了 `DD_KNOWN_BUILD`/`DD_CANDIDATE_BUILD` 而且还原出来等于确认时的、证据文件的 sha256、按确认时的清单重新核对还在的运行记录、用到的全部候选运行目录里没有不通过的记录；逐行改动只能是把这个 SHA1 的候选记录换成同参数的 `DD_KNOWN_BUILD`。以后清单又改过时，在 accept 那次的提交上跑（`git worktree add` 一份，`--tree` 指过去）。证据在 `build/` 下、不进仓库，`build/` 清掉以后只能核对记录本身：这时退出码是 3（「记录本身对得上，有 N 份证据不在、没法核对」），不是 0。原型检查要在 exe 上重做，audit 只列出用它确认的项。
   `DD_KNOWN_BUILD` 编进 DDCore，所以 accept 之后重新构建 DDCore，再按第 6 步自检一次：「已知版本」，「全部通过，没有停用任何能力」。
10. **更新知识库的 RVA**：知识库的地址是基准版本（Steam 版）的。用第 3 步的 `rva_map.tsv`（`old`、`new` 两列，`names` 是清单里的名字）逐条替换 `knowledge/dd1/*.md` 里的 RVA，对照表里没有的地址用 `dd_disasm.py` 的 `x`、`s` 命令重新找；`knowledge/dd1/hooks.md` 的地址要先换，`verify` 和别的插件的重叠检查只在标签是 `steam` 的 exe 上按这张表比较。改完把 `knowledge/README.md` 的 SHA1 和文件大小换成新版本。
11. **重建生成表和 Ghidra 工程**：`bash knowledge/tools/regen.sh --ghidra`（约 7 分钟）。Steam 版和离线版都换成新版本、基线都重新生成之后，`dd_update.py blind` 跑一遍盲定位。`selftest` 的变异样本、清单变异冒烟和往返是照 Steam 版 `9db2d73b`、离线版 `3f133c26` 和它们的基线写的，旧版本被替换后要留一份旧 exe 和旧基线才能接着跑（见 `tools/ddupdate/mutants.py` 开头）。

## 实现简报

每次派发都写明：

- 阶段目标和范围，明确列出不做的内容
- 开工前要读的文档和知识库主题
- 验收清单
- 约束：不 commit、不碰真实安装、启动游戏前确认 guest 上没有 `Darkest.exe` 在运行、遇到 360 拦截就停下
- 报告：构建结果、每条验收的证据、改动文件、没做到的事和失败的尝试

## 审核简报

审核者的任务是证伪，只审核不修改。给阶段要求、产物位置和 [04-roadmap.md](04-roadmap.md) 的审核重点，不给实现者的结论。

除阶段自己的重点外，每次都检查：

- 逆向结论要自己读反汇编或反编译结果复核，不采信知识库和实现者的说法
- 每个 [运行] 标记都要有对应的运行证据，覆盖范围不能超过实际测到的
- 自造的测试条件（如手动调用游戏函数）不能当作真实路径的证据
- 发布的产物本身要实际运行过，而不只是共用源码的测试版本
- 给用户的脚本和操作步骤要实际跑过
- 进入用户手动验收之前，任何可能损坏存档、卡死或让验证失效的问题都是阻断项

和现有 DD 插件的共存、新旧版本的搭配都不算发现项（[ADR 0017](adr/0017-no-legacy-plugin-compat.md)、[ADR 0018](adr/0018-no-version-compat-until-p7.md)）。

报告分为阻断、应修、备注，每条写位置、问题、触发条件、证据、修法。无法确认的问题单列并说明缺什么证据，最后写清楚查过且没发现问题的范围。
