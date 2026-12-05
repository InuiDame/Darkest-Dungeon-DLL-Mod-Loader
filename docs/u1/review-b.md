# U1 对抗审核报告 B（第二轮）

审核对象是 U1 的全部改动：清单、运行时核对、`tools/dd_update.py` 和 `tools/ddupdate/`、基线、对照测试、ADR 0035/0036、手册和接手说明，包括修复简报（FA、FB）之后的状态。审核期间用户在 11-21 把这些改动提交成了 `a6bb4da`，提交时间晚于审核开始。核对过文件的修改时间和 `layout.inc`、`layout_check.cpp` 的哈希，内容和审核开始时的工作区相同，所以 diff 的基准用 `git diff ea788bf HEAD`。

没有读 `docs/u1/` 下六份实现报告。结论都来自读代码和在 guest 上跑的命令。审核期间没有启动游戏，没有改源码和文档（本文件除外），没有 commit。脚本、变异 exe 和输出都在 guest 的 `DD.ModLoader/build/u1review2/`，各目录的用途见文末。

**结论**：阻断 3 项，应修 5 项，备注 14 条。

- 第一轮的 B1、B2、S1–S7 和备注 1–7 都处理了，重放和变体大部分挡住了。但 B1 在 accept 一侧和修复简报不一致，S4 的确认机制可以空洞地通过。
- 三项阻断都属于「错误修复」或「verify 误判通过」，换一种真实的更新形状就会出现：虚表里多一个同形状的 getter、两个字段换序、结果对象插入一个字段。这三种情况下 verify、repair 和运行时核对都没能拦住，accept 之后会按错误偏移写游戏内存或越界写栈缓冲。

## 第一轮发现的复核

| 编号 | 结论 | 证据 |
| --- | --- | --- |
| B1 | **部分修复** | 见下文 |
| B2 | 已修复 | 见下文 |
| S1 | 已修复 | 见下文 |
| S2 | 已修复 | 见下文 |
| S3 | 已修复 | 见下文 |
| S4 | **部分修复** | 见下文 |
| S5 | 已修复 | 见下文 |
| S6 | 已修复 | 见下文 |
| S7 | 已修复（点名的样本都做了），覆盖缺口见新发现 | 见下文 |
| 备注 1–7 | 1、2、3、4、6 已修复；5、7 部分修复 | 见下文 |
| 备注 8–10 | 按决定写进 ADR | 见下文 |

### B1：部分修复

verify 和 repair 一侧已修复：
- 当前清单上，审核 A 的 `inst44.exe`（`63903d…`）、FB 的 `inst44.exe`（`b53630…`）、`inst_remove44.exe` 的 verify 退出码都是 1。Inst* 的运行时依据不成立，依据位置一节是「对上 90、对不上 0、没法对照 0」。证据在 `accept/rA_inst44.*`、`fb_inst44.*`、`inst_remove44.*`。
- 两个薄封装的行为：`check_actor_layout.py`（`--only layout`）结论相同；`check_sigs.py` 退出码 0（特征码本身没问题），位置核对照样做了。
- repair 把挪动的 14 个字段全部修对。InstSubHash、InstAmount、InstSource、InstSourceData 报 MANU，删除样本里已经不存在的 InstSubHash 也报 MANU。
- 换回审核时的宽松依据（`accept/loose/`）以后，verify 退出码 2，那 4 项报 `UNKN`；repair 报 MANU，原因写进了 `report.txt`；预演 verify 也是 2。
- 故意改坏的实验：把 `mark_unconfirmed` 改成从不计入，selftest 的 gate 步骤报「宽松依据……应当报无法确认」（`brk_selftest/summary.txt`）。

还没修好的有两处：
- 修复简报的决定是「accept 在有这类项时拒绝」，实现改成了「带 `--confirm` 就放行」：`repair.py` 的 `accept_gate` 把 `unconfirmed` 放进 confirm，ADR 0035 第 59、63 行和手册第 4 步都写明可以这样放行。确认本身又可以是空洞的（新发现应修 2），所以「没法对照」最后只隔着一句随便写的 method。见新发现应修 3。
- 未知 exe 自己的基线绕过：显式 `--baseline` 指向它自己的基线、或者副本里只剩这一份基线时，位置核对和同一性检查会变成自己和自己比，repair 对 4 个错值判 ok。见新发现应修 1。

### B2：已修复

