# 接手说明

更新于 2026-11-25。这里只放当前状态和下一步；设计看 02、03，取舍看 [adr/](adr/)，流程看 06。

## 当前状态

- **U1（游戏更新的校验与修复）**：2026-11-15 插在 P5 之前。四个小阶段做完后经过三轮对抗审核，工作文件都在 `docs/u1/`（验收后删除），设计见 [ADR 0035](adr/0035-update-pipeline.md)、[0036](adr/0036-runtime-layout-check.md)，操作手册在 [06-workflow.md](06-workflow.md) 的「游戏更新后」，候选场景在 [11-candidate-scenario.md](11-candidate-scenario.md)。
  - 第一轮：审核 A（2 个阻断、7 个应修、10 条备注，`review-a.md`），按 `fix-brief.md` 由 FA（清单和 C++，`fa-report.md`）、FB（Python 工具、自测、文档，`fb-report.md`）修完。
  - **提交**：用户在 11-21 把截至第一轮修复的全部改动提交成 `a6bb4da`（提交信息「update」，已推到 `origin/main`）。之后 HEAD 上还有一个别人的提交 `52e8e67`，只加了 `预制功能说明 Built-in Features.txt`。
  - 第二轮：审核 B（3 个阻断、5 个应修、14 条备注，`review-b.md`），按 `fix-brief-2.md` 由 FC（Python 工具、依据模式、样本，`fc-report.md`）、FD（C++ 的组规则、对照、文档、全量回归，`fd-report.md`）修完。
  - 第三轮：审核 C（2 个阻断、3 个应修、9 条备注，`review-c.md`），按 `fix-brief-3.md` 由 FE（C++、候选模式、结构化记录、游戏内验证，`fe-report.md`）、FF（Python 的确认机制、样本、文档，`ff-report.md`）修完。**第二、三轮的改动都还没有 commit**（`git status` 里 `core/`、`tests/`、`tools/`、`docs/`、`templates/` 的改动和新文件 `core/src/candidate.*`、`tests/plugins/probe_layout.cpp`、`layout_record.h`、`tools/candidate_check.py`、`tools/ddupdate/confirm.py`、`records.py`、`docs/11-candidate-scenario.md`、`docs/u1/` 下的审核和报告）。下一步是第四轮对抗审核（审核 D），然后是用户验收。
  - 交付：布局清单 `core/src/game/layout.inc`（285 项：RUNTIME 92、NONE 172、OFFLINE 21；117 条依据、50 个组、64 个结构 168 个字段、17 个位置型项、22 个 `DD_ATTEST`、5 个 `DD_FUNC`）和 `signatures.inc`（62 条），C++ 全部从清单取常量；`tools/dd_update.py` 的 `verify`、`baseline`、`repair`、`accept`、`audit`、`blind`、`selftest`（模块在 `tools/ddupdate/`，基线在 `tools/baseline/`，accept 的确认记录在 `tools/baseline/confirm/`）；DDCore 的运行时核对、按依赖表和按组停用、候选模式（`core/src/game/layout_check.cpp`、`core/src/candidate.*`）；结构化核对记录的检查工具 `tools/candidate_check.py`；C++/Python 对照（`tests/layout_compare`、`tools/ddupdate/cpp_compare.py`，含组级结论）；插件作者用的 `--sigs`（`templates/native/README.md`）。
  - 审核 A 之后改的规则（ADR 0035）：依据位置「没法对照」又没有佐证时记为无法确认（B1）；accept 只放行运行时自己会发现的失效，NONE 项、同组升级的项、无法确认的项要逐项确认并留记录（B2、S4）；对照测试只把纯静态检查算作 Python 独有（S5）；GLOBAL_ANY 比较候选数和每个命中函数（S6）；变异样本带上新字段完整的代码（S7）。FA：装 hook、改虚表槽、调用游戏函数都算「写」（S1），HOOK 入口检查进了运行时，原型和宽度项进了清单（S3），靠邻居偏移区分的依据收紧了。
  - 审核 B 之后改的规则（ADR 0035、0036）：位置核对不再有 skip，基线带虚表快照，由虚表槽读出的值变了时要整张虚表没有平移才当作字段变化（阻断 1）；同一结构里字段不能重叠，**组也是运行时的单位：一组里有一个成员运行时不成立，整组按不成立处理、停用全组依赖的能力**，verify 给出同样的组级结论（阻断 2）；依据模式的结尾要有锚（阻断 3）；只有已知版本的基线能当参照（应修 1）；只有位置型依据的项和依据模式重新生成也纳入同组升级（应修 5）。
  - 审核 C 之后改的规则（ADR 0035、0036）：
    - **候选版本**（FE 做运行时一侧，FF 做工具一侧）：`repair --apply --label <版本名>` 写候选记录 `DD_CANDIDATE_BUILD`；重新构建以后，测试目录里 `rig.py run --candidate` 按候选版本运行（三个条件：环境变量等于 exe 的 SHA1、exe 在测试目录里、构建里有候选记录），照已知版本运行，DDCore、`test_events`、`probe_layout` 对没有静态依据的项写结构化核对记录 `LAYOUT-RECORD`；
    - **确认机制重写**（阻断 1）：去掉关键词子串匹配。核实方式只有三种：候选运行的结构化记录（运行标识、SHA1、清单哈希、项名、值都对上，结论是通过，不是弱检查）、反汇编复核（只认清单把这一项关联到的函数，指令边界按从函数入口的线性反汇编，按类型核对值，原型和表不能用）、人工声明（只限 `DD_ATTEST` 标了的项，要写理由，单独列出）。batch 里每一项都要有自己的记录；
    - **accept 是用户的步骤**：写之前在终端里问一次、答 `yes` 才写，主清单不能 `--yes`，确认记录写 git 身份和是否交互确认；候选记录原地换成 `DD_KNOWN_BUILD`，清单哈希随之变，记录存确认时和接受后的哈希、逐行改动，`dd_update.py audit` 事后复查；
    - `EffectApplyResultSize` 退回 NONE，DDCore 用 0x100 字节的缓冲加哨兵调 `ApplyEffect`，越界就停用 `effect_apply`（阻断 2，FE）；Listener 组按结构拆成 6 个组，`EventTime`、Query 表项变了只停对应的桥（应修 1，FE）；组规则在未知版本上的路径、`Resolve` 扣下组不成立的特征码有了测试（应修 2、3，FE）；重叠检查的「超出大小项」、layoutfix 的虚表平移守卫、确认的指令边界有了测试，宽度登记补了数组、内嵌子对象和 32 个负载结构（应修 3、备注 1，FF）。
  - 证据：FE 见 `docs/u1/fe-report.md` 第 8 节（全部目标构建 0 警告，`dd_core_tests` 1819 项、`dd_lua_tests` 1291 项失败 0，对照 28 个 exe 一致，候选运行 `u1fe-candidate` 的 20 条记录、主菜单 18 项通过）；FF 见 `docs/u1/ff-report.md`（selftest 全部通过、审核 C 两个阻断的重放都挡住、FE 的候选日志正向确认菜单层面的 18 项、手册在副本里走通）。
  - **测试目录**：部署的是 `scenario4`，`dbghelp.dll` 是 `09ffb796…`（FE 重新构建过加载器），真实安装未被改动（`rig.py status`）。几样要注意：
    - **里面的 DDCore 是旧构建**：FE 最后一处 C++ 改动（`buff_remove` 的停用）之前构建的，清单哈希是 FE 的 `0dddc186…`；FF 之后改了 `layout.inc`（宽度登记、`DD_FUNC`、`DD_ATTEST`，C++ 展开成空），现在的清单哈希不同。下一次候选运行前要重新构建、`rig.py deploy candidate`，FE 的 `u1fe-candidate` 记录只对 FE 那一版清单有效（FF 的走查在清单副本里用它，见 `ff-report.md`）。
    - 不是 U1 放的两样，都没动：`mods/DD Mod Lib/SpineFix.dll`（11-21 16:08）和 `DDModLoader/cfg/SpineFix.cfg`，它在 `2585E0` 装一个 hook，和布局核对无关；`mods/DDShield/`（11-24 03:20，和真实安装里 11-24 03:22 更新的 `DDShield.dll` 相同）。`DDShield` 本来在 `rig.py` 的 `UNINSTALLED_MODS` 里，`rig.py refresh` 会把它从测试目录删掉。它改 `BuffRuleActive` 里 `479F49` 的指令，那正是 `InstRuleHash` 的依据；它和 DDCore 的核对是竞争关系，取决于先后（审核 C 备注 8：加载器在自己的线程里 `Sleep(1500)` 之后加载旧式 DLL，DDCore 在主线程的 `CreateAppSystems` detour 里启动，两边没有同步），DDCore 先核对时看不到这个补丁，后核对时 `InstRuleHash` 不成立、Buff::Instance 整组停用（`build/rig_logs/u1fd-selfcheck` 就是这样）。FD、FE 跑自检时都用测试目录的 `DDModLoader.cfg` 临时禁用它，跑完删掉了这个 cfg。**请确认这两样是谁放的、要不要留**；留着 DDShield 时测试目录的自检不能当作「已知版本全部通过」的证据。
