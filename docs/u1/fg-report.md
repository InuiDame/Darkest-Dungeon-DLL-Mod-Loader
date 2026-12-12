# U1 第四轮修复 FG 报告

阶段工作文件，用户验收后删除。简报见 [fix-brief-4.md](fix-brief-4.md)，审核见 [review-d.md](review-d.md)。FG 负责 C++、加载器、`rig.py`、清单条目和游戏内验证；改动叠在 HEAD `b0e1864` 上，没有 commit。

`rig.py` 的改动交给一个子代理做（只改 `tools/rig.py`，不启动游戏），我核对了结果，并在游戏内验证里实际用了这些改动。中间产物在 guest 的 `DD.ModLoader/build/u1fg/`，子代理的离线测试在 `build/u1fg/rig/`。

**清单的最终哈希是 `93bd920ad867afba6a6cebb7f3984582facb6e9f9c5b7a1bfe9d6fbc66592fe8`。** 游戏内的三次运行都用这份清单构建，FH 不能再改 `layout.inc`、`signatures.inc`，否则这些记录会作废。

## 1. 逐条处理

每条审核发现都先复核过。下面的发现都成立，没有判为不成立而不修的。

### 测试目录和候选运行

**D3-B1 受管 cfg：已修。**
- 复核：`common/dll_config.h` 对没列出的 DLL 返回 false；`core/src/plugin/discovery.cpp` 套用同一个判定；`rig.py` 原来不写 cfg。
- 修法：`rig.py deploy` 按方案生成 `DDModLoader\cfg\DDModLoader.cfg`，记进 `.rig.json` 的 managed，换方案时重写。
  - 方案部署的、`DD Mod Lib` 之外的插件写 `1|<绝对路径>`。
  - 扫描范围内其余非 `DD Mod Lib` 的 DLL 写 `0|…`。扫描范围和 C++ 一致：`mods` 递归、创意工坊、`extra_mods.cfg`。
  - 用户的设计「非 DD Mod Lib 的 DLL 默认不加载」没有改。
- 新增 `rig.py check-cfg [方案...]`：离线模拟每个方案。17 个方案全部通过（`build/u1fg/rig/check_cfg_all.txt`）。
- `rig.py status` 列出每个 DLL 实际会不会加载。`run` 打印会加载哪些 `DD Mod Lib` 之外的 DLL。
- 证据：
  - 单元测试「加载器」一节的 `TestDiscoveryCfg`：用 DDCore 真实的 `discovery.cpp` 和构建目录里真的 `test_events.dll`，验证 cfg 里写 1 的加载、写 0 的（DDShield）和没列出的不加载、`DD Mod Lib` 强制加载。
  - 子代理用审核 D 的 `discovery_probe.exe` 逐例对照，结果一致。
  - 游戏里 `u1fg-candidate` 的三个测试插件都「加载成功」；DDShield、hero_level_cap、BeaconDLL 是「跳过（配置已禁用）」。
- 方案表见第 2 节。

**D2-S2 存档备份：已修。**
- 复核：Steam 存档在 `userdata\<账号>\262060\remote`，测试目录和真实安装共用。另外查到文档目录的 `Darkest`（`G:\Doc\Darkest`），里面有 `persist.options.json` 和离线版的 profile。
- 修法：
  - `rig.py run` 每次启动前把三处复制到 `build/rig_backup/<时间>/`：全部账号的 `userdata\<账号>\262060`、`<文档>\Darkest`、测试目录的 `DDModLoader\save`。写清单 `manifest.json`，核对文件数和字节数；备份失败就不启动。
  - 新增 `rig.py restore-saves <备份>`：要在终端里输入 `yes`，stdin 不是终端、游戏在运行、清单对不上时都拒绝。被覆盖的目录改名保留。Steam 在运行时会提示云同步。
  - 另有 `backup-saves` 子命令。
- 证据：
  - 这一轮 4 次游戏运行都先备份了：3 处、329 个文件、12448770 字节，例如 `build/rig_backup/20261210-215304`。
  - 子代理的 15 个备份、恢复用例只对假目录做（`build/u1fg/rig/test_rig.txt`）。
- ADR 0036 里「用测试存档跑」的说法已改正。

**D2-N3：已修。** `run` 不带 `--candidate` 时从子进程环境里去掉 `DD_LAYOUT_CANDIDATE`（各种大小写），并打印一行说明。

