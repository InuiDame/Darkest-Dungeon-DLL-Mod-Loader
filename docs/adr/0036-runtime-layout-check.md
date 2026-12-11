# 运行时核对布局清单，不能核对的写能力停用

[ADR 0006](0006-signature-addressing.md) 只管地址：特征码命中、SHA1 未知时只警告。结构偏移变了（字段后移、虚表加槽）发现不了，DDCore 会照旧按旧偏移读写游戏内存。U1 把全部布局常量登记进 `core/src/game/layout.inc`（流水线见 ADR 0035），这里定运行时怎么用它：玩家的游戏被 Steam 自动更新、我们还没跑工具时，DDCore 自己发现布局变化，只停用依赖它的能力。

## 决策

- **什么时候核对**：`game::Resolve` 解析完特征码之后、装任何 hook 之前，求值 `layout.inc` 的全部运行时依据（`DD_EVIDENCE`，含特征码的同一性依据）。实现在 `core/src/game/layout_check.cpp`，语义和 `tools/ddupdate` 的 `sigs.resolve`、`evidence.evaluate` 相同：函数范围自己解析异常目录，不用 `RtlLookupFunctionEntry`；锚点特征码（`ANCHOR`）也解析，只给依据用。已知版本也照样核对。函数表在解析特征码之前建一次，HOOK 的入口检查和依据的 FUNC 范围共用。Steam 版自检实测（U1 第四轮修复 FG，`build/rig_logs/u1fg-selfcheck`；测试目录里别人放的 `DDShield.dll` 由 `rig.py deploy` 写的受管 `DDModLoader.cfg` 显式禁用）：65 条特征码扫描 61 ms（含函数表 2 ms），120 条依据求值 10 ms（117 条成立，另 3 条挂在 DDCore 不扫描的加载器特征码上，由加载器自己求值），51 个组全部成立。
- **HOOK 的命中位置必须是函数入口**（U1 修复 FA，审核 A 的 S1）：命中位置落在异常目录记录的某个函数里、却不是那个函数的入口（是链式分块、间接表项或函数中间）时，这条特征码按失效处理，已知版本和未知版本都做（`check::CheckHookEntry`，和 `sigs.py` 的 `check_hook` 同一条）。编译器在原来的序言前面插了指令时，带通配的特征码可能命中挪下去的旧序言，hook 会装在函数中间。加载器对 `CreateAppSystems` 做同样的检查（`RtlLookupFunctionEntry`），偷取字节数不小于 5 在编译期核对。
- **两边一致**：`tests/layout_compare`（`dd_layout_compare`）把 exe 按节映射、不执行，跑同一份 C++；`tools/ddupdate/cpp_compare.py` 和 `dd_update.py verify --json` 逐项比较特征码的命中和解析结果、每条依据的 `status`、`hit`、`captured`，逐组比较组级结论（U1 修复 FD），并核对 C++ 按已知版本和未知版本（U1 修复 FE，审核 C 的应修 2）生成的停用开关都覆盖了不成立的组里全部成员的依赖表；U1 修复 FE 起另外逐项比较组成员表、比较被扣下的特征码（审核 C 的应修 3）。运行时不做、只在 Python 做的检查：HOOK 偷取范围的指令和 `hooks.md` 重叠（要反汇编，hook 引擎装 hook 时自己核对入口，[ADR 0007](0007-hooks-on-demand.md)）、`DD_ENTRY` 和入口字节的比较（入口可能已被旧式 DLL 打成 `E9`，hook 引擎串联）、依据位置核对（依据唯一命中、值也对，命中的却不是基线里那条指令，见 [ADR 0035](0035-update-pipeline.md)）。对照测试把它们单列为「Python 独有的检查」。
- **每一项的结论**：成立；不成立（命中次数不对、读到的值不对、起点不在函数里……）；没法求值（起点或 `rel` 的特征码失效，或者锚点特征码的同一性依据不成立）；只能离线核对（`OFFLINE`）；没有静态依据（`NONE`）。
- **「写」和「读」**：会写游戏内存、调用游戏函数或改变结算的能力是「写」。装内联 hook、改虚表槽、调用游戏函数都算写，包括只读主题背后的 hook（U1 修复 FA，审核 A 的 S1：原实现把 hook 主题、`persist`、`game.actor_info` 归为读，和这条定义冲突）。只读：只读游戏内存，偏移错了只会读出错的值或给不出结果。
- **停用规则**，都按依赖表（`layout.inc` 每项的 deps）：

  | 结论 | 已知版本 | 未知版本 |
  | --- | --- | --- |
  | 成立 | 照常 | 照常 |
  | 不成立 | 依赖表里的能力和主题全部停用（读写都停） | 同左 |
  | 没法求值 | 按「不能核对」 | 按「不能核对」 |
  | 只能离线核对、没有静态依据 | 照常（`accept` 拒绝离线依据不过的版本，NONE 项、同组升级的项要在确认清单里逐项核实，确认记录存在 `tools/baseline/confirm/`；规则见 ADR 0035「确认新版本」） | 按「不能核对」 |

  「不能核对」：写的能力停用，只读能力写一行警告后照常。主题停用「写」的那些：可写或可取消（`.pre`、`damage.final`、`query.*`），或者背后装内联 hook、改虚表槽（`Topic::hooked`：语义 hook 主题、`buff.*`、`app.*`、`campaign.save`）；只读、只靠往游戏的 listener 列表注册的主题（`native.*` 和映射来的语义主题）照常，注册本身归 `events.native` 管。这个判断在 `events::GatedAsWrite`，DDCore 和单元测试共用（U1 修复 FD，审核 B 备注 1：单元测试用真实的主题注册代码建好全部内置主题，断言哪些是 `hooked`）。依赖表里有 `core` 的必需项落到停用时，DDCore 整体停用，照 ADR 0006 写明原因、列出不会加载的插件。特征码的同一性依据不成立时，这条特征码按缺失处理（不给地址），它的 `DD_DEPS` 停用。