- **U1 需要用户决定的事**（ADR 0035「确认新版本」「确认机制」、ADR 0036「考虑过的方案」）：
  1. **未知版本的停用范围**。A（现在）：写能力在依赖的布局项不能运行时核对时停用，只读能力警告；装内联 hook、改虚表槽、调用游戏函数都算写。代价（FE 这一轮的未知版本自检，`build/rig_logs/u1fe-unknown`，这次运行导出的 `topics.json`）：停用 10 个能力，**主题表 150 个里只剩 4 个可用**（`app.tick`、`app.state`、`campaign.load`、`campaign.unload`）。**这已经接近方案 C**（未知版本 DDCore 整体停用）。B：未知版本只停「不成立」「没法求值」的，那 193 项（NONE 172、OFFLINE 21）任何一项变了都会按旧偏移写游戏内存、按旧原型调用游戏函数。候选模式不改这个取舍：它只在测试目录里、带开关时生效。定了之后把 `docs/README.md` ADR 表里 0036 的「草稿」去掉。
  2. **组规则的代价**（ADR 0036「组规则」）：一项不成立停的范围扩大到整组的依赖表。Listener 组拆开以后，必需项和可选项还在同一个组里的只有 `ListenerObj`（可选的是 RTTI 和伪造虚表的 NONE 项，它们不会让组不成立）。只有位置型依据的 17 项每次同组有变化都要确认。**`GameTextCap`**（FE 报告第 1 节、审核 C 备注 2）：它是 Effect、技能也用的公共宽度项，在 Buff::Instance 组里，Instance 组不成立时 `combat.effect_get`、`combat.skill` 跟着停；拆成 Instance 专用的宽度项要加一个 NONE 项、改 C++ 的读写、清单哈希变（候选记录作废，要重跑候选运行）。方向安全，要不要拆由用户定。
  3. **accept 的确认负担和人工声明的范围**：每次 accept 都要确认全部 NONE 项（172 个）加上同组升级、位置型和依据位置无法确认的项（往返样本 `struct_shift` 是 183 项）。主菜单能确认 18 项，其余要用户玩一遍候选场景（[11-candidate-scenario.md](11-candidate-scenario.md)），再加反汇编复核和人工声明。**`DD_ATTEST` 现在标的 22 项是 FF 的提案**（`ff-report.md` 的人工声明候选表：3 个只有弱检查的 hook 原型、`BuiltinStatus`、`EffectTargets`、`EffectBlockMax`、`EffectReadSize`、`QyTownGoldInterestBuff_interest`、14 个只读的指针负载字段），**审定之前不当作已批准**；不同意的删掉 `layout.inc` 末尾对应的一行（删了以后那一项要靠反汇编复核或补检查，否则 accept 接受不了）。
  4. **候选场景交给用户之前，先做一轮场景就绪审核**（FE 报告第 12 节）：看 `docs/11-candidate-scenario.md` 的步骤能不能触发覆盖表写的项、存档要求是不是够。城镇、地牢、战斗里的检查只用模拟日志验证过，第一次真实运行很可能像 `u1fe-candidate-pre1` 那样先暴露检查本身的问题。
  5. **accept 是用户的步骤**：主清单的 accept 要用户在 guest 的终端里运行、输入 `yes`（代理只在副本里跑）。工具分辨不了往标准输入里灌的 `yes`，确认记录的 `stdin_is_terminal` 只是旁证（Git Bash 的 mintty 下原生 Python 看到的是管道，这一项为假）。用户要更硬的约束（例如要求终端）时改 `repair.cmd_accept`。
  6. **「依据位置无法确认的项可以确认后放行」是主线的决定，用户可以推翻**：第一轮修复简报定的是「拒绝」，FB 改成可以确认，第二轮修复简报改定为维持、但收紧确认。现在这类项只能用它自己的依据所在函数里的反汇编复核确认，并写出核实到的值。推翻时改 `repair.accept_gate` 的 `unconfirmed` 一支和 ADR 0035。
  7. ADR 0036 原有的几项：
     - **A 的两个例外**：`core` 不因「只能离线核对、没有静态依据」停用（否则 DDCore 每帧 hook 的原型 `ProtoUpdateStateInternal` 会让未知版本上 DDCore 整体停用，等于 C）；`loader` 由加载器自己核对，DDCore 不管。代价：未知版本上这两个 hook 的原型变了时照样装。
     - `ListenerFunction`（必需）的依据锚在可选特征码 `MonsterBlockReturn` 上，那条特征码失效时 DDCore 整体停用（FE 拆出 `QueryClassNameStride` 以后只剩这一条）。
     - `StdFunctionSize`、`StdFuncImplVtableSlots` 的依据是按 MSVC `std::function` 的结构推出来的，仍是 RUNTIME；FE 给它们加了余量和陷阱槽，被碰到时停用对应能力、写不通过的记录（这种记录出现在候选运行里时 accept 拒绝）。`EffectApplyResultSize` 已经退回 NONE。
     - 行为变化：`RaidCurrent` 缺失时，除了 `.pre` 主题，Query 写回和 combat 写操作也停（依赖表对 `pvp` 的定义）。
     - 测试开关 `DD_LAYOUT_ASSUME_UNKNOWN`（让已知版本按未知版本处理，只会更严；候选模式的演示也靠它）是否留在发布版里。
  8. **测试目录里多出来的 `SpineFix.dll`、`SpineFix.cfg` 和 `mods/DDShield/`**：见上面「测试目录」。
  - 审核 A 备注 7、审核 B 备注 4 指出这里原来写的样本后果和停用开关的实际结果不符。按 FD 时的实现（`dd_layout_compare` 的已知版本开关，`build/u1fd/compare_pre/`，含组规则）：`hook_entry` 停 `combat.buff_add`、`buff_remove` 和 `stress.*`、`damage.*`、`heal.*`、`damage.final`、`buff.remove`；`evidence_misbind` 停 `combat.effect_get` 和 `effect.*`；`vslot` 停 `game.actor`、`game.actor_info`、combat 的 `buff_read`、`buff_add`、`buff_remove`、`skill` 和 `damage.*`、`heal.*`、`effect.*`、`damage.final`、`stress.*`、`buff.*`；`inst_swap_amt_dur`（字段换序）停 combat 的 buff 读写、定义、规则、`effect_get`、`effect_apply`、`skill` 和 `buff.*`；`result_ptr8` 停 `combat.effect_apply`。FE 拆开 Listener 组以后，`relocate_sched`、`query_entry_grow` 只停 `events.query`，`event_time_shift` 只停 `events.native`。静默误绑定（`decoy`）运行时仍然不查，依据误绑定到邻居字段、诱饵函数、相邻同形状字段换序是运行时的局限（ADR 0036）。
