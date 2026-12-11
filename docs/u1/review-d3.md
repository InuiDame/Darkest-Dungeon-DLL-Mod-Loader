# U1 第四轮对抗审核（审核 D）路线 3：12 月的加载器提交与 U1 的配合

## 审核对象和范围

- 提交：`e6dbeeb`（DLL 默认不加载、cfg 共用判定、`env.sh` 清 `DDPATH`、主菜单加载器版本；其中带进的 U1 第二、三轮改动归路线 1、2）、`92ae389`（版本 hook 改为只换主菜单那一处 call 的 rel32）、`b0e1864`（统一诊断日志、DDCore/插件 WARN/ERROR 汇聚）。HEAD `b0e1864`。
- 做了什么：读 `loader/{dllmain.cpp,early_hook.h,version_ui.h,near_alloc.h,xmake.lua}`、`common/{dll_config.h,diag_text.h}`、`core/src/{log.cpp,plugin/discovery.cpp}`、`tools/{rig.py,candidate_check.py,ddupdate/records.py}` 和相关文档；在 Steam 版、离线版上自己扫特征码、读反汇编（`dd_disasm.py`、capstone，没有用 Ghidra）；造了 5 个 exe 变异样本跑 `dd_update.py verify`；在 `build/u1review4/route3/harness/` 用独立的 xmake 工程把真实的 `version_ui.h`、`dllmain.cpp`、`core/src/plugin/discovery.cpp` 编进 3 个测试程序运行；用已有日志和按新格式构造的样本跑 `candidate_check.py`；只读查看测试目录（`rig.py status`、cfg、日志）；跑了现成的 `dd_core_tests.exe`（1855 项，失败 0）。
- 没做什么：没有启动游戏，没有改测试目录和真实安装，没有在主工程目录跑 xmake，没有跑 `dd_update.py selftest`，没有用 Ghidra。下面凡是「游戏里会怎样」的结论都来自反汇编、离线样本或自造的测试程序，不是游戏里的运行证据，已在各条里标明。
- 主仓库 `git status`：开始时干净；结束时只有主线改的 `docs/04-roadmap.md`、`docs/08-handoff.md`（主线已说明），本路线没有改仓库内的文件。全部产物在 `build/u1review4/route3/`（git 忽略）。

**结论计数**：阻断 1，应修 5，备注 5，无法确认 4。

---

## 阻断

### B1. 「默认不加载」让测试目录各方案的测试插件不再加载，候选运行产不出 `test_events`、`probe_layout` 的记录，`test_combat` 的写操作也不触发

- **位置**：`common/dll_config.h:48-54`（不在 cfg 里的一律不启用）；`core/src/plugin/discovery.cpp:72-83`（DDCore 的新协议插件发现同样套用）；`loader/dllmain.cpp:484-497`；`tools/rig.py:634-703`（`cmd_deploy` 不写 `DDModLoader.cfg`，`PROFILES` 里也没有这个文件）。
- **问题**：`e6dbeeb` 把「不在 `DDModLoader.cfg` 里的 DLL」从默认加载改成默认不加载，**DDCore 的新协议插件发现也跟着改了**（原来 `DllEnabled` 对没列出的返回 true）。`rig.py` 把测试插件部署在 `mods\DDEventsTest`、`mods\DDCombatTest`、`mods\DDProbe` 等目录（`DD Mod Lib` 之外），测试目录里没有 `DDModLoader.cfg`，`rig.py` 也从来不写它。结果 `candidate` 方案只会加载 `DD Mod Lib` 里的 DDCore、DDLua：
  - `test_events`、`probe_layout` 不写任何 `LAYOUT-RECORD`；`test_combat` 不做写操作，DDCore 那边 combat 原型的核对（`ProtoBuffGroupAdd`、`ProtoApplyEffect`、`EffectApplyResultSize` 等）也触发不了；
  - 06「游戏更新后」第 7 步（菜单层面的候选运行）在主菜单就有 9 项来自 `probe_layout`（`StdVectorFirst/Last`、`UserServicesInstalled`、`Ugc*` 七项）会是「没有记录」；第 8 步（`11-candidate-scenario.md`，用户玩一遍城镇、地牢、战斗）大部分项拿不到记录。U1 的验收「候选运行在测试目录里产生结构化记录……用户玩过候选场景」（`docs/04-roadmap.md` U1 验收）在现状下达不成，而且用户要玩完一整轮才会从检查结果里看到大面积 MISS。
  - 工具不提示原因：`candidate_check.py` 对缺少 `test_events.log`、`probe_layout.log` 不报日志层面的问题，只写「读到记录 7 条（DDCore.log）」，然后逐项 MISS（`cc_noplug.txt`）；`11-candidate-scenario.md` 的准备步骤只让用户看 `rig.py status` 的方案名和 DDCore.log 的候选横幅，插件被跳过的那几行（INFO 级「跳过（未在 GUI 中启用）」）不会被注意到。
  - 同样受影响的方案：`hello`、`events`、`probe`、`probe-actor`、`topics`、`scenario`（`probe_p3c`）、`negative`、`combat`（P4 场景第二段）、`candidate`、`probe4`。不受影响：`formal`、`core`、`lua`、`lua-dev`、`lua-p4b`、`p4b`、`scenario4`（只有 `DD Mod Lib` 和 Lua Mod；Lua Mod 按存档的启用列表加载，不读 `DDModLoader.cfg`）。
