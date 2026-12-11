# U1 第四轮修复（续）FJ 报告

阶段工作文件，用户验收后删除。简报见 [fix-brief-5.md](fix-brief-5.md)（FJ 的部分和文末「FI 之后主线的决定」），FI 的报告见 [fi-report.md](fi-report.md)。FJ 负责 Python、样本和文档；改动叠在 HEAD `b0e1864`、第四轮（FG、FH）和 FI 的未提交改动上，没有 commit。

没有改 `layout.inc`、`signatures.inc`、C++、`rig.py`：清单哈希仍是 FI 的 `9db9f39c…`，基线 `steam.json` `5c2dcb3b…`、`nosteam.json` `683ceae1…` 没变，`tools/baseline/confirm/` 仍是空的。accept 只在副本里跑过，没有启动游戏。中间产物在 guest 的 `DD.ModLoader/build/u1fj/`。

## 1. 逐条处理

每条都先复核过。复核后不成立、因此不做的：没有。另外发现两处问题（第 1.7、1.8 节）：一处修了，后果交主线；另一处只记录，交主线和审核 E。

### 1.1 覆盖表接上 FI 的新检查（简报 FJ-1，FI 留给 FJ 的第 1 项）

- 复核：成立。改之前 `candidate_check --self-check` 报 15 个问题（14 处源码写的检查不在覆盖表、`EffectListBuffIds` 不在清单），`selftest --only confirm` 在 `EffectListBuffIds` 上抛 KeyError（`build/u1fj/cc_selfcheck_pre.txt`、`st_confirm_pre.txt`）。
- 修法（`tools/ddupdate/records.py`）：
  - 加 FI 第 4 节的检查，强度照 FI 的建议：`HitDataScalarSize/apply_hit_damage_arg`（battle，strong）、`ProtoStdFuncDoCall/do_call_payload_class`（menu，strong）、`ProtoStdFuncDoCall/predicate_arg_in_table`（town，strong）、`InstId/buff_library_id_hash`、`InstIdHash/buff_library_id_hash_field`、`InstSubType InstSubHash/buff_library_sub_hash`、`InstAmount InstRemoveInactive InstRemoveBattle InstSubType/buff_library_matches_data`（town，strong）、`InstTarget/buff_library_target_range`（town，weak）。
  - 去掉 `EffectListBuffIds/effect_buff_ids_count`；`NOT_CHECKABLE` 去掉 `EffectList*` 四项，`QyTownGoldInterestBuff_interest` 的说明改成「只读、清单允许人工声明」。
  - `InstScalarSize`、`InstFlagSize`、`GameTextCap` 改成 RUNTIME 以后，原来的 `buff_library_scalars`、`_flags`、`_keys`（GameTextCap）挪进 `RUNTIME_EXTRA`（不算确认，不通过时整个版本不接受）。
  - `WRITABLE` 去掉 `EffectList*`、`QyTownGoldInterestBuff_interest` 和三个改成 RUNTIME 的项，加 FI 复核出会影响写的 `ActorFloatSize`、`ActorIdSize`、`BattleIntSize`、`BuffGuidSize`（写明 DDCore 在哪里用）。
- 证据：
  - `candidate_check --self-check` 0 个问题，双向一致性检查 0 个问题（`build/u1fj/cc_selfcheck.txt`）。
  - 覆盖表 190 条（strong 52、medium 12、weak 126），另有 RUNTIME 附加检查 6 条，`candidate_check --coverage --markdown` 在 `build/u1fj/coverage.md`。
  - FI 的 `u1fi-candidate`：`candidate_check --scope menu` 退出码 0，要通过的 8 项全部通过（第 4.3 节）。

### 1.2 成批的人工声明（简报主线的决定、FJ-1）

- 修法（`tools/ddupdate/confirm.py`）：
  - 确认清单的 `batches` 认 `method: "attest"`：`items` 逐项写名字（不认通配，确认人要看到自己声明了哪些项），全部是 `DD_ATTEST` 的项，在同一个结构（`DD_STRUCT` 的字段、字段的宽度项、结构的大小项）或同一个 `DD_GROUP` 里，共用 `reason`（不能照抄任何一项清单的理由，至少 8 个字）。只有一项的 batch 照样可以（单位记成 `item:<项>`）。
  - 每一项照样逐项核对、逐项进确认记录：`attested` 每项记 `via`（来自哪份 batch）；确认记录另记 `attest_declarations`（逐项写的每项一条、成批的每份一条）。
  - accept 的输出逐项列人工声明的项和声明条数，每份 batch 写明单位和理由的开头；提示 yes 的那句也写声明条数（`repair.py`）。
  - 模板加 `attest_groups`：要人工声明的项按结构、组分好的建议（贪心：每次取盖住剩下的项最多的单位，一样多时结构优先）。
- 证据：
  - `step_confirm`：同一结构 6 项、同一组（Ugc）3 项通过；跨两个结构、通配、夹带没有 `DD_ATTEST` 的项、照抄理由、没写理由都被拒绝；声明条数的算法（`build/u1fj/st_confirm.txt`）。
  - 往返：73 项按 36 份成批声明 accept，确认记录 `attested` 73 项、`attest_declarations` 36，每项的 `via` 都是 `batches[n]`；另有 5 种成批声明的反例被拒绝（第 4.1 节）。
- 成批前后的条数见第 3 节。

### 1.3 `BuildNumberCall` 的位置核对收窄（简报「`BuildNumberCall` 的位置核对」）

- 修法（`tools/ddupdate/position.py`、`image.py`）：FH 加的「起点是 HIT/TARGET、不在 `.text`、基线里也没有函数时算对上」收窄成 `readonly_identity`：
  - 这条依据是特征码自己的同一性依据（`ev.item == ev.sig`，`read` 是 `NONE`，走到位置核对就是唯一命中、成立）；
  - 起点是 HIT/TARGET、ENTRY；
  - 起点不在 `.text`，在只读数据节里（`Image.in_readonly_data`：已初始化数据、可读、不可写、不可执行，`Image` 新记了每节的 `Characteristics`）；
  - 基线里这条依据当时也不在函数里（原来就有）。