- P0–P4 都已通过用户验收。P4（Effect 与 Buff）在 2026-11-15 按 [10-p4-scenario.md](10-p4-scenario.md) 验收，四轮对抗审核，修复 F1–F7：
  - 第一次运行（必做部分和第二段，日志在 guest 的 `DD.ModLoader/build/rig_logs/scenario4`、`rig_logs/combat`）：检查脚本 46 项，通过 36，失败 0，必需项没有触发 2。`shield.natural` 是归因问题：游戏在技能演出时才施加 Smite 的 `shield_self_gain_5`，晚于 `skill.post`，F6 让 shield_lite 按执行者记最近一次技能，同一份日志重判通过。`persist.battle` 是那次没做战斗中读档。
  - 补跑一段（构建含 F6、F7，日志在 `rig_logs/scenario4-battle`）：战斗中存档读档后载体 9 条（英雄 6、怪物 3）的状态、guid 和标签一致，`persist.battle` 通过；`shield.natural` 通过，护盾 237 次变化逐行重放都和 DDShield 一致，读档后英雄和怪物的护盾从载体恢复（`shield.persist`）；退出存档时只丢弃状态、不调用 `on_remove`（F7）。检查脚本报的 2 项失败是 `p4c_persist` 对两条旧载体（guid 221、222）的误报：上一次运行 `tamper-persist` 造成的不一致读档按设计丢弃了状态，空状态的载体留在英雄身上，回城时游戏照样删掉它们，原因 `town_visit`，`remove.match` 通过。主线随后改了 `tests/lua/scenario/p4c_persist/lua/main.lua`，这种载体只记信息（`town_visit.stale`），离线测试 1291 项和检查脚本自测通过，游戏里没有再跑。
  - 用户目测：有护盾时圣骑士头顶 tray 里多出载体 buff 的图标，护盾全部挡下时弹 Blocked；没有护盾条，护盾数值看不出来。
  - 可选部分只做了 C（随补跑那段）；A、B、D、E 和加载线程上的延迟 `buff.*` 见「仍未验证」。