**D3-S4 compare-log：已修。**
- 认新旧两种格式，去掉时间、级别前缀，只比加载器自己的模块。
- 运行标识、版本号、摘要计数等每次都会变的内容先归一化。
- DDCore 的行和汇聚进来的插件行单列，不参与 diff。
- 子代理用历次日志测过（见它的说明，产物在 `build/u1fg/rig/`）。

**D3-N4：已修，命令没有运行。**
- 新命令 `rig.py rebaseline-real`：打印新旧指纹，要在终端里输入 `yes` 才写 `.rig.json` 的 baseline。
- 只验证了拒绝路径：非终端、灌 `yes`、`/dev/null` 都拒绝，`.rig.json` 没变。
- 要用户自己跑，见第 7 节。

### 加载器

**D3-S1 版本显示的布局依赖：已修。**

复核：`version_ui.h` 把特征码、偏移 46、14 字节入口、0x100 和变参原型都写死在代码里。审核的 `v_frame`、`v_string` 两个样本上，verify 都报 OK。

修法：
- 依赖全部登记进清单，条目见第 5 节，能力名 `loader.version_ui`。
- 加载器在 `DllMain` 里用 DDCore 同一份 `layout_check.cpp`（`loader/xmake.lua` 编进去），只解析这两条特征码，求值两条特征码的同一性依据和依赖 `loader.version_ui` 的 RUNTIME 项的全部依据（`loader/version_check.h`）。
- 全部成立、格式化函数是异常目录里的函数入口，才改那条 call。任一条不成立时只写一条 WARN。

接进 verify 和 DDCore：
- `manifest.py`：词汇里加 `loader.version_ui`。`Sig.need` 把依赖表里没有 `loader` 的 LOADER 特征码算成 OPT，所以 v_frame 是退出码 1，不会被说成 DDCore 整体停用。
- `repair.need_class` 照同样的规则改。
- `cpp_compare.gate_covers_groups` 跳过这个词。
- C++ 一侧：
  - `Dep::LoaderVersionUi`；
  - `IsLoaderDep`；
  - `ResolveSignatures` 的 `only` 参数；
  - `RunCheck` 不把没扫描的 LOADER 特征码算误绑定；
  - `BuildGate` 把只依赖加载器词、因此没法求值的项列进 `loaderItems`，不再逐项告警；已知版本上这一行是 INFO；
  - `core.cpp` 的依据统计把挂在 LOADER 特征码上的依据单列为「加载器自己求值」，不记 WARN。

证据：
- verify：Steam、离线版退出码 0（`build/u1fg/verify_known.txt`）。`v_frame` 退出码 1，3 项可选项失效；`v_string` 退出码 2，`BuildNumberCall` 误绑定、`BuildNumberBufferSize` 无法确认（`build/u1fg/mut/*.verify.txt`）。
- selftest：`mutants.py` 加了 `v_frame`、`v_string` 两个样本，`selftest --only mutants --samples v_frame,v_string` 通过（`build/u1fg/selftest_v`）。
- 运行时拒绝有单元测试 `TestVersionLocate`：在真实的 Steam 版、离线版映像上分别找到 `416DBB`→`444CB0`、`4065F1`→`432E90`；在内存副本上做 5 种改坏（v_frame、v_string、call 改调别的函数、容量改成 0x80、格式化函数入口变了），全部被拒。
- 游戏里：已知、未知、候选三次运行都写了「加载器版本号 hook 已安装」，截图（`build/u1fg/shots/known_menu.png`）上主菜单左上角显示「版本：28385 / 加载器版本：2026.12.10.6」。
- 基线已重新生成。

**D3-S2 gate 的栈对齐：已修。**
- 修法：gate 改成 `E9 jmp 原函数`（`loader/version_gate.h`），detour 那次 call 就是原函数的调用帧。
- 证据：单元测试 `TestVersionGate`：
  - 直接调用时入口 `rsp%16==8`；
  - 原来的 `call; ret` gate 是 0，测试同时断言了这一点，证明测试分得出新旧写法；
  - 新 gate 是 8，且和直接调用时的 rsp 相同。
- 游戏里：主菜单正常显示版本号，没有崩溃。

**D3-S3 SEH：已修。**
- 修法：新增 `loader/seh_capture.h`，过滤表达式里调 `CaptureException`，复制异常码、地址、访问违例的读写地址和线程号。
  - 涉及的处理块：`version_ui.h` 一处、`early_hook.h` 三处，处理块只用 `LogCapturedException` 读复制下来的值。
  - `MiniDumpWriteDump` 那条路径照旧用有效的指针，先复制再写日志。