- 证据（`step_confirm` 第 9 段）：
  - 真实的 `BuildNumberCall`（E7B840，`.rdata`）：agree；Steam 版 verify 里 `BuildNumberCall[0]` 是 agree，说明写着「起点是特征码自己的同一性依据解析到的只读数据」。
  - 反例全部是 unknown：起点在 `.text` 里但不在任何函数里（20E4）、在可写的 `.data`（108C000）、清单项的依据（`BuildNumberBufferSize` 换上同样的起点）、要读值的依据（read U32）。
  - `verify` Steam、离线版退出码 0；变异样本 `v_frame`（repaired）、`v_string`（误绑定）按原预期通过（`build/u1fj/st_mut.txt`）。

### 1.4 `EffectReadSize` 的反汇编复核（简报 FJ-1，FI 留给 FJ 的第 4 项）

- 复核：FI 去掉了它的 `DD_ATTEST`。它在 Effect 组里，关联函数有 `ParseEffectFile`。
- 结果：
  - Steam 版 `4F287A lea rcx, [rsi + 0x438]`（4F02D0 里）按 SIZE 的规则合格，`step_confirm` 用它作反汇编复核的正例；离线版的模板里同样找得到合格指令。
  - 近邻错值 0x430、0x434、0x43C、0x440、0x448 在关联函数里都没有合格指令，近邻错值规则（第 1.7 节）下它仍然区分得出。
  - 写成人工声明时被拒绝（「清单没有标 EffectReadSize 允许人工声明」）。
- 不需要改代码：`can.disasm` 本来就列着它。改的是自测（正例、人工声明换成 `EvHeroDeath_hero_id`）。

### 1.5 宽度核对（主线的决定：「宽度」反汇编核对）

- 复核：成立。Steam 版关联函数里同一个位移上既有 4 字节也有 8 字节的访问：
  - `ActorIdSize` 的 0x1320 有 `4A1210 mov rax, qword ptr [rcx+0x1320]`：这是 Hero 自己 +0x1320 的字段，`MonsterGuid` 在 Monster 的 +0x1320；
  - `ActorFloatSize` 的 0x10A8 有 `5FCC6E mov r14, qword ptr [rax+0x10a8]`；
  - `BattleIntSize` 的 0xA8 有 `5A542D mov rbx, qword ptr [rbx+0xa8]`。
  
  只要求「关联函数里有一条访问这个位移、操作数大小等于值的指令」时，把值换成 8 也能确认。所以宽度核对不能在关联函数里随便找。
- 修法（`confirm.py` 的 `width_fields`、`is_width_item`、`width_insns`、`check_width`）：
  - 宽度项是 SIZE、值是 1/2/4/8、`DD_FIELDS` 里有字段用它（单独一个名字）当宽度的项。它们不走「值是 0/1/4/8 不能反汇编复核」的限制，改按访问宽度核对。
  - 能引用的指令只有「用这个宽度登记的字段自己的运行时依据读偏移的那条指令」，条件：
    - 字段是 RUNTIME、不是位置型、在这个 exe 上依据成立；
    - 依据读的是这条指令的内存位移（`mul` 1，位移等于依据读到的值）；
    - 从指令开头到位移之前的字节（前缀、REX、操作码、ModRM）在模式里都不是通配。所以依据成立就说明游戏按这个操作数大小访问这个字段：`mov r32` 和 `mov r64`、`movss` 和 `movsd`、`inc dword` 的编码不同，宽度变了模式就不命中。
  - 指令的内存操作数大小要等于值。字段经 `DD_FIELDS` 和宽度项关联，不要求在同一个组里（`BuffGuidSize` 在 GroupEntry 组，用的是 Actor 组 `ActorNextGuid` 的依据）。
  - 模板的 `can.disasm` 直接列出能用的指令。
- 结果（Steam 版；离线版的模板同样都找得到）：

| 项 | 能用的依据指令 | 访问宽度 | 换成 2、8 |
| --- | --- | --- | --- |
| `ActorFloatSize` | `478190 movss xmm1, dword ptr [rcx+0x10a8]`（`ActorHp` 依据 0）、`4781B3 comiss xmm0, dword ptr [rcx+0x10a8]`（依据 1）、`48178A movss xmm1, dword ptr [rbx+0x12fc]`（`ActorStress`） | 4 | 不通过 |
| `ActorIdSize` | `4A1200 mov eax, dword ptr [rcx+0x137c]`（`HeroId`，槽 5 的 getter）、`5FAE60 mov eax, dword ptr [rcx+0x1320]`（`MonsterGuid`） | 4 | 不通过 |
| `BattleIntSize` | `5A4F48 inc dword ptr [rdi+0x4b6c]`（`BattleGuidCounter`，Raid+Battle+计数）、`5A6515 inc dword ptr [rbx+0xa8]`（`BattleRound`） | 4 | 不通过 |
| `BuffGuidSize` | `5CE3D3 mov r15d, dword ptr [rcx+0x478]`（`ActorNextGuid`，槽 13） | 4 | 不通过 |
| `EffectFlagSize`（另有人工声明） | `4C50DF movzx eax, byte ptr [r9+0x3e0]`（`EffectSwap`） | 1 | 换成 2、4、8 不通过 |
| `HitDataScalarSize`（另有 strong 的运行检查） | `5BA5F5 movss xmm2, dword ptr [rdi+8]`（`TargetDamage`） | 4 | 不通过 |

- 自测（`step_confirm`）：
  - 四项各一个正例；
  - 值换成 2、4、8 里别的宽度时，同一条指令不通过，而且依据指令里没有访问那个宽度的；
  - 引用依据以外的同位移访问时不通过：`4A1210 mov rax, qword ptr [rcx+0x1320]`（别的对象），`483725 movss xmm8, dword ptr [rbx+0x10a8]`（依据以外）；
  - 不是宽度项的 `EffectNameCap` 照旧按立即数核对。
  - 重放脚本另把全部宽度项的值换成邻近宽度，合格的指令都是 0 条（第 4.2 节）。
