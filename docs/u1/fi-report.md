# U1 第四轮修复（续）FI 报告

阶段工作文件，用户验收后删除。简报见 [fix-brief-5.md](fix-brief-5.md)。FI 负责清单、C++、探针和游戏内验证；改动叠在 HEAD `b0e1864` 和第四轮（FG、FH）的未提交改动上，没有 commit，没有对主清单跑 accept。中间产物在 guest 的 `DD.ModLoader/build/u1fi/`。

**清单的最终哈希是 `9db9f39cce5d51698cb3c71a9cf30f0deaea122a28f9c78ae07396bdadcc278a`**（原来 `93bd920a…`）。游戏内的两次运行都用这份清单构建，FJ 不能再改 `layout.inc`、`signatures.inc`。基线 `steam.json` `5c2dcb3b…`、`nosteam.json` `683ceae1…`。

## 1. 写入的 19 项：办法表

原则照简报：证据要在「把值换成邻近的错值」时不通过，做不到的用护栏，值错了只停用能力、不写错地方。

| 项 | 办法 | 错值时会发生什么 |
| --- | --- | --- |
| `InstScalarSize` | 改成 RUNTIME：两对相邻、各自有语义依据的字段的距离。构造函数里 duration→duration_type（`48 C7 41 ?? 09 …` 的位移 = `InstDuration` + 宽度），`BuffRuleActive` 里 rule_type→false_rule（`41 80 7F ?? 00` 的位移 = `InstRule` + 宽度） | 依据不成立，Instance 组整组停用。值换成 1、2、8 时 verify 都判不成立（第 6.1 节） |
| `InstFlagSize` | 改成 RUNTIME：复制构造里 false_rule 的单字节复制紧跟 id 的第一条 movups。第一条依据（`mul 0`、rel `InstFalseRule`）把这条字节复制绑到 false_rule，第二条读 movups 的位移 = `InstFalseRule` + 宽度 | 同上，值换成 2、4 时不成立。字节复制变成 dword 复制时模式不命中 |
| `HitDataScalarSize` | 仍是 NONE，加区分检查 `apply_hit_damage_arg`（DDCore，候选模式，战斗）：ApplyHit 前按 float 读目标数据 +TargetDamage 的位模式，同一次调用里目标进槽位 50 时比较伤害参数（`5BA5F5 movss xmm2,[rdi+8]` 原样传入） | 字段换成 double、int 或偏移不对时，游戏换算出的参数和我们按 float 读的位模式不同，记 fail。伤害为 0 时看不出，不记 |
| `GameTextCap` | 改成 RUNTIME：复制构造里 sub_type、rule_string 各 4 对 movups 的长度（位移全写 `??`，读最后一条 movups 的位移 = 起点 + 长度 − 0x10）。另加护栏：`PutText` 写字符串不越过字符串自己的哈希字段，`kInstSubHash − kInstSubType` 等不够 `GameTextCap` 时 `buff_define` 停用 | 长度变了时 4 对的模式不命中或错开一对命中，读到的值不符；值换成 0x30、0x3C、0x44、0x48、0x50 时都不成立 |
| `EffectListKillEnemyTypes`、`EffectListBuffIds`、`EffectListSummonMonsters`、`EffectListSummonRanks`、`EffectListSetMonsterClassIds` | **从清单去掉**。`logic.cpp` 的 `ListCrashes` 不再用游戏读的项数：从键往后按游戏的分项规则一直查到块尾 | 项数和 DDCore 无关了：游戏读的前 N 项是这一串的前缀，项数怎么变都不会漏掉「某一项从块尾的引号开始」的文本，多查的只会多拒绝。单元测试加了第 5、第 9 项从块尾引号开始的反例 |
| `QyTownGoldInterestBuff_interest` | `QueryDefs` 里改成只读（`writable=false`），按决定 1 加 `DD_ATTEST`；`topics.json`、`dd_topics.lua` 跟着改 | 只读，错了只影响脚本拿到的值（游戏没有派发点，这个主题本来就不可用） |
| `InstId` | probe_layout 的 `buff_library_id_hash`：+InstId 的字符串在 `GameTextCap` 里以 0 结尾、游戏哈希等于 Buff 库 map 的键 | 偏移错一字节字符串就变，哈希对不上 |
| `InstIdHash` | probe_layout 的 `buff_library_id_hash_field`：+InstIdHash 的 uint32 等于键 | 邻近的 target、标志、id 末尾不会恰好等于键 |
| `InstSubType`、`InstSubHash` | probe_layout 的 `buff_library_sub_hash`：sub_type 字符串的游戏哈希等于 +InstSubHash（要有非空的）；`InstSubType` 另有 `buff_library_matches_data` 的字符串对照 | 两个偏移任何一个错了都对不上 |
| `InstAmount` | probe_layout 的 `buff_library_matches_data`：按 id 和游戏本体的 `shared/buffs/*.buffs.json` 对照 amount | 偏移换到邻近的 int、哈希、字符串上时读到的 float 和数据几乎全不相等 |
| `InstRemoveInactive`、`InstRemoveBattle` | 同上，对照两个 `remove_*`：数据为 true 的项（本体 1 项、12 项）必须全读到 1 | 落在填充上、两个互换时这些项读到 0 |
| `InstTarget` | `DD_FUNC(InstTarget, BuffInstanceSave)`，新 ANCHOR 特征码 `BuffInstanceSave`（Instance 的存档函数 4A9D00，离线版 497E70）：`4A9E35 mov eax,[rdi+0A8h]` 紧跟 `lea rdx,'target'`，按键名读 target。另有弱的 `buff_library_target_range` | 反汇编复核在依据所在函数以外有合格指令；`struct_shift` 上验证过（第 6.3 节） |
| `ProtoStdFuncDoCall` | 运行时护栏 + 区分检查，见第 2 节 | 原型变了时参数对不上，不读、不写，事件桥这一类型停用或 `buff_remove` 停用 |