- **组规则**（U1 修复 FD，审核 B 的阻断 2；主线的决定）：`layout.inc` 的 `DD_GROUP` 在 C++ 里展开（`check::Groups`），组也是运行时的单位。一组里只要有一个成员运行时不成立，整组都按不成立处理：组里每个成员依赖表里的能力和主题全部停用（读写都停，主题整条停用），日志按组写一行错误，列出不成立的成员、一起按不成立处理的成员和停用了什么。「运行时不成立的成员」（`check::EvaluateGroups`，和 verify 的 `group_verdicts` 同义）：
  - RUNTIME 清单项的结论是「不成立」或「没法求值」（含依据的起点、`rel` 是同一性依据不成立的特征码）；
  - 特征码扫描过却失效（命中次数、必需 GLOBAL 的节、HOOK 的函数入口），或者同一性依据不成立。DDCore 不扫描的 `LOADER` 不算。

  NONE、OFFLINE 项和原型项不会让组不成立（运行时核对不了），组不成立时它们依赖的能力一起停用。组里自己没失效的特征码也停用它的依赖表、不给地址。理由：依据成立的成员值也可能是错的。审核 B 的反例里 `Buff::Instance` 的 amount 和 duration 换序，`InstDuration` 的依据不成立，`InstAmount` 的依据只按位置匹配复制构造里的一串复制，照样成立、值是错的；只停 `InstDuration` 依赖的能力时，`buff_define` 照样按错的偏移写 amount。已知版本上没有旧式 DLL 改依据所在的代码时全部组都成立，行为不变；有的话结果取决于补丁和核对的先后（见「局限」）。

  **代价**：一项不成立停的范围从这一项的依赖表扩大到整组的依赖表。例如 `HeroId` 不成立时，原来只停 `game.actor` 和 `buff.*`，现在 Actor 结构组的 `combat.buff_read`、`buff_add`、`buff_remove`、`skill`、`game.actor_info` 和 `damage.*`、`heal.*`、`stress.*`、`effect.*` 也停；`InstRuleHash` 不成立时整个 combat 的 buff、规则、`effect_get`、`skill` 都停（测试目录里别的 DLL 改了 `BuffRuleActive` 里那条指令时就是这样，见「局限」）。组里有必需项时没有例外：组里一项不成立，组里的必需项一起按不成立处理，DDCore 整体停用；verify 对这种情况按必需项失效算（退出码 2），accept 拒绝。

- **组按结构划分**（U1 修复 FE，审核 C 的应修 1）：组的定义是「同一张虚表、同一个结构、同一个函数和它的原型」。U1 修复 FD 时的 `Listener` 组跨了 ListData、两种表项、`Listener<T>`、Event 基类 5 个结构，可选的 `EventTime`、`QueryListenerEntrySize` 一变就经组里的必需项拖下 DDCore（审核 C 用 `event_time_shift`、`query_entry_grow` 两个样本复现，`a6bb4da` 时只停对应的桥）。现在拆成：
  - `ListData`（`ListDataSize`、`ListDataDirty`，必需）；
  - `ListenerEntry`（Event 的表项：`ListenerEntrySize`、`ListenerEntryListener`、`ListenerEntryActive`，必需）；
  - `QueryListenerEntry`（Query 的表项：`QueryListenerEntrySize` 和新拆出的 `QueryListenerEntryListener`、`QueryListenerEntryActive`，可选，只给 `events.query`）。原来 Query 表项的 listener、active 用的是 Event 表项那两项（它们的第 3 条依据锚在可选的 `QueryListenerAdd` 上），Query 的容器变了会经必需项拖下 DDCore；
  - `ListenerObj`（`Listener<T>`：必需的 `ListenerPriority`、`ListenerFunction`，可选的 RTTI 和伪造虚表的 NONE 项）；
  - `EventBase`（Event 基类的时间戳 `EventTime` 和派生事件负载的读取表 `NativePayloadFields`，可选，只给 `events.native`）；
  - `QueryClassTable`（Query 类名表的步长 `QueryClassNameStride`、容量 `QueryClassCapacity`，可选）。原来 Query 类名表的步长是必需的 `ClassNameStride` 的第 2 条依据，锚在可选的 `QueryClassNames` 上，那条特征码失效时 DDCore 整体停用（审核 C 的备注 7）。

  结果：`EventTime` 不成立只停 `events.native`（`EventBase` 组拖下的 `NativePayloadFields` 的依赖是 `native.*` 和映射来的语义主题，本来就跟着 `events.native` 停）；Query 的容器、类名表变了只停 `events.query`。必需项和可选项还在同一个组里的只剩 `ListenerObj`：可选的是 NONE 项，不会让组不成立，能让它不成立的 `ListenerPriority`、`ListenerFunction` 自己就是必需项，所以这个组不会因为可选项把 DDCore 拖下。以后再把必需项和可选的 RUNTIME 项放进同一个组，就要接受「可选项一变 DDCore 整体停用」，单元测试 `TestGroups` 断言了 `ListenerObj` 里的 RUNTIME 成员都是必需项。
- **被组拖下的特征码不给地址**：`game::Resolve` 按 `check::UsableSignatures` 给地址（失效、同一性依据不成立、所在的组不成立的都不给），`dd_layout_compare` 用同一个函数输出被扣下的特征码，对照测试拿它和 verify 的结论推出的集合比较（U1 修复 FE，审核 C 应修 3 的 K4）。现在的清单里没有必需特征码会被组里别的成员拖下，所以「必需特征码被扣下、Resolve 返回失败」这条路只有单元测试，没有样本。