- 找不到合格指令、要交主线的：没有。`EffectScalarSize`、`SkillScalarSize` 也是宽度项，没有能用的依据指令（字段是 OFFLINE、位置型或 NONE），它们本来就有人工声明。
- 局限（写进 ADR 0035）：一个宽度项登记了几个字段时，只核对得到有运行时依据的字段。`BuffGuidSize` 的 `BuffEntryGuid` 是 NONE，它换了宽度看不到。

### 1.6 往返不再模拟（简报 FJ-2，FI 留给 FJ 的第 2、3 项）

- 样本（`mutants.py`）：
  - `INSTANCE_NONE` 只剩 `InstStat`，另立 `INST_DERIVED`（三个改成 RUNTIME 的项）；
  - `struct_shift` 的 `GameTextCap` 从 group 变成 optional，组结论加上它；
  - `inst44`、`inst_remove44` 的三项 optional、进组结论，repair 判 ok；
  - `inst_swap_amt_dur` 的 `InstScalarSize` 仍是 manual；
  - 去掉按 `EffectList` 过滤的条件。
  - `selftest --only mutants --samples struct_shift,inst44,inst_remove44,inst_swap_amt_dur,v_frame,v_string` 退出码 0（`build/u1fj/st_mut.txt`）。
- 自测里的旧断言：
  - `want_grouped`（往返）去掉三项；
  - `gate_fc` 的 `want6` 去掉三项，另断言它们不再同组升级；
  - SIZE 的 `[基址+大小]` 反例换成 `EffectNameCap`；
  - 小值反例换掉 `EffectListBuffIds`（动态挑一个值 4/8 的非宽度 NONE 项，现在是 `EntryHero`）。
- 往返（`struct_shift`）：
  - 去掉在副本里给没有方式的项加 `DD_ATTEST`、在进程里加模拟运行检查的两段。现在先断言模板里没有方式的项正好是交主线的 `PENDING_ATTEST`（只有 `EffectNameCap`，第 1.7 节），只给它在副本里加一行 `DD_ATTEST`。
  - 之后模板 176 项、没有方式的 0 项、退出码 0，填确认清单时没有填不了的项：
    - 夹具的候选运行记录（照覆盖表写，含 FI 的新检查）确认 57 项，位置型 `InstId`、`InstIdHash`、`InstAmount`、`InstSubType`、`InstSubHash`、`InstRemoveBattle`、`InstRemoveInactive` 都用的是 FI 的检查；
    - 反汇编复核 10 项：宽度核对 5 项，`InstTarget` 用 `BuffInstanceSave` 的 `mov eax, dword ptr [rdi+0xa8]`；
    - 原型检查 36 项；
    - 人工声明 73 项（36 份成批）。
  - accept 交互答 yes 后写记录；audit 按预期（第 4.1 节）。
  - 这里用的是夹具记录，不是游戏跑出来的：城镇、战斗里 FI 的新检查还没有真实记录。

### 1.7 近邻错值规则（新发现，修了；后果交主线）

- 问题：完整重放审核 D 的复现时（第 4.2 节），`ClassIdCap` 换成 0x48 仍能用反汇编复核确认（正确的 0x40 在关联函数里没有合格指令，0x48 有 3 条）。FH 把它当作 SIZE 立即数的余量留下了，但简报要求复现全部被拒绝或修好。`EffectNameCap` 也一样：0x40 有 40 条合格指令，0x38、0x44、0x48 也都有。按「能区分错值才算确认」，这两项的反汇编复核都不算数。
- 修法（`confirm.py` 的 `neighbor_values`、`imm_ambiguity`）：
  - 只管按立即数核对的 SIZE、COUNT、CONST、ENUM（SIZE 另认 `lea` 的位移），宽度项除外。
  - 在这一项能引用的函数里（同组升级时同样去掉依据所在函数和命中范围），把值换成 ±1、±2、±4、±8、两倍、一半，只要找得到合格的指令，反汇编复核就不算确认。
  - 模板不列 `disasm`，另写一行「不能反汇编复核」，说明是哪些近邻。
- 后果：Steam 版、离线版上 `EffectNameCap` 一种确认方式都没有了。另外 `ClassIdCap`、`EffectApplyResultSize`、三个 RTTI 大小也不能反汇编复核了，但它们各自另有人工声明或运行记录，不受影响。
  - `EffectNameCap` 只读（`events/system.cpp` 1119 行按它把名字复制进局部缓冲，交给 `effect.*` 负载）。按用户的决定 1，它可以走人工声明，但要改清单，FJ 不能改。
  - **交主线**：给它加 `DD_ATTEST`，或者放宽规则。往返现在在副本里模拟这一行（`selftest.PENDING_ATTEST`），主线决定以后删掉那个常量。
- 为什么不放宽：
  - 放宽就是承认「近邻错值也能确认」；
  - `ClassIdCap` 的 0x48 是审核 D 复现过的形状；
  - 近邻错值只有 0x50 有合格指令。任何不看近邻的规则都会接受 0x48。
- 证据：`step_confirm` 有两个反例：`EffectNameCap` 引用 `4C539C mov r8d, 0x40` 被拒绝，列出近邻 0x20、0x38、0x44、0x48；`ClassIdCap` 换成 0x48 时近邻 0x50 也有合格指令。重放第 4.2 节。

### 1.8 OFFSET 的反汇编复核也有近邻余量（新发现，没修，交主线和审核 E）

- 重放脚本另查了能反汇编复核的 OFFSET 项。近邻错值在关联函数里照样有合格访问的：
  - `HeroClassSkills`、`HeroClassMoveSkills` 换成 0xBE0；
  - `RttiTypeDescriptorName` 换成 0、4、0x18、0x20；
  - `UgcPath`、`UserServicesInstalled` 换成 0x10。
