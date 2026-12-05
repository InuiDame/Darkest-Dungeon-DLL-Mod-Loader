# U1 第二轮修复 FD 报告：C++ 的组规则、对照测试、文档、全量回归

阶段工作文件，用户验收后删除。修复简报见 [fix-brief-2.md](fix-brief-2.md)「FD」一节，审核报告见 [review-b.md](review-b.md)，FC 的结果见 [fc-report.md](fc-report.md)。改动叠在 `a6bb4da` 上（HEAD 是别人的 `52e8e67`，只加了「预制功能说明」文件），**没有 commit**；没碰真实安装，没遇到 360 拦截；测试目录最后是 `scenario4`。

完整输出在 guest 的 `D:\workplace\DD.ModLoader\build\u1fd\`（下文的文件名都相对这个目录），一次性脚本在 `scripts/`，自检日志在 `build/rig_logs/u1fd-*`。

## 1. 结论

| 审核编号 | 处理 | 证据 |
| --- | --- | --- |
| 阻断 2（FD 的部分）运行时也按组处理 | C++ 展开 `DD_GROUP`（`check::Groups`），`check::EvaluateGroups` 照 `verify.group_verdicts` 给组级结论，`BuildGate` 对不成立的组把组里每个成员的依赖表全部停用（读写都停、主题整条停用），每个不成立的组记一行错误；组里没失效的特征码也停用依赖表、`game::Resolve` 不给它地址。规则见第 2 节 | 单元测试 `TestGroups`（第 3 节）；`cpp_compare` 28 个 exe 加 1 个新样本逐组一致，C++ 的停用开关覆盖不成立的组里全部成员的依赖表（第 4 节）；测试目录里实际触发过一次（第 5.2 节）；改坏实验 5 项都抓住（第 6 节） |
| 阻断 2 的组级结论对照 | `dd_layout_compare` 的 JSON 加 `groups`（`{组: {status, triggers, members}}`），`cpp_compare` 逐组比较 `status`、`triggers`，并核对停用开关的覆盖；分类规则自检加了组级结论的 7 个用例 | `compare_pre.txt`、`compare_vt3.txt`；`cpp_compare.py --self-check` 通过 |
| 备注 1 `hooked` 标志没有单元测试 | 把「写」主题的判断抽成 `events::GatedAsWrite`（`hub.h`），DDCore 的 `ApplyTopicGate` 和单元测试共用；`dd_core_tests` 编进事件系统、combat、persist 的游戏侧实现，`TestBuiltinTopicClass` 用真实的主题注册代码（地址全空）建好全部内置主题，断言 25 个背后装 hook 或改虚表槽的主题是 `hooked`、映射主题不是，再按未知版本的停用开关查一遍。`test_main.cpp` 原来把 `stress.post` 写成「不装 hook 的只读主题」的断言换成了不在组里的 `DamageEpsilonBits` | 改坏实验 5 项都抓住：审核 B 的改法（`AddSemantic` 的 `hooked` 改成 false）失败 33 项，`app.*`、`buff.*`、`campaign.save` 各自改坏、`GatedAsWrite` 少看 `hooked` 都抓住（第 6 节） |
| 备注 2（ADR 0035:14 的「不编组的项全部是 NONE」） | 改成「NONE 或 OFFLINE」，组数 45，组的清单检查放宽后的说法 | ADR 0035「清单是唯一来源」 |
| 备注 3 `02-architecture.md` 和实现不一致 | 停用的说法跟上 S1（「写」含装 hook、改虚表槽）和组规则；耗时改成 U1 修复 FD 的实测，补上 HOOK 入口检查；「不崩溃、不读写错位置」改成列出运行时发现不了的变化、指到 ADR 0036「局限」 | `02-architecture.md`「地址、布局清单和校验」和「主要风险」 |
| 备注 4 `08-handoff.md` 里 `hook_entry` 一句偏轻 | 按现在的停用开关重写那一段（`hook_entry` 停 `damage.*` 整条，另外组规则让虚表槽组的 `stress.*`、`heal.*`、`damage.final`、`buff_add`、`buff_remove` 一起停），另加 `inst_swap_amt_dur`、`result_ptr8` 两个新样本的后果 | `compare_pre/*.cpp.json` 的 `gate.known` |
| 备注 5 `u1fa-selfcheck/topics.json` 不是那次运行的产物 | `rig.py save-log` 会把测试目录日志目录里的旧文件一起复制。FD 存的 4 份日志里，修改时间早于本次运行的文件挪进各自的 `stale_not_this_run/`（`topics.json`、`probe_*.log`、`test_events.log`、`test_combat.log` 等，都是 11-11 到 11-19 的）；ADR 和 08 不再引用 `u1fa-selfcheck/topics.json` | `build/rig_logs/u1fd-*/stale_not_this_run/` |
| 备注 8 手册第 4 步 | 写明 `--apply` 有需要人工的项时退出码 1、看的是之后那次 verify；可以留下的两种（人工核实过的 `UNKN`、带着发版的运行时会发现的失效加 `--allow-optional`）；apply 之后报重叠时人工改那一项 | `06-workflow.md` 第 4 步 |
| 备注 11 HOOK 命中不在异常目录里 | C++ 不跟着改：叶函数可以是合法的 hook 目标；运行时判失效的话，对照测试要把这一类从 `static` 改成运行时类别，Python 的 `sigs.py` 也要改，超出「只为组规则对照做必要的改动」。缺口写进 ADR 0036「局限」：verify 判失效、accept 拒绝，已知版本上不会出现，未知版本上运行时照样装 | ADR 0036「局限」 |
| 备注 14 | 只是提醒，没动（08 里写明了 `a6bb4da` 的提交信息是「update」） | — |
| 文档（FC 第 8.4 节交来的） | ADR 0035、0036、`06-workflow.md`、`08-handoff.md`、`04-roadmap.md`、`02-architecture.md`、`docs/README.md`、`templates/native/README.md`、`knowledge/README.md` 全部按 FC 列的点改了，计数是现在的（282 项：RUNTIME 90、NONE 171、OFFLINE 21；118 条依据；45 个组；28 个结构；17 个位置型项） | 第 8 节 |
| `layout.h` 的 `#undef`（FC 第 8.1 节） | 补了 `DD_STRUCT`、`DD_FIELDS`、`DD_POSITIONAL`；`layout_check.cpp` 末尾同样 `#undef` | `layout.h` |