- **两个例外**：
  - `core` 不因「只能离线核对、没有静态依据」停用，只警告。DDCore 自己的每帧 hook（`UpdateStateInternal`）的原型（`ProtoUpdateStateInternal`）不能运行时核对，按「写」停用就等于未知版本上 DDCore 整体停用，也就是下面的方案 C。`core` 仍在必需项不成立、没法求值时停用（例如 `ListenerFunction` 的锚点 `MonsterBlockReturn` 失效）。
  - `loader`、`loader.version_ui` 由加载器自己核对，DDCore 不管依赖它们的项（U1 第四轮修复 FG，审核 D 的 D3-S1：原来这里只列了 `ProtoCreateAppSystems`，漏了主菜单版本号）。加载器在 `DllMain` 里的全部游戏布局依赖：
    - 早期 hook（`loader`）：特征码 `CreateAppSystems`（`LOADER`）的唯一命中、命中位置是函数入口、入口字节和 `DD_ENTRY` 一致、偷取字节数（编译期）；原型 `ProtoCreateAppSystems`（NONE，加载器不核对）。
    - 主菜单版本号（`loader.version_ui`）：特征码 `BuildNumberCall`、`BuildNumberFormat`（`LOADER`），`BuildNumberCall` 的同一性依据（第一条 `lea` 引用的键是 `str_build_number`），`BuildNumberCallOffset`（要改的 call 在调用序列里的偏移，依据核对它是 `E8`、目标是格式化函数）、`BuildNumberBufferSize`（容量）两个 RUNTIME 项，原型 `ProtoBuildNumberFormat`（NONE）。加载器用 DDCore 同一份 `layout_check.cpp` 只解析这两条特征码、求值这些依据（`loader/version_check.h`），全部成立、格式化函数是异常目录里的函数入口才改那一条 call 的 rel32，不成立时只写一条 WARN、不显示版本号。版本号不看 `DD_KNOWN_BUILD`：特征码固定了这一处调用只经 `rcx`、`rdx`、`r8d`、`r9d` 传 4 个参数，被调函数读不到更多参数，所以未知版本上原型变了也只会让依据不成立。
    DDCore 不扫描 `LOADER` 特征码，挂在它们上的依据在 DDCore 里没法求值，按「加载器自己求值」计数、不记警告，依赖表只有加载器词的项列进一行信息（`BuildGate`）。

- **词汇和开关**（写/读的划分写在 `layout_check.cpp` 的 `kDepInfo`）：

  | 词汇 | 写/读 | 停用开关 |
  | --- | --- | --- |
  | `core` | 写（例外见上） | `CoreBoot` 返回停用，插件不加载 |
  | `loader` | 写 | 加载器自己核对，DDCore 不管 |
  | `loader.version_ui` | 写：改主菜单那一条 call 的 rel32 | 加载器自己核对（清单核对不成立时不装），DDCore 不管；verify 里按可选项算 |
  | `events.native` | 写：调用 `ListenerAdd` 往游戏的 listener 列表注册，游戏经伪造的 `std::function` 实现回调 | `native.*` 和映射来的语义主题停用，不往游戏的 listener 列表注册 |
  | `events.query` | 写：同上，回调还能写回 Query 的结果 | `query.*` 停用 |
  | `pvp` | 写 | `.pre` 主题和 `damage.final`、`query.*` 停用，combat 写操作和规则注册拒绝（[ADR 0011](0011-pvp-no-mutating-dispatch.md) 的前提） |
  | `game.actor` | 读 | 不给任何 actor 句柄（`ActorEnvNow` 的虚表置空），按句柄解析 actor 的能力随之失败 |
  | `game.actor_info` | 写：调用游戏函数 `ActorMaxStat` 取最大生命 | `actor_info` 返回失败 |
  | `game.actor_list` | 读 | `party_heroes`、`battle_monsters` 返回失败 |
  | `game.battle` | 读 | `battle_state` 返回 -1、`battle_serial` 返回 0、不再取样战斗、不给怪物句柄 |
  | `game.mods` | 读 | `mods_available` 为假，进存档不读启用列表 |
  | `combat.buff_read`、`effect_get`、`skill`、`enum` | 读 | 对应的服务函数返回失败（`enum_count` 0、`enum_name` 空、`enum_value` -1、`source_flags` 0） |
  | `combat.buff_add`、`buff_remove`、`buff_define`、`effect_apply`、`effect_define` | 写 | 服务函数返回 `DD_COMBAT_E_UNAVAILABLE`，说明写明是布局核对 |
  | `combat.rule` | 写：装规则 hook，判定结果交还游戏 | `rule_register` 拒绝，规则 hook 不会装 |
  | `persist` | 写：在存档读写等 4 个函数上装内联 hook，按固定的参数个数转发给原函数 | 不创建 persist 服务（`campaign.save` 不注册，DDLua 的 `dd.store` 只在内存里） |
  | `topic:<主题>` | 主题可写、可取消或背后装 hook、改虚表槽时是写 | 主题在 hub 里标成停用（`Hub::Gate`，之后不能再置为可用），订阅返回失败 |

  `game.actor` 算读：句柄每次解析都核对虚表，偏移错了只会给不出句柄，不会读写错对象；写操作自己的依赖（`combat.buff_add` 等）另外登记在依赖表里。`combat.enum` 算读：枚举表用在写操作参数校验的那些项，依赖表里同时有 `combat.buff_define` 等词。`combat.buff_read` 只读 Buff 库的 map 和 actor 的 buff 表，不调用会插入的 `BuffLibraryIndex`。