- `enum.exe` 带不带 `--allow-optional`，accept 都拒绝（退出码 2）。拒绝信息写明 `--allow-optional` 和 `--confirm` 都不管用，副本没被改动（`accept/enum.accept*.txt`）。
- `hook_entry.exe` 的失效全是运行时会发现的那类：不带 `--allow-optional` 时拒绝；带上以后还要求 `--confirm`。
- 改坏实验：让带离线检查失败的 RUNTIME 项也算「运行时会发现」，gate 步骤的 inst44 两种情况都报「没有按预期拒绝」（`brk_selftest`）。
- 遗留：accept 的最后一道关是确认清单，它的问题见新发现应修 2。

### S1：已修复

- `kDepInfo`（`layout_check.cpp:937-960`）和 ADR 0036 的词汇表逐条一致；`persist`、`game.actor_info`、`events.*` 都归为写。
- 调用游戏函数、装 hook、改虚表的点全部落在「写」的词下，或者落在标了 `hooked` 的主题下：combat 的 10 个函数指针、`ActorMaxStat`、persist 的 4 个 hook、语义 hook、虚表槽、buff hook。
- `ApplyTopicGate` 在全部内置主题注册之后、插件加载之前调用。
- 已知版本没有回归：
  - `build/u1review2/tree` 新编的 `dd_layout_compare` 在 Steam 版和离线版上，known 开关什么都不停，主题规则 0 条。
  - unknown 开关停 10 个能力、73 条主题规则，和游戏内日志 `u1fa-unknown` 一致。
  - 启动到每帧 hook 约 1.14 s（P4 时 1.04–1.10 s），布局核对约 72 ms。
- 单元测试：`dd_core_tests` 1272 项，失败 0。`TestPolicy` 里 `stress.post` 的断言改成停用，理由成立（它改虚表槽 36）。
- 测试覆盖有缺口，见备注 1。

### S2：已修复

- 新依据 `VtSlotStress`（锚点 `ActorStressInternal`，Hero、Monster 各一条 REL32）和 `VtSlotHeal` 的第 2 条依据，C++ 和 Python 的求值语义逐条一致。cpp_compare 跑 Steam、离线、`vslot`、`hook_entry` 四个 exe 全部一致（`runtime/compare.txt`）。
- 变体样本：
  - `vt_swap_36_37`：VtSlotStress 的两条依据都不成立，repair 修出 36→37（FIX中，对），`stress.*` 停用。
  - `vt_swap_50_51`：verify 报 3 条 BIND，repair 把槽号换回来，修对；`heal.*`、`damage.*` 停用。
  - `vt_insert_30`：5 个槽号都修对，治疗专用的那条依据起了作用（`mut/`）。

### S3：已修复

- 登记了：原型项 `Proto*`（37 个）、宽度项、`BuffEntryGuid`、`StdVectorFirst`、`ForgedListenerVtableSlots`、`Rtti*Size`，都是 NONE，依赖表齐全。
- 代码里用 `static_assert(layout::kArgs<...> == layout::kProto...)` 把原型项和实际的函数声明绑定。

### S4：部分修复

已经做到的：
- 44 个组，每个组都同时有触发成员和待升级成员。
- verify 报 GRP，repair 把同组的 NONE、OFFLINE 项升级成需要人工，accept 要求逐项确认，确认记录写进 `tools/baseline/confirm/`。
- 改坏实验：去掉「特征码模式和基线不同」这个触发条件，roundtrip 报「同组升级的项缺 ProtoBuffGroupAdd」。

还缺的：
- 只有位置型依据的 RUNTIME 项不在升级范围里（新发现阻断 2）。
- RUNTIME 项的依据模式被重新生成时不触发升级（备注 2）。
- 有漏组（备注 2）。
- 确认可以是空洞的，记录也不足以追溯（新发现应修 2）。

### S5：已修复

- 在副本 `accept/s5tree/` 里把 `layout_check.cpp:700` 改成 `if (false)`，用 `statelast_text.exe` 跑 cpp_compare，报「Python 失效、C++ 成立（section）」，退出码 1。
- 变体：去掉 C++ 的 HOOK 入口检查（`dlc_noentry.exe`）再跑 `hook_entry.exe`，报 2 处不一致，退出码 1（`accept/cmp_*.txt`）。

### S6：已修复

gate 的检查都按预期判误绑定：EventTypeCount 的命中函数代表换成别的模板族时报「都不像」（最高 0.107），基线候选数改成 2 时报候选数不同。

### S7：已修复

`inst44`、`inst_remove44`、`evidence_misbind`（带新字段的解析代码和新键名）、`twin_callers` 四个样本的形状和说明都看过：
- 都带上了新字段的复制、初始化和解析代码；
- 函数原地变长，后面的函数依次后移；
- 写明了做不到真实的地方。