对 `InstScalarSize`、`InstFlagSize`、`GameTextCap` 的推导：依据读的都是「下一个字段的位置」，而起点字段（`InstDuration`、`InstRule`、`InstFalseRule`）有 `BuffInstanceCtor`、`BuffRuleActive` 里的语义依据，不是位置型；`GameTextCap` 第二条依据的 rel 是位置型的 `InstRuleString`，第一条的 `InstSubType` 也是位置型，但两条要同时成立，且读的是 movups 串的长度，和字段换序无关。

## 2. `ProtoStdFuncDoCall` 的评估

游戏经实现虚表调用我们的 `_Do_call(this, 参数)`。原型错了的实际后果：

- **少传**（只传 this）：rdx 是垃圾。事件桥会把它当负载指针读；Query 会按可写字段的偏移**写回到垃圾地址**；删除谓词会按垃圾读 guid，返回值决定游戏删不删这条 buff。
- **多传、参数换位置**（例如负载挪到 r8）：同上，rdx 不再是负载。
- **返回方式变化**（按值返回的大对象用隐藏指针）：rcx 是返回缓冲、rdx 是 this、r8 才是参数，我们会把返回缓冲当实现对象。
- **末尾多传、我们不用的参数**：没有后果。

所以后果不只「读到错的参数」，Query 写回和谓词都会变成错写。加的护栏（`system.cpp` 的 `ImplDoCallSeh`、`combat.cpp` 的 `PredDoCall`）：

1. this 要是我们自己的实现对象：虚表是 `kImplVtableStorage`，它的 type 指回来的 `impl`/`probeImpl` 就是它（谓词：就是 `DoRemove` 这次传进去的那个）。
2. 事件、Query：参数（`T const*&&`）指向的对象，虚表 −1 的 COL 所指的类型、或 CHD 里某个基类的修饰名以 `.?AV<T>@` 开头（类名表是短名，带命名空间的 RTTI 名是 `.?AV<T>@<命名空间>@@`）。核对过的虚表记在类型上，之后同一个虚表不再走 RTTI。
3. 删除谓词：参数在这个 actor 的 buff 表 `[first, last)` 里、和 first 差 `BuffEntrySize` 的整数倍（`5C46D0` 传 `first + i*0x418`，Hero 槽位 14 的 lambda `5DB3E0` 原样转过来，见知识库）。