- **原型和宽度也登记进清单**（U1 修复 FA，审核 A 的 S3）：被 hook 的函数和被调用的游戏函数各有一个原型项 `Proto<函数>`（COUNT，值是 C++ 声明并转发或传入的参数个数，代码里用 `static_assert(layout::kArgs<函数指针类型> == layout::kProto...)` 绑定），按固定宽度读写的字段有宽度项（`InstScalarSize`、`BuffGuidSize`、`ActorFloatSize` 等，SIZE），伪造 Listener 虚表的假设（`ForgedListenerVtableSlots`）、MSVC RTTI 结构的大小（`Rtti*Size`）、偏移 0 的字段（`BuffEntryGuid`、`StdVectorFirst`）也各占一项。它们都没有静态依据（`NONE`）：特征码命中、依据成立都不代表参数个数没变。登记的作用是让未知版本的策略和「更新后要人工核实」的清单看得到它们。
- **候选版本**（U1 修复 FE，审核 C 的阻断 1；主线的决定，见 `docs/u1/fix-brief-3.md`）：未知版本上依赖 NONE 项的能力停用，拿不到确认这些项要的运行证据；accept 的确认机制于是只能靠关键词、任意一条同位移的指令这类代用品（审核 C 的阻断 1）。补上的一步：`repair --apply`、重新构建之后、accept 之前，新 exe 是「候选版本」，在测试目录里按候选版本跑一次，DDCore 把它当作已知版本运行（照常做运行时核对和组规则，但不因为「未知版本、不能运行时核对」停用能力），同时对没有静态依据的项做合理性检查，写结构化的核对记录。
  - **开关**：环境变量 `DD_LAYOUT_CANDIDATE=<exe 的 SHA1>`，`tools/rig.py run --candidate` 设它（按测试目录里 `Darkest.exe` 的 SHA1）。DDCore 启动时（`CandidateBoot`，在发现插件、解析特征码之前）只在三个条件**同时**满足时接受（`game::DecideCandidate`，纯函数，单元测试逐条覆盖）：
    1. 值等于正在运行的 exe 的 SHA1（不区分大小写）；
    2. exe 在测试目录里：`GetModuleFileNameW` 的路径和打开文件后 `GetFinalPathNameByHandleW` 的实际路径（解开联接、符号链接）都是 `…\steamapps\common\DarkestDungeon_<字母、数字、下划线、减号>\_windows[nosteam]\win64\Darkest.exe`（`rig.py` 的 `RIG_NAME_PATTERN`），实际路径取不到也算不满足；
    3. 构建里有这个 SHA1 的候选记录 `DD_CANDIDATE_BUILD("<SHA1>", "<版本名>")`（`signatures.inc`，`repair --apply` 写，accept 换成同参数的 `DD_KNOWN_BUILD`）。`DD_LAYOUT_ASSUME_UNKNOWN=1` 时已知版本的 `DD_KNOWN_BUILD` 也算候选记录：在已知版本上模拟「未知版本被当作候选运行」，这时候选模式的停用开关和不带开关的已知版本完全相同。

    不全满足时忽略开关，每个不满足的条件写一条警告（「候选开关 DD_LAYOUT_CANDIDATE 被忽略：…」），按原来的规则运行。满足时 `DDCore.log` 开头（「启动」那一行之后）写横幅「==== 候选版本 <版本名>，仅限测试目录 ====」和用到的记录、exe 的实际路径、清单哈希；布局核对的汇总行写「候选版本（按已知版本处理，仅限测试目录）」，`game_info` 服务的 `layout_mode()` 返回 `candidate`。
  - **真实安装里不会误开**：三个条件缺一不可，真实安装每一条都不满足。(1) 没有人会给 Steam 启动的游戏设这个环境变量，值还要正好是 exe 的 SHA1；(2) 真实安装的目录是 `steamapps\common\DarkestDungeon`（GOG 等是别的目录名），不符合 `DarkestDungeon_<名字>`，经联接从测试目录名指过去的情形由实际路径挡住；(3) 发布的 DDCore 是在 accept 之后的清单上构建的，accept 把候选记录换成了 `DD_KNOWN_BUILD`，发布的构建里没有 `DD_CANDIDATE_BUILD`（单元测试断言 Steam 版的 SHA1 没有候选记录；`DD_LAYOUT_ASSUME_UNKNOWN` 只对已知版本起作用，已知版本本来就按已知版本运行）。万一发布的构建里留了候选记录，(1)、(2) 照样挡住真实安装；发布前清单里不留候选记录由 accept 保证（ADR 0035）。另外候选模式本身不比已知版本宽：停用开关和已知版本相同，只是对未知 exe 不再停用依赖 NONE、OFFLINE 项的写能力，这正是 accept 之后它会得到的待遇。
  - **结构化核对记录**：每条一行，`[时间] [INFO] LAYOUT-RECORD {JSON}`，字段 `v`（1）、`run`（运行标识，`DDCore.log` 开头那个）、`exe_sha1`、`manifest_sha256`（构建 DDCore 时的清单哈希，xmake 的 `dd.manifest_hash` 规则按 `confirm.py` 同一个算法编进去）；插件写的记录另带 `plugin_manifest_sha256`（插件自己编进去的清单哈希，U1 第四轮修复 FG，审核 D 的 D2-N2），插件和 DDCore 的不同时插件不写任何记录、写一条 ERROR、`mode`（`candidate`）、`label`、`source`（`DDCore`、`test_events`、`probe_layout`）、`scene`（`menu`、`town`、`dungeon`、`battle`）、`item`、`value`（这个构建里这一项的值）、`check`、`observed`、`verdict`（`pass` / `fail`）。DDCore 写自己调用游戏函数、装 hook 时看得到的（listener 注册后的表项、`_Do_call` 的参数、语义 hook 和存档 hook 的参数、combat 写操作前后的状态、ApplyEffect 结果缓冲的填充和哨兵、bool 负载的原始字节，以及 Query 可写字段被游戏自己的回调写的位置：U1 第四轮修复 FG 起，有可写字段的 Query 在候选模式下另注册一个排序键 `INT_MIN` 的前置探测 listener，记下负载的原始字节，排在最后的通用 listener 再比一次，游戏回调改过的字节都落在登记的可写字段里、这个字段自己被改了才记 pass，有改过的字节不在任何可写字段里时这个 Query 的每个可写字段记 fail，check 名 `game_listener_writes`；游戏回调没写时不记，两个同宽度的可写字段互换分不出），`test_events` 写事件和 Query 负载的字段（英雄指针要能转成名册里的英雄句柄，整数、浮点、字符串按类型和含义查范围），`probe_layout` 遍历游戏的数据结构（RTTI、UGC 列表、名册、职业的技能表、Buff 库、effect map）。同一项同一检查的 pass 只写一次，fail 最多 3 条。解析、校验和覆盖表在 `tools/ddupdate/records.py`，`tools/candidate_check.py` 检查一次运行、打印覆盖表、离线预演。一项在一次候选运行里有 pass、没有 fail，记录的运行标识、exe SHA1、清单哈希、值都对得上，才算这次运行确认了它；确认机制怎么用这些记录由 ADR 0035 定。
  - **在哪里触发**：主菜单就有 listener 注册、`_Do_call`、RTTI、UGC 列表、读文件 hook 等；城镇、地牢、战斗里的项写在给用户的候选场景脚本 `docs/11-candidate-scenario.md` 里（照 [ADR 0016](0016-test-rig-and-manual-scenarios.md) 由用户来玩，`rig.py deploy candidate`）。