- 这些都不在审核 D 的复现里，而且这几项都另有强的运行检查。
- 试过把近邻规则用到 OFFSET（去掉同一结构里别的登记字段占着的近邻）：`RttiTypeDescriptorName` 的 0x4 和真值差 0xC、`HeroClassSkills` 差 0x18，都不在 ±8 的近邻里，挡不住；扩大近邻又会让位置型 `Inst*` 在 `struct_shift` 上的反汇编复核不可用（变异样本只改了清单依据涉及的函数，`BuffInstanceSave` 里还有旧偏移的访问）。所以退回，只对立即数用这条规则，写进 ADR 0035「局限」和 08。

### 1.9 主线已定、FJ 照着落实的几项

- `StorageDeviceNameCap` 和 5 个 `Ugc*` 的人工声明保留：理由照 FI 写的（护栏把后果限成「不可用、少加载」），人工声明表里标成「只读，护栏」。
- `EffectList*` 五项从清单删除：覆盖表、`NOT_CHECKABLE`、`WRITABLE`、样本、自测、文档都去掉了。
- `GameTextCap` 不拆：写进 08「U1 需要用户决定的事」第 2 项，作为主线的建议。
- `InstSource`、`InstSourceData` 补 `DD_FUNC` 不在这一轮做：写进 08 的遗留整理项。它们现在在 `struct_shift` 上靠依据所在函数以外的关联函数里的指令确认（往返的确认记录里分别是 `mov eax, dword ptr [rbx + 0x54]`、`mov dword ptr [rcx + 0x58], edi`）。

### 1.10 文档（简报 FJ-3，FI 留给 FJ 的第 6 项）

- ADR 0035：
  - 「证据的强度」：只读字段按用户的决定走人工声明；新增「护栏可以代替确认」的两种用法（`ProtoStdFuncDoCall`：护栏挡住后果，同时记区分得出的记录；`StorageDeviceNameCap`、`Ugc*`：护栏把项变成只读、不可用，再人工声明）。
  - 反汇编复核：宽度核对、近邻错值规则。
  - `attest` 的项数；batches 的 attest。
  - `BuildNumberCall` 的位置核对。
  - 「无法确认」那段改成位置型 `Inst*` 有了运行检查；自测一段；「局限」的 165 项和统计、人工声明 73 项。
  - 末尾日期行。
- 06：
  - 第 7 步：菜单范围 8 项；
  - 第 8 步：新检查的触发；
  - 第 9.1 步：模板的「不能反汇编复核」、`attest_groups`；
  - 第 9.2 步：宽度项、近邻规则、成批人工声明（例子）；
  - 第 9.3、9.4 步：输出和记录里的声明条数。
- 11：
  - 第 1、2、6 步写上 FI 新检查的触发；
  - 菜单 8 项；
  - 只有弱检查、不能用运行记录确认的两段按现状改；
  - 新增「U1 第四轮修复续加的检查」覆盖表。
- 03：`TownGoldInterestBuffQuery` 的 `interest` 只读；超出 int32 的例子换成 `CampingPointBuffQuery` 的 `points`。
- 07：`TownGoldInterestBuffQuery` 一行的备注写明 `interest` 只读；`tools/event_coverage.py` 的 `NOTES` 同步改，重新生成时会保留。
- 08：
  - 当前状态加续篇的段落、交付的清单数字（283 项等）、证据、测试目录；
  - 「U1 需要用户决定的事」第 2 项写主线对 `GameTextCap` 的建议，第 3 项合并成人工声明表的审定；
  - 「U1 要主线决定的事」换成现在的 3 条；
  - 「仍未验证」的候选版本、反汇编复核、手册三行；
  - 遗留整理项加 `InstSource`/`InstSourceData`，以及 `build/u1fi`、`u1fj`、`rig_logs/u1fi-*`。
  - 主线写的段落都保留，按实际结果改了数字。
- 04：U1 的进度和第五轮审核重点（续篇改动要看的几处）。

## 2. 交用户审定的人工声明表（`DD_ATTEST`，73 项）

- 理由原文在 `layout.inc` 末尾（原来的 16 项在「人工声明」一段，FI 加的 57 项在「只读字段」一段），每一项都写了交给哪个接口。
- 下表按成批的单位排（模板 `attest_groups` 给的分法，36 份）。
- 「会不会写」一列：
  - 只读：DDCore 只按这一项读出值交给脚本；
  - 只读，护栏：读错会让一项能力不可用或少加载，不会读写别的东西；
  - 影响写、影响调用：DDCore 的护栏用它，值错时护栏放过了不该放的输入。
- **审定之前不当作已批准**。不同意的删掉 `layout.inc` 末尾对应的一行（清单哈希会变，候选运行要重跑）。