修复简报点名的样本都做了。没覆盖到的真实形状见新发现阻断 1–3。

### 备注 1–7

- **已修复**：
  - 1：`signatures.inc:277-278` 的注释已改。
  - 2：Python 一侧也查 LOADER 的 GLOBAL，gate 测了。
  - 3：`evidence.read_value` 读不满宽度时返回 None。
  - 4：清单检查和 verify 都查 steal，C++ 有 `static_assert`。
  - 6：两个薄封装都做位置核对，和 `knowledge/README.md` 的描述一致。
- **备注 5，部分修复**：Effect 的字段改成按键名核对，`raid_battle_lea` 加了位置约束。`instance_copy_fields`、`hero_stress_slot` 仍然只查「出现过」，ADR 0035 的局限里写了。
- **备注 7，基本修复**：`08-handoff.md` 里 `hook_entry` 那一句写的是「停 `damage.*` 里可写的主题」。实际 `damage.pre`、`damage.post`、`damage.final` 三个都停了：前两个标了 `hooked`，`damage.final` 本身就缺失（`runtime/mut_hook_entry.json`）。

### 备注 8–10

照决定写进了 ADR 0035、0036 的「局限」。

## 新发现

### 阻断

#### 阻断 1：虚表槽里换成一个同形状的 getter 时，repair 把 HeroId、MonsterGuid 高可信度地修成错值，预演 verify 通过，accept 不再过问

**位置**
- `tools/ddupdate/layoutfix.py:241-259`（`assess_evidence`）：位置核对返回 `skip` 时按「对上」处理，值变了就记成「模式命中，值变了」，`confirmed=True`，可信度沿用锚点的「高」。
- `tools/ddupdate/position.py:126-135`：起点是虚表槽、范围是 ENTRY、槽里是没有 `.pdata` 的叶函数时，槽里函数的同一性给不出结论，直接返回 `skip`。
- `layout.inc:130、132`（HeroId、MonsterGuid：固定槽 5、ENTRY、`8B 81 ?? ?? ?? ?? C3`，各只有这一条依据）。
- 手册 `06-workflow.md:62`：「`FIX高` …… 可以直接接受」。

**问题**：按固定槽号取函数的依据，槽里换了函数时一定要报需要人工（ADR 0035「什么时候一定报需要人工」）。叶函数没存指纹，工具分不清「字段挪了」还是「槽里换了一个形状相同的函数」，却当成前者，给出高可信度的新值。

**触发条件**：Actor 基类在第 5 个虚函数之前加了一个虚函数，Hero 或 Monster 的覆盖是「取一个 int 字段」的叶函数（`mov eax,[rcx+X]; ret`，和 `GetId` 形状相同）。槽 5 及以后整体后移一槽。真值：HeroId 0x137C、MonsterGuid 0x1320 不变，`GetId` 挪到槽 6。

**证据**：`build/u1review2/self/mut_getter5.py`。两张虚表都在第 5 槽插入新函数，新函数放在 `.text` 的空隙里，原来的最后一槽去掉。
```
python -B DD.ModLoader/build/u1review2/self/mut_getter5.py DD.ModLoader/build/u1review2/self/getter5.exe
python -B DD.ModLoader/tools/dd_update.py verify …/getter5.exe        # 退出码 2：HeroId、MonsterGuid 0/1（值不对），VtSlot* 失效，VtSlotHeal[0] BIND
python -B DD.ModLoader/tools/dd_update.py repair --exe …/getter5.exe --out …/getter5_repair
  FIX高 HeroId       [OPT] 0x137c → 0x1380   依据 0：模式命中，值变了
  FIX高 MonsterGuid  [OPT] 0x1320 → 0x1324
  预演 verify 剩下的失效里没有这两项（HeroClass、ActorHp 等报 MANU）
```

**后果**：
- 照手册，FIX高 直接接受、`--apply`。HeroId、MonsterGuid 是 RUNTIME 项，不在确认清单里。
- accept 之后，运行时的依据在槽 5 读到 0x1380，判成立。
- 句柄按 `Read(hero + kHeroId) == id` 解析（`actors.cpp:122、157、210、223`）。用一个别的 int 字段当 id，句柄会解析到错的英雄，或者解析不到。`combat.buff_add` 这类按句柄的写操作会作用到别的英雄身上，写进存档。buff 主题的负载也带错的 id（`combat.cpp:648`）。