- **推出来、一旦判错就越界写的大小**（U1 修复 FE，审核 C 的阻断 2）：DDCore 交给游戏写的缓冲按清单的大小分配时，大小判错就是写越界。`EffectApplyResultSize` 退回 NONE，`G_ApplyEffect` 用 0x100 字节的缓冲：前面填 `0xA5`、末尾 16 字节放哨兵，调用后看游戏写到的最高字节（填充检查）和哨兵（越界检查），超出清单的大小或哨兵被改写时停用 `combat.effect_apply`、记错误。没有用清零的缓冲：ApplyEffect 自己构造结果对象（先清零），清零看不出它写到了哪里。同样的余量也给了 `std::function`（按值传给槽位 14 的 0x40 字节后面多 0x40 字节的 0，`StdFunctionSize` 是推出来的，余量被写时停用 `buff_remove`）、伪造的 `std::function` 实现虚表（`StdFuncImplVtableSlots` 是推出来的，后面补 8 个陷阱槽，被调用时返回 0、记一条 fail）、`Buff::Instance` 的临时副本（0x40 字节余量加哨兵，复制写到余量里时停用 `buff_add`）、伪造的 `Listener<T>`（`std::function` 之后 0x40 字节的 0：实现指针读错位置时读到空，游戏跳过调用）；注销 listener 时要求列表长度是表项大小的整数倍，不再按 `!= last` 走（步长错了会越过 `last` 去写 active）。全部 RUNTIME 项的排查表在 U1 修复 FE 的报告里（验收后随阶段文件归档）。
- **写入的项：区分得出的依据、检查，或者让错值不会写错地方的护栏**（U1 第四轮修复续 FI，`docs/u1/fix-brief-5.md`；用户 2026-12-10 决定写游戏内存、决定调用的项不走人工声明）：
  - 宽度、容量改成由相邻的、各自有语义依据的偏移推出（RUNTIME）：`InstScalarSize`（构造函数里 duration → duration_type、`BuffRuleActive` 里 rule_type → false_rule 的距离）、`InstFlagSize`（复制构造里 false_rule 的字节复制到 id 第一条 movups 的距离）、`GameTextCap`（复制构造里 sub_type、rule_string 各 4 对 movups 的长度）。值换成邻近的错值时依据不成立。
  - `GameTextCap` 另有护栏：`buff_define` 写 Instance 的字符串时不越过字符串自己的哈希字段（三个哈希的偏移都在运行时核对），距离不够 `GameTextCap` 时 `buff_define` 停用。
  - `effect_define` 的列表检查不再用游戏读的项数（原来的 `EffectList*` 五项去掉了）：从键往后按游戏的分项规则一直查到块尾，游戏读的前 N 项是这一串的前缀，项数怎么变都不会漏掉会让进程被终止的文本，多查的只会多拒绝。
  - `_Do_call` 的护栏（`ProtoStdFuncDoCall`：游戏调用我们的实现，原型检查用不上）：事件桥每次先核对 this 是我们的实现对象、参数指向的对象的 RTTI 类型（或基类）是这个 listener 的 T，删除谓词核对参数是这个 actor 的 buff 表里的元素；不成立时不读、不写，这个类型的事件桥或 `buff_remove` 停用。原型变了（少传、多传、隐藏的返回值指针挤占 rcx/rdx）时拿到的参数几乎不可能恰好满足这些条件；多传、我们不用的末尾参数没有后果。
  - `HitDataScalarSize` 补了区分检查：候选模式下 `ApplyHit` 前按 float 读目标数据的伤害，和同一次调用里目标的槽位 50 收到的伤害参数比位模式（`apply_hit_damage_arg`）。
  - `QyTownGoldInterestBuff_interest`：游戏没有派发点，不再当可写字段（只读）。
  - 只读项（用户决定 1）里有两类错值会影响能力、但不写游戏内存的，加了护栏让后果只是不可用：`StorageDeviceNameCap`（设备名填满容量时 persist 按取不到设备名拒绝，不会让两个 profile 共用目录）、`Ugc*`（启用列表的 name、source 对上不止一个已安装的 Mod 时按没找到处理，只会少加载 Lua Mod）。
- **特征码缺失**照 ADR 0006（地址为空，用它的功能不可用）。它当锚点时，以它为锚点的依据「没法求值」，走上面的规则。例如 `RaidCurrent` 缺失时 `RaidPvpName` 没法求值，`pvp`（写）停用，于是 `.pre` 主题、Query 写回、combat 写操作都停；原来只停 `.pre` 主题。
- **补的依据**：按上面的规则，`ListenerPriority`、`ListenerFunction`（必需）、`StdFunctionImpl` 不能核对时，DDCore 会在每次游戏更新后整体停用。U1b 给它们和同组的 `StdFunctionSize`、`StdFuncImplVtableSlots`、`EventTime` 补了运行时依据（`layout.inc` 里有指令和推理），新增锚点 `ListenerEntryVtable`。U1 修复 FA 给 `VtSlotStress` 补了依据（槽 36 的函数调用压力结算 `480FE0`，新锚点 `ActorStressInternal`，Hero、Monster 各一条 REL32），给 `VtSlotHeal` 补了一条能区分槽 50、51 互换的依据（治疗函数里 `hp += min(治疗量, 最大生命 - hp)` 的指令串，伤害函数里没有）。

## 局限

运行时核对做不到的，写在这里，不当作已经防住：