阻断 1、3 和应修 1–5 的工具部分是 FC 做的（[fc-report.md](fc-report.md) 第 1 节），FD 只改了文档；第 7 节列出 FD 复核这些结论时跑过的东西。

## 2. 组规则的实现

### 2.1 C++

- **展开**：`layout_check.cpp` 第三遍包含 `layout.inc`，`#define DD_GROUP(id, text, ...) { #id, text, #__VA_ARGS__ }`，成员列表整个变成一个字符串常量（换行和多余的空白被预处理器压成一个空格），`Tables` 里按逗号切开，`GroupDef::members` 是指向这个常量的 `string_view`。`check::Groups()`、`check::FindGroup()`。45 个组、213 个成员，和 Python 的 `manifest.py` 解析出的相同（单元测试断言每个成员都是清单项或特征码、`BuffInstance` 25 个成员的首尾、`EffectApplyResult` 2 个成员）。
- **组级结论**（`check::EvaluateGroups(report, sigs)`，`RunCheck` 末尾填进 `CheckReport::groups`）：组里的成员是
  - RUNTIME 清单项、结论是 `Fail` 或 `Blocked`（`Blocked` 包括依据的起点或 `rel` 是同一性依据不成立的特征码，这是 `RunCheck` 原有的判定）；
  - 特征码、`scanned && !ok && !external`，或者在 `misbound` 里。`scanned` 为假的是 DDCore 不扫描的 `LOADER`；`external` 是新加的 `SigResult` 字段，只有对照测试的 `--sig-fail`（模拟 Python 独有的静态检查）会置上，DDCore 里始终是 false。

  有一个这样的成员整组不成立，`triggers` 按组里的顺序。只看 `items`、`misbound` 和 `sigs`，所以手工构造的 `CheckReport` 也能用（`BuildGate` 每次自己调它，单元测试不用先跑 `RunCheck`）。
- **停用**（`BuildGate`，放在单项和同一性依据的处理之后、「不能核对」的汇总之前）：对每个不成立的组，组里的
  - 清单项：已经是 `Fail` 的跳过（上面已经按「运行时依据不成立」停了全部依赖），其余（`Ok`、`Blocked`、`Offline`、`Unverified`）都按 `Fail` 的方式停用依赖表（`failDeps`：能力读写都停，`topic:` 整条停用；`check` 跳过，`loader` 照旧归加载器）。原因写「布局项 X 同组 G 的 … 运行时不成立，整组按不成立处理」。
  - 特征码：失效的、同一性依据不成立的跳过（前者 DDCore 不用它的地址，后者上面已经停过），其余停用它的 `DD_DEPS`。`game::Resolve` 另外把它当作缺失（不给地址，`notes` 里写「同组 G 不成立」）。
  - 每个不成立的组记一行错误：「组 G（说明）不成立：<triggers> 运行时不成立，整组按不成立处理；组里一起按不成立处理的 <成员>，停用 <词汇>」。`ApplyLayoutCheck` 的汇总行加了「组 45 个（不成立 N）」。
  - 依赖表里有 `core` 的成员被拖下时 `core` 停用，DDCore 整体停用，没有例外（`Listener` 组，见 ADR 0036「组规则」的代价）。
- `layout.h` 末尾补了 `DD_STRUCT`、`DD_FIELDS`、`DD_POSITIONAL` 的 `#undef`；`layout_check.cpp` 包含完也全部 `#undef`。

### 2.2 Python 侧的改动（只为组规则对照，`evidence.py` 没改）

1. **`verify.group_verdicts`**：依据的起点（`ev.sig`）或 `rel` 是同一性依据不成立的特征码时，这一项也算组里不成立的成员。原来（FC 版）只看依据本身的状态；DDCore 的 `RunCheck` 把这种项判为 `Blocked`，C++ 照「Fail 或 Blocked」算组规则时两边会不一致。用一个新样本核实了这个差别（`mut/misbound_vt3.exe`，脚本 `scripts/mut_vt3.py`：Steam 版副本里 Hero 虚表第 3 槽换成第 5 槽的函数，`HeroVtable` 照样唯一命中、同一性依据命中 0 次）：FD 版两边都是 `ActorVtableSlots`、`ActorStruct`、`StdFunction` 三个组不成立；按 FC 版的规则重算（`scripts/old_group_rule.py`，`old_group_rule_vt3.txt`）三个组都成立，和 C++ 不一致。改坏实验 `py_no_misbound`（第 6 节）在对照测试里抓住。选「Fail 或 Blocked」而不是只看依据状态，是因为同一性依据不成立的特征码 DDCore 不给地址，和特征码失效（`Blocked`，两边原来就算）是同一类情况。
2. **`verify._summarize`、`print_report`**：组规则拖下的成员是必需项（REQUIRED 清单项、`required == "REQUIRED"` 的特征码）时，这条 `group` 类失效带 `required: True`，退出码按必需项失效算（2）；文本的 `GFAIL` 行写明「组里的必需项 … 一起按不成立处理，DDCore 整体停用」。原来是 `group` 类、退出码 1（「只有可选项失效」），accept 加 `--allow-optional` 就放行，而运行时 DDCore 会整体停用。会这样的只有 `Listener` 组（组里有 7 个必需项和 2 个可选的 RUNTIME 项）；现有样本里 `relocate_sched` 是这个组不成立，它原来就有必需项直接失效、退出码 2，断言没变。
3. **`repair.accept_gate`**：带 `required` 的 `group` 类失效一律拒绝。
4. **`cpp_compare.py`**：`compare_groups`（逐组比较 `status`、`triggers`，组的集合也要相同，任何一边没有组级结论都算不一致）、`gate_covers_groups`（C++ 按已知版本生成的停用开关覆盖不成立的组里全部成员的依赖表：清单项都算，特征码只算 C++ 判成立的；能力要停用，`topic:` 要有整条停用的规则），`self_check` 加了 7 个用例（相同、C++ 没有组规则、多报一个成员、少一个组、没有输出组级结论、覆盖完整、少停两样），每个 exe 的输出多一行「组级结论 45 个组逐组比较：不成立 N（…）」。
5. **`selftest.py`**：规则自检加 `gate_fd`：清单里把 `QueryListenerEntrySize` 改成错的值，Steam 版 verify 的 `Listener` 组不成立、只因为它，7 个必需项带 `required`，退出码 2，accept 一律拒绝的里有这 7 项，`QueryListenerEntrySize` 自己仍是只要 `--allow-optional` 的那类。直接跑一次通过（`gate_fd_direct.txt`）；它进 `selftest` 的时候完整的 selftest 已经开始跑了，见第 7.3 节。