- 证据：单元测试 `TestSehCapture` 制造一次写 `0x10` 的访问违例，处理块里先用掉 8 KB 栈，再断言：
  - 异常码是 `0xC0000005`；
  - 地址在本模块里；
  - 读写标志是 1（写）、地址是 `0x10`；
  - 线程号对。

**D3-N1：已修。**
- 跳板页改为以 callSite 为中心分配。
- `dd_loader::Rel32` 先核对 int32 范围；call 点到跳板、gate 到原函数两处都核对，不成立时释放页、不装。
- 单元测试覆盖超出范围的情形，并断言不成立时一个字节都不写。

**D3-N2：已修。** `DD Mod Lib` 里没有 `DDCore.dll` 时写 INFO，诊断状态记「未安装」。只看文件不存在；`LoadLibrary` 失败照旧写 ERROR。

**D3-N5 补测试：已修。** `dd_core_tests` 新增「加载器」一节，都走真实代码：
- 受管 cfg 的加载判定：`discovery.cpp`；
- gate：`version_gate.h`；
- SEH：`seh_capture.h`；
- 版本号的清单核对：`version_check.h`，用真实 exe；
- `Resolve`：`game.cpp`，见 D2-N4。

**D2-N4：已修。** 单元测试 `TestResolveUsable`：
1. 把 Steam 版 exe 用 `LoadLibraryExW(DONT_RESOLVE_DLL_REFERENCES)` 当映像载入（不运行），`Resolve` 给出的 `heroVtable` 等于解析结果。
2. 把 HeroVtable 槽 3 的 `mov rax,rcx` 改成 `xor eax,eax` 后，`UsableSignatures` 把它扣下，`Resolve` 不给 `heroVtable`，`eventManager` 照给。

### 确认机制里标了 FG 的部分

**D2-B2(a) / 第 5 条：清单部分已做。**
- `layout.inc` 新增宏 `DD_PROTO(id, "参数种类")`：`i` 整数类、`f` 浮点，末尾可以有 `...`。
- 37 个原型项全部写了，原型表见第 3 节。
- `manifest.py` 解析成 `Item.proto` 并做 lint：
  - 每个 Proto 项都要有；
  - 种类只能是 `i`、`f`；
  - 固定参数个数不能多于 COUNT。
- `proto` 检查本身由 FH 实现。

**D1-S4 / 第 6 条：已做。**
- 去掉了 5 条 `DD_ATTEST`：`QyLootDarknessBuff_result`、`QyTownGoldInterestBuff_interest`、`ProtoSaveSlotBackup`、`ProtoAppShutdown`、`ProtoCreateAppSystems`。
- 剩下 17 条的理由逐项改成和代码一致，开头注明会不会写游戏内存、调用游戏函数：
  - `BuiltinStatus` 影响写（规则判定）；
  - `EffectTargets`、`EffectBlockMax` 影响调用（调 `ParseEffectFile` 之前的护栏）；
  - `EffectReadSize` 和 13 个指针字段只读。
- 整张表仍然等用户审定，更新后的表由 FH 交主线。

**D2-S1 / 第 10 条：清单部分已做。**
- 新增 ANCHOR 特征码 `EffectAddBuff`：Steam `4CA390`、离线 `4B84A0`，两边各唯一命中。
- 加了 `DD_FUNC(EffectApplyResultSize, EffectApplyInternal, EffectAddBuff)`。
- `DD_UNVERIFIED` 改写为：清零，加上 `4C5050`、`4CA390` 里经结果引用的全部写入；运行检查只覆盖走到的分支。
- 强度降为 medium、能不能单独确认，由 FH 处理。

**D1-S5、D2-B2(b) / 第 4 条：C++ 一侧已做。**
- 设计：Query 可写字段改用「游戏自己的回调写在哪里」区分。
- 实现：`system.cpp` 在候选模式下给有可写字段的 Query 另注册一个排序键 `INT_MIN` 的前置探测 listener。
  - 前置 listener 记下负载 `[8, 最远字段末尾)` 的原始字节；排在最后的通用 listener 派发前再比一次。
  - 改动的字节全落在登记的可写字段里、这个字段自己被改了：记 `game_listener_writes` pass。
  - 有改动不在任何可写字段里（负载插了字段、清单还是旧偏移时就是这样）：这个 Query 的每个可写字段记 fail。
  - 游戏回调没写时不记。