**同类**：固定槽号、ENTRY 范围、槽里是叶函数、只有一条依据的还有 HeroClass（槽 6）和 EventTime（`ListenerEntryVtable` 槽 1）。这两项没构造样本。

**修法**：
- 起点是虚表槽、同一性给不出结论（`skip`、`unknown`）的依据，值变了一律报需要人工，原因写明「槽里的函数可能换了」。
- 基线存叶函数的规范化字节，用它核对槽里的函数。
- 同一张虚表里有槽号类的项变了（VtSlot* 失效或值变了）时，这张表上所有按固定槽号取函数的依据都降为需要人工。
- selftest 加这个样本。

#### 阻断 2：两个字段换序时，verify 和运行时都把 InstAmount 判通过（值是错的），repair 把 InstDuration 修到同一个偏移，accept 照样放行

样本来自分支 2。

**位置**：
- `layout.inc:219`：InstAmount 唯一的依据是复制构造里按位置匹配的复制串。
- `layoutfix.py:255`。
- 清单检查没有「同一结构的 OFFSET 项不能重叠」这一条。这是审核 A 的 B1 修法第 3 条，没有做；`ddupdate` 里 grep「重叠」只有 hook 的那一处。
- 同组升级只升级 NONE、OFFLINE 项。

**触发条件**：`Buff::Instance` 的 amount（0x48）和 duration（0x4C）在源码里换了顺序，这是真实的字段重排。模拟出来的变化：
- 复制构造按偏移升序逐个复制 4 字节，字节完全不变；
- 构造函数的 qword 清零拆成两个 dword，duration 的 -1 写到 0x48；
- BuffDurationUpkeep 的访问跟着互换。

真值：InstAmount 0x4C，InstDuration 0x48。

**证据**：`build/u1review2/mut/gen.py` 里的 `inst_swap_amt_dur`。
```
verify：OK InstAmount = 0x48 运行时 1/1（错）；WARN InstDuration = 0x4c 运行时 0/2；依据位置 对上 100、对不上 0、没法对照 0；退出码 1
repair：FIX高 InstDuration 0x4c → 0x48；InstAmount 不动；预演 verify「OK（全部通过）（退出码 0）」
副本 mut/tree_swap：repair --apply → layout.inc 第 219、221 行都是 0x48；verify 退出码 0
accept --confirm（模板里 172 项都填 method="x"、evidence="DD.ModLoader/README.md"）→ 退出码 0，DD_KNOWN_BUILD、基线、确认记录都写了
```
同组升级只列了 InstStat、InstScalarSize、InstFlagSize、GameTextCap，InstAmount 不在确认清单里。

**后果**：已知版本上，`G_FillDefinition` 把 amount 和 duration 写到同一个偏移，插件定义的 buff 经 `buff_add` 复制到英雄身上，进存档。

**修法**：
- 清单检查和 verify 都加一条：同一组的 OFFSET 项按宽度项算出区间，区间不能重叠；repair 的结果重叠时报需要人工。
- 同组有 RUNTIME 项的值变了时，组里只有位置型依据（同一串复制里按位置匹配）的 RUNTIME 项也升级成需要人工。
- 写操作用到的字段各补一条绑定语义的依据，例如 amount 被 `movss` 读的地方、source 被拿去比较的地方。

#### 阻断 3：EffectApplyResultGuids 收紧之后，在它声称要防的形状上仍然误绑定，verify 退出码 0；accept 之后 `G_ApplyEffect` 的栈缓冲会被写越界

样本来自分支 2。

**位置**：
- `layout.inc:405`，模式是 `89 11 48 89 51 ?? 48 89 51 10 48 89 51 18`：开头锚住了，结尾没有。
- ADR 0036:57 和 `layout.inc:401` 的说法：前者称「带整段清零……插入、删除字段时依据不成立而不是误绑定」，后者在 NONE 项 `EffectApplyResultSize` 的说明里写「+8 起是 vector（EffectApplyResultGuids 有依据）」。
- `combat.cpp:205` 的 `res[kEffectApplyResultSize]`（0x20）。

**触发条件**：ApplyEffect 的结果对象在 +8 插入一个指针，清零多出一条 `mov [rcx+20h],rdx`。前四条照样唯一匹配，`??` 读到 0x08。真值：vector 在 0x10，对象大小 0x28。

**证据**：`mut/result_ptr8.*`。
- verify 结论「OK（全部通过）（退出码 0）」，`OK EffectApplyResultGuids = 0x8 运行时 1/1`；repair 退出码 0。
- C++（`result_ptr8.cpp.json`）：`status ok, captured 8`，known 开关什么都不停。
- 同组 `EffectApplyResult` 不触发升级，因为 Guids 的值「没变」。