不成立时这次不读、不写（返回 0 / 「不匹配」），记 ERROR，这个类型的事件桥停用、`buff_remove` 停用；候选模式记 fail。原型变了时拿到的参数几乎不可能恰好满足 2、3。

候选模式另记 `do_call_payload_class`（每个类型第一次通过时）和 `predicate_arg_in_table`。游戏内候选运行里 `LocalizationAvailableEvent` 记了 pass（第 5 节）。

**为什么不需要人工声明**：错值的后果被护栏挡成「不可用」，正常情况下（原型没变）`do_call_payload_class` 是区分得出的运行检查，可以确认这一项；只有「末尾多传、我们不用」看不出，而它没有后果。所以没有加 `DD_ATTEST`。

## 3. 只读的 60 项：复核结果

逐项查了 C++ 里每个 `layout::k<项>` 的用法（`build/u1fi` 里有 grep 的记录）：事件负载只经 `ReadRaw` 读进负载，原生事件没有写回；Query 只写 `QueryDefs` 里 `writable` 的字段；技能对象只给 `skill_info`；容量项只用来读定长字符串。

**加了 `DD_ATTEST` 的：57 项**（56 项来自 fh-report 3.1，加上改成只读的 `QyTownGoldInterestBuff_interest`）。理由逐项写了交给哪个接口：

| 类 | 项 | 交给 |
| --- | --- | --- |
| 事件负载 36 项 | fh-report 3.1 列的 36 个 `Ev*` | 对应主题（`actor.deathsdoor`、`actor.heartattack`、`actor.death`、`raid.torch`、`town.enter`、`town.building`、`town.activity`、`town.activity.finish`、`hero.recruit`、`hero.dismiss`、`hero.quirk`、`hero.skill`、`inventory.add`、`estate.currency`）和 `native.<事件>` 的负载字段 |
| Query 只读 8 项 | `QyInventoryExtraStackingLimit_arg`、`_item_id`、`QyInventoryReplacementEffectId_arg`、`_item_id`、`QyIsDisabled_hero_id`、`QyLootDarknessBuff_arg`、`_light`、`QyTownGoldInterestBuff_interest` | `query.<名字>` 的只读字段 |
| 技能 4 项 | `SkillFriendly`、`SkillLevel`、`SkillScalarSize`、`SkillType` | `combat.skill` 的 `skill_info`、`skill_from_pointer`（`SkillLevel` 还用于在职业的技能表里按 id、等级找技能，找到的指针只用来读） |
| 宽度 2 项 | `EffectFlagSize`、`EffectScalarSize` | `combat.effect_get` 的 `DDEffectInfo`；`EffectFlagSize` 另决定 `effect.*` 负载里报哪一方是实际的执行者、目标（只决定负载） |
| 容量 7 项 | `ClassIdCap` | `game.actor_info` 的 `class_id` |
| | `StorageDeviceNameCap` | persist 选存储目录用的设备名（不交给脚本） |
| | `UgcIdNameCap`、`UgcIdSource`、`UgcIdSourceCap`、`UgcListKeyCap`、`UgcPathCap` | `game.mods`（`mod_count`/`mod_at`），DDLua 按它决定加载哪些 Lua Mod |

**判断不严格是「只影响脚本拿到的值」、加了护栏以后才加的 6 项**（交主线审，可以收回）：
- `StorageDeviceNameCap`：persist 按设备名选目录。容量偏小、名字被截断时，两个只差在截掉部分的 profile 会共用目录。加了护栏（`persist.cpp` 的 `ReadProfileDevice`）：设备名填满容量时按取不到设备名处理，persist 拒绝。容量偏大时名字照样在 0 处结束，没有影响。
- `Ugc*` 五项：决定加载哪些 Lua Mod。`ReadFixedString` 本来就要求在容量里以 0 结尾（容量错了读不出，列表不可用或按没找到处理）。`UgcIdSource` 读错时启用列表和已安装列表读的是同一种错字节，同名的两个 Mod（本地一份、创意工坊一份）可能都对上，原来取第一个。加了护栏（`mods.cpp`）：对上的不止一个时按没找到处理。所以错值只会少加载，不会加载别的 Mod。理由里照实写了这个后果。