| 份 | 项 | 会不会写游戏内存、调用游戏函数 | 交给（接口） | Steam 版模板里别的方式 |
| --- | --- | --- | --- | --- |
| 1 struct:EvMonsterDeathPayload | `EvMonsterDeath_attacker_id`、`_class_field_cc`、`_class_field_d0`、`_damage_type`、`_flag`、`_monster_guid`（6） | 只读 | 主题 `actor.death`、`native.MonsterDeathEvent` 的同名负载字段（`dd.on` 回调、`DDEventsService` 的 `get_*`） | — |
| 2 group:Ugc | `UgcIdNameCap`、`UgcIdSource`、`UgcIdSourceCap`、`UgcListKeyCap`、`UgcPathCap`（5） | 只读，护栏：容量错了读不出、列表不可用或按没找到处理；`UgcIdSource` 读错时对上不止一个按没找到（FI 加的护栏），只会少加载 | `game.mods`（`DDGameInfoService` 的 `mod_count`/`mod_at`：name、source、dir），DDLua 按它决定加载哪些 Mod 的 Lua 脚本 | disasm 列着，但关联函数里找不到合格指令 |
| 3 struct:SkillObj | `SkillFriendly`、`SkillLevel`、`SkillScalarSize`、`SkillType`（4） | 只读（`SkillLevel` 另用于在职业的技能表里按 id、等级找技能，找到的指针只用来读） | `combat.skill` 的 `skill_info`、`skill_from_pointer` | — |
| 4 struct:EvTorchModifiedPayload | `EvTorchModified_delta`、`_flag`、`_torch_after`、`_torch_before`（4） | 只读 | 主题 `raid.torch`、`native.TorchModifiedEvent` | — |
| 5 struct:EvQuirkAppliedPayload | `EvQuirkApplied_hero_id`、`_kind`、`_quirk`、`_quirk_cap`（4） | 只读（`_quirk_cap` 只是字符串的容量） | 主题 `hero.quirk`、`native.QuirkAppliedEvent` | — |
| 6 struct:EvHeartAttackPayload | `EvHeartAttack_flag0`、`_flag1`、`_flag2`、`_heart_attacks`（4） | 只读 | 主题 `actor.heartattack`、`native.HeartAttackEvent` | — |
| 7 struct:EvBuildingStateChangedPayload | `EvBuildingStateChanged_flag`、`_name`、`_name_cap`、`_value`（4） | 只读（`_name_cap` 只是字符串的容量） | 主题 `town.building`、`native.BuildingStateChangedEvent` | — |
| 8 struct:EvInventoryAddItemPayload | `EvInventoryAddItem_inventory`、`_item`（指针）、`_value`（3） | 只读（指针字段读出指针值，交给 Lua 时是 nil） | 主题 `inventory.add`、`native.InventoryAddItemEvent` | — |
| 9 struct:EvHeroReachedDeathsDoorPayload | `EvHeroReachedDeathsDoor_damage_type`、`_source_id`、`_source_type`（3） | 只读 | 主题 `actor.deathsdoor`、`native.HeroReachedDeathsDoorEvent` | — |
| 10 struct:QyLootDarknessBuffPayload | `QyLootDarknessBuff_arg`、`_light`（2） | 只读（`QueryDefs` 里不可写，写回不碰它们） | `query.LootDarknessBuffQuery` 的只读字段 | — |
| 11 struct:QyInventoryReplacementEffectIdPayload | `QyInventoryReplacementEffectId_arg`、`_item_id`（2） | 只读（同上） | `query.InventoryReplacementEffectIdQuery` 的只读字段 | — |
| 12 struct:QyInventoryExtraStackingLimitPayload | `QyInventoryExtraStackingLimit_arg`、`_item_id`（2） | 只读（同上） | `query.InventoryExtraStackingLimitQuery` 的只读字段 | — |
| 13 struct:EvInventoryPreMergePayload | `EvInventoryPreMerge_inventory`、`_other`（2，指针） | 只读 | 主题 `native.InventoryPreMergeEvent` 的指针字段 | — |
| 14 struct:EvInventoryPostMergePayload | `EvInventoryPostMerge_inventory`、`_other`（2，指针） | 只读 | 主题 `native.InventoryPostMergeEvent` 的指针字段 | — |
| 15 struct:EvHeroSkillUpgradedPayload | `EvHeroSkillUpgraded_hero_id`、`_skill_index`（2） | 只读 | 主题 `hero.skill`、`native.HeroSkillUpgradedEvent` | — |
| 16 struct:EvEstateCurrencyChangePayload | `EvEstateCurrencyChange_currency`、`_delta`（2） | 只读 | 主题 `estate.currency`、`native.EstateCurrencyChangeEvent` | — |
| 17 struct:EvActivityOpenedPayload | `EvActivityOpened_activity`（指针）、`_flag`（2） | 只读 | 主题 `town.activity`、`native.ActivityOpenedEvent` | — |
| 18 struct:EffectObj | `EffectFlagSize`、`EffectScalarSize`（2） | 只读（`EffectFlagSize` 另决定 `effect.*` 负载里报哪一方是实际的执行者、目标，只决定负载） | `combat.effect_get` 的 `DDEffectInfo`，`effect.*` 负载 | `EffectFlagSize`：disasm（宽度核对 `4C50DF movzx eax, byte ptr [r9+0x3e0]`） |
| 19 struct:StorageDevice | `StorageDeviceNameCap` | 只读，不交给脚本，护栏：设备名填满容量时按取不到设备名处理，persist 拒绝（FI 加的护栏），不会两个 profile 共用目录 | persist 按设备名选存储目录 | disasm 列着，但关联函数里找不到合格指令 |
| 20 struct:QyTownGoldInterestBuffPayload | `QyTownGoldInterestBuff_interest` | 只读（FI 改成不可写；游戏没有派发点，主题本来就不可用） | `query.TownGoldInterestBuffQuery` 的只读字段 | — |
| 21 struct:QyProvisionSupplyBuffPayload | `QyProvisionSupplyBuff_items_first`（指针） | 只读 | `query.ProvisionSupplyBuffQuery` | — |
| 22 struct:QyIsDisabledPayload | `QyIsDisabled_hero_id` | 只读（`QueryDefs` 里不可写） | `query.IsDisabledQuery` 的只读字段 | — |
| 23 struct:QyFindNonRosterHeroesPayload | `QyFindNonRosterHeroes_container`（指针） | 只读 | `query.FindNonRosterHeroesQuery` | — |
| 24 struct:QyCurioInteractionBuffPayload | `QyCurioInteractionBuff_curio`（指针） | 只读 | `query.CurioInteractionBuffQuery` | — |
| 25 struct:EvTownEventOnStartTownVisitPayload | `EvTownEventOnStartTownVisit_event`（指针） | 只读 | `native.TownEventOnStartTownVisitEvent` | — |
| 26 struct:EvRaidStartPayload | `EvRaidStart_raid`（指针） | 只读 | `native.RaidStartEvent` | — |
| 27 struct:EvRaidFinishResultsPayload | `EvRaidFinishResults_results`（指针） | 只读 | `native.RaidFinishResultsEvent` | — |
| 28 struct:EvPreOnStartTownVisitPayload | `EvPreOnStartTownVisit_flag` | 只读 | 主题 `town.enter`、`native.PreOnStartTownVisitEvent` | — |
| 29 struct:EvHeroRecruitedPayload | `EvHeroRecruited_hero_id` | 只读 | 主题 `hero.recruit` | — |
| 30 struct:EvHeroDismissedPayload | `EvHeroDismissed_hero_id` | 只读 | 主题 `hero.dismiss` | — |
| 31 struct:EvHeroDeathPayload | `EvHeroDeath_hero_id` | 只读 | 主题 `actor.death`、`native.HeroDeathEvent` | — |
| 32 struct:EvActivityFinishedPayload | `EvActivityFinished_activity_id` | 只读 | 主题 `town.activity.finish` | — |
| 33 struct:ActorClass | `ClassIdCap` | 只读（要在容量里以 0 结尾，读不出就留空） | `game.actor_info` 的 `class_id` | —（近邻错值规则以后不能反汇编复核） |
| 34 item:BuiltinStatus | `BuiltinStatus` | 影响写：`combat.rule` 注册规则时的护栏，表错时同名的内置状态判定会被插件接管、改变结算；DDCore 不按它写游戏内存 | `combat.rule`（`dd.buff.rule`） | — |
| 35 item:EffectBlockMax | `EffectBlockMax` | 影响调用：`effect_define` 调 `ParseEffectFile` 之前的护栏，值偏大时超长的块会让游戏被 CRT 终止 | `combat.effect_define`（`dd.effect.define`） | — |
| 36 item:EffectTargets | `EffectTargets` | 影响调用：同上，表错时游戏解析到认不出的 `.target` 会弹 assert | `combat.effect_define` | — |