**后果**：
- 未知版本上，运行时因为 NONE 项 `EffectApplyResultSize` 停用 `effect_apply`，是安全的。
- verify 退出码 0，手册会直接走到 accept。唯一的拦截是在确认清单里人工核对 `EffectApplyResultSize`，而它的说明正好在误导确认的人。
- accept 之后，游戏往 0x20 字节的栈缓冲里写 0x28 字节，`FreeU32Vector` 释放的是错位的字段，结果是崩溃或者栈数据被破坏。

**修法**：
- 模式锚上结尾：接下一条不是清零的指令；或者另加一条读这个 vector 的依据。
- 同时给对象大小补一条运行时依据，例如调用方给结果对象分配栈空间的那条指令。
- 改正 ADR 0036:57 和 `layout.inc:401` 的说法。
- selftest 加这个样本。

### 应修

#### 应修 1：未知 exe 自己的基线有退路，同一性和位置核对会变成自己和自己比

样本来自分支 1。

**位置**：
- `verify.py:122`：`usable = own or [b … != sha1] or baselines`。
- `verify.py:192`：`pick_baseline` 里也是 `… or baselines`。排除掉自己以后列表为空，就退回到全部基线，也就是只剩它自己那一份。
- `repair.py:209-210`：显式 `--baseline` 时直接用 `baselines[0]`，不做过滤。
- `dd_update.py:56、65`：`baseline` 命令遇到未知 exe 也照写，不带 `--out` 时写进 `tools/baseline/<sha1 前 12 位>.json`。

**证据**：宽松清单，加上 FB 的 inst44。
- 不带 `--baseline`：退出码 2，4 项 UNKN。
- `--baseline` 指向它自己的基线：退出码 1，「无法确认 0」（`accept/loose.verify_ownbl.txt`）。
- 副本里只留这一份基线：结论相同（`loose3`）。
- `repair --baseline <自己的>`：InstSubHash、InstAmount、InstSource、InstSourceData 判 ok，值 0x44/0x48/0x54/0x58，真值 0x48/0x4C/0x58/0x5C（`loose_repair_ownbl/report.json`）。
- 整个过程不打印任何警告。verify 文件头和 ADR 0035 写的是「未知版本放一份自己的基线进来不算」。

**触发条件**：
- 插件作者照 `templates/native` 的流程，更新后才生成基线，再拿它 verify；
- 或者更新后照 ADR 0035「改了清单要重新生成基线」，跑了不带参数的 `baseline`：默认 exe 在真实安装里，更新后已经是新版本。

如果主线认为这算「让验证失效」，可以升为阻断。

**修法**：
- 去掉 `or baselines` 这条退路；没有别的基线时判「没法核对」，退出码 2。
- repair 和 accept 的 `--baseline` 用同一个过滤。
- `baseline` 命令遇到未知 exe 又没给 `--out` 时拒绝。

#### 应修 2：确认清单可以空洞地通过，不绑定值和清单版本，记录不足以追溯

**位置**：
- `repair.py:813-836`（`check_confirm`）：只查 sha1、项齐全、method 非空、证据路径存在。路径按当前目录、`D:\workplace`、`DD.ModLoader` 三处找，`.` 也算存在。
- `repair.py:908-917`：确认记录就是用户的文件，加上 label、日期、`allow_optional`、项数。

**证据**（分支 1，`accept/t_hook*/`、`hook_*.json`、`hook.accept_valuechanged.txt`）：
- 172 项全部填 `method: "x"`、`evidence: "."`，`hook_entry.exe` 带 `--allow-optional --confirm` 就接受了（退出码 0）。
- 填好以后把副本里 NONE 项 InstStat 从 0x00 改成 0x04，同一份确认清单照样接受。
- 阻断 2 的样本也是这样接受的。
- 改坏实验：去掉证据路径必须存在的检查，selftest 不报（`brk_selftest`）。
- selftest 的往返本身就用同一句话、同一个文件填了 172 项（`selftest.py:321-323`）。

**问题**：
- ADR 0035:61 说确认记录「可以追溯是谁、按什么核实的」。记录里没有每项确认时的值、清单的哈希、verify 的摘要和确认人。
- 手册给的证据路径都在 `build/` 下，被 git 忽略，进不了仓库。
- 确认错了的项，事后无从发现。