**复核发现会影响写、没有加的 4 项（交主线）**：

| 项 | 为什么不是只读 | 可选的办法（FI 的建议，没做） |
| --- | --- | --- |
| `ActorFloatSize` | `system.cpp` 的 `SetActorHp`：`damage.final` 部分吸收时按 float 把生命写回 `Actor+ActorHp` | 治疗路径的区分检查：`heal.post` 时按 float 读的 hp 差等于 `min(治疗量, 最大生命 − hp)`（游戏自己 movss 写的）；或者用户审定人工声明 |
| `ActorIdSize` | hero id、怪物 guid 用来解析 actor 句柄，解析出的指针再交给 `buff_add`、`effect_apply` 等写操作 | 槽位 5 的 getter 是 `mov eax,[rcx+X]; ret`（`HeroId`、`MonsterGuid` 的依据按 ENTRY 匹配这条 32 位 mov），宽度其实由依据的指令形式固定，但现在的依据格式没法把「4」读出来比较；可以加一种按指令编码核对宽度的依据，或者 DERIVED |
| `BattleIntSize` | 战斗状态、怪物 guid 计数算战斗序号（`PhaseTracker`），决定怪物句柄还有没有效 | 同上：`BattleRound` 的依据 `FF 83 … inc dword`、`BattleGuidCounter` 的依据是 32 位 inc |
| `BuffGuidSize` | `buff_remove` 按 guid 删除时谓词按 uint32 读组 guid，返回值决定游戏删哪条 | 同上：槽位 13 `mov r15d,[rcx+X]`（`SlotAddBuff` 的依据）是 32 位读；分析下来错值最坏是删不到，不会删错（guid 都经同一种读法得到），主线可以据此决定走人工声明 |

`EffectReadSize` 的 `DD_ATTEST` 已去掉（简报：改用反汇编复核，FJ 做）。现在 `DD_ATTEST` 共 73 条：原来的 16 条加这 57 条。

## 4. 新检查的覆盖表（交给 FJ 写进 `records.py`）

| 来源 / 检查 | 项 | 场合 | 强度建议 | 能区分的错值 | 分不出、或者可能没有记录 |
| --- | --- | --- | --- | --- | --- |
| DDCore / `apply_hit_damage_arg` | `HitDataScalarSize` | battle | strong | 伤害字段换成 double、int，偏移错 | 伤害为 0 时不记；技能不造成伤害时（ApplyHit 不进槽位 50）不记 |
| DDCore / `do_call_payload_class` | `ProtoStdFuncDoCall` | menu（事件）、town（Query） | strong | 少传、参数换位置、隐藏返回指针 | 末尾多传、我们不用的参数（没有后果） |
| DDCore / `predicate_arg_in_table` | `ProtoStdFuncDoCall` | town、battle（`test_combat` 的 `buff_remove`） | strong（只覆盖删除谓词那条路） | 同上 | 表是空的时不记 |
| probe_layout / `buff_library_id_hash` | `InstId` | town | strong | 偏移 ±1 及以上 | — |
| probe_layout / `buff_library_id_hash_field` | `InstIdHash` | town | strong | 邻近字段 | — |
| probe_layout / `buff_library_sub_hash` | `InstSubType`、`InstSubHash` | town | strong | 任何一个偏移错 | Buff 库里 sub_type 全空时不通过 |
| probe_layout / `buff_library_matches_data` | `InstAmount`、`InstRemoveInactive`、`InstRemoveBattle`、`InstSubType` | town | strong | amount 偏移到邻近字段；两个标志落在填充上、互换 | Mod 覆盖本体 buff 的不符容许 2%；数据为 true 的标志项被 Mod 改掉时 fail；读不了 `shared/buffs` 时不记 |
| probe_layout / `buff_library_target_range` | `InstTarget` | town | weak | 只看 0/1（id 末尾的 0 也满足） | `InstTarget` 改用反汇编复核（`BuffInstanceSave`） |

去掉的：probe_layout / `effect_buff_ids_count`（`EffectListBuffIds` 不在清单里了，源码不再写它）。

`town` 场合的记录在 `CampaignLoad` 之后 3 秒（probe_layout 的「进存档之后」），和原来的 `buff_library_*` 一样。