- 游戏里：8 个 Query 注册了前置 listener。主菜单不派发 Query，这个检查在游戏里还没触发过，要等候选场景。
- 各字段的区分检查见第 4 节。
- 覆盖表 `records.py` 要由 FH 加上这个检查名，否则城镇里写出的记录会被判不合格，见第 8 节。

**D2-N2：C++ 一侧已做。**
- `core/xmake.lua` 原来的 `on_load` 挪成 `xmake/native.lua` 的规则 `dd.manifest_hash`，DDCore、`test_events`、`probe_layout` 共用。
- `layout_record.h`：
  - 没有这个宏时编译失败；
  - 插件编进去的清单哈希和 DDCore 的不同时不写任何记录，写一条 ERROR；
  - 每条记录带上 `plugin_manifest_sha256`。
- 游戏里 `probe_layout` 的记录带这个字段，值和 `manifest_sha256` 相同。
- Python 校验由 FH 做。

### 其余

**D2-S3：已做。** 用 HEAD 加这一轮改动的构建，在候选模式下重跑了 `u1fg-candidate`。ADR 0036 的数字和产物目录已更新。

**D2-B1：没改，留给 FH。** 这一条在「确认机制」里，属于 FH。C++ 的检查名 `guid_counter_u32`（`combat.cpp:851`）没有改，FH 把它加进覆盖表。主菜单走不到这条记录，所以不影响本轮的 menu 检查。

**D3-S5：FG 范围内的文档已改。**
- `02-architecture.md`：版本 hook 的做法、SEH、DDCore 缺失时的 INFO。
- ADR 0036：
  - 加载器的全部依赖；
  - `loader.version_ui` 词汇；
  - 受管 cfg 禁用 DDShield；
  - 存档并不受测试目录保护，以及备份、`restore-saves`；
  - `DD_PROTO`；
  - Query 可写字段检查、插件清单哈希；
  - 三次自检的新数字。
- `knowledge/dd1/hooks.md`「DDCore 与加载器」：加了版本 hook 的条目（Steam `416DBB`、离线 `4065F1`），带可信度标记。
- 06、11、README 由 FH 改。

**D3-N3：部分处理。**
- 已处理：DDShield 由受管 cfg 显式禁用，跑完 SHA1 仍是 `3196465b…`，没动。
- 没处理：测试目录的 `DD Mod Lib` 比真实安装少 6 个 DLL。
- 子代理发现一个隐患：真实安装里有 DDShield 目录时，`rig.py refresh` 会删掉测试目录的 `mods\DDShield`，这和「DDShield 不删」冲突。这次没有跑 refresh，代码也没改，交主线决定。

## 2. 受管 cfg 的方案表

所有方案的 `DD Mod Lib` 都强制加载这些 DLL：buff_icon、DarkestCrashFix、DeathBlowCapMod、FmodCrashFix、MinHook.x64、ProtectionCapMod、SpineFix。

所有方案都显式禁用这三个：`mods\Arena  Bosses\scripts\BeaconDLL.dll`、`mods\DDShield\DDShield.dll`、`mods\HeroLevelCap\hero_level_cap.dll`。

创意工坊的 25 个 DLL 都在排除名单里（fmod、sdl2、steam_api 等），不扫描。

| 方案 | `DD Mod Lib` 另有 | cfg 里启用 |
| --- | --- | --- |
| formal | — | — |
| core | DDCore | — |
| hello | DDCore | `DDHello\hello_native`、`hello_chain` |
| events | DDCore | `DDEventsTest\test_events` |
| probe | DDCore | `DDProbe\probe_p3` |
| probe-actor | DDCore、DDLua | `DDProbe\probe_p3c` |
| topics | DDCore、DDLua | `DDTopicDump\topic_dump` |
| scenario | DDCore、DDLua | `DDProbe\probe_p3c` |
| lua、lua-dev、lua-p4b、p4b、scenario4 | DDCore、DDLua | — |
| negative | DDCore | hello_native、hello_chain、11 个 `neg_*` |
| combat | DDCore | `DDCombatTest\test_combat` |
| candidate | DDCore、DDLua | `test_events`、`test_combat`、`probe_layout` |
| probe4 | DDCore | `DDProbe\probe_p4` |

cfg 的写法：UTF-8 带 BOM，CRLF，第一行是 `# rig.py deploy <方案> …` 的注释（`LoadDllConfig` 跳过）。路径的拼法和加载器、DDCore 一致。