**修法**：
- 模板写入每项的当前值（和依据模式），accept 时值变了就拒绝。
- 记录加上清单的 sha256、verify 的退出码和失效列表、确认人。
- evidence 必须是文件，记下它的 sha256，或者复制进仓库。
- 无法确认、同组升级的项单独列出来，要求写明核实到的值。

#### 应修 3：accept 允许经 `--confirm` 放行「依据位置无法确认」的项，偏离修复简报的决定

**位置**：
- `repair.py:768-769`（`accept_gate` 把 `unconfirmed` 放进 confirm）；
- ADR 0035:59、63；
- 手册 `06-workflow.md:69`：「唯一可以留下的是人工核实过的 `UNKN`……靠第 7 步的确认清单放行」。

**问题**：修复简报的 B1 决定是「accept 在有这类项时拒绝」。实现方在 ADR 里写了理由：人工改对以后，位置核对照样「没法对照」，流水线会卡死。所以改成了可以确认。这是改了主线的决定，没有回到主线确认。roadmap 和 08 也只把「accept 的人工确认」列为待用户决定，没说它覆盖 B1。

再加上应修 2，「无法确认」实际上只隔着一句 method。已经验证过的值（例如工具重新生成的依据在新 exe 上唯一命中、位置对上）和根本没人看过的值，在确认清单里是同一个待遇。

**修法**：
- 由主线决定是回到「拒绝」，还是接受「人工确认」。
- 如果接受，至少要求这类项写明核实到的值和依据（应修 2），并在 08 的「需要用户决定」里单列。
- 另一个出路：人工改好依据以后，用新的依据在新 exe 上生成一条「新基线里的位置」，作为佐证。

#### 应修 4：复制构造里同形状的相邻字段换序，任何依据都发现不了

样本来自分支 2，ADR 没写这个局限。

**位置**：InstSubHash、InstAmount、InstSource、InstSourceData、InstIdHash、InstTarget 的依据全部来自 BuffInstanceCopy 的复制串，而复制构造只按偏移复制，和字段的语义无关。

**证据**：source 和 sourcedata 换序时，exe 里所有有依据的函数字节都不变。这些函数是复制构造、构造函数、BuffRuleActive、Upkeep、Erase、GroupAdd。查过 BuffRuleActive、Upkeep、GroupAdd 里单独访问 0x54、0x58 的指令都是 0 条（`mut/gen.py` 的 swap 日志）。verify 和运行时都判通过。

**问题**：ADR 0036 的「局限」只写了插入、删除和诱饵，没写换序。阻断 2 是这个局限的一个特例：那里 duration 有语义依据，修复工具把它修到了 amount 的位置上。

**修法**：
- 写进 ADR 0036 的「局限」和 08 的「需要用户决定」。写操作用到的字段，换序以后已知版本上会写错。
- 给这几项补绑定语义的依据。
- 至少要有阻断 2 的重叠检查兜底。

#### 应修 5：同组升级不看 RUNTIME 项的依据模式被重新生成，也不覆盖只有位置型依据的 RUNTIME 项

样本来自分支 3，只读了代码，没构造样本。

**位置**：
- `verify.py:276-290`：RUNTIME 成员只在失效、或值和基线的 `items` 不同时才触发；特征码则多一条「模式和基线不同」（`:292`）。
- `repair.py:356-363`：`group_upgrade` 只认 `repaired` 且有新值的项。

**触发条件**：结构改动只打断了 FA 收紧的依据的界标，值没变。例如新字段落进 Instance 0x152 之后的尾部填充，复制构造多一对复制。这时 repair 重新生成模式，apply 之后 verify 通过、值和基线相同，同组的 OFFLINE 成员不会升级。Effect 组里有 OFFLINE 成员，会漏。

**修法**：基线存依据的模式，依据模式和基线不同也算触发；只有位置型依据的 RUNTIME 项同样升级（见阻断 2）。

### 备注

1. **S1 的主题侧归类没有单元测试**（分支 3）。
   - `TestPolicy` 调用 `TopicOff` 时 `writes` 是写死的，不经过真实主题的 `hooked` 标志。
   - 在副本（`runtime/mut_tree`）里把 `AddSemantic` 的 `hooked` 改成 false，`dd_core_tests` 没有任何一项失败；把 `kDepInfo` 的 `persist` 改成读，有 2 项失败。主题侧现在只有游戏内日志一份证据。
   - `test_main.cpp:3155` 的注释把 `stress.post` 写成「不装 hook 的只读主题」，实际它改虚表槽 36。
   - 建议加测试：建好 System、combat、persist 的主题后，断言语义主题、`buff.*`、`app.*`、`campaign.save` 都是 hooked。