- 下一步：U1 的第四轮对抗审核（审核 D，审核重点见 [04-roadmap.md](04-roadmap.md) 的 U1，重点看候选模式和重写的确认机制）、候选场景的就绪审核和用户跑候选场景、用户对上面几项的决定和用户验收，然后是 P5（回合外系统）。
- P4 的阶段工作文件（简报、进度、审核报告、整理记录）在验收后删除，备份在 guest 的 `DD.ModLoader/build/p4_worklog/`，不被 git 跟踪。代码和测试里的审核编号、简报的设计编号（D1–D12）查 [history/p4-review-findings.md](history/p4-review-findings.md)。
- 测试目录部署的是 `scenario4` 方案（U1 修复 FE 在 11-25 用当时的构建重新部署过），`dbghelp.dll` 是 `09ffb796`，真实安装未被改动（`rig.py status`）；里面的 DDCore 是旧构建，见上面「测试目录」。
- U1 第二、三轮修复（FC、FD、FE、FF）的改动还没有 commit，用户要求时才提交，commit 信息只写主题和正文，不加 Claude 署名。

## 接手 P5

1. 读 [04-roadmap.md](04-roadmap.md) 的 P5（含 P4 留下的几项）、[03-lua-system.md](03-lua-system.md) 的「需求四：回合外系统」、ADR 0024、0025、0031、0034，以及 [06-workflow.md](06-workflow.md) 的流程和简报要求。
2. 开工前先做逆向准备：各系统的单例和字段（`knowledge/dd1/campaign.md` 的「系统对象」只有类名），名册、庄园、库存的写入函数和它们会触发哪些存档写入，结论写进 `campaign.md`，能用探针核实的先核实。P4 就是这样准备的：静态分析（P4-0A、0B）、探针插件、用户跑一次探针场景、按日志逐项判定再改知识库（P4-0C、0D）。
3. 按 06 写实现简报，工程量大时拆成小阶段；派 Opus 实现，再派另一个 Opus 对抗审核。