另外，**交主线、还不在表里的 1 项**：`EffectNameCap`（只读，`effect.*` 负载按它复制名字，第 1.7 节）。主线加了 `DD_ATTEST` 以后，它和第 18 份（struct:EffectObj）合成一份。

原来的 16 项（FH 第 2 节的 17 项减 `EffectReadSize`）是：
- 三个护栏项（第 34–36 份）；
- 13 个指针字段：第 8、13、14、17、21、23–27 份里标「指针」的，`EvInventoryAddItem_*` 两个、`EvInventoryPreMerge_*`、`PostMerge_*` 各两个、`EvActivityOpened_activity`、`EvRaidFinishResults_results`、`EvRaidStart_raid`、`EvTownEventOnStartTownVisit_event`、`QyCurioInteractionBuff_curio`、`QyFindNonRosterHeroes_container`、`QyProvisionSupplyBuff_items_first`。

其余 57 项是 FI 加的。

## 3. 确认模板统计、成批声明前后的条数

### 3.1 Steam 版的确认模板统计

在副本里 `accept --tree <副本> --confirm-template`（`build/u1fj/tpl/`，脚本 `build/u1fj/scripts/tpl_stats.py`）。Steam 版、离线版结果相同，各 165 项要确认（FH 时 173 项：`EffectList*` 五项删了，三个 Instance 宽度项改成 RUNTIME）。

| 能用的方式 | FH（`93bd920a…`） | FJ，近邻错值规则之前 | FJ（现在） |
| --- | --- | --- | --- |
| 只有 run | 33 | 34 | 38 |
| run 或 disasm | 15 | 16 | 12 |
| 只有 disasm | 9 | 6 | 5 |
| 只有 proto | 36 | 36 | 36 |
| 只有 attest | 16 | 65 | 66 |
| attest 或 disasm | 1 | 8 | 7 |
| **一种都没有** | **63** | **0** | **1** |

- 「只有 disasm」的 5 项（四个宽度项、`EffectReadSize`）在 Steam 版、离线版的关联函数里都找得到合格指令。
- 「attest 或 disasm」的 7 项里只有 `EffectFlagSize` 找得到（宽度核对），其余 6 项（`StorageDeviceNameCap`、5 个 `Ugc*`）要人工声明。
- 「run 或 disasm」里有几项（`TargetHit`、`UgcPath` 等）在 Steam 版的关联函数里找不到合格指令，靠运行记录。
- **一种都没有的 1 项：`EffectNameCap`**，原因见第 1.7 节：
  - 它的反汇编复核区分不出近邻错值 0x38、0x44、0x48；
  - 覆盖表里只有弱检查（名字在 0x40 字节里以 0 结尾）；
  - 清单没有 `DD_ATTEST`。
  - 它只读，主线给它加 `DD_ATTEST` 以后就是 0。

### 3.2 每次 accept 要声明的条数

Steam 版每次 accept：
- 要人工声明的项是 72 项（只有 attest 的 66 项，加上 disasm 找不到指令的 6 项；`EffectFlagSize` 用宽度核对）。
- 主线给 `EffectNameCap` 加 `DD_ATTEST` 以后是 73 项。

| | 成批之前（每项一条） | 成批之后（每个结构或组一条） |
| --- | --- | --- |
| 清单里全部 `DD_ATTEST`（73 项） | 73 | 36 |
| Steam 版实际要声明的（72 项） | 72 | 36 |
| 加上 `EffectNameCap`（73 项） | 73 | 36（它并进 struct:EffectObj） |
| 只有 attest 的项（66 项） | 66 | 34 |

- 成批之后的 36 份里，20 份是只有一两项的事件、Query 负载，因为负载结构各自独立。
- 简报只允许同一个结构或同一个组成批。如果允许按共同的基类成批（事件负载都派生自 `EventObj`），46 个 `Ev*` 能合成一份，总数大约 16。这要主线定，FJ 没做。

## 4. 收尾验证

### 4.1 完整 selftest

`python -B DD.ModLoader/tools/dd_update.py selftest --out DD.ModLoader/build/u1fj/selftest`：**退出码 0，3522 秒（58 分 42 秒）**。之前先在 `DD.ModLoader` 下 `dd_config`、`xmake build dd_layout_compare`。输出在 `build/u1fj/selftest_full.txt`、`selftest/summary.txt`。

| 步骤 | 结果 | 用时 |
| --- | --- | --- |
| 盲定位 | 通过 | 105 秒 |
| 变异样本 19 个 | 全部通过 | 1710 秒 |
| 清单变异冒烟 | 通过 | 128 秒 |
| 确认机制的单元检查 | 通过 | 51 秒 |
| 往返 | 通过 | 319 秒 |
| 规则自检 | 通过 | 512 秒 |
| C++/Python 对照 | 全部一致，退出码 0 | 697 秒 |