## 5. 构建、测试、游戏内验证

**构建、测试**

| 项 | 结果 |
| --- | --- |
| `xmake build -r -a` | 0 警告（`build/u1fi/build_all.log`） |
| `dd_core_tests` | 1945 项，失败 0（FG 时 1923：按清单逐项的检查随依据、特征码增加，另加了 effect 列表走到块尾的 3 个用例） |
| `dd_lua_tests` | 1291 项，失败 0 |
| `cpp_compare.py` | 31 个 exe 全部一致，退出码 0（`build/u1fi/cpp_compare.txt`） |
| verify | Steam、离线版退出码 0，没有同组升级（`build/u1fi/verify_final.txt`） |
| 基线 | 重新生成，三次生成字节一致（`baseline_sha_1.txt`、`_2.txt`，加 `DD_ATTEST` 之后再生成一次也相同） |

**游戏内验证**（启动前确认没有 `Darkest.exe`，只用测试目录，没有遇到 360 拦截，没有模拟点击；两次启动前都由 `rig.py run` 备份了存档）

| 日志 | 方案、开关 | 结果 |
| --- | --- | --- |
| `u1fi-selfcheck` | candidate，已知版本，60 秒 | 特征码 66 条（多了 `BuffInstanceSave`）；运行时依据 126 条（成立 123、加载器自己求值 3）；组 51 个全部成立，没有停用能力；三个测试插件加载成功；全部日志没有 WARN、ERROR；加载器版本号 hook 已安装 |
| `u1fi-candidate` | candidate，`--assume-unknown --candidate`，60 秒 | 候选横幅、清单哈希 `9db9f39c…`；记录 21 条，全部 pass；新检查 `do_call_payload_class` 在主菜单记了 pass（`LocalizationAvailableEvent`），护栏没有误拦；没有 ERROR |

- `candidate_check --scope menu`（`build/u1fi/cc_menu.txt`）：要通过的 7 项全部通过；退出码 3，原因是 `do_call_payload_class` 还不在覆盖表里（FJ 加），以及覆盖表还列着已删的 `EffectList*`。
- 测试目录里 `SpineFix.dll` `884a2503…`、DDShield `3196465b…`、`SpineFix.cfg` `8f48bb4e…` 跑前跑后相同；`rig.py verify-real` 退出码 0。跑完后测试目录换回 `scenario4`（用的是这一轮的构建）。
- 没跑 `rig_textdiff`：这一轮没有新增 hook 或补丁，护栏都在已有的 detour 里。

**城镇、战斗里的新检查没有在游戏里跑过**：主菜单不加载 Buff 库、不派发 Query、不打仗，读档又要点击桌面。离线做了能做的：
- `shared/buffs` 的 JSON 解析：抽出同一段代码编了一个小程序（`build/u1fi/jtest`），`base.buffs.json` 解析出 2020 项（amount 2020，`remove_if_not_active` true 1 项，`remove_on_battle_complete` true 12 项），`non_exported.buffs.json` 2 项。
- 删除谓词的参数形状、ApplyHit 传伤害的方式都按反汇编确认过（写进了知识库，[静态]）。
- 要等用户玩候选场景（`docs/11-candidate-scenario.md`）才有这些记录。

## 6. 其他证据

### 6.1 新依据的区分力

`build/u1fi/scripts/mut_values.py` 把值换成邻近的错值，`verify --only layout` 在 Steam、离线版上都判这一项不成立（`build/u1fi/mut_values.txt`）：`GameTextCap` 0x30、0x3C、0x44、0x48、0x50；`InstScalarSize` 1、2、8；`InstFlagSize` 2、4。

### 6.2 Instance 组的变异样本（给 FJ 的数据）

`selftest --only mutants --samples struct_shift,inst44,inst_remove44,inst_swap_amt_dur`（`build/u1fi/selftest_inst_samples.txt`）按旧预期不通过，差别都是这三项从 NONE 改成 RUNTIME 带来的，方向正确：
- `struct_shift`：`GameTextCap` 的第二条依据（rule_string 那串后移了 8）运行时不成立，verify 里从 group 变成 optional；repair 把三项都判 ok（真值 4、1、0x40 没变）。
- `inst44`、`inst_remove44`：三项的依据都跟着后移、不成立（optional），repair 判 ok。
- `inst_swap_amt_dur`：`InstScalarSize` 仍是 manual（构造函数里 duration、duration_type 的写法变了），`InstFlagSize`、`GameTextCap` 判 ok。