## 3. 单元测试

`dd_core_tests` 1681 项（带 DLL 目录）/ 1676 项（不带），失败 0（`dd_core_tests.txt`）；`dd_lua_tests` 1291 项，失败 0（`dd_lua_tests.txt`）。新加和改的：

- `TestGroups`：组的展开；全部成立时 45 个组都成立；阻断 2 的形状（`InstDuration` 不成立）只让 `BuffInstance` 组不成立、`InstAmount` 依赖的读能力 `buff_read` 也停、宽度项 `GameTextCap` 依赖的 `effect_get`、`skill` 一起停；只有 NONE、OFFLINE 项变化不让组不成立；特征码成员（`Ugc` 组：`UserServices` 失效时 `AppliedUgcVector` 也停 `game.mods`，日志有组的那一行；`external` 的不算；没扫描的 `LOADER` 不算）；同一性依据不成立的特征码让 `FnApplyHit` 组不成立；`Listener` 组里可选的 `QueryListenerEntrySize` 不成立时 `core` 停用；未知版本、全部成立时组规则不额外停用。
- `TestPolicy`：原来的「运行时依据不成立」「只读能力的项没法求值」两个用例用的 `HeroId`、`RaidHeroes`、`ActorStress` 都在组里，组规则下结论变了：
  - 单项的规则改用不在任何组里的 `MapNodeLeft`（不成立：读写都停；没法求值：写停、读照常）和 `DamageEpsilonBits`（没法求值时只停「写」的 `damage.final`，第二个参数是 `GatedAsWrite` 的结果）；
  - `HeroId` 不成立、`RaidHeroes` 没法求值、`VtSlotStress` 不成立改成按组规则断言（组里别的项的依赖也停，组外的不停，原因里有「同组 …」，日志有组的那一行）。
  - 审核 B 备注 1 说的那条注释（「不装 hook 的只读主题」写的是 `stress.post`）随着用例换掉了。
- `TestBuiltinTopicClass`（备注 1）：见第 1 节。`tests/xmake.lua` 给 `dd_core_tests` 加了 `game.cpp`、`events/system.cpp`、`combat/combat.cpp`、`persist/persist.cpp`；地址全空时这几个服务只注册主题，不装 hook、不碰游戏（`System` 要 `eventTypeCount`、`eventClassNames` 非空，给了 0 个事件类型；`exe` 用测试程序自己的模块）。

## 4. 对照测试

`cpp_compare.py`（默认的 28 个 exe：Steam、离线、`build/u1a`、`u1b`、`u1d` 的样本），主 build 用 FD 的源码重新构建的 `dd_layout_compare`：**28 个全部一致，退出码 0**（`compare_pre.txt`，`compare_pre/` 里每个 exe 两份 JSON）。逐组比较的组级结论：

| exe | 不成立的组（不成立的成员） |
| --- | --- |
| Steam、离线版 | 无（45 个组全部成立） |
| `u1a/Darkest_layout` | ActorStruct（HeroId） |
| `u1a/Darkest_layout_sig` | ActorStruct（HeroId）、FnUpdateStateInternal（UpdateStateInternal） |
| `u1b/C_vtable_sig` | ActorVtableSlots、ActorStruct、StdFunction（`HeroVtable` 失效，按它取函数的项都没法求值） |
| `u1b/E_text_dup` | Roster（RosterAlt、RosterHeroes） |
| `u1b/F_vslot` | ActorVtableSlots（VtSlotDeathsDoor）、ActorStruct（ActorHp） |
| `u1b/G_anchor` | 7 个：ActorVtableSlots、ActorStruct、ActorClassStruct、BuffInstance、Listener、StdFunction、MonsterBlock |
| `u1b/H_rel32` | RaidBattle（BattleGuidCounter） |
| `u1b/I_pdata` | BuffInstance、BuffGroupEntry、StdVector（`BuffGroupErase` 只因静态检查失效，`--sig-fail` 之后不算组里不成立的成员，两边一致） |
| `u1b/J_entry_hooked` | HitData（`ApplyHit` 同上） |
| `u1d/evidence_misbind` | Effect（8 项） |
| `u1d/getter5` | ActorVtableSlots、ActorStruct、StdFunction |
| `u1d/hook_entry` | ActorVtableSlots（VtSlotDamage）、FnConsumeHealthDamageBlock |
| `u1d/inst44`、`inst_remove44` | BuffInstance（6 项）、BuffGroupEntry |
| `u1d/inst_swap_amt_dur` | BuffInstance（InstDuration）、BuffGroupEntry（BuffEntryInstance） |
| `u1d/relocate_sched` | Listener（3 项）、FnQueryListenerAdd |
| `u1d/result_ptr8` | EffectApplyResult（2 项） |
| `u1d/struct_shift` | BuffInstance（9 项）、BuffGroupEntry（`BuffGroupAdd` 只因静态检查失效，不算） |
| `u1d/vslot` | ActorVtableSlots（4 项）、ActorStruct（3 项） |
| `u1b/D_epsilon`、`u1d/decoy`、`enum`、`frame`、`relocate`、`twin`、`twin_callers` | 无 |

另加 FD 的新样本 `mut/misbound_vt3.exe`（第 2.2 节第 1 条）：一致，三个组不成立，C++ 清单项 `blocked 19`（`compare_vt3.txt`）。

每个 exe 上「C++ 的停用开关覆盖不成立的组里全部成员的依赖表」也都通过（不通过时算不一致）。已知版本开关下几个样本停了什么（`compare_pre/*.cpp.json` 的 `gate.known`）：