2. **漏组**（分支 3，`runtime/groups.txt`）。
   - MonsterClass 结构有 RUNTIME 项 `MonsterClassCanBeDamagedDirectly`，同一个结构的 `MonsterClassSkills`（NONE）和 `ClassId`（OFFLINE，`game.actor_info` 依赖它）不在任何组里。
   - `layout.inc:955-958` 和 ADR 0035:14 说「不编组的项全部是 NONE」，实际 `ClassId`、`SkillEffects`、5 张枚举表是 OFFLINE，accept 时不要求确认它们。
3. **`02-architecture.md` 和实现不一致**（分支 3）。
   - `:133` 还写着「停用写能力和可写的主题」，没跟上 S1 的新归类。
   - `:132` 的耗时数字不准，也没提 HOOK 入口检查。
   - `:140`「不崩溃、不读写错位置」和 ADR 0036 的「局限」矛盾，阻断 1–3 也是反例。
4. **`08-handoff.md` 备注 7 的 `hook_entry` 一句偏轻**：实际是 `damage.*` 整条停用（见上）。
5. **`build/rig_logs/u1fa-selfcheck/topics.json` 不是那次运行的产物**：它是 15:51 未知版本模拟留下的，只有 4 个可用主题，容易被当成已知版本回归。FA 之后没有导出过已知版本的主题表。
6. **accept 不查标签重复**（`patch.py:80`，分支 1）：`--label steam` 不带 `--replace` 时会出现两个 `steam`，`steam.json` 被新基线覆盖。`accept --out` 时 `DD_KNOWN_BUILD` 写进副本，基线和确认记录却写到别处。
7. **`--confirm-template` 在有一律拒绝的项时也返回 0**（`repair.py:849-856`），只打印一行注意。
8. **手册第 4 步「要求退出码 0」和实际不一致**：有同组升级的 MANU 项时，`--apply` 的进程退出码是 1，apply 之后的 verify 是 0（`accept/hb/3_apply.txt`）。「唯一可以留下的是 UNKN」也漏了第 7 步允许的 `--allow-optional`。
9. **佐证依据不检查是否真的约束这一项的值**（`verify.py:229-251`）：`mul=0` 的 REL32、`read=NONE` 又不含值的依据也能当佐证。当前清单里没有被利用的例子。
10. **FA 收紧的 14 条依据会误报，方向是安全的**（分支 2）：
    - `inst_bool_ae`：新 bool 放进 0xAE 的填充，InstRemoveInactive、InstRemoveBattle 判失效，repair 报 MANU。
    - `copy_merge`：编译器把两个 int 的复制合并成一次 8 字节复制，8 项误报，repair 修对 2 项、其余 MANU。
    - `effect_shift_150`：EffectDotBurn 值没变也判失效，报 MANU。
    - 都没有唯一命中到别处。repair 重新生成的模式保住了原范围，但把字段自己的目的偏移写成了字面量（例如 `89 81 A8 00 00 00`），和原来 `??` 的约定不一致。
11. **HOOK 命中落在没有 `.pdata` 的位置时**：C++（`layout_check.cpp:584-592`）和 Python（`sigs.py:218-221`）都放行，两边一致，ADR 没点明这个缺口。
12. **selftest 不变式 1 的缺口**：`selftest.py:147-149` 对 repair 判 manual 的项不核对 verify 的结论是否等于真值。verify 误判通过、而 repair 因为同组升级报 manual 的 OFFLINE 项，抓不到。
13. **selftest 的样本缺阻断 1–3 那三种形状**：虚表槽里多一个同形状的 getter、字段换序、结果对象插入字段。
14. **工作区状态**：U1 的改动已被用户提交成 `a6bb4da` 并推到了 `origin/main`，提交信息是「update」。按 CLAUDE.md 的约定，commit 信息要写主题和正文，阶段文件（`docs/u1/`）也一起进了仓库。这条只是提醒，不算 U1 的问题。

## 无法确认的问题

- **真实更新下这些形状出现的概率**：虚表加同形状 getter、字段换序、结果对象加字段在真实更新里各有多常见，没有真实的新旧 exe，只能从代码推断后果，没有游戏内的证据。
- **两份新构建互相当参照**：更新后 Steam 版和离线版的两份新基线都进了 `tools/baseline` 时，`pick_baseline` 会不会选中兄弟构建、让位置核对失效，没有构造出来。缺同一份新代码的两个构建。
- **HeroClass、EventTime 是否也会被修成错值**：它们和阻断 1 同类，没构造样本。
- **R3 路径**（应修 5）：只读了代码，没构造样本。
- **测试目录里部署的 DDCore.dll 是哪次构建**：没有核对哈希，构建不是逐字节可复现的。游戏内证据的新鲜度按源码核对过，见下。