### 6.3 `InstTarget` 在 `struct_shift` 上的反汇编复核

`build/u1fi/scripts/struct_shift_target.py`：按同组升级（kinds `group`）去掉依据所在函数 482480 以后，`InstTarget` 在 `BuffInstanceSave`（4A9D00）里找到 `4A9E35 mov eax, dword ptr [rdi + 0xa8]`，`check_insn` 通过。另外 7 个位置型项在依据所在函数以外仍没有合格指令（存档函数里是 `lea r8,[rdi+X]`），由第 4 节的运行检查确认。

## 7. `GameTextCap` 要不要拆成 Instance 专用项（08「U1 需要用户决定的事」第 2 项）

评估：**现在不必拆**。
- 现在的依据只核对 Instance 的两个 char 数组，`GameTextCap` 同时被 Skill 的 id、type（只读，`skill_info` 和按 id 找技能）、SDK 的 `DD_COMBAT_TEXT`、`kTextMax`（buff_define、effect 名字长度的参数校验）用。
- 游戏里这些都是 `char[64]`。将来只有 Skill 的数组单独变了时，Instance 的依据照样成立，Skill 的读取会读错（只读，`hero_class_skills` 对 `SkillId` 是 strong，会发现）；Instance 的写入有依据和护栏。
- 真要拆时：`InstTextCap`（RUNTIME，现在的两条依据），`SkillTextCap`（只读，走人工声明），`DD_COMBAT_TEXT` 和 `kTextMax` 绑 `InstTextCap`。等真有一个版本两者不一致再拆，代价是多一条人工声明。

## 8. 改动文件

- 清单：`core/src/game/layout.inc`（`InstScalarSize`、`InstFlagSize`、`GameTextCap` 改 RUNTIME 加依据；去掉 `EffectList*` 五项和它们的 `DD_FUNC`；`DD_FUNC(InstTarget, BuffInstanceSave)`；`HitDataScalarSize`、`ProtoStdFuncDoCall`、`QyTownGoldInterestBuff_interest` 的说明；`DD_ATTEST` 加 57 条、去掉 `EffectReadSize`）、`core/src/game/signatures.inc`（ANCHOR `BuffInstanceSave`）
- C++：`core/src/combat/combat.cpp`（`PutText` 的护栏、`buff_define` 的停用、删除谓词的护栏）、`core/src/combat/logic.cpp`（列表查到块尾）、`core/src/events/system.cpp`（`_Do_call` 的护栏、`apply_hit_damage_arg`、TownGold 改只读）、`core/src/persist/persist.cpp`（设备名截断的护栏）、`core/src/game/mods.cpp`（对上不唯一时按没找到）
- SDK：`sdk/include/dd/dd_api.h`（effect_define 的说明）、`sdk/lua/topics.json`、`sdk/lua/dd_topics.lua`（`gen_lua_types.py` 重新生成，只差 interest 的「可写」）
- 测试：`tests/plugins/probe_layout.cpp`（Buff 库的区分检查、数据文件对照、去掉 `effect_buff_ids_count`）、`tests/unit/test_main.cpp`、`tests/unit/layout_golden.cpp`
- 基线：`tools/baseline/steam.json`、`nosteam.json`
- 文档：`docs/adr/0036-runtime-layout-check.md`（「写入的项」一段、局限里的说法）、工作区的 `knowledge/dd1/combat.md`（列表读几项的写法、`Instance::Save` 的键和偏移、ApplyHit 传伤害、槽位 14 的 lambda，均 [静态]）
- 本报告

没有改 `tools/` 下的 Python（除了运行）。

## 9. 没做到的事