可以直接用的东西：

- 写操作的时机和队列（[ADR 0025](adr/0025-combat-write-timing.md)）：P5 的写操作照同样的规则，安全点立即执行、事件回调里排队。
- `game` 服务的只读枚举（`party_heroes`、`battle_monsters`、`battle_state`），`dd.raid` 在它上面扩展（[ADR 0034](adr/0034-party-monster-enumeration.md)）。
- `persist` 服务和 `campaign.save`（[ADR 0031](adr/0031-persist-sidecar-content-hash.md)）：DDCore 按（设备，文件名）记每个存档文件的读写哈希，可以用来确认某个操作写了哪些存档文件；P5 改名册、庄园之后，旁路和存档照样对得上。
- 离线测试的假宿主（`tests/unit/lua_tests.cpp`，有假的 combat、persist、game 服务和场景预演），场景测试 Mod 和检查脚本的写法（`tests/lua/scenario/p4*`、`tools/p4_scenario_check.py`），探针插件 `tests/plugins/probe_p4.cpp`（用法写在它开头）和分析脚本 `tools/p4_probe_report.py`。

## 仍未验证

| 项目 | 现状 |
| --- | --- |
| U1：真实的游戏更新 | 没有旧版本或新版本的 exe，流水线只在 Steam 版和离线版的互相盲定位、Steam 版副本上的变异样本上验证过；变异样本照真实的编译器输出改，做不到真实的地方写在 `tools/ddupdate/mutants.py` 和 U1d、FB 报告里（例如只改了清单依据涉及的函数、搬迁只能用 .text 末尾 0x110 字节的空隙、函数原地变长后后面的函数不再 16 字节对齐） |
| U1：同一性阈值和修复的区分力（审核 A 备注 8、10） | 相似度数据只来自同源的两个构建：最近冒充者有 3 条高于阈值 0.85（`BuffLibraryIndex` 0.941、`FreeU32Vector` 1.0、`VectorDtor64` 1.0），「同一函数跨版本」最低 0.929；盲定位「错误 0」只证明流程在两个几乎一样的版本之间走得通，不能证明在真实更新上的区分力。缺一个真实的旧版本或新版本 exe（ADR 0035「局限」） |
| U1：未知版本的停用 | 只在已知版本上用 `DD_LAYOUT_ASSUME_UNKNOWN=1` 模拟过（主菜单的主题表和日志）；combat 写操作被拒绝的路径只有单元测试和代码审阅，没在游戏里触发过（U1b） |
| U1：候选版本 | 只在已知版本上用 `DD_LAYOUT_ASSUME_UNKNOWN=1` 加候选开关演示过（`build/rig_logs/u1fe-candidate`，主菜单 20 条记录）；真正的未知 exe 走 `DD_CANDIDATE_BUILD` 的路只有单元测试和 FF 的往返（副本里 `--apply` 写候选记录、编译、编进 DDCore 的清单哈希和工具算的一致，记录是夹具）。城镇、地牢、战斗里的检查只用模拟日志验证过 |
| U1：确认机制的反汇编复核 | 只核对关联函数里有一条按类型带着值的指令，不核对它确实在读写这个字段（ADR 0035「局限」）；SIZE 项几乎没有能用的指令（`EffectApplyResultSize` 在 ApplyEffect 里一条都没有），实际上靠候选运行 |
| U1：组规则的运行时路径 | 单元测试（`TestGroups`、`TestPolicy`）和对照测试（28 个 exe 的组级结论、停用开关覆盖组里全部成员的依赖表）；游戏里只在测试目录有 `DDShield.dll` 时触发过一次（`build/rig_logs/u1fd-selfcheck`：`InstRuleHash` 不成立，Buff::Instance 组其余 24 项一起按不成立处理，combat 的 buff、规则能力和 `buff.*` 停用）。按组停用之后 combat 写操作被拒绝的路径没在游戏里触发过 |
| U1：手册的第 6–8 步 | 「游戏更新后」的手册在源码副本里用变异样本走过一遍（U1d 报告；FB 走了第 2、3、4、7 步，`build/u1fb/manual/`；FF 用 FE 的候选日志走了改过的第 4、7、9 步：`--apply` 写候选记录、候选检查、确认、accept、audit，`build/u1ff/walk/`），但变异样本不能运行，测试目录里的自检和候选运行只用真实的 exe 跑过，候选场景（第 8 步）还没有人玩过 |
| 加载线程上的延迟 `buff.*` | P4 的游戏内运行（探针、`test_combat` 场景、两次最终场景，含走廊和战斗中读档）里都没有出现，只有离线测试；静态上 `load_raid`、`load_town` 线程可能增删 |
| 战斗结算画面期间的 `dd.actor.in_battle()` | 读进战斗中的存档时为真（探针的 `batt=46`；补跑那段里 `p4c_persist`、`p4b_combat` 据此认出读进来的战斗）；结算画面期间的值没有日志 |
| `damage.final` 的免疫怪物、死门上的吸收 | 只有静态依据（`5FC3E0` 的免疫分支、英雄槽位 40/43），死门（可选部分 E）两次场景都没做；英雄和普通怪物的全部、部分吸收有运行证据 |
| effect 文本的预检 | 块长 1024、列表项的边界、零长度块只在离线测试和审核的独立复刻里验证过；游戏里只定义过短文本 |
| tray 里载体 Buff 的分组 | 用户看到了图标，归 buff 组还是 debuff 组没有分辨（数值 0，按 `4A9C80` 的正负判定） |
| `buff.remove` 的原因 | 两次最终场景出现过 `expired`、`plugin`、`predicate`、`refresh`、`reset`、`skill_instant`、`town_visit`（P4a 场景另有 `other`）；`trinket`、`burn_decay`、`by_guid`、`effect`、`item` 没出现过 |
| 新战役、读 backup、旁路真的落后、刚存档就退到桌面 | 只有静态依据和离线测试：新战役按名册和 `scripts\starting_save` 相同判断；读 backup 按路径前缀判断；`2624022` 谁置位、Steam `FileWrite` 是否原子都没查 |
| 读到上一代（`prev`）、地牢里的 raid 不一致、没有 Lua Mod 的存档、生命 ≤ 0 时护盾清零 | 最终场景的可选部分 D、B、A 和 `shield.zero`，两次都没做，只有离线测试和预演 |
| Lua 施加的 effect：`.on_miss false`、饰品类目标、会改战斗结构的 | `e:apply` 走游戏的 `ApplyEffect`；第一种以游戏为准，后两种没有证据（审核 A 的「无法确认」） |
| 阵亡、解雇英雄的句柄 | 最终场景里招募、解雇各两次（各自立刻写名册），没有专门核对解雇后的句柄；阵亡仍没有发生过 |
| 战斗序号的盲区 | 同 P3：一场战斗销毁和下一场创建落在同一帧、中间没有 actor 调用时会漏判，静态上不会发生（`phase_tracker.h`） |
| 大堆的 GC 停顿补偿 | 只有离线测试；嵌套入口里的紧急 GC 没有专门的用例 |
| 6 个伪造虚表的事件、Query 的游戏回调是否返回 `1`、PvP 判定、`ResourceManager`/`StorageManager` 后台线程是否碰 listener 列表、`3E06C2` 写 next=4、离线版 | 同 P3，没有新证据；离线版只验证了特征码（P4 新增的 32 条都唯一命中） |