- **触发条件**：任何时候在测试目录 `rig.py deploy candidate`（或上面列的方案）后运行。
- **证据**：
  - 用 DDCore 真实的 `discovery.cpp` 编的 `harness/discovery_probe.exe`，对照 `rig.py deploy candidate` 布置的假游戏目录 `fakeroot/common/DarkestDungeon_Fake`（DLL 是 `build/windows/x64/releasedbg` 里的真文件）：没有 cfg 时候选只有 `DD Mod Lib\DDLua.dll`，`test_combat`、`test_events`、`probe_layout` 都是「跳过（未在 GUI 中启用）」（`harness/disc_nocfg.txt`）；写上三行 `1|<路径>` 后四个都成为候选（`harness/disc_cfg.txt`）。这是自造的目录，但走的是 DDCore 的真实代码。
  - 测试目录现状：`DDModLoader\cfg` 只有 `DeathBlowCap.cfg`、`ProtectionCap.cfg`、`SpineFix.cfg`（`rig_snapshot/cfg_ls.txt`、`rig_status.txt`）；测试目录 12-05 的真实运行里，新 DDCore 对 `DD Mod Lib` 之外的 DLL 都写了「跳过（未在 GUI 中启用）」（`rig_snapshot/DDCore.log`，那次是 formal 方案，测试插件目录是空的，所以只看到 DDShield、hero_level_cap、BeaconDLL）。
  - `rig.py` 里没有任何写 `DDModLoader.cfg` 的代码（`rig_snapshot/rig_cfg_grep.txt`）。
  - 缺插件日志时检查工具的输出：`cc_noplug.txt`（`build/rig_logs/u1fe-candidate` 的副本删掉三份插件日志；这份旧证据本身的清单哈希已经过期，只用来看工具怎么报）。
- **修法**：`rig.py deploy` 按方案生成一份受管的 `DDModLoader\cfg\DDModLoader.cfg`（记进 `managed`，换方案时删），对方案里每个 `DD Mod Lib` 之外的 DLL 写 `1|<测试目录>\mods\<目录>\<名字>.dll`，对测试目录里其余 DLL（`DDShield.dll`、`hero_level_cap.dll`、`BeaconDLL.dll` 等）显式写 `0|…`，让「哪些第三方 DLL 在跑」由方案决定而不是靠缺省；`rig.py status` 列出这份 cfg 启用了什么；`candidate_check.py` 在 `test_events.log`、`probe_layout.log` 缺失或 DDCore.log 里没有「插件 … 加载成功」时报运行层面的问题；`11-candidate-scenario.md` 的准备步骤加一条核对插件加载成功。DDCore 跳过新协议插件那一行可以提到 WARN。改完在测试目录跑一次 `deploy candidate` + `run --candidate --assume-unknown --seconds 90`，确认三份插件日志都有记录。

---

## 应修

### S1. 版本 hook 是新的游戏布局依赖，没有进清单，`verify`、基线、修复、知识库都看不到它