| 样本 | 停用的能力 | 停用的主题 |
| --- | --- | --- |
| `inst_swap_amt_dur` | combat 的 `buff_read`、`buff_add`、`buff_remove`、`buff_define`、`effect_get`、`effect_apply`、`rule`、`skill` | `buff.*` |
| `getter5` | `events.native`、`events.query`、`game.actor`、`game.actor_info`、combat 的 `buff_read`、`buff_add`、`buff_remove`、`skill` | `buff.*`、`damage.*`、`heal.*`、`effect.*`、`stress.*`、`damage.final`、`buff.remove` |
| `hook_entry` | `combat.buff_add`、`buff_remove` | `stress.*`、`damage.*`、`heal.*`、`damage.final`、`buff.remove` |
| `result_ptr8` | `combat.effect_apply` | — |

## 5. 测试目录自检

### 5.1 环境

- 启动游戏前每次 `tasklist` 确认没有 `Darkest.exe`。`rig.py status`：方案 `scenario4`、真实安装未被改动。`.rig.json` 只记着 `mods/DD Mod Lib/DDCore.dll`、`DDLua.dll` 和 4 个 Lua Mod 目录，`deploy` 不会动 SpineFix；部署前后 `SpineFix.dll`（`884a2503…`，11-21 16:08）、`SpineFix.cfg`（`8f48bb4e…`）的 SHA1 不变。部署的 `DDCore.dll` 和构建产物同一个 SHA1（`2f83210f…`），`dbghelp.dll` 是 `d15ebf90…`。
- **测试目录里另有一个不是我们放的 `mods/DDShield/`**（实体目录，11-24 03:20；`DDShield.dll` 和真实安装里 11-24 03:22 更新的 `DDShield.dll` 相同，`3196465b…`；真实安装的 `mods/DDShield/` 里还有 `backup-20261124-0321`）。`DDShield` 在 `rig.py` 的 `UNINSTALLED_MODS` 里，`rig.py refresh` 会把它从测试目录删掉；看起来是有人在并行工作时部署进来的，FD 没删也没改它，也没跑 `refresh`。它影响了已知版本的自检（下一节），所以已知版本和未知版本各跑了两次：照现状跑一次，再用测试目录的 `DDModLoader\cfg\DDModLoader.cfg`（原来没有这个文件）写一行 `0|<测试目录>\mods\DDShield\DDShield.dll` 临时禁用它跑一次，两次「禁用」的运行之后马上删掉了这个 cfg（`DDModLoader.cfg` 的内容另存在 `DDModLoader.cfg.temp` 和两份日志目录里）。

### 5.2 已知版本

**照现状**（`build/rig_logs/u1fd-selfcheck`，DDShield 加载了）：

```
[18:32:07.518] [INFO] 布局核对：特征码 62 条扫描 58.2 ms（含函数表 2.9 ms）；运行时依据 118 条（成立 117、不成立 1、没法求值 0），求值 9.6 ms；清单项 282 个（运行时核对通过 89、不成立 1、没法求值 0、只能离线核对 21、没有静态依据 171）；组 45 个（不成立 1），已知版本
[18:32:07.519] [ERROR] 布局核对：InstRuleHash 的依据 0（BuffRuleActive 的解析结果，所在函数内匹配 41 8B 87 ?? ?? ?? ?? 0F 57 F6）不成立：命中 0 次，要求唯一
[18:32:07.519] [ERROR] 布局核对：组 BuffInstance（Buff::Instance 的字段、大小和宽度）不成立：InstRuleHash 运行时不成立，整组按不成立处理；组里一起按不成立处理的 InstSubType、InstSubHash、InstAmount、InstDuration、InstDurationType、InstSource、InstSourceData、InstRule 等 24 项，停用 combat.buff_add combat.buff_define combat.buff_read combat.buff_remove combat.effect_get combat.rule combat.skill topic:buff.*
[18:32:07.519] [WARN] 布局核对：停用的能力 [combat.buff_read combat.buff_add combat.buff_remove combat.buff_define combat.effect_get combat.rule combat.skill]；整条停用的主题 [buff.*]；只停写主题的规则 0 条
[18:32:07.530] [INFO] 布局核对：按主题停用 3 个
```

原因：磁盘上的 Steam 版 verify 全部通过，`InstRuleHash` 的依据在 Steam 版上命中 `479F49`（`mov eax,[r15+0F4h]`）；运行中的 `.text`（`textdiff_known.txt`）在 `479F49` 有一个 7 字节的跳转，跳到 `7FF60003012D` 那一页，和 `DDShield.dll` 的其余 12 个跳板在同一页。DDShield 在加载器阶段装了这个 hook，DDCore 核对时那条指令已经不在了。组规则把这一项扩大成 Buff::Instance 整组停用：这是组规则在游戏里第一次实际触发，方向是安全的。DDCore、DDLua 没有别的 WARN/ERROR。

**禁用 DDShield**（`build/rig_logs/u1fd-selfcheck-noshield`）：

```
[18:37:05.092] [INFO] 跳过（配置已禁用）-> D:\Program Files (x86)\Steam\steamapps\common\DarkestDungeon_Dev\mods\DDShield\DDShield.dll
[18:37:05.207] [INFO] Darkest.exe steam，SHA1 9db2d73b89aa034e2055df65a139403e18df641f，svn_revision=3d13bd246147c9ce3d9ca88e8b20647e
[18:37:05.208] [INFO] 布局核对：特征码 62 条扫描 64.9 ms（含函数表 2.9 ms）；运行时依据 118 条（成立 118、不成立 0、没法求值 0），求值 11.2 ms；清单项 282 个（运行时核对通过 90、不成立 0、没法求值 0、只能离线核对 21、没有静态依据 171）；组 45 个（不成立 0），已知版本
[18:37:05.208] [INFO] 布局核对：已知版本：只能离线核对的 21 项、没有静态依据的 171 项按 accept 时的离线核对和自检处理，不停用
[18:37:05.208] [INFO] 布局核对：全部通过，没有停用任何能力
[18:37:05.218] [INFO] 每帧 hook 已安装：UpdateStateInternal=00007FF649A7CE10
[18:37:05.948] [INFO] 阶段 AssetsReady，帧 2，线程 47836
```

依据 118 条全部成立、45 个组全部成立、没有停用任何能力；DDCore.log、DDLua.log 的 WARN、ERROR 都是 0；到了主菜单（AssetsReady 之后读了 `persist.game.json`、`persist.campaign_log.json`）；AppReady 和 AssetsReady 的 hook 报告都是 5 个目标（每帧 + 4 个 persist 观察 hook）、状态正常。

**SpineFix 的日志行**（两次一样，这是 `u1fd-selfcheck-noshield/SpineFix.log`，不算我们的错误）：