- **依据误绑定到邻居字段**：依据唯一命中、读到的值也等于旧常量，命中的却是邻居字段的指令（审核 A 的 B1 样本 `inst44.exe`、U1d 的 `evidence_misbind` 样本里 `EffectDotBurn` 的情形）。离线的依据位置核对靠基线发现它，运行时没有基线。能做的缓解是把依据模式写得更具体：U1 修复 FA 把靠一条指令的字面量区分字段的依据收紧了：Instance 复制构造里的字段带上同一串复制里它后面的全部复制和界标（形状不同的下一个字段），`EffectDotBurn`/`EffectDotStress` 带前后两个字段。U1 修复 FC（审核 B 的阻断 3）又要求每条依据的模式结尾有锚（读的指令后面还有完整的指令，处在一串同形状指令里时写到这一串结束、再带上形状不同的界标），补齐了 48 条。`EffectApplyResultGuids` 原来的模式在开头锚住了整段清零，结尾没有锚（`89 11 48 89 51 ?? 48 89 51 10 48 89 51 18`），结果对象在 +8 插入一个指针、清零多一条时前四条照样唯一匹配、读到错的 0x08，verify 和运行时都判通过（审核 B 的阻断 3，原来这里说它「插入、删除字段时依据不成立」是错的）；现在的模式带上清零之后的第一条别的指令 `C7 45 ?? 01 00 00 00`（函数自己的异常状态），清零多一条或少一条时依据不成立。这一串里插入、删除字段时依据不成立而不是误绑定。代价是紧挨着这一串插入别的形状的字段时，值没变的字段的依据也不成立，要人工核实、改模式。没收紧的依据（按位置读一串同形状指令里的某一条、或者模式本身只有一条指令）仍可能误绑定。
- **相邻同形状字段换序**（审核 B 的应修 4）：复制构造只按偏移复制、和字段语义无关，`InstSource`/`InstSourceData` 这类两个同形状的相邻字段换序时，所有有依据的函数字节都不变，verify 和运行时都判通过，写操作在已知版本上会写错字段。缓解：组规则（一方有语义依据、换序后不成立时整组停用，`inst_swap_amt_dur` 就是这样挡住的）、离线的重叠检查、位置型项（`DD_POSITIONAL`）同组有变化时要人工核实。两方都只有位置型依据时发现不了。
- **虚表里原地换成一个形状相同的 getter**：槽数不变、别的槽都没动，换进来的函数是 `mov eax,[rcx+X]; ret` 这样只差位移的叶函数时，运行时的依据读到新的位移判不成立（值变了），但离线的虚表快照分不出「字段挪了」和「换了一个函数」，修复工具会当作字段变化给出新值。插入一个 getter、整张表平移的情形（审核 B 的阻断 1）已经能分出来。
- **`EffectApplyResultSize` 没有静态依据**：调用方都在栈上分配结果对象、没有 `new`，栈帧里看不出这个对象多大。U1 修复 FC 曾把它改成按清零结尾推出来的 RUNTIME 项，结尾加一个不清零的成员时依据照样成立、值是错的，accept 也不再问它，DDCore 的栈缓冲会被写越界（审核 C 的阻断 2，`result_tail_flag` 样本）。U1 修复 FE 退回 NONE（每次 accept 都要确认：候选运行的填充和哨兵检查，或者反汇编复核），DDCore 调用时用 0x100 字节的缓冲加哨兵。剩下的风险：结果对象超过 0xF0 字节时哨兵会被改写，DDCore 停用 `effect_apply`，但那一次调用已经写到了缓冲外；填充检查看不出游戏写进去的恰好是 `0xA5` 的字节。
- **HOOK 的命中不在异常目录里**（审核 B 备注 11）：命中位置不落在任何 `RUNTIME_FUNCTION` 里时（叶函数没有表项，也可能是别处的代码），运行时不当作失效（`check::CheckHookEntry` 只拦「在某个函数里、却不是入口」），hook 引擎装 hook 时只核对入口字节。verify 从 U1 修复 FC 起判它失效（类别 `static`，accept 一律拒绝），所以已知版本上不会出现；未知版本上运行时照样装。C++ 没跟着改：叶函数可以是合法的 hook 目标，运行时判失效会让对照测试的分类和组规则两边不一致。
- **别的 DLL 改了依据所在的代码，先后不固定**：DDCore 的核对和旧式 DLL 的补丁是竞争关系，不是「加载完旧式 DLL 之后才核对」（U1 修复 FD 时这里这样写，不对，审核 C 的备注 8）。加载器的 `ModLoaderThread` 先 `Sleep(1500)`，再在自己的线程里逐个加载旧式 DLL（`loader/dllmain.cpp`）；DDCore 由主线程上的 `CreateAppSystems` detour 启动、马上核对，两边没有同步。旧式 DLL 的补丁打在核对之前时，落在补丁上的依据不成立（不是没法求值），组规则再把整组停掉；打在核对之后时 DDCore 看到的是原来的代码、照常启用，之后旧式 DLL 改掉的代码 DDCore 看不见。同一个测试目录每次运行的停用结果可能不同：U1 修复 FD 的 `u1fd-selfcheck` 里 `DDShield.dll` 先加载成功、再「CreateAppSystems 命中」，它在 `BuffRuleActive` 里 `479F49` 的一条 `mov eax,[r15+0F4h]` 上装了 7 字节的跳转，正是 `InstRuleHash` 的依据，Buff::Instance 整组停用；禁用 DDShield 的那次顺序相反。所以「已知版本上全部组都成立」只在没有旧式 DLL 改依据所在的代码时成立。停的方向是安全的；漏的方向（补丁打在核对之后）DDCore 发现不了，和没有运行时核对时一样。按 [ADR 0017](0017-no-legacy-plugin-compat.md)，这不算共存问题，冲突的旧式 DLL 从测试目录卸载（`rig.py` 的 `UNINSTALLED_MODS` 里本来就有 `DDShield`）。
- **诱饵函数**：真函数改得不再匹配，别处恰好有一份能唯一命中的相似代码（U1d 的 `decoy` 样本，`BuffRemoveByGuid`）。离线靠基线的指纹和调用关系发现，运行时只有特征码的同一性依据（目前只有 `HeroVtable`、`MonsterVtable` 有），其余特征码误绑定时运行时发现不了。
- **原型**：参数个数、调用约定变了，特征码照样命中、依据照样成立。原型项让未知版本上依赖它的能力停用，已知版本靠 accept 时确认。U1 第四轮修复 FG（审核 D 的 D2-B2）给每个原型项加了 `DD_PROTO`（游戏函数实际的参数种类），给 accept 的原型检查用（函数入口到第一个 `call`/`ret` 之间读了哪些参数寄存器和栈参数，规则见 ADR 0035）；运行时仍然核对不了。
- **DDCore 和加载器自己的 hook**：见上面的两个例外。未知版本上 `UpdateStateInternal`、`CreateAppSystems` 的原型变了，DDCore 和加载器照样装 hook。
- **可选特征码当必需项的锚点**：`ListenerFunction` 锚在可选的 `MonsterBlockReturn` 上，那条特征码失效时 DDCore 整体停用。U1 修复 FE 把锚在 Query 那边的两处拆开了：Query 表项的 listener、active（原来是 `ListenerEntryListener`、`ListenerEntryActive` 的第 3 条依据，锚在 `QueryListenerAdd` 上）成了 `QueryListenerEntryListener`、`QueryListenerEntryActive`，Query 类名表的步长（原来是 `ClassNameStride` 的第 2 条依据，锚在 `QueryClassNames` 上，审核 C 的备注 7）成了 `QueryClassNameStride`，都只给 `events.query`；U1d 的 `relocate_sched` 样本原来让 DDCore 整体停用，现在只停 `events.query`。单元测试断言必需的 `ClassNameStride`、`ListenerEntry*` 的依据不锚在 Query 的特征码上。
- **候选版本**：
  - 合理性检查不等于静态依据。记录说的是「这次运行里看到的值合理」：指针可读、整数在范围里、hook 之后游戏照常推进。偏移错到另一个形状相同的字段上、或者参数个数多了一个但多的那个没被用到时，检查照样通过。所以记录给确认机制当证据，不是自动确认；检查分 strong、medium、weak 三档（`tools/ddupdate/records.py` 的 `COVERAGE`），weak 检查不算确认。U1 第四轮修复 FH（审核 D）：强度按「把值换成邻近的错值时这条检查会不会不通过」标，范围检查、字符串以 0 结尾、容量和宽度、原型项的前缀参数检查都是 weak（ADR 0035「证据的强度」），原型项改用 exe 上的原型检查。
  - 只确认这次运行触发过的项。没去过的场合、没发生的事件（心脏病、英雄死亡、扎营）没有记录，检查工具列成「没有记录」；有些项不能用运行记录确认（`BuiltinStatus`、`EffectBlockMax`；`EffectList*` 已经去掉，见上），`QyTownGoldInterestBuff_interest` 的 Query 游戏不派发（只读，走人工声明）。城镇、战斗里的区分检查（Buff 库和游戏数据文件的对照、`apply_hit_damage_arg`、删除谓词的参数）要用户玩候选场景才有记录。
  - 记录在测试目录里的日志里，工具能核对运行标识、exe SHA1、清单哈希和值，不能证明日志不是手写的（和 ADR 0035 的确认清单一样）。
  - 候选模式下 DDCore 照已知版本运行：要核实的项万一真的变了，这次运行里依赖它的写能力会按错的布局写游戏内存，包括存档。测试目录挡住的只是「在真实安装里误开」（三个条件里的第 2 条），不隔离存档：Steam 版的存档在 `<Steam>\userdata\<账号>\262060\remote`，测试目录和真实安装共用，还会被 Steam 云同步（审核 D 的 D2-S2，原来这里写「用测试存档跑」不对）。所以 `rig.py run` 启动游戏之前把存档（全部账号的 `userdata\<账号>\262060`、文档目录的 `Darkest`、测试目录的 `DDModLoader\save`）复制到 `build/rig_backup/<时间>/`，备份失败就不启动；写坏了用 `rig.py restore-saves <备份>` 恢复（要在终端里确认，被覆盖的目录改名保留）。检查到不通过时回到 repair。
  - 在已知版本上演示时用的是 `DD_LAYOUT_ASSUME_UNKNOWN=1` 加候选开关，候选记录是 `DD_KNOWN_BUILD`；真正的未知 exe 走 `DD_CANDIDATE_BUILD` 那条路，这一轮没有真实的新 exe，那条路只有单元测试（`TestCandidate`）。