- **位置**：`loader/version_ui.h:28-39`（特征码、`kCallOffset = 46`、14 字节入口）、`:142-155`（按 `(void*, char*, int, int)` 转发、按 0x100 缓冲追加）；对照 `core/src/game/signatures.inc:3`（「全部特征码的唯一来源，加载器、DDCore 和 tools/dd_update.py 都从这里读取」）、`docs/adr/0036-runtime-layout-check.md:44,95`（「DDCore 不管依赖 `loader` 的项（只有 `ProtoCreateAppSystems`）」）、`docs/u1/brief.md:9,28,65`。
- **问题**：版本 hook 依赖的东西有：51 字节特征码（含栈帧偏移 `rbp+130h`、`rbp+1C0h` 和 `mov r8d,100h`）、第二条 `E8` 在特征码里的偏移 46、格式化函数入口 14 字节、格式化函数是 `char* f(LocalizedString*, char* buf, int size, ...)` 的变参原型（反汇编：`444CB0` 把 r8d、r9 存进 home 区、`lea rax,[rsp+58h]` 当 va_list）、第一条 `lea rdx` 指向 `str_build_number`。这些都硬编码在 `version_ui.h`，不在 `signatures.inc`、`layout.inc`；`dd_update.py verify`、基线、`repair`、`knowledge/dd1/hooks.md` 的「DDCore 与加载器」都没有它。U1 要求「一条命令逐项判定加载器、DDCore 依赖的每个地址和每个结构偏移」，这一处漏了。另外 brief 的 A7 要求「`rig_textdiff.py` 没有多余补丁」，现在主菜单那条 call（Steam 版 `416DBB`）会多出一处 5 字节改动，`hooks.md` 里没有登记，比对时会被当成来历不明的补丁。
- **运行时的行为**（离线推演，不是游戏里的运行证据）：找不到唯一命中、目标不是 `E8`、入口字节不符时什么都不改，是失败关闭的；但它只核对结构，不核对语义，也不看 `DD_KNOWN_BUILD`：
  - `mut/v_frame.exe`（缓冲从 `rbp+1C0h` 挪到 `rbp+1C8h`，模拟栈帧重排）：命中 0 次，加载器只写一条 WARN，版本号静默消失；`dd_update.py verify` 对这个 exe 的结论是「OK（全部通过）」，退出码 0。
  - `mut/v_string.exe`（第一条 `lea rdx` 改指 `str_start_screen_scroll`，模拟这一行换了本地化键）：仍然唯一命中、入口字节相符，加载器照样装上，把版本号追加到另一条文本后面；`verify` 同样 OK、退出码 0。
  - 缓冲写入有长度检查（`len + suffixLen < size`，`size` 来自 `mov r8d,100h`，特征码固定了它），不会越界；所以错位的后果是显示错，不是崩溃或坏档。
- **证据**：`vscan.py`（照 `version_ui.h` 的逻辑独立实现）在两个已知版本上的输出 `vscan.txt`，变异样本上的 `vscan_mut.txt`；`verify_v_frame.txt`、`verify_v_string.txt`（及同名 `.json`）；`disasm_4162b0.txt`（`416D75`–`416DBB`）。
- **修法**：把这条依赖登记进清单：`signatures.inc` 加一条 `LOADER` 的特征码（call 点，`DD_DEPS(…, "loader")`）和格式化函数的 `DD_ENTRY`，`layout.inc` 加缓冲偏移、大小和原型项（例如 `ProtoBuildNumberFormat`，`NONE`，写明核实办法）；`version_ui.h` 像 `early_hook.h` 那样从 `signatures.inc` 取特征码；运行时另外核对第一条 `lea` 指向 `str_build_number`；`hooks.md` 的「DDCore 与加载器」加上这一处；ADR 0036 的「两个例外」改成列出加载器的全部依赖；重新生成基线。

### S2. gate 用 `call 原函数; ret`，原函数入口的栈对齐差 8 字节（违反 x64 ABI）