往返的细节（`selftest --only roundtrip`，`build/u1fj/st_rt.txt`）：
- 模板：
  - `struct_shift` 加 `PENDING_ATTEST` 之前：没有方式的正好是 `EffectNameCap`，退出码 2。
  - 加上之后：176 项、没有方式的 0 项、退出码 0，模板的清单哈希等于工具算的。
  - 同组升级的 15 项正好是 `InstStat`、`BuffEntryGuid`、`BuffGuidSize`、`ProtoBuffGroupAdd` 和 11 个位置型 `Inst*`。
- 填确认清单：运行记录 57 项（一份 batch）、反汇编复核 10 项（宽度核对 5 项）、原型检查 36 项、人工声明 73 项（36 份成批）。
- 确认清单的反例 30 种全部按预期拒绝。FJ 新加 5 种：成批声明照抄理由、没写理由、通配、跨两个结构、夹带 `UgcPath`。指令中间、无关函数两个反例改用非宽度项。
- accept：
  - 没有输入时退出码 3、输入 no 时 3，都拒绝；
  - 答 yes 后退出码 0；候选记录原地换成 `DD_KNOWN_BUILD`，生成基线；
  - 确认记录有确认人、交互、两个清单哈希，人工声明 73 项、36 条声明，每项的 `via` 都是 batch。
- audit：
  - 对得上 0；
  - 证据改过 1；
  - 清单改过 1；
  - 证据目录不在 3；
  - 用到的目录里 `BattleIntSize` 不通过时报出；
  - `accept_edit` 加了别的 SHA1 时 1。
- 再 verify 是已知版本、退出码 0；仓库的清单和基线不变。

### 4.2 重放审核 D 的复现

- 脚本是 `build/u1fj/scripts/replay.py`，从 FH 的 `build/u1fh/scripts/replay.py` 复制而来。输出改到 `build/u1fj/replay/`，另加两类条目：宽度项的近邻宽度；全部按立即数核对的项在近邻规则下的结论。
- 结果 `build/u1fj/replay.txt`：**30 条全部被拒绝或修好**（FH 时 21 条里留下 1 条）。

| 复现 | 结果 |
| --- | --- |
| D1-B1 `TargetHit=0x18`，自己 FAIL、改写 disasm | 拒绝，副本不变；那条 `call` 单独看也被拒绝；审核那份已经 accept 的记录 audit 退出码 1 |
| D1-S2 值是 0/1/4/8 的非宽度项 | 都不能反汇编复核 |
| D1-S2 `TargetHit` 的近邻 | 没有可确认的近邻 |
| D1-S2 `ClassIdCap` 换成 0x48 | **现在拒绝**（近邻 0x50 也有合格指令）；FH 时是留下的那 1 条 |
| D1-S2 `EffectNameCap` 换成 0x38、0x44、0x48 | 都拒绝；正确的 0x40 自己也区分不出，不能反汇编复核（第 1.7 节） |
| D1-S2 全部按立即数核对的项的近邻错值 | 在近邻规则下没有一个会被接受 |
| D1-S2（宽度核对）8 个宽度项换成邻近的宽度 | 合格的指令都是 0 条 |
| D1-S3 依据自己命中的指令（e5 的形状） | 50 项，按 group 确认时全部拒绝 |
| D1-S6 三种写法 `--yes`、D1-S7 插件不带 `--out` | 都拒绝，仓库和副本的基线不变 |
| D2-B1 `sim_guid`、双向核对 | `candidate_check` 退出码 0；0 个问题 |
| D2-B2(a) 四个原型项末尾多一个参数 | 运行记录 weak，`proto` 不通过 |
| D2-B2(b) Curio stress 挪到 0x20 | 只有 float_range 时拒绝；`game_listener_writes` 不通过时拒绝 |

不在审核 D 的复现里、FJ 另查到的 OFFSET 近邻余量（`HeroClassSkills` 等 8 个近邻）只打印出来，不算条目（第 1.8 节）。

### 4.3 `candidate_check --scope menu`（FI 的 `u1fi-candidate`）

- **退出码 0**，要通过的 8 项全部通过（`build/u1fj/cc_menu.txt`）：`RttiTypeDescriptorName`、`RttiObjectLocatorSize`、`RttiClassHierarchySize`、`RttiBaseClassDescriptorSize`、`UserServicesInstalled`、`UgcPath`、`UgcObjectId`、`ProtoStdFuncDoCall`（`do_call_payload_class`）。
- `step_confirm` 用这份日志按现在的清单正向确认了正好这 8 项。同一份日志按 FE 的清单副本确认 0 项，FG 的 `u1fg-candidate`（清单哈希 `93bd920a…`）按现在的清单确认 0 项。
- 离线预演 `--self-check` 通过。

### 4.4 06 改过的步骤在副本里走一遍

- 脚本 `build/u1fj/scripts/walk.py`，产物 `build/u1fj/walk/`。副本由 `selftest.copy_tree` 复制，用 Steam 版加 `u1fi-candidate`。
- 第 7 步：`candidate_check --scope menu --exe <SHA1> --tree <副本>`，退出码 0。
- 第 9.1 步：`accept --tree <副本> --confirm-template`：
  - 165 项，`attest_groups` 36 份；
  - 退出码 2，提示「1 项现在没有能用的核实方式：EffectNameCap」。
- 第 9.2 步：
  - `batches` 写一份 run（`u1fi-candidate`，`items ["*"]`），照 `attest_groups` 写 36 份成批声明；
  - 原型项写 `proto`；
  - 宽度项照 `can.disasm` 列的依据指令写 `disasm`（证据文件是那一行 RVA 加指令）。