## 查过没有发现问题的范围

- **完整 selftest**：`dd_update.py selftest --out build/u1review2/selftest` 全部通过，退出码 0，约 37 分钟。
  - 盲定位两个方向错误都是 0。
  - 13 个样本断言全过。
  - 往返在副本里编译了 DDCore。
  - gate、对照都一致。
- **自测抓不抓得住改坏的实现**（`build/u1review2/brk/`，同时改坏 4 处，跑 `--only gate,roundtrip`）：
  - B1 回退：抓到。
  - B2 回退：抓到。
  - 同组升级去掉模式触发：抓到。
  - 证据路径不查：没抓到（见应修 2）。
  - 分支 1、3 的 C++ 改坏实验：去掉 .data 检查、去掉 HOOK 入口检查都被对照抓到；把 persist 归为读被单元测试抓到；hooked 改坏没被抓到（备注 1）。
- **游戏内证据的新鲜度**：`u1fa-selfcheck`（19:12）、`u1fa-unknown`（19:24）之后，C++ 能看到的改动只有注释和展开成空的 `DD_GROUP`。
  - 把 FA 19:21 往返副本的清单反向打上 struct_shift 补丁再比较，只差这两样；`layout_check.cpp` 只差注释，`layout.h` 只多一行 `#undef`（`runtime/fa_era/`）。
  - tree 新编的 `dd_layout_compare` 计数是特征码 62、依据 117、清单项 282，和日志一致。
  - 主 build 的 `dd_layout_compare` 和新编的在 Steam 版上逐项一致。
- **构建**：当前源码的副本 `xmake build -a` 全部目标通过（`build_tree.log`）。
- **HOOK 入口检查**：C++ `FunctionTable`/`CheckHookEntry` 和 `image.py`/`sigs.check_hook` 逐条一致，包括重复的 BeginAddress、链式和间接表项（32 层）、入口的判定。
  - 加载器的 `IsFunctionEntry` 结论相同，`kSteal_CreateAppSystems >= 5` 在编译期核对。
  - 变体 `hook_prologue`（ApplyHit 入口前插入一条 `mov [rsp+10h],rdx`）：两边都判失效，repair 修对。
- **新构造的变体**里 verify 没有误判通过、repair 没有修错的：`inst_int_4c`、`vt_swap_36_37`、`vt_swap_50_51`、`vt_insert_30`、`hook_prologue`、`inst_bool_ae`、`copy_merge`、`effect_shift_150`。所有变体的 cpp_compare 都一致（`mut/compare.txt`）。
- **accept 的其他路径**：
  - 拒绝时不改副本；
  - `--replace` 和标签的组合绕不过闸门；
  - 未知 exe 自己的基线和别的基线放在一起时会被排除；
  - sha1 不符、缺项都会拒绝。
- **文档**：
  - ADR 0036「后果」的数字（10 个能力、150 个主题里 146 个不可用、193 项、62.3 ms/10.1 ms）、词汇表、两个例外、A/B/C 的描述，和实现、日志一致。
  - `08-handoff.md` 的计数、`knowledge/README.md` 的「维护」、`04-roadmap.md` 的状态一致。
  - 手册的 verify → repair → `--apply` → `--confirm-template` → accept 在副本里实际走过（`accept/hb/`），行的含义和描述一致，差异见备注 8。

## 审核产物（guest `DD.ModLoader/build/u1review2/`）

- `tree/`：当前源码的副本和全部构建产物（`build_tree.log`）。
- `selftest/`、`selftest.txt`：完整 selftest。
- `brk/`、`brk_selftest/`：改坏 4 处实现的副本和它的 selftest。
- `self/`：阻断 1 的 `mut_getter5.py`、`getter5.exe`、verify 和 repair 的输出，以及 `vt_dump.py`。
- `mut/`：分支 2 的生成器 `gen.py`、各变异 exe 和真值、verify/repair/C++ 输出、`tree_swap/`（阻断 2 已 accept 的副本）。
- `accept/`：分支 1 的 B1/B2/S5 重放、宽松清单副本、自己基线的绕过、空洞确认、手册走查。
- `runtime/`：分支 3 的单元测试改坏实验、组脚本 `groups.py`、FA 时期清单的还原（`fa_era/`）、对照输出。
- `mut_snapshot/`：审核开始时 `build/u1d/mut/` 的副本。