## 3. 原型项的原型表（`DD_PROTO`）

`i` 是整数类，`f` 是浮点。表里「函数的位置」一列给 FH 的 `proto` 检查找函数入口用。

| 原型项 | COUNT | `DD_PROTO` | 函数的位置 | 入口检查能否适用 |
| --- | --- | --- | --- | --- |
| ProtoActorMaxStat | 3 | `i i i` | `ActorMaxStat`（CODE） | 能 |
| ProtoBuffInstanceCopy | 2 | `i i` | `BuffInstanceCopy`（GLOBAL，call 目标） | 能 |
| ProtoVectorDtor64 | 1 | `i` | `VectorDtor64`、`VectorDtor64b` | 能（两个函数） |
| ProtoEhVectorDtor | 4 | `i i i i` | `EhVectorDtor` | 能 |
| ProtoAddBuff | 4 | `i i i i` | Hero/Monster 虚表槽 13 | 能（按 `SlotAddBuff` 找函数，两张表） |
| ProtoRemoveBuffs | 2 | `i i` | 虚表槽 14 | 同上 |
| ProtoBuffLibraryIndex | 2 | `i i` | `BuffLibraryIndex` | 能 |
| ProtoBuffGroupAdd | 3 | `i i i` | `BuffGroupAdd`（HOOK） | 能 |
| ProtoBuffGroupErase | 3 | `i i i` | `BuffGroupErase` | 能 |
| ProtoBuffDurationUpkeep | 3 | `i i i` | `BuffDurationUpkeep` | 能 |
| ProtoBuffRuleActive | 5 | `i i i i i` | `BuffRuleActive` | 能（第 5 个在 `[rsp+28h]`） |
| ProtoApplyEffect | 12 | `i i i i i f i f i i i i` | `ApplyEffect` | 能 |
| ProtoPrngFloat | 1 | `i` | `PrngFloat` | 能 |
| ProtoFreeU32Vector | 1 | `i` | `FreeU32Vector` | 能 |
| ProtoParseEffectFile | 2 | `i i` | `ParseEffectFile` | 能 |
| ProtoActorDamage | 8 | `i i f i i i i i` | 虚表槽 50（`VtSlotDamage`） | 能（第 3 个在 xmm2） |
| ProtoActorHeal | 8 | `i i f i i i i i` | 虚表槽 51 | 能 |
| ProtoActorStress | 5 | `i i f i i` | 虚表槽 36 | 能 |
| ProtoActorPredicate | 1 | `i` | 虚表槽 40、43 | 能（叶函数） |
| ProtoConsumeHealthDamageBlock | 3 | `i i f` | `ConsumeHealthDamageBlock` | 能 |
| ProtoEffectApplyInternal | 13 | `i i i i i f i f i i i i i` | `EffectApplyInternal` | 能 |
| ProtoApplyHit、ProtoApplyMiss | 3 | `i i i` | `ApplyHit`、`ApplyMiss` | 能 |
| ProtoActorDoAttackSkill | 4 | `i i i i` | `ActorDoAttackSkill` | 能 |
| ProtoActorDoSkillFriendly | 5 | `i i i i i` | `ActorDoSkillFriendly` | 能 |
| ProtoBattleAdvanceRound | 1 | `i` | `BattleAdvanceRound` | 能 |
| ProtoCombatStartTurn | 3 | `i i i` | `CombatStartTurn` | 能 |
| ProtoListenerAdd、ProtoQueryListenerAdd | 2 | `i i` | `ListenerAdd`、`QueryListenerAdd` | 能 |
| ProtoStdFuncDoCall | 2 | `i i` | 游戏调用我们的实现，没有游戏函数入口 | **不能**（只能看游戏的调用点） |
| ProtoStorageQueueWrite | 9 | `i`×9 | `StorageQueueWrite` | 能 |
| ProtoStorageReadFile | 6 | `i`×6 | `StorageReadFile` | 能 |
| ProtoSaveSlotBackup | 4 | 空（没有参数） | `SaveSlotBackup` | 能（detour 原样转发 4 个寄存器，COUNT 多于原型） |
| ProtoAppShutdown | 4 | 空 | `AppShutdown` | 能（同上） |
| ProtoUpdateStateInternal | 1 | `i` | `UpdateStateInternal` | 能 |
| ProtoCreateAppSystems | 1 | `i` | `CreateAppSystems`（LOADER） | 能 |
| ProtoBuildNumberFormat | 4 | `i i i ...` | `BuildNumberFormat`（LOADER） | 能（变参，入口把 r8d、r9 存进 home 区；调用序列本身已被特征码固定为 4 个寄存器参数） |