```
[11/25/26 18:37:00][info](Logger.hpp:237) Logger init - SpineFix 10000
[11/25/26 18:37:00][info](main.cpp:15) game type : Darkest.exe
[11/25/26 18:37:00][info](Config.cpp:162) cfg: repaired-timelines=1 blend-modes=true additive=true max-passes=8 verbose=true
[11/25/26 18:37:00][info](Hooks.cpp:482) Located Render +2585E0, GetAttachment +853330, SetAttachment +8559A0
[11/25/26 18:37:00][info](Hooks.cpp:497) SpineSprite::Render hook installed
[11/25/26 18:37:06][info](Hooks.cpp:156) probe: slots=23 blend normal/add/mul/screen/other=23/0/0/0/0 animation="show" timelines=45 attachment=0 drawOrder=0 color=21 | all: anims=2 attachment=0 drawOrder=0
```

### 5.3 `rig_textdiff.py`

运行到第 80 秒左右跑（`textdiff_known.txt`、`textdiff_known_noshield.txt`，也复制进了日志目录）：

- **禁用 DDShield 时 21 处**，和 FA 时的 21 处逐项相同：DDCore 5 处（`3DCE10` 每帧、`2487E0`、`248D60`、`2923A0`、`3D1CC0` 4 个 persist 观察 hook）、加载器 1 处（`3E9320`）、`buff_icon.dll` 5 处（`5C48B0`、`6F2DC0`、`6FBF50`、`6FC9C0`、`6FCD60`）、跳到私有页 5 处（`258201`、`259444`、`2968BF`、`49120D`、`493250`）、数据补丁 4 处（`AEF18`、`26BC86`、`478A94`、`722348`）、**SpineFix 1 处（`2585E0 → SpineFix.dll+2CAF0`，`SpineSprite::Render`）**。没有我们多出的补丁。
- 照现状时 34 处：上面 21 处，加上 DDShield 的 13 处（`480400`、`4836A0`、`4849F0`、`4C5050`、`5A6670`、`5FC3E0`、`6F7D20`、`7705D0`、`7F7580`、`7F8000`、`80E340`、`80E5A0` 跳到 `DDShield.dll`，`479F49` 跳到同一页的跳板）。

### 5.4 未知版本（`DD_LAYOUT_ASSUME_UNKNOWN=1`）

**禁用 DDShield**（`build/rig_logs/u1fd-unknown-noshield`）：依据 118 条全部成立、组 45 个全部成立，组规则没有额外停用任何东西，结果和 FA 的 `u1fa-unknown` 相同：

```
[18:39:50.963] [WARN] 环境变量 DD_LAYOUT_ASSUME_UNKNOWN=1：布局核对按未知版本处理（只用于测试）
[18:39:50.963] [INFO] 布局核对：特征码 62 条扫描 59.2 ms（含函数表 2.7 ms）；运行时依据 118 条（成立 118、不成立 0、没法求值 0），求值 9.6 ms；清单项 282 个（运行时核对通过 90、不成立 0、没法求值 0、只能离线核对 21、没有静态依据 171）；组 45 个（不成立 0），未知版本
[18:39:50.963] [WARN] 布局核对：停用的能力 [events.native events.query game.actor_info combat.buff_add combat.buff_remove combat.buff_define combat.effect_apply combat.effect_define combat.rule persist]；整条停用的主题 []；只停写主题的规则 73 条
[18:39:50.969] [WARN] persist 服务被布局核对停用（未知版本上不能运行时核对：StorageDeviceNameCap、ProtoStorageQueueWrite、ProtoStorageReadFile、ProtoSaveSlotBackup、ProtoAppShutdown），persist 服务和 campaign.save 主题不可用
[18:39:50.969] [INFO] 布局核对：按主题停用 31 个
```

**未知版本上停用的能力清单**：

| 能力 | 结果 | 依赖的不能运行时核对的项（日志原文，节选） |
| --- | --- | --- |
| `events.native` | 停用 | ProtoListenerAdd、ProtoStdFuncDoCall、Rtti* 4 项、ForgedListenerVtableSlots |
| `events.query` | 停用 | ProtoQueryListenerAdd、ProtoStdFuncDoCall、Rtti* 4 项、ForgedListenerVtableSlots |
| `game.actor_info` | 停用 | ClassId、ClassIdCap、ProtoActorMaxStat、ActorFloatSize |
| `combat.buff_add` | 停用 | LibraryAltMap、InstScalarSize、BuffGuidSize、ProtoBuffInstanceCopy 等 12 项 |
| `combat.buff_remove` | 停用 | BuffEntryGuid、InstScalarSize、BuffGuidSize、ProtoRemoveBuffs、StdVectorFirst、GameHashMul、ProtoStdFuncDoCall |
| `combat.buff_define` | 停用 | InstStat、LibraryAltMap、InstScalarSize、InstFlagSize、ProtoBuffLibraryIndex、Enum* 等 17 项 |
| `combat.effect_apply` | 停用 | BuffGuidSize、StdVectorFirst、ProtoApplyEffect、ProtoPrngFloat、ProtoFreeU32Vector、GameHashMul |
| `combat.effect_define` | 停用 | ProtoParseEffectFile、EffectTargets、EffectList* 等 9 项 |
| `combat.rule` | 停用 | InstScalarSize、InstFlagSize、ProtoBuffRuleActive、EnumRule、BuiltinStatus、GameHashMul、GameTextCap |
| `persist` | 停用（不创建服务，`campaign.save` 不可用，DDLua 写「`dd.store` 只在内存里」） | StorageDeviceNameCap、4 个存档 hook 的原型 |
| `game.actor`、`game.actor_list`、`game.battle`、`game.mods`、`combat.buff_read`、`effect_get`、`skill`、`enum` | 照常，各写一行警告 | — |
| `core` | 照常（ADR 0036 的例外，`ProtoUpdateStateInternal` 只警告） | — |
| `loader` | 加载器自己核对，DDCore 不管 | ProtoCreateAppSystems |

主题：73 条只停「写」的规则，按主题停用 31 个（语义 hook 主题 17 个、`buff.*` 3 个、`query.*` 11 个）；`events.native` 停用后原生事件桥（`native.*` 91 个和映射来的语义主题）也不可用；`campaign.save` 不注册。150 个主题里只剩 `app.tick`、`app.state`、`campaign.load`、`campaign.unload` 4 个可用，和 FA 的主题表一致（这次没有重新导出主题表：`rig.py deploy topics` 会换掉测试目录的方案）。