- **位置**：`loader/version_ui.h:100-108`（`gate[0] = 0xE8 … gate[5] = 0xC3`）和 `:143`（detour 用普通调用进 gate）。
- **问题**：detour 是正常编译的函数，调用 gate 时 rsp 16 字节对齐；gate 再 `call` 一次，原函数入口处 rsp 变成 16 的倍数（ABI 要求 ≡ 8）。注释说「原函数自己的 prologue/epilogue 完整执行，栈 cookie 与栈平衡全部保持原样」：cookie 和平衡确实没问题，对齐不对。原函数 `444CB0` → `444D70` → 导入的 `ucrtbase!__stdio_common_vsnprintf_s`（`iat.txt`），整条链都在错位的栈上跑；系统 CRT 在这条路径上只要有 `movaps`/`movdqa` 存取栈上的变量就会 `#GP`，崩在主菜单。用户在这台 guest 上验证过没崩（提交说明），在别的 Windows 版本、别的 ucrtbase 上是否同样不崩取决于系统 DLL 的实现，没有保证。
- **触发条件**：每次进主菜单（`FrontEndDisplay::PrePanelShowInternal`）。
- **证据**：`harness/gate_align.exe`（真实的 `version_ui.h` 的 `Install`、gate 和 `DDVersion_FormatDetour`，作用在测试程序 `.text` 里照抄游戏 51 字节调用序列、入口 14 字节相同的自造函数上；函数返回自己入口时的 rsp）：不装 hook 时 `rsp % 16 = 8`，装了以后 `= 0`，追加的文本正常（`harness/run.txt`）。这是自造的被调函数，证明的是 gate 的机制，不是游戏里会崩。
- **修法**：gate 改成 `jmp 原函数`（`E9 rel32`），由 detour 的那次 `call` 当原函数的调用帧，原函数直接返回 detour；或者 gate 先 `sub rsp,8` 再调用、返回后 `add rsp,8`。改完在 Steam 版和离线版的主菜单各看一次版本号，再读一次档。

### S3. 诊断用的 SEH 处理块读的是已经失效的异常信息，记出来的异常码和位置是错的

- **位置**：`loader/version_ui.h:133-134`、`loader/early_hook.h:157-158`、`:194-195`、`:206-207`（`__except ((g_lastException = GetExceptionInformation(), EXCEPTION_EXECUTE_HANDLER)) { LogException(…, g_lastException); }`）；`docs/02-architecture.md:98` 说这些 SEH 会「记录异常码、异常地址和所在模块 + 偏移」。
- **问题**：`GetExceptionInformation()` 返回的指针只在过滤表达式里有效，指向的 `EXCEPTION_POINTERS`、`EXCEPTION_RECORD` 在分发器的栈上，进入 `__except` 块时栈已经展开，处理块里再调用函数就会覆盖那片栈。`LogException` 的局部 `wchar_t text[512] = {}` 一清零就把记录抹掉了。实测记出来的是「异常码 0x00000000，位置 (空地址)」，实际应为 0xC0000005、位置在读入口字节的指令上。更坏的情况是那片栈被写成非零的垃圾，`record->ExceptionAddress` 解引用时在处理块里二次访问违例：处理块不在 `__try` 里，这时 DllMain（早期 hook、版本 hook）或 CreateAppSystems detour（DDCore 启动）就直接崩了，破坏这几处 SEH 要保证的「任何异常都不能阻止游戏启动」「DDCore 启动异常已隔离」。DDCore 在未知版本上启动时出异常，正是 U1「自己发现并停用」要兜住的情形。
- **证据**：`harness/seh_log.exe` 把真实的 `loader/dllmain.cpp` 整个编进测试程序，自造 `.text` 让 `dd_version::Install` 读格式化函数入口时访问违例，`InstallGuarded` 正确返回 false，但日志是 `安装版本号 hook：异常码 0x00000000，位置 (空地址)`（`harness/seh_out.log`）。没有观察到二次崩溃，那一点是推断。
- **修法**：在过滤表达式里调用一个过滤函数，把 `ExceptionCode`、`ExceptionAddress`（需要的话还有线程号）复制进全局变量，处理块只用复制下来的值写日志；加一个单元测试（或把 `seh_log` 这个程序留作测试）断言记出来的是 0xC0000005。

### S4. `rig.py compare-log` 在新的日志格式下失效

- **位置**：`tools/rig.py:1125-1148`；06 工具表列了它（`docs/06-workflow.md:29`）。
- **问题**：每行开头现在有毫秒时间戳，真实安装和测试目录的日志逐行全不相同，diff 报出全部行；DDCore、插件汇聚进来的 WARN/ERROR 行模块是插件名，不带 `[DDCore]`，会被算进「旧式路径日志」；`成功: \d+` 的归一化也对不上新的摘要「成功 16，失败 0，未启用 7」。这条命令原来用来证明「旧式路径没有回归」，现在给不出结论。
- **证据**：`compare_log.txt`（两边都是 2026.12.5.17 的加载器写的，diff 列出了全部行）。
- **修法**：`normalized_log` 先去掉 `[日期 时间] [级别] ` 前缀，只比较模块是加载器自己的那些行（`诊断`、`配置`、`扫描`、`加载`、`加载器`、`摘要`、`版本`，去掉运行标识和版本号），汇聚进来的行单独列出。