## 已知限制

- 执行预算防住意外，不承诺挡住刻意构造的卡顿，完整清单在 03 的「沙箱和稳定性」（[ADR 0020](adr/0020-lua-budget-best-effort.md)）。P4 加了嵌套入口的隔离和补时间（[ADR 0025](adr/0025-combat-write-timing.md)）；`dd.fs.write` 每次同步刷盘，单次可能超出预算。
- 只有弱键的 Lua 表按强引用处理；`dd.import` 返回的对象是共享的；硬链接能让 `dd.fs` 读到 Mod 目录外的文件（只能本机创建）。
- 按存档的 Lua Mod 收不到 `campaign.unload`；恢复已保存的战斗、读档恢复的战斗不派发 `battle.start`，用 `dd.actor.in_battle()` 判断（[ADR 0034](adr/0034-party-monster-enumeration.md)）。
- `native.AwardAchievementEvent`、`query.TownGoldInterestBuffQuery` 不可用，游戏里没有对应的类型描述符。
- `battle.turn.*` 只在英雄回合触发，只读；跳过回合要走 `TurnResult=2` 的路径，需要实测。战斗最后一回合没有 `battle.round.end`，用 `battle.end`。`inventory.modified` 静态上没找到派发点。
- 插件的内联 hook 只能在主线程、且不在加载过程中修改，否则返回 `DD_HOOK_E_BAD_TIMING`。
- P4 的：
  - 运行时定义的 effect 不能被技能引用；buff 定义只开放 POD 字段；重新定义 effect 时列表字段追加；运行时定义没有个数上限（[ADR 0028](adr/0028-runtime-definitions.md)）。
  - 规则名全局唯一，游戏内置的 8 个状态名不能注册；加载线程上的判定一律交还原函数（[ADR 0029](adr/0029-rule-extension-entry-hook.md)）。
  - `skill.pre` 只读；技能自带的 effect 在技能演出时、晚于 `skill.post` 才施加，要把 effect 归到技能上得按执行者记最近一次技能（shield_lite 的做法，[ADR 0033](adr/0033-skill-pre-read-only.md)）。
  - `damage.final`：死门上部分吸收无效；别的插件在 `480400` 上排在 DDCore 前面时认不出怪物（[ADR 0030](adr/0030-damage-final-absorb.md)）。
  - 加载画面期间读接口返回「加载中」；`buff.remove` 的原因是按调用栈推断的（[ADR 0025](adr/0025-combat-write-timing.md)、[0026](adr/0026-buff-topics-on-container-ops.md)）。
  - 持久化：不一致时不收回已交出的 `dd.store`，也没有专门的通知；`battle_snapshots` 里没打完的战斗、备用名册上英雄的状态和标签不保存；取不到 SteamID 时整次运行按 `local`（[ADR 0031](adr/0031-persist-sidecar-content-hash.md)）。
  - 不在 P4 范围：自定义 tray 图标和提示文字、跨回城保留的「永久」脚本 Buff（[ADR 0027](adr/0027-script-buff-carrier.md)）。
  - 复刻 `shield_lite` 和 DDShield 的差异（没有护盾条，护盾数值只在日志里；上限来自配置表等）写在它的 README 里。