**照现状**（`build/rig_logs/u1fd-unknown`，DDShield 加载了）：在上面的基础上，`InstRuleHash` 不成立让 Buff::Instance 整组停用，停用的能力多了 `combat.buff_read`、`effect_get`、`skill`（13 个），`buff.*` 整条停用。

### 5.5 收尾

最后的 `rig.py status`：方案 `scenario4`，游戏没有运行，真实安装未被改动；`DDModLoader\cfg` 里是原来的 `DeathBlowCap.cfg`、`ProtectionCap.cfg`、`SpineFix.cfg`；SpineFix、DDShield 的文件 SHA1 和开始时相同。

## 6. 改坏实验

脚本 `scripts/brk_fd.py`：在源码副本（`brk/tree/DD.ModLoader`，旁边放一份 `knowledge/dd1`）里一次只改坏一处，构建、跑对应的检查；每个实验前把要改的文件从仓库恢复（只复制内容、修改时间设成现在，否则 xmake 按时间判断不重编，第一遍就因为这个让后面的实验带着前一个的改坏，作废重跑了）。汇总 `brk/summary.txt`，每个实验的完整输出在 `brk/<名字>.txt`。

| 实验 | 改坏了什么 | 检查 | 结果 |
| --- | --- | --- | --- |
| `hooked_semantic` | 审核 B 的改法：`AddSemantic` 的 `hooked` 改成 false | 单元测试 | 抓住，失败 33 项（17 个语义主题各报「应当是 hooked」，未知版本的停用开关查不到它们） |
| `hooked_app` | `app.*` 的 `hooked` 改成 false | 单元测试 | 抓住，失败 5 |
| `hooked_buff` | `buff.*` 的 `hooked` 改成 false | 单元测试 | 抓住，失败 6 |
| `hooked_save` | `campaign.save` 的 `hooked` 改成 false | 单元测试 | 抓住，失败 2 |
| `gated_as_write` | `GatedAsWrite` 少看 `hooked`（DDCore 原来自己写的那个表达式少一项） | 单元测试 | 抓住，失败 30 |
| `no_group_eval` | `EvaluateGroups` 永远判成立 | 单元测试、对照（`inst_swap_amt_dur`、`misbound_vt3`） | 都抓住：失败 15；对照报 5 个组「Python fail / C++ ok」 |
| `no_group_gate` | `BuildGate` 不停组里其余成员 | 单元测试、对照（`inst_swap_amt_dur`） | 都抓住：失败 12；对照的覆盖检查报「组 BuffInstance 不成立，成员 InstRule 依赖的 combat.rule 没有停用」等 |
| `external_counted` | `--sig-fail` 置为失效的特征码也算组里不成立的成员 | 单元测试、对照（`J_entry_hooked`、`struct_shift`） | 都抓住：失败 1；对照报 `FnApplyHit`、`FnBuffGroupAdd`「Python ok / C++ fail」 |
| `blocked_not_trigger` | 没法求值（Blocked）的项不算组里不成立的成员 | 单元测试、对照（`misbound_vt3`、`relocate_sched`） | 都抓住：失败 2；对照报 4 个组不一致 |
| `py_no_misbound` | Python：`group_verdicts` 退回 FC 版（不看同一性依据不成立的特征码） | 对照（副本里的 Python、主 build 的 `dd_layout_compare`，`misbound_vt3`） | 抓住：3 个组「Python ok / C++ fail」 |
| `py_no_required` | Python：组规则拖下的必需项不记 `required` | 规则自检 `gate_fd` | 抓住：verify 退出码 1、没有带 required 的项 |

对照组：全部恢复以后副本重新构建，`dd_core_tests` 1676 项失败 0。

## 7. 全量回归

命令都在 guest 的 `D:\workplace` 下、先 `source DD.ModLoader/tools/env.sh`；`DDPath` 没有设（构建不部署）。

### 7.1 构建和单元测试

`dd_config` 之后 `xmake build -r -v <目标>` 逐个重建（`build_<目标>.log`），6 个目标都是 0 个警告、0 个错误：DDCore 10.0 s、DDModLoader 2.6 s、DDLua 8.3 s、dd_core_tests 4.5 s、dd_lua_tests 11.9 s、dd_layout_compare 1.8 s。另外构建了 `hello_native`（`dd_core_tests` 带 DLL 目录时要用，0 个警告）。

- `xmake run dd_core_tests <releasedbg 目录>`：1681 项检查，失败 0（`dd_core_tests.txt`）。
- `xmake run dd_lua_tests`：Lua 5.4.9，1291 项检查，失败 0（含 P4c2 场景预演 347 行通过）（`dd_lua_tests.txt`）。

### 7.2 verify

`dd_update.py verify --json verify_final.json`（`verify_final.txt`）：Steam 版、离线版都是「OK（全部通过）」，总退出码 0；每个 exe 失效 0、依据位置对上 118、对不上 0、没法对照 0，45 个组全部成立。

### 7.3 selftest

`dd_update.py selftest --out DD.ModLoader/build/u1fd/selftest_final`（`selftest_final.txt`，汇总 `selftest_final/summary.txt`），18:45:34 开始、19:32:57 结束，约 47 分钟，**退出码 0**（「结果：全部通过」）。逐步：

- 跨版本盲定位（90 秒）：steam 基线 → 离线版、离线版基线 → Steam 版都是特征码正确 62、需要人工 0、错误 0；函数级错误 0。
- 变异样本（1317 秒）：16 个样本全部通过（FC 的断言没改；`group_verdicts` 的同一性传递没有改变任何样本的组级结论），没有给错结论的项。
- 清单变异冒烟（122 秒）：修错 0。
- 往返（382 秒）：`repair --apply` 后 verify 通过，副本里用 FD 的 C++ 编译 DDCore 成功；确认清单的 9 种反例全部拒绝，填对后 accept 退出码 0，确认记录 182 项带证据和 sha256；仓库里的清单和基线没有变化。
- 规则自检（350 秒）：原有各项都通过。
- C++/Python 对照（581 秒）：28 个 exe 全部一致（含组级结论和停用开关的覆盖）。