### S5. 文档和代码不一致

- `docs/02-architecture.md:60`：还写着「hook 格式化函数入口，用返回地址确认是 `PrePanelShowInternal` 的那一次调用」，这是 `92ae389` 删掉的、导致读档闪退的旧做法，现在是只换那一条 call 的 rel32。
- `docs/02-architecture.md:98`：SEH 能记录异常码和位置，和 S3 的实测不符。
- `docs/adr/0036-runtime-layout-check.md:44、51、95`：加载器的依赖只列了 `ProtoCreateAppSystems`，没有版本 hook（S1）。`:7、:122` 写「测试目录里别人放的 `DDShield.dll` 用 `DDModLoader.cfg` 临时禁用」，现在测试目录里没有这份 cfg，DDShield 不加载是因为默认不加载（N3），说法要更新。
- `docs/11-candidate-scenario.md`「准备」、`docs/06-workflow.md`「游戏更新后」第 7、8 步：没有提到新协议插件要在 `DDModLoader.cfg` 里启用（B1），照现在的步骤做出来的候选运行缺两份插件日志。
- `knowledge/dd1/hooks.md`「DDCore 与加载器」：没有版本 hook（Steam `416DBB`、离线 `4065F1`，改 call 的 rel32）（S1）。
- `README.md:17`「非侵入式加载：不修改 `Darkest.exe`，不触碰游戏核心逻辑」：磁盘文件确实没改，但加载器在内存里改了两处游戏代码（早期 hook、版本 hook），措辞会误导排错的人；可以写成「不修改磁盘上的 `Darkest.exe`」。
- **修法**：按上面逐条改；`hooks.md` 加的条目带可信度标记（两处位置由本路线的反汇编确认，是 [静态]；版本号显示和读档不闪退用户确认过，可以标 [运行]）。

---

## 备注

### N1. 跳板页按格式化函数的位置分配，call 点到跳板页的 rel32 没有做范围检查

- `loader/version_ui.h:86`、`:117-120`。`AllocNear` 保证的是跳板页离 `target`（`444CB0`）在 ±0x7FFF0000 以内，被改的却是 `callSite`（`416DBB`，比 target 低约 0x2DEF5）。跳板页落在 `target + 0x7FFD2100` 以上时，`newRel` 被 `static_cast<int32_t>` 静默截断，call 会跳到错的地址。`AllocNear` 先往下找，映像下方一般空闲，所以实际几乎走不到；只是缺一道检查。修法：以 `callSite` 为中心分配，写入前核对 `newRel` 等于 64 位差值。

### N2. 没有 DDCore 的安装每次启动都写一条 ERROR

- `loader/early_hook.h:238-241`。`DD Mod Lib` 里没有 `DDCore.dll` 是现在正式安装的常态（真实安装 12-09 的日志每次都有 `[ERROR] [DDCore] 未加载 DDCore.dll（错误码 2…）`）。玩家排错时会以为出了问题，A7「日志没有新的错误」这类验收看 formal 方案时也会被它干扰。文件不存在时用 INFO。

### N3. 测试目录里第三方 DLL 的现状：DDShield 现在不加载，`DD Mod Lib` 里的第三方 DLL 仍然强制加载

- 测试目录 `mods\DDShield\DDShield.dll` 还在（`UNINSTALLED_MODS` 只在真实安装有这个目录时才删），以前没列出就默认加载，ADR 0036 记过它改掉 `InstRuleHash` 依据、让 Buff::Instance 整组停用的竞争。现在因为测试目录没有 cfg 而被跳过（`rig_snapshot/DDModLoader.log`），对自检证据是好事，但这是缺省带来的，B1 的修法（受管 cfg 显式写 `0|…DDShield.dll`）应当把它固定下来。
- 测试目录 `DD Mod Lib` 里的 `SpineFix`、`DarkestCrashFix`、`FmodCrashFix`、`buff_icon`、`DeathBlowCapMod`、`ProtectionCapMod`、`MinHook` 每次运行（包括候选运行、自检）都强制加载，这和这三个提交无关。按 `hooks.md` 记录的补丁点在 exe 副本上照样改字节（`mut/third_party_forced.exe`：入口写跳转、立即数按表改），`verify` 仍然全部通过（`verify_third_party.txt`），说明这些静态补丁点不在清单的特征码和依据上，不会让 DDCore 的核对不成立。没有覆盖它们运行时另外装、`hooks.md` 没登记的 hook。
- 真实安装的 `DD Mod Lib` 比测试目录多 6 个 DLL（`custom_type_effects`、`dd_immune`、`hero_aura`、`hero_level_cap`、`level_up_buff`、`scroll_wheel`）；测试目录的 `DD Mod Lib` 是创建时复制的，之后不跟着更新，所以测试目录里的「全部组成立」不代表真实安装里也成立。