- 城镇、战斗里的新检查（第 4 节除 `do_call_payload_class` 以外的全部）没有在游戏里跑过，要用户玩候选场景。
- 第 3 节的 4 项（`ActorFloatSize`、`ActorIdSize`、`BattleIntSize`、`BuffGuidSize`）没有确认方式，交主线；在这之前它们所在的版本 accept 仍然接受不了。
- 没有给 `InstSource`、`InstSourceData` 这两个位置型项补东西（不在简报的 19 项里）。`BuffInstanceSave` 里它们是按键名读写的（`mov eax,[rdi+54h]` 紧跟 `'source'`），主线要的话可以同样加 `DD_FUNC`。
- 护栏（`_Do_call`、谓词、persist、mods）没有单元测试：都在匿名命名空间或要真实的游戏对象；`_Do_call` 的护栏只在游戏里对 `LocalizationAvailableEvent` 跑过。

## 10. 留给 FJ 的事项

1. **覆盖表**（`records.py`）：加第 4 节的检查；去掉 `EffectList*`（`COVERAGE` 的 `effect_buff_ids_count`、`NOT_CHECKABLE`、`WRITABLE`），`WRITABLE` 去掉 `QyTownGoldInterestBuff_interest`；`InstScalarSize`、`InstFlagSize`、`GameTextCap` 现在是 RUNTIME（原来的 `buff_library_scalars`、`_flags`、`buff_library_keys` 对它们成了 RUNTIME 的附加检查）。双向一致性检查要接上新的检查名。之后 `candidate_check --scope menu` 应当在 `u1fi-candidate` 上通过（现在退出码 3 只因为覆盖表）。
2. **样本**（`mutants.py`）：`INSTANCE_NONE` 只剩 `InstStat`；`struct_shift`、`inst44`、`inst_remove44`、`inst_swap_amt_dur` 的预期按第 6.2 节改（数据在 `build/u1fi/selftest_inst_samples.txt`）。第 360 行按 `EffectList` 过滤的条件已无对象。
3. **selftest**：
   - 第 727 行 `want_grouped`、第 1470 行 `want6` 里的 `InstScalarSize`、`InstFlagSize`、`GameTextCap` 不再是 NONE；
   - 第 993–996 行用 `GameTextCap` 当 SIZE 的反例、列表里的 `EffectListBuffIds` 要换；
   - 往返的 `struct_shift`：`InstTarget` 可以用反汇编复核（第 6.3 节），另外 7 个位置型项用第 4 节检查的夹具记录。
4. **`EffectReadSize`**：已去掉人工声明，改反汇编复核（`4F287A lea rcx,[rsi+438h]`）。
5. **成批声明**：新增的 57 条按结构分得很整齐（事件负载按事件、Query、技能、容量），理由按类共用一段、逐项写接口。
6. **文档**：08「U1 要主线决定的事」第 1 项（10 项写字段）按第 1 节改，加第 3 节的 4 项；`docs/03-lua-system.md`、`07-event-coverage.md` 里 `TownGoldInterestBuffQuery` 的 interest 不再可写；11 候选场景加第 4 节检查的触发步骤（进存档、打一场有伤害的战斗、`test_combat` 的 `buff_remove`）；ADR 0035 写护栏替代确认的情形（`ProtoStdFuncDoCall`）。
7. **确认模板统计**：在 Steam 版上重新出第 3 节那张表。按这一轮的改动，「一种方式都没有」应当只剩第 3 节的 4 项。

## 11. 需要主线或用户决定的事

**主线**：
1. 第 3 节的 4 项（`ActorFloatSize`、`ActorIdSize`、`BattleIntSize`、`BuffGuidSize`）：复核发现会影响写，按简报没加人工声明。可选办法在表里。
2. `StorageDeviceNameCap` 和 5 个 `Ugc*`：错值会影响能力（persist 选目录、加载哪些 Lua Mod），不严格是「只影响脚本拿到的值」。FI 加了护栏，把后果挡成「不可用、少加载」以后加了人工声明，理由照实写；主线可以收回。
3. `EffectList*` 五项从清单删除（不是改成只读）：DDCore 不再用这些值，知识库保留项数。
4. `GameTextCap` 拆不拆：建议暂不拆（第 7 节）。

**用户**：
1. 人工声明表（原来 16 条 + 这 57 条）审定，FJ 整理成表。
2. 候选场景里跑一遍城镇和战斗，产出第 4 节检查的记录。