`gate_fd` 是在这次 selftest 开始之后才加进 `selftest.py` 的（运行中的进程已经载入了旧的模块），所以用最终的代码另跑了一次 `selftest --only gate --out DD.ModLoader/build/u1fd/selftest_gate`（`selftest_gate.txt`）：通过（376 秒），退出码 0，`gate_fd` 一行是「QueryListenerEntrySize 改错时 Listener 组 fail ['QueryListenerEntrySize']，verify 退出码 2，带 required 的 7 个必需项，accept 一律拒绝的里有这 7 项」。两次之间别的代码没有改。跑完后 `tools/baseline/` 的两份基线 sha256 和 FC 报告第 6.1 节相同，`git status` 只有本轮的改动。

### 7.4 cpp_compare

见第 4 节：28 个 exe 全部一致（含组级结论和停用开关的覆盖），`misbound_vt3` 一致；`cpp_compare.py --self-check` 通过。selftest 的对照一步另跑了一遍（第 7.3 节）。

## 8. 文档的改动

- **ADR 0035**：组（45 个、不编组的是 NONE 或 OFFLINE、两个用途）、结构和宽度、位置型依据、依据的锚；基线的虚表快照和依据模式、只有已知版本的基线能当参照、`baseline` 命令拒绝未知 exe；verify 的位置核对没有 skip、整张虚表没有平移的规则、重叠、锚、组级结论（含 `required`）、佐证要约束值、同组升级的扩展、HOOK 不在异常目录；repair 只有对上算确认、由虚表槽读出的值变了的规则、重新生成的模式过锚定检查、同组升级的扩展、预演里重叠的处理、`--apply` 的退出码；accept 的表（新的一律拒绝的类别、`group` 要 `--allow-optional`、带 `required` 的拒绝）、标签和 `--out` 的规则、确认清单的 7 条、「无法确认的项可以人工确认后 accept」是主线的决定和理由；「一定报需要人工」补两种；自测的 16 个样本和新的规则自检；考虑过的方案补 5 条；局限补原地换 getter、相邻同形字段换序、171 项确认和分组确认、伪造日志、`search_not_agree` 没被抓住。
- **ADR 0036**：实测数字改成 FD 的自检；对照测试逐组比较；`GatedAsWrite`；**组规则**（规则、理由、代价：一项扩大到整组、`Listener` 组拖下 DDCore）；局限改正 `EffectApplyResultGuids` 的说法（原来说「插入、删除字段时依据不成立」是错的，现在的模式和界标），补相邻同形字段换序、原地换 getter、`EffectApplyResultSize` 是推出来的、HOOK 不在异常目录（备注 11）、别的 DLL 改了依据所在的代码（DDShield 的实例）；考虑过的方案补组规则的三种取舍；后果改成 FD 的自检；B 方案的「193 项」改成 192 项。
- **`06-workflow.md`**：工具表的 verify、accept、baseline、selftest、cpp_compare；手册第 2 步的 `NOBL`、`NREF`、`ANCH`、`OVLP`、`GFAIL`、「不用的基线」、`GRP` 的位置型；第 3 步的「槽里的函数可能换了」「字段重叠」；第 4 步（备注 8）；第 6 步的组计数和旧式 DLL 改了依据的处理；第 7 步确认清单的写法（`methods`、`evidence`、`insns`、`verified_value`、`batches` 和 `test_events` 分组确认的例子、模板退出码 2、拒绝的原因、确认记录里有什么）。
- **`08-handoff.md`**：当前状态（已提交 `a6bb4da`、之后 `52e8e67`、第二轮的改动没提交、要审核 C）、交付的计数、审核 B 之后改的规则、FD 的证据、测试目录的 SpineFix 和 DDShield；用户待定的事（未知版本的停用范围接近方案 C、组规则的代价和位置型项的人工确认、171 项确认的负担和分组确认、「无法确认的项可以人工确认后放行」是主线的决定、ADR 0036 原有的几项、测试目录里多出来的东西）；样本后果那一段（备注 4）；下一步；「仍未验证」加组规则的运行时路径；遗留整理项的产物目录。
- **`04-roadmap.md`**：当前进度和 U1 的状态、运行时和自测两条。
- **`02-architecture.md`**：备注 3。
- **`docs/README.md`**：ADR 0036 的一句话。
- **`templates/native/README.md`**：插件作者的基线要对着已知版本生成，对未知 exe 校验又没有能用的基线时 verify 退出码 2（`NOBL`）、修复拒绝开始；第 6 步改成等新版本成为已知版本之后再生成基线。
- **`knowledge/README.md`**：「维护」补基线带虚表快照和依据模式、只有已知版本的基线能当参照；完整校验包含的部分。

## 9. 改动文件

- `core/src/game/layout_check.h`、`layout_check.cpp`：`GroupDef`、`Groups`、`FindGroup`、`SigResult::external`、`GroupResult`、`CheckReport::groups`、`EvaluateGroups`、`RunCheck` 填组级结论、`BuildGate` 的组规则、去掉 `(void)sigs`、包含完 `#undef` 全部宏
- `core/src/game/layout.h`：补 3 个 `#undef`，开头的说明
- `core/src/game/layout.inc`：只改了两处说明 C++ 展开 `DD_GROUP` 的注释（FC 的依据条目没动）
- `core/src/game/game.cpp`：所在的组不成立的特征码不给地址
- `core/src/core.cpp`：汇总行加组数，`ApplyTopicGate` 用 `events::GatedAsWrite`
- `core/src/events/hub.h`：`GatedAsWrite`
- `tests/layout_compare/main.cpp`：`--sig-fail` 置 `external`，JSON 加 `groups`，stderr 汇总加组数
- `tests/unit/test_main.cpp`：`TestGroups`、`TestBuiltinTopicClass`、`TestPolicy` 的用例调整
- `tests/xmake.lua`：`dd_core_tests` 加 4 个源文件
- `tools/ddupdate/verify.py`：`group_verdicts` 的同一性传递、`required`、`GFAIL` 的说明、文件开头
- `tools/ddupdate/repair.py`：`accept_gate` 拒绝带 `required` 的 `group`、文件开头
- `tools/ddupdate/cpp_compare.py`：`compare_groups`、`gate_covers_groups`、自检用例、输出
- `tools/ddupdate/selftest.py`：`gate_fd`、文件开头
- 文档：`docs/adr/0035-update-pipeline.md`、`0036-runtime-layout-check.md`、`docs/02-architecture.md`、`04-roadmap.md`、`06-workflow.md`、`08-handoff.md`、`docs/README.md`、`templates/native/README.md`、`knowledge/README.md`（工作区根目录，不在 DD.ModLoader 的仓库里）
- `docs/u1/fd-report.md`（本文件）