### N4. 真实安装的 `dbghelp.dll` 已经换成新加载器，`rig.py` 的真实安装保护从此一直报警

- 真实安装和测试目录的 `dbghelp.dll` 都是 `8461aa83…`（2026.12.5.17，12-05 23:54 放进真实安装，原文件在 `dbghelp.dll.bak`），`.rig.json` 的基线还是 `533fedeb…`，`rig.py status` 一直打印「真实安装的 `_windows/win64/dbghelp.dll` 和基线不同」（`rig_snapshot/rig_status.txt`）。这是用户自己发版，不是 rig 写穿，但保护检查一直报同一条，以后真被写穿也看不出来；`rig.py` 没有更新基线的命令（`refresh` 只在没有基线时记）。建议加一个经用户确认后重记基线的命令。

### N5. 新单元测试只覆盖纯函数，B1、S2、S3 都没被测到

- `tests/unit/test_main.cpp:3726-3825`：`TestDllConfig` 测解析和查找（大小写、斜杠、显式 0、未列出），`TestDiagText` 测 `SplitLogTag`、`LoadErrorHint`、`CheckPeHeader`。这些都是加载器、DDCore、GUI 实际在用的函数，测到的部分是真实路径；没测到的是 `DiscoverPlugins`/`ScanAndLoadDLLs` 里 `DD Mod Lib` 豁免和 cfg 判定的组合以及它对测试方案的影响（B1）、`LogException` 在 SEH 处理块里的结果（S3）、版本 hook 的 gate（S2）、`AggregateToLoader` 的 200 条上限和来源标签。可以把 `harness/discovery_probe.cpp`、`seh_log.cpp`、`gate_align.cpp` 的思路改成单元测试。

---

## 无法确认（缺什么证据）

1. **S2 在别的机器上会不会真崩**：要看各 Windows 版本 `ucrtbase!__stdio_common_vsnprintf_s` 在 `%d` 这条路径上有没有依赖 16 字节对齐的指令，以及 `444D70` 走哪一支（`[rcx+8]` 的位 30）。这台 guest 上用户进主菜单没崩；没有别的系统版本可试。
2. **S3 在真实的 DllMain、CreateAppSystems detour 里是记错还是二次崩溃**：测试程序里是记错（读到清零的栈），真实栈帧布局不同，没有游戏里的异常样本。
3. **英文界面下版本号那一行能不能显示**：后缀写死为中文「加载器版本：」，英文语言下游戏字体有没有这些字形没有验证（README 英文部分说主菜单会显示版本号）。要在英文语言的游戏里看一次。
4. **加载器日志退回 `%LOCALAPPDATA%` 时的汇聚**：DDCore 总是往 `<游戏根目录>\DDModLoader\log\DDModLoader.log` 汇聚（`core/src/log.cpp:155`），加载器退回别处时两边写到两个文件，排错入口不再唯一。没有构造游戏目录不可写的环境去验证。

---

## 查过、没发现问题的范围