- 审核备注里没改的，影响都很小：同名 DLL 加载失败时的去重差异、跨线程注册时极窄的重复回调（P3）；DDCore 加载插件的重名检查区分大小写，只在 persist 声明处拦住；联机模式下 `effect_get` 只查普通 effect map（审核 A-N9）；`unavailable` 时旁路不归档（R2B 备注 4）；`campaign.save` 先于同一帧的延迟事件派发（R2B 备注 3）；`DoAdd` 加完无条件记标签，条目在加上时的刷新里就被删掉时留下一条等清理的标签。

## 遗留整理项

- U1：功能清单和 Mod 作者指南里的 U1 内容（布局核对和停用、`dd_update.py`、插件作者的 `--sigs`）推迟到 P7，和 P4 一样不改 Inno Setup 目录里的文件。
- U1：`docs/u1/` 的简报、报告、审核报告和修复简报在用户验收后删除（照 06 第 6 步，备份到 `build/u1_worklog/`）；guest 的 `build/u1a`–`u1d`、`build/u1main`、`build/u1review`、`build/u1review2`、`build/u1fa`、`build/u1fb`、`build/u1fc`、`build/u1fd`、`build/u1fe`、`build/u1ff`、`build/u1review3`、`build/repair`、`build/ddupdate-tmp` 是验证产物，`build/rig_logs/u1fa-*`、`u1fd-*`、`u1fe-*` 是自检和候选运行的日志（`u1fe-candidate` 是候选模式的样本，FF 的 selftest 用它，删之前先改 `selftest.step_confirm`），`build/ddupdate-cache/` 是函数索引的缓存（按 SHA1，删了会重建）。`tools/baseline/confirm/` 现在是空的（Steam 版、离线版是确认清单之前 accept 的），第一次真实更新 accept 时才有记录。
- U1：`DD.Plugins/docs/`（`ARCHITECTURE.md`、`DEV-TEST-DEPLOY.md`）和 `DD.Plugins/ScrollWheel` 的文档里还写着 `DD.ModLoader/tools/check_sigs.py`，薄封装仍可用，不在本项目范围，没改。
- U1：`tests/unit/layout_golden.cpp` 是 U1a 时的旧值快照，游戏更新改了值时要同步改（手册第 4 步）；以后可以随一次基线刷新整个删掉。
- P7：DDLua 的配置项（`DDLua.cfg`：预算、内存、`frame_budget_ms`、`teardown_budget_ms`、`log_max_mb`、`log_lines_per_sec`、`max_per_mod`、开发模式，P4 加的 `rule_budget_ms`、`combat_frame_ms`、`data_max_mb`、`data_max_files`、`store_max_kb`）写进 Mod 作者文档；双语功能清单和 Mod 作者指南（对 06 第 6 步的有意推迟，P4 同样没改 Inno Setup 目录里的文件）。
  - 功能清单要补的 P4 内容：`combat` 服务（buff 的读写和标签、运行时 buff 和 effect 定义、施加 effect、规则扩展、技能句柄）、`buff.add/remove/tick` 和 `damage.final` 主题、`persist` 服务和 `campaign.save`（存档旁路在 `DDModLoader\save\`）、`game` 服务的队伍和怪物枚举；Lua 的 `dd.buff`、`dd.effect`、脚本 Effect、脚本 Buff、`dd.buff.rule`、`dd.store`/`dd.store_status`、`dd.fs` 的写入（`DDModLoader\data\`）、`dd.actor.party/monsters/in_battle`；示例 `examples/lua/shield_lite`。
  - Mod 作者指南要写的：写操作的返回约定和 `done`、加载中读不到、运行时定义的限制、规则的数据层写法（`is_actor_status`/`actorStatus` + `rule_data.string`）、载体来源的三个标志、`dd.store` 的几种状态和不一致时的处理。
- P7 的 API 整理：按 Mod 的运行时定义个数上限（R2A-N5）、`damage.final` 改用槽位 50 的上下文认怪物（R2A-N1）、raid 二次核对不一致时给 Lua 的通知（审核 B 的 S1）、`dd.actor` 对旧 DDCore 的处理（R4 备注 7）、检查脚本用到的 DDCore 日志格式集中并加对照测试（R3 备注 5）。
- `docs/07-event-coverage.md` 是 P2 的 `test_events` 日志生成的，P4 的 `buff.*`、`damage.final`、`campaign.save` 还列在「后续阶段的主题」里，要用 `test_events` 重跑一次场景再生成。
- `core/src/hook/engine.cpp` 里串联第三方跳转的代码保留，有单元测试；`FF 25` 跳转槽超出 ±2GB 的回退分支没有用例。按 [ADR 0017](adr/0017-no-legacy-plugin-compat.md) 不再投入。
- P4 的探针：`tests/plugins/probe_p4.cpp`（rig 方案 `probe4`）和 `tools/p4_probe_report.py` 留作 P5 探针的参考，是否删掉由用户决定。`test_combat`（方案 `combat`）是场景第二段要用的，保留。
- guest 的 `DD.ModLoader/build/` 里留着 P1–P4 的验证产物，不被 git 跟踪，可以删。P4 的有 `p4_probe_fake*`、`p4a*`、`p4b_offline`、`p4c_rehearsal`（`dd_lua_tests P4c2` 会重新生成，检查脚本的 `--selftest` 要用）、`p4f3_*`、`f1*`、`f2*`、`f3`、`f4*`、`f5`、`f7_selftest.txt`、`final`、`main_*`、`review_a/b/c`、`review2_*`、`review3*`、`review4*`，以及 `rig_logs` 下 P4 的自检目录。P4 场景的日志在 `rig_logs/p4_scenario`（探针）、`p4a_combat`、`scenario4`、`combat`、`scenario4-battle`，是验收的证据，删之前确认不再需要；P3 场景的在 `rig_logs/scenario`、`rig_logs/lua`。阶段工作文件的备份在 `build/p3_worklog/`、`build/p4_worklog/`。
- 旧目录 `G:\Doc\GitHub\Darkest Dungeon DLL Mod Loader`、`G:\Doc\repo` 已退役，是否删除由用户决定。
- 环境：guest 访问 `github.com`、lua.org 经常失败，下载依赖时在 host 下载、同步到工作区并核对 sha256。在没有 `xmake.lua` 的子目录里运行 xmake 要带 `-P .`，否则会按默认配置重编主工程。