## 10. 验收清单 A1–A8（截至 FD）

| 编号 | 内容 | 状态 | 证据 |
| --- | --- | --- | --- |
| A1 | 清单覆盖全部游戏布局常量、C++ 不再有散落的定义、每项有依据或写明怎么核实、有依赖表 | 完成 | U1a 的盘点；FA 补了原型和宽度项（S3）；FC 补了 `ActorClassStruct` 组（备注 2）、28 个结构、17 个位置型项、`EffectApplyResultSize` 的运行时依据；清单检查 0 个问题。282 项、118 条依据、45 个组 |
| A2 | verify 在 Steam 版和离线版上全部通过；原两个脚本的检查全部覆盖；JSON 和退出码 | 完成 | 第 7.2 节；JSON 多了 `groups`；退出码的含义随第二轮扩充（ADR 0035），两个薄封装退出码 0（FC 第 6.2 节） |
| A3 | 基线可复现，相似度阈值有数据支撑 | 完成（阈值的区分力仍只有同源两个构建的数据，ADR 0035「局限」） | FC 第 6.1 节：带虚表快照和依据模式的新基线两次生成字节一致；FD 没改基线 |
| A4 | repair、`--apply`、accept、RVA 对照表 | 完成 | FC 的样本、往返（9 种确认反例）、重放（FC 第 5、6 节）；FD 的 selftest（第 7.3 节）；accept 拒绝组规则拖下的必需项（`gate_fd`） |
| A5 | 运行时核对和停用、C++/Python 对照一致、ADR | 完成（ADR 0036 的未知版本默认值、组规则的代价待用户决定） | 第 2–6 节：组规则进运行时，28 + 1 个 exe 逐组一致、停用开关覆盖组里全部成员的依赖表，改坏实验 11 项都抓住 |
| A6 | selftest 一条命令全部通过：盲定位错误为 0、变异样本每类都有断言、往返通过 | 完成 | 第 7.3 节：完整 selftest 退出码 0（约 47 分钟）：盲定位两个方向错误 0，16 个变异样本修错 0、每类都有断言，往返通过；加了 `gate_fd` 之后另跑规则自检通过 |
| A7 | 构建、单元测试；测试目录自检到主菜单、运行时核对全部通过、没有新错误；`rig_textdiff.py` 没有多余补丁 | 完成，带一个环境问题 | 第 5、7.1 节：6 个目标重建 0 警告，两个单元测试失败 0；禁用测试目录里别人放的 DDShield 后，已知版本 118 条依据和 45 个组全部成立、不停用、DDCore 和 DDLua 没有 WARN/ERROR，textdiff 21 处和 FA 相同；照现状（DDShield 加载）时 `InstRuleHash` 被它的 hook 改掉、Buff::Instance 整组停用（第 5.2 节），要用户决定 DDShield 留不留 |
| A8 | 文档；手册里的命令实际跑过 | 完成，手册第 7 步的新写法只在工具的往返里跑过 | 第 8 节；第 7 步的确认清单（`batches`、`disasm`、`verified_value`）是 FC 的往返用测试夹具日志跑通的（FC 第 4.4 节），没有用真实的游戏日志走一遍 |

## 11. 没做到的事

- 已知版本的自检在测试目录照现状跑不过：别人放的 `mods/DDShield/` 改了 `InstRuleHash` 的依据所在的指令。FD 没删它（不是我们放的，看起来是并行的工作部署进来的），用临时 cfg 禁用后跑出了干净的结果，cfg 已删。要用户或主线决定是 `rig.py refresh` 卸载它，还是另开测试目录给 DDShield 用。
- 未知版本的主题表没有重新导出（`rig.py deploy topics` 会换掉测试目录的方案）；「150 个只剩 4 个」是按日志里的规则数、停用数和 FA 的主题表核对的，规则数（73）、停用数（31）、停用的能力和 FA 相同。
- 备注 11（HOOK 命中不在异常目录）C++ 没跟着改，理由见第 1 节。
- 组规则在游戏里只在 DDShield 那次实际触发过（主菜单，没有写操作）；按组停用之后 combat 写操作被拒绝的路径只有单元测试。
- `game.cpp` 里「所在的组不成立、自己没失效的特征码不给地址」那一段没有测试覆盖：会走到它的只有 `Ugc`（`UserServices`、`AppliedUgcVector`）和 `FnVectorDtor64`（`VectorDtor64`、`VectorDtor64b`）两个组，现有样本和那次 DDShield 的运行都没有让它们不成立；`dd_layout_compare` 不经过 `game::Resolve`。这两组的特征码依赖的能力（`game.mods`、`combat.buff_add`）由 `BuildGate` 停用，对照测试核对过这一层。
- 手册第 7 步的分组确认没有拿真实的 `test_events` 日志走一遍（要用户跑场景）。
- FC 第 10 节留下的几项（写操作字段的语义依据、`EffectApplyResultSize` 绑到分配大小、`search_not_agree` 的样本、伪造日志）FD 没有处理，ADR 里写成了局限。

## 12. 留给下一个代理的事项

- 审核 C：重点看组规则（`layout_check.cpp` 的 `EvaluateGroups`、`BuildGate` 的组规则一段、`game.cpp` 不给地址的一段，和 `verify.group_verdicts` 的对应）、`required` 的退出码和 accept、确认清单（FC 的 `confirm.py`）。
- 主线和用户：08 的「U1 需要用户决定的事」第 1–6 条；测试目录里的 SpineFix 和 DDShield。
- 以后改 `layout.inc` 的组：C++ 也展开，`TestGroups` 断言了 `BuffInstance` 的首尾成员和 `EffectApplyResult` 的成员数、总成员数不少于 200，改组时同步改；组里有必需项时要想清楚组规则会把 DDCore 整体拖下。
- 改坏实验脚本 `build/u1fd/scripts/brk_fd.py` 可以复用（实验表在文件开头，副本在 `build/u1fd/brk/tree/`）。