## 考虑过的方案（由用户决定）

U1 修复 FA 之后的 A 在未知版本上停用的能力明显变多（下面的「后果」），A、B、C 仍由用户定：

- **A（现在的实现）**：写的能力（含装 hook、改虚表槽、调用游戏函数）在依赖的布局项不能运行时核对时停用，只读能力警告；`core`、`loader` 是例外。
- **A 的缩小办法**：继续给不能核对的项补运行时依据。原型可以考虑「入口序言里的参数接收指令」这类依据（看得到用了哪些参数寄存器，看不出有没有多的参数，属于推出的依据）；`ListenerAdd`、`QueryListenerAdd`、`ProtoStdFuncDoCall`、RTTI 几项补上之后，未知版本上事件桥可以恢复；`StorageDeviceNameCap` 和 4 个存档 hook 的原型补上之后 persist 可以恢复。
- **A 的旧实现（只读主题背后的 hook 和 persist 算读）**：未知版本上保留只读主题和 persist（U1b 的同一模拟里 151 个主题有 135 个照常），但和「写」的定义冲突：hook 按旧原型转发参数、虚表槽按旧槽号改写，原型或槽号变了时直接影响结算和存档写入（审核 A 的 S1、S2）。
- **B**：未知版本只停「不成立」「没法求值」的，`OFFLINE`/`NONE` 的项只警告。更新后写能力照常，但那 192 项（NONE 171、OFFLINE 21）任何一项变了都会按旧偏移写游戏内存或按旧原型调用游戏函数。
- **C**：未知版本 DDCore 整体停用。最安全，但每次游戏更新都要等我们发版，只读的 actor 能力也跟着没了。和 A 的差别已经不大（A 在未知版本上只剩生命周期主题和几项只读服务）。
- 运行时数据自洽检查（读游戏已有的 listener 表项、RTTI，看函数指针、优先级、表项大小是否合理）：只能在 AppReady 之后做，那时插件已经加载，必需项失败时没法按 ADR 0006 整体停用；没做。
- 运行时自动采用读到的新值（`implied`）：不做（简报的「不做」），新值要经过修复工具和人工确认。
- 组规则（U1 修复 FD）的几种取舍：
  - 只在离线做组级结论、运行时按单项停用：审核 B 的阻断 2 在已知版本上就会按错的偏移写 amount（accept 之后运行时不再核对 NONE 项，`InstAmount` 自己的依据又成立）。没选。
  - 组不成立时只停组里的「写」：读能力在偏移错时读出错的值、交给插件，不会坏存档，但会让插件据此写别的东西。按「不成立」处理（读写都停）和单项的规则一致。
  - 组里的必需项不跟着拖下（只停它的非 `core` 依赖）：`Listener` 组里一个可选项不成立时 DDCore 不必整体停用，但组规则的前提就是「组里依据成立的项也可能是错的」，必需项错了时 DDCore 自己的 listener 注册会按错的布局写游戏内存。没选，代价写在上面，由用户定。