- **「只替换主菜单那一处 call」**：Steam 版特征码在 `416D8D` 唯一命中，改的 call 在 `416DBB`，所在函数 `4162B0` 是 `FrontEndFlow::Screen::FrontEndDisplay::PrePanelShowInternal`（虚函数，没有直接调用者）；离线版在 `4065C3` 唯一命中，call 在 `4065F1`，函数 `405AF0`；两边第一条 `lea` 都指向 `str_build_number`，栈帧布局相同，是同一处调用。格式化函数（Steam `444CB0`、离线 `432E90`）另外还有 228、227 个调用点，都没被改；入口也没被改（旧做法 hook 入口、按返回地址猜调用者导致读档时坏缓冲的那条路径已经不存在）。入口 14 字节在整个映像里只有 `444CB0` 一处。（`vscan.txt`、`xref_444cb0.txt`、`disasm_4162b0.txt`）
- **detour 本身**：缓冲在每次进入前被清零（`416D75`、`416D7C`），不会越追越长；追加有长度检查且保留结尾的 0；原函数只写 detour 调用帧的 home 区；gate 没有展开信息，但在原函数里出异常时按叶函数展开正好正确（推断）。只有主线程显示主菜单面板时走到这条 call。
- **版本 hook 和 DDCore 运行时核对的相互影响**：把两个已知版本 exe 副本上的这条 call 改成装好 hook 以后的样子（`mut/v_patched_{steam,nosteam}.exe`），`verify` 全部通过（`verify_patched.txt`），说明改动不在任何特征码和依据上，DDCore 的核对不受影响。
- **`env.sh` 清 `DDPATH`**：source 之后 bash、子进程 Python、`cmd` 里都看不到 `DDPath`/`DDPATH`；`rig.py` 不读这个变量，测试目录的部署不受影响。
- **日志改动和 U1 证据链**：`LAYOUT-RECORD` 由 DDCore（`CandidateSink`，INFO）和插件（`layout_record.h:115`，INFO）写进各自的日志，格式没变；汇聚只收 WARN/ERROR，记录不会进 `DDModLoader.log`，也就不会出现两次；200 条上限只限汇聚，`DDCore.log` 和插件日志完整。`records.py`、`candidate_check.py`、`confirm.py` 只读 `DDCore.log`、`test_events.log`、`probe_layout.log`。在 `all_pass` 样本里加一份按新格式写的 `DDModLoader.log`（含正文里带 `LAYOUT-RECORD {…}` 的汇聚 WARN、照抄 DDCore.log 的一条记录），`candidate_check.py` 的输出和原样本完全相同（`cc_agg_sample.txt`、`cc_all_pass.txt`）；`--self-check` 通过（`cc_selfcheck.txt`）。`p3_scenario_check.py`、`p4_scenario_check.py`、`event_coverage.py` 只读 DDCore/DDLua/插件日志，格式没变。`save-log` 把轮转出来的 `DDModLoader.prev.log`（修改时间早于这次启动）放进 `stale_not_this_run/`，不会混进这次运行。
- **第三方补丁点和清单**：见 N3。
- **现成的单元测试**：`dd_core_tests.exe` 1855 项、失败 0，包括「DLL 启用配置」「日志诊断文本」两节。

## 产物目录（guest 的 `DD.ModLoader/build/u1review4/route3/`）

| 文件 | 内容 |
| --- | --- |
| `vscan.py`、`vscan.txt`、`vscan_mut.txt` | 照 `version_ui.h` 独立实现的定位，Steam/离线版和变异样本的结果、上下文反汇编 |
| `disasm_4162b0.txt`、`disasm_444d70.txt`、`disasm_4447f0.txt`、`xref_4162b0.txt`、`xref_444cb0.txt`、`iat.txt` | `dd_disasm.py` 的反汇编和引用、格式化函数调用的导入 |
| `mut/v_frame.exe`、`mut/v_string.exe`、`mut/v_patched_{steam,nosteam}.exe`、`mut/third_party_forced.exe` | 变异样本（Steam 版或离线版的副本） |
| `verify_v_frame.*`、`verify_v_string.*`、`verify_patched.txt`、`verify_third_party.txt` | `dd_update.py verify` 对这些样本的输出 |
| `harness/`（`xmake.lua`、`gate_align.cpp`、`discovery_probe.cpp`、`seh_log.cpp`、`stub/`、`build/`） | 独立的 xmake 工程，编入真实的 `version_ui.h`、`dllmain.cpp`、`discovery.cpp`；`run.txt`（S2）、`disc_nocfg.txt`/`disc_cfg.txt`（B1）、`seh_out.log`（S3） |
| `fakeroot/` | 按 `rig.py deploy candidate` 布置的假游戏目录（B1） |
| `cc_noplug/`、`cc_noplug.txt`、`cc_orig.txt` | 缺插件日志时 `candidate_check.py` 的输出 |
| `selfcheck/`、`cc_selfcheck.txt`、`agg_sample/`、`cc_agg_sample.txt`、`cc_all_pass.txt` | 离线预演样本和按新日志格式加的汇聚样本 |
| `compare_log.txt` | `rig.py compare-log` 的输出（S4） |
| `rig_snapshot/` | 测试目录的 `DDModLoader.log`、`DDCore.log`（12-05）、`rig.py status`、cfg 目录列表、`rig.py` 里和 cfg 有关的行 |