- 第 9.3 步：`accept --confirm`，标准输入 `/dev/null`，另一次带 `--yes`（副本）：
  - 输出「确认：运行记录 8 项、反汇编复核 6 项、原型检查 36 项、人工声明 72 项；没确认 43 项」，人工声明一行写着「36 条声明」，每份 batch 列出单位、理由开头和确认的项；
  - 拒绝的 43 项是城镇、地牢、战斗里的项（没有记录），以及 `EffectNameCap`、`EffectReadSize`（走查没给它写 disasm）；
  - 拒绝时在问 yes 之前就停了，副本没变。
- 和 FH 的走查一样，只有菜单层面的日志，accept 走不到问 yes、转换、audit；这几段由 selftest 往返覆盖。
- 第 6、7 步的 `rig.py deploy`、`run` 要启动游戏，FJ 没跑，FI 在游戏内验证里跑过。

### 4.5 其他

- `verify`（Steam 版、离线版）退出码 0，`BuildNumberCall` 两个版本都是 OK（`build/u1fj/verify.txt`）。
- 清单哈希 `9db9f39c…`、两份基线的 sha256 和 FI 报告的相同；selftest、重放、走查前后仓库的清单和基线不变。

## 5. 改动文件

- 工具：
  - `tools/ddupdate/records.py`：覆盖表、`NOT_CHECKABLE`、`WRITABLE`、`RUNTIME_EXTRA`。
  - `tools/ddupdate/confirm.py`：
    - 成批的人工声明（`check_attest_batch`、`attest_units`、`attest_suggestions`、`attest_declarations`），模板的 `attest_groups`；
    - 宽度核对（`width_fields`、`is_width_item`、`width_insns`、`check_width`）；
    - 近邻错值规则（`neighbor_values`、`imm_ambiguity`），模板的「不能反汇编复核」；
    - 输出和记录里的声明条数。
  - `tools/ddupdate/position.py`：`readonly_identity`。
  - `tools/ddupdate/image.py`：节的 `Characteristics`、`in_readonly_data`。
  - `tools/ddupdate/mutants.py`：`INSTANCE_NONE`、`INST_DERIVED`，四个 Instance 样本的预期，去掉按 `EffectList` 的过滤。
  - `tools/ddupdate/selftest.py`：
    - `find_insn` 认宽度项，`fill_confirm` 成批声明；
    - `confirm_negatives` 的成批声明反例；
    - 往返去掉模拟、`PENDING_ATTEST`；
    - `step_confirm` 的宽度核对、近邻规则、`EffectReadSize`、成批声明、`u1fi-candidate`、`BuildNumberCall` 位置核对；
    - `gate_fc` 的 `want6`。
  - `tools/ddupdate/repair.py`：accept 提问里写声明条数。
  - `tools/event_coverage.py`：`TownGoldInterestBuffQuery` 的备注。
- 文档：`docs/adr/0035-update-pipeline.md`、`docs/06-workflow.md`、`docs/11-candidate-scenario.md`、`docs/03-lua-system.md`、`docs/07-event-coverage.md`、`docs/08-handoff.md`、`docs/04-roadmap.md`、本报告。
- guest 上的脚本（`build/u1fj/scripts/`，不进仓库）：`tpl_stats.py`、`replay.py`、`walk.py`。

工作区里被改过的这些文件换行变成了 CRLF。`.gitattributes` 是 `text=auto`，提交时会归一成 LF，内容和清单哈希不受影响（清单文件没碰）。

## 6. 没做到的事

- **`EffectNameCap` 没有确认方式**（第 1.7 节）：要改清单，FJ 不能改。在主线决定之前，Steam 版的「一种方式都没有」是 1，accept 对新版本仍然接受不了。往返在副本里模拟了这一行。
- OFFSET 的反汇编复核没有近邻规则（第 1.8 节）。
- 成批声明没有按共同基类合并（第 3.2 节），事件负载仍是每个事件一份。
- 宽度核对只在两个已知版本上验证过，`BuffEntryGuid` 这类没有运行时依据的字段，宽度变了看不到。
- FI 加的城镇、战斗里的检查都没有游戏里的记录。往返用的是夹具，候选场景要用户玩。
- 没有启动游戏，没有跑 `rig.py`。

## 7. 交给主线、用户和下一个代理的事项

**主线：**
1. `EffectNameCap` 加 `DD_ATTEST`（只读，理由照 FI 的写法：「只读，错了只影响脚本拿到的值；交给 `effect.*` 负载的 `effect_name`，按它把名字复制进局部缓冲」），或者放宽近邻规则。加了以后：
   - 清单哈希变，`u1fi-candidate` 作废，要重新构建、重跑候选运行（主菜单 60 秒就够菜单范围）；
   - 删掉 `selftest.PENDING_ATTEST` 里的这一项；
   - 改 08 和本报告第 2 节的表。
2. OFFSET 的反汇编复核要不要也加近邻规则（会让位置型 `Inst*` 在变异样本上的反汇编复核不可用）。
3. 成批声明的单位要不要放宽到共同基类（`EventObj`）：73 项会从 36 份降到大约 16 份。
4. `InstSource`、`InstSourceData` 的 `DD_FUNC`，下次改清单时一起加（08 的遗留项）。

**用户：**
1. 审定第 2 节的人工声明表（73 项，36 份），和 08「U1 需要用户决定的事」第 3 项是同一件事。
2. 候选场景里跑一遍城镇和战斗（11 的第 2、6 步），产出 FI 新检查的第一份记录。
3. 08 里原有的几项（`rebaseline-real`、主菜单版本号、读档不闪退、`GameTextCap` 拆不拆等）。

**下一个代理（审核 E）：**
- 看宽度核对「只认字段依据指令」能不能被绕过：
  - 依据的操作码在模式里写成了通配；
  - `mul` 不是 1；
  - 同一字段几条依据访问宽度不一。
- 看近邻错值规则的范围和近邻集合，OFFSET 的余量（第 1.8 节的 8 个近邻）。
- 看成批人工声明的单位：宽度项、大小项算进结构以后，会不会把不相干的项凑进一份。
- 看 `BuildNumberCall` 收窄后的形状：只读数据节的判定，同一性依据 `read NONE` 的前提。
- 重放脚本在 `build/u1fj/scripts/replay.py`，可以直接复用。