## 后果

- 已知版本：Steam 版自检全部成立，51 个组全部成立，没有停用任何能力，DDCore、DDLua、三个测试插件的日志没有 WARN、ERROR（U1 第四轮修复 FG，`build/rig_logs/u1fg-selfcheck`，HEAD 加这一轮改动的构建；测试目录里别人放的 `DDShield.dll` 由受管的 `DDModLoader.cfg` 显式禁用，它加载时会改掉 `InstRuleHash` 的依据，见「局限」）。
- 组规则不改变下面的未知版本模拟：依据全部成立时没有组不成立，停用的范围和 U1 修复 FA 时相同（U1 修复 FE 重跑，`build/rig_logs/u1fe-unknown`）。
- 未知版本（在 Steam 版上用测试开关模拟；U1 第四轮修复 FG 重跑 `build/rig_logs/u1fg-unknown`，同时导出了主题表 `topics.json`，结果和 U1 修复 FE 的 `u1fe-unknown` 相同）：
  - 停用 10 个能力：`events.native`、`events.query`、`game.actor_info`、`combat.buff_add`、`buff_remove`、`buff_define`、`effect_apply`、`effect_define`、`rule`、`persist`。原因主要是原型项（`ProtoListenerAdd`、`ProtoActorMaxStat`、`ProtoStorage*` 等）、RTTI 和伪造虚表的假设、宽度项，以及原来就不能核对的枚举表、`GameHashMul`。
  - 主题表 150 个主题里 146 个不可用，可用的只有 `app.tick`、`app.state`、`campaign.load`、`campaign.unload`（`u1fg-unknown/topics.json`，DDCore.log 记「按主题停用 31 个」、只停写主题的规则 73 条）：语义 hook 主题 17 个和 `buff.*` 3 个（原型项），原生事件桥 115 个（`native.*` 和映射来的语义主题），Query 桥 11 个；`campaign.save` 不注册。
  - 照常：DDCore 本身（每帧 hook、插件加载、生命周期阶段）、4 个应用主题（`app.tick`、`app.state`、`campaign.load`、`campaign.unload`），只读服务 `game.actor`、`game.actor_list`、`game.battle`、`game.mods`、`combat.buff_read`、`effect_get`、`skill`、`enum`（各写一行警告）。
  - U1b 时的同一模拟只停 6 个写能力和 15 个主题。玩家更新游戏后，这些能力要等我们跑 `dd_update.py repair`、`accept` 并发版才恢复。
- `StdFunctionSize`、`StdFuncImplVtableSlots` 的依据是按 MSVC `std::function` 的结构推出来的（实现指针是最后一个成员、`_Delete_this` 是倒数第二个虚函数）；这个结构本身变了要人工确认。
- 测试开关：环境变量 `DD_LAYOUT_ASSUME_UNKNOWN=1` 让 DDCore 在已知版本上按未知版本处理（只会更严），用来验证停用路径；`rig.py run --assume-unknown` 设它（不给开关时照旧继承外面的环境变量，并打印一行提醒）。
- 候选版本：`rig.py deploy candidate` 加 `run --assume-unknown --candidate` 在 Steam 版上模拟候选运行。U1 第四轮修复 FG 用 HEAD 加这一轮改动的构建重跑（`build/rig_logs/u1fg-candidate`，清单哈希 `93bd920a…`；审核 D 的 D2-S3：原来的 `u1fe-candidate` 是 FE 的构建、旧清单）：开头有候选横幅，布局核对按已知版本处理、不停用任何能力，`test_events`、`probe_layout`、`test_combat` 都按受管的 cfg 加载，主菜单上写了 20 条结构化核对记录（DDCore 7 条、`probe_layout` 13 条；`test_events` 加载了、进了候选模式，主菜单没有带负载的事件，0 条），FH 改之前的 `tools/candidate_check.py --scope menu` 18 项全部通过（listener 注册两项、`_Do_call`、RTTI 四项、已安装的 UGC 列表七项、`StdVectorFirst`、`StdVectorLast`、读文件 hook、每帧 hook）；FH 按区分力重新标强度以后菜单范围是 7 项（RTTI 四项、`UserServicesInstalled`、`UgcPath`、`UgcObjectId`），同一份日志全部通过，确认机制用它正向确认这 7 项（`build/u1fh/`）。城镇、地牢、战斗里的项（含 `game_listener_writes`）要用户照 `docs/11-candidate-scenario.md` 玩一遍。
- 已知版本上的「没法求值」（例如别的 DLL 改了锚点所在的代码）同样按「不能核对」处理：这时内存里的代码已经不是 accept 时核对过的那份。

2026-11-16 起草（U1b），2026-11-19 按审核 A 修正「写」的实现（U1 修复 FA），2026-11-25 按审核 B 加组规则、改正 `EffectApplyResultGuids` 的说法、补局限（U1 修复 FD）；同日按审核 C 加候选版本、按结构拆组、`EffectApplyResultSize` 退回 NONE 和大缓冲、改正旧式 DLL 先后的说法（U1 修复 FE）。2026-12-10 按审核 D 补加载器的主菜单版本号依赖、`loader.version_ui`、原型的 `DD_PROTO`、Query 可写字段的候选检查、插件记录的清单哈希，改正「测试目录保护存档」的说法，用 HEAD 的构建重跑三种自检（U1 第四轮修复 FG）。未知版本的默认值、组规则的代价待用户确认。