能否适用只是我按函数的位置做的判断。哪些入口在第一个 call 之前读不到全部参数（例如参数先搬到非易失寄存器、call 之后才用），由 FH 实现检查时列出来。

## 4. 可写字段的区分检查表

| 字段 | 宽度 | 区分检查 | 区分得出 | 分不出、或者可能一直没有记录 |
| --- | --- | --- | --- | --- |
| QyCampingPointBuff_points | 4 | `game_listener_writes`（DDCore，候选模式） | 负载插了字段、清单是旧偏移时，游戏回调改的字节不在登记的字段上，记 fail | 扎营时没有游戏回调累加点数：不记 |
| QyCurioInteractionBuff_stress、_heal | 4、4 | 同上 | 同上 | 两个同宽度的可写字段互换（两个都被写时）；没有影响奇物的饰品、怪癖时不记 |
| QyInventoryExtraStackingLimit_limit | 4 | 同上 | 同上 | 游戏可能没有回调写它，那样一直不记 |
| QyInventoryReplacementEffectId_effect_id | 4 | 同上 | 同上 | 同上 |
| QyIsDisabled_disabled | 1 | 同上 | 同上 | 同上 |
| QyLootDarknessBuff_result | 8 | 同上 | 同上 | 同上 |
| QyProvisionIsItemTooltipsEnabled_enabled | 1 | 同上 | 同上 | 同上 |
| QyTownVisitIdleStressBuff_stress_relief | 4 | 同上 | 同上 | 知识库实测回城时游戏回调把它从 0 累加到 10.0，城镇里应当会记 pass |
| QyTownVisitIdleStressBuff_flag | 1 | 同上 | 同上 | 游戏回调不写它时不记 |
| QyTownGoldInterestBuff_interest | 4 | 没有 | — | 游戏没有派发点（也没有 `Listener<T>` 虚表，这次没注册），运行检查做不到；只能反汇编复核或用户声明 |
| TargetHit（combat 写） | 1 | 已有 `hit_flag_on_apply_hit`/`_miss`（strong） | 命中时是 1、未命中时是 0，审核 D 的夹具里 0x18 照实写了 fail | 不变 |
| HitData 的伤害、暴击，Buff::Instance 的字段（combat 写） | — | 偏移是 RUNTIME 项，在组里 | 运行时依据加组规则 | 宽度项（`HitDataScalarSize`、`InstScalarSize`、`InstFlagSize`）给 FH 判断：相邻字段都是 RUNTIME 偏移，加上 `DD_FIELDS` 的重叠检查，宽度变大会和下一个字段重叠，verify 报出；变小（例如 float 换成 half）分不出 |

给 FH 的强度建议：
- `game_listener_writes` 对负载里没有同宽度可写邻居的字段标 strong；
- `QyCurioInteractionBuff_stress`、`_heal` 标 medium（两者互换分不出）；
- 场合按 `EVENT_SCENES`。

## 5. 版本显示的清单条目

| 条目 | 文件 | 内容 |
| --- | --- | --- |
| `BuildNumberCall` | signatures.inc | GLOBAL，LOADER，capture 3，依赖 `loader.version_ui`。调用序列 `416D8D`（离线 `4065C3`），模式固定了两条 lea 的栈帧位移 `rbp+130h`/`rbp+1C0h`，`mov r8d` 的立即数写成通配。解析结果是 `.rdata` 里的 `str_build_number` |
| `BuildNumberFormat` | signatures.inc | CODE，LOADER，依赖 `loader.version_ui`。格式化函数 `444CB0`（离线 `432E90`）的入口到 va_list 的建立，整个映像里唯一 |
| `BuildNumberCall` 的同一性依据 | layout.inc | TARGET 起点处匹配 `"str_build_number\0"`（v_string 上不成立） |
| `BuildNumberCallOffset` | layout.inc | OFFSET 46，RUNTIME。HIT_VALUE 起点处是 `E8 rel32` 加界标 `8B 1D`，REL32 的目标等于 `BuildNumberFormat` |
| `BuildNumberBufferSize` | layout.inc | SIZE 0x100，RUNTIME。命中 +28 的 `mov r8d` 立即数，界标是下一条 `lea rdx` |
| `ProtoBuildNumberFormat` | layout.inc | COUNT 4，NONE，`DD_PROTO "i i i ..."`，和 `static_assert(kArgs<FormatFn> == kProtoBuildNumberFormat)` 绑定 |
| 组 `FnBuildNumberFormat` | layout.inc | `BuildNumberFormat`、`ProtoBuildNumberFormat` |

两个 RUNTIME 项没有编组。DDCore 不扫描 LOADER，编组会让组在 DDCore 里「不成立」、每次启动都记一条 ERROR。

## 6. 构建、测试、游戏内验证

**构建**
- `xmake build -r -a`：0 警告，全部成功（`build/u1fg/build_all.log`）。
- 加载器 `DDModLoader.dll` 编进 `layout_check.cpp` 后是 408576 字节。

**测试**

| 项 | 结果 |
| --- | --- |
| `dd_core_tests` | 1923 项，失败 0（原 1855；新增「加载器」一节） |
| `dd_lua_tests` | 1291 项，失败 0 |
| `cpp_compare.py` | 31 个 exe（含新的 `v_frame`、`v_string`）全部一致，退出码 0（`build/u1fg/cpp_compare.txt`） |
| verify | Steam、离线版退出码 0 |
| 基线 | 两次生成字节一致（`build/u1fg/baseline_1.txt`、`baseline_2.txt`；steam.json `46f7ee30…`，nosteam.json `53a60a4b…`） |
| selftest | 只跑了 `--only mutants --samples v_frame,v_string`，通过。完整 selftest 是 FH 的收尾项，没跑（审核 D 的 D1-S1 两个样本还是旧预期） |

**游戏内验证**
- 每次启动前都确认没有 `Darkest.exe` 在运行。只用测试目录 `DarkestDungeon_Dev`。没有遇到 360 拦截。
- 跑完后测试目录里这些文件的 SHA1 和 FE 时相同：`SpineFix.dll` `884a2503…`、DDShield `3196465b…`、`SpineFix.cfg` `8f48bb4e…`。
- 测试目录最后是 `scenario4`，`dbghelp.dll` 是 `a74457b6…`（加载器版本 2026.12.10.7）。

| 日志 | 方案、开关 | 结果 |
| --- | --- | --- |
| `u1fg-selfcheck` | candidate，已知版本 | 65 条特征码 61 ms；依据 120 条：成立 117，加载器自己求值 3；51 个组全部成立；没有停用能力。DDCore、DDLua、`test_events`、`probe_layout`、`test_combat`、`DDModLoader.log` 都没有 WARN、ERROR。版本号 hook 已安装。`rig_textdiff`（`textdiff_known.txt`）有 33 段改动，含 `416DBC` 的 4 字节 rel32（加载器）和 `3E9320`（早期 hook），其余是 DDCore 的 hook（`test_events` 订阅了全部主题，所以比 FE 时多）、SpineFix、buff_icon、私有页和数据常量，没有来历不明的补丁 |
| `u1fg-unknown` | topics，`--assume-unknown` | 停用的 10 个能力和 FE 时相同；按主题停用 31 个，只停写主题的规则 73 条。`topics.json`：150 个主题，可用的只有 `app.tick`、`app.state`、`campaign.load`、`campaign.unload`（ADR 里「只剩 4 个主题」的数字不变） |
| `u1fg-candidate` | candidate，`--assume-unknown --candidate` | 有候选横幅；三个测试插件都加载成功；记录 20 条（DDCore 7 条，`probe_layout` 13 条带 `plugin_manifest_sha256`；`test_events` 进了候选模式，主菜单没有负载事件，0 条，和 FE 时相同）；8 个 Query 注册了前置探测 listener |

**candidate_check**
- FH 改之前的 `candidate_check.py --scope menu`：18 项全部通过，退出码 0（`build/rig_logs/u1fg-candidate/candidate_check_menu_preFH.txt`）。
- FH 改完后要用同一份日志再查一遍。

**主菜单版本号和读档**
- 主菜单版本号正常显示，截图在 `build/u1fg/shots/known_menu.png`。
- 读档没有做。这台 guest 的桌面用户正在用（截图里有别的窗口在前台），我没有模拟鼠标去点存档，交给用户在候选场景里看：读一次档不闪退。

## 7. 改动文件

- C++
  - `core/src/game/layout.inc`
  - `core/src/game/signatures.inc`
  - `core/src/game/layout_check.cpp`、`layout_check.h`
  - `core/src/core.cpp`
  - `core/src/events/system.cpp`
- 加载器
  - `loader/version_ui.h`（重写）
  - `loader/version_check.h`、`loader/version_gate.h`、`loader/seh_capture.h`（新）
  - `loader/dllmain.cpp`
  - `loader/early_hook.h`
  - `loader/xmake.lua`
- 测试
  - `tests/unit/test_main.cpp`
  - `tests/plugins/layout_record.h`、`test_events.cpp`、`probe_layout.cpp`
  - `tests/xmake.lua`
- 构建：`xmake/native.lua`（新规则 `dd.manifest_hash`）、`core/xmake.lua`
- 工具
  - `tools/rig.py`（子代理）
  - 为清单格式和新样本做的最小改动：`tools/ddupdate/manifest.py`、`repair.py`、`cpp_compare.py`、`mutants.py`
- 基线：`tools/baseline/steam.json`、`nosteam.json`
- 文档
  - `docs/02-architecture.md`
  - `docs/adr/0036-runtime-layout-check.md`
  - 工作区的 `knowledge/dd1/hooks.md`（不在 DD.ModLoader 仓库里）
  - 本报告

## 8. 没做到的事

- `game_listener_writes` 在游戏里还没触发过：主菜单不派发 Query，读档又没做。要等用户玩候选场景。
- 读档不闪退没有验证（原因见第 6 节）。
- 测试目录 `DD Mod Lib` 少 6 个 DLL（D3-N3 的后半）没处理；`rig.py refresh` 会删测试目录 DDShield 的隐患没改。
- 完整 selftest 没跑（FH 的收尾项）。
- 安装包的功能清单（`Inno Setup 6\Output\功能清单 Feature List.txt`）没有更新：这一轮是对加载器已有功能的修复，还没验收合并。合并时由主线补更新记录（版本号的清单核对、SEH 日志修正、缺 DDCore 时改 INFO）。

## 9. 留给 FH 的事项

1. **覆盖表**：
   - `game_listener_writes`（source DDCore，强度建议见第 4 节）加进 `records.COVERAGE`，覆盖 10 个可写 Query 字段；`QyTownGoldInterestBuff_interest` 仍然不可查。
   - `guid_counter_u32`（D2-B1）加进覆盖表。
   - 两项都要进双向一致性检查。
2. **插件记录**：`plugin_manifest_sha256` 不存在或和 `manifest_sha256` 不同时，整条记录不算（D2-N2）。
3. **`proto` 检查**：按 `Item.proto` 实现（manifest.py 已解析，lint 要求每个 Proto 项都有），接进确认。原型表和「能否适用」见第 3 节；`ProtoStdFuncDoCall` 不适用。
4. **`DD_ATTEST` 已经是 17 条**。selftest 的 confirm、roundtrip 里如果按旧的 22 条或这 5 项写了预期，要跟着改；更新后的人工声明表从 `layout.inc` 末尾读。
5. **`EffectApplyResultSize`**：已经有 `DD_FUNC`（`EffectApplyInternal`、`EffectAddBuff`），覆盖表里 `apply_result_extent` 改 medium，并判断它能不能单独确认。
6. **注释里的旧说法**：清单哈希现在由 `xmake/native.lua` 的 `dd.manifest_hash` 规则编进去，`records.py`、`confirm.py`、`selftest.py:510` 的注释还写着「core/xmake.lua 的 on_load」。`manifest_hash_input.bin` 仍在 DDCore 的 autogendir，路径没变。
7. **文档**：06 第 4、7、9 步，以及受管 cfg、`check-cfg`、存档备份、`restore-saves`、`backup-saves`、`rebaseline-real`；11 的准备步骤（受管 cfg、存档备份、主菜单版本号和读档的观察点）；README。
8. **复查用的日志**：`build/rig_logs/u1fg-candidate`，清单哈希 `93bd920a…`。selftest 的 `step_confirm` 可以改用它。

## 10. 需要用户做的事

- 确认真实安装的 `dbghelp.dll`（`8461aa83…`，12-05 23:54）是你自己装的构建，然后在自己的终端里运行下面的命令，输入 `yes`。
  ```
  python -B DD.ModLoader/tools/rig.py rebaseline-real
  ```
- 候选场景里看一次主菜单版本号，并读一次档，确认不闪退。
- 审定 `DD_ATTEST` 剩下的 17 条。
- 决定 `rig.py refresh` 删除测试目录 DDShield 的行为要不要改。
