# U1 第四轮修复（续）简报：没有确认方式的项

阶段工作文件，用户验收后删除。接在 [fix-brief-4.md](fix-brief-4.md) 之后：FG、FH 按它修完审核 D（[fg-report.md](fg-report.md)、[fh-report.md](fh-report.md)），完整 selftest 退出码 0。但按「能区分错值才算确认」重新标强度以后，Steam 版上有 63 项一种确认方式都没有，另有同组升级的 8 个位置型项在 `struct_shift` 上确认不了（`fh-report.md` 第 3 节）。**accept 现在对任何新版本都接受不了**，这一轮补上这个缺口，然后做第五轮审核（审核 E）。

改动叠在当前工作区上（HEAD `b0e1864` 加第四轮的未提交改动），**不 commit**。

分两个代理按顺序做：**FI** 负责清单、C++、探针和游戏内验证，先做；**FJ** 负责 Python、样本和文档，在 FI 之后接手。报告分别写到 `fi-report.md`、`fj-report.md`。

## 用户的决定（2026-12-10）

1. **只读字段走人工声明**：`fh-report.md` 3.1 节的 60 项（读错只让脚本拿到错值，不写游戏内存、不调用游戏函数）加进 `DD_ATTEST`，理由写明「只读，错了只影响脚本拿到的值」，以及这一项具体交给哪个接口。
2. **写游戏内存或决定调用的项补检查或运行时护栏**：3.2 节的 10 项、3.3 节的 8 个位置型 `Inst*` 项、3.4 节的 `ProtoStdFuncDoCall`，不走人工声明，补能区分错值的检查，或者加运行时护栏让错值不会造成越界写、错写。

## 主线的决定

### 只读的 60 项（FI 改清单，FJ 改工具）

- FI 在 `layout.inc` 里给这 60 项加 `DD_ATTEST`，理由逐项写（可以按负载结构共用一段说明，但每一项都要写它交给哪个接口）。加之前逐项复核它确实只读：C++ 里没有按这个偏移或宽度写游戏内存、没有用它决定调用。复核发现会写的，不加，列进报告交主线。
- `EffectReadSize` 去掉 `DD_ATTEST`，改用反汇编复核（`fh-report.md` 第 2 节）。
- FJ 让人工声明可以成批：确认清单里一条 attest 可以列出同一个结构（或同一个 `DD_GROUP`）的多项、共用一段理由；确认记录和 accept 的输出仍然逐项列出。每次 accept 时用户要声明的条数，FJ 在报告里给出成批前后的对比。
- 人工声明表（原来的 17 项减 `EffectReadSize`，加这 60 项）整理成一张表放进 `fj-report.md`，**交用户审定**；审定前不当作已批准，和 08「U1 需要用户决定的事」第 3 项合并。

### 写入的 19 项（FI）

原则：证据要在「把值换成邻近的错值」时不通过；做不到的就用护栏，让值错了也只是停用能力，不会写错地方。每一项写清楚用的是哪种办法、错值时会发生什么。

- **`InstScalarSize`、`InstFlagSize`、`HitDataScalarSize`**：优先补区分得出的运行检查（例如 `buff_add` 写入一个已知值，再由游戏自己的读取路径读回、对上；宽度错时读回的值必然不同）。补不出来时，宽度改由相邻两个已在运行时核对的偏移推出（改清单），或者写入前核对「偏移 + 宽度」不越过下一个已核对字段，越过就停用。
- **`GameTextCap`**：写入前把长度钳制在「到下一个已核对字段的距离」以内，钳制以后仍然用不上就停用对应能力；能补区分检查的补上。08「U1 需要用户决定的事」第 2 项的「`GameTextCap` 要不要拆成 Instance 专用项」，FI 顺带评估，写进报告，不自行拆。
- **`EffectList*` 五项**：优先给 `ParseEffectFile` 里读这些上限的指令写依据，改成 RUNTIME；做不到时照 `EffectBlockMax` 的思路，由 DDCore 在调用前把列表长度钳制到一个和游戏无关的安全值以内。
- **`QyTownGoldInterestBuff_interest`**：游戏里没有这个 Query 的派发点（已知限制里它不可用），DDCore 不再把它当可写字段；之后改成只读，按上面第 1 条处理。
- **8 个位置型 `Inst*` 项**（`InstAmount`、`InstId`、`InstIdHash`、`InstRemoveBattle`、`InstRemoveInactive`、`InstSubHash`、`InstSubType`、`InstTarget`）：给 `probe_layout` 或 DDCore 加区分得出的记录，例如 `InstId` 的哈希等于 map 的键、`InstSubType` 在 sub_type 表里、`InstAmount` 等于 `buff_add` 写入的值、`InstTarget` 和别的字段的关系；或者用 `DD_FUNC` 关联到别的确实读写这些字段的函数，让反汇编复核在依据所在函数以外有合格指令（在 `struct_shift` 样本上验证）。这些检查多数要在城镇或战斗里触发，写进 11 候选场景的覆盖表。
- **`ProtoStdFuncDoCall`**：游戏经实现虚表调用我们的 `_Do_call`。FI 评估原型错了的实际后果（少读参数、返回方式变化、参数的含义变化）。后果只限我们读到错的参数时，加运行时护栏（例如参数指针在预期的对象里、陷阱槽），并写明为什么不需要人工声明；如果评估下来确实只能人工声明，写进报告交主线，不自行加。

### `BuildNumberCall` 的位置核对（FJ）

FH 在 `position.entry_position` 里加的规则（起点是 HIT/TARGET、不在 `.text`、基线里也没有函数时，算对上）保留，但收窄到：起点解析到只读数据节，且这一条特征码的同一性依据成立。selftest 加反例：起点在 `.text` 里但不在任何函数里时仍然是「无法确认」。

## 分工

### FI：清单、C++、探针、游戏内验证（`core/`、`tests/`、`layout.inc`、`signatures.inc`、ADR 0036、`knowledge/` 里相关的主题）

1. 上面分给 FI 的全部条目。先复核，再动手；复核后认为不成立的，写理由。
2. **清单的改动全部做完以后才做游戏内验证**，FJ 不再改清单。
3. 构建全部目标 0 警告，`dd_core_tests`、`dd_lua_tests`、`cpp_compare` 通过，verify 在 Steam 版、离线版上退出码 0，基线重新生成、两次生成字节一致。
4. 游戏内验证照 `fix-brief-4.md`「游戏内验证」一节：已知版本自检、候选模式自检（产出新清单哈希下的记录），日志存成 `u1fi-*`；启动前确认没有 `Darkest.exe`，只用测试目录，`mods/DDShield/`、`mods/DD Mod Lib/SpineFix.dll` 不删不改。
5. 新检查的覆盖表（检查名、强度建议、在菜单、城镇、地牢、战斗哪里触发、能区分哪些错值），交给 FJ。

### FJ：Python、样本、文档（`tools/` 除 `rig.py`、`docs/`、`knowledge/README.md`）

1. 覆盖表接上 FI 的新检查（双向一致性检查照旧要通过）；成批的人工声明；`BuildNumberCall` 规则的收窄和反例；`EffectReadSize` 的反汇编复核。
2. 往返样本 `struct_shift` 不再靠「进程里模拟的运行检查」：在副本里用 FI 新加的检查的夹具记录、成批的人工声明，把 accept、audit 真实走完。再给出 Steam 版的确认模板统计（像 `fh-report.md` 第 3 节那张表），「一种方式都没有」应当是 0；不是 0 的逐项说明。
3. 文档：ADR 0035（成批声明、护栏作为确认的替代）、06 第 9 步、11 候选场景（新检查的触发步骤和覆盖表）、08（当前状态、交用户审定的人工声明表）、04。
4. 收尾：完整 selftest 退出码 0；审核 D 的复现重放（`build/u1fh/scripts/replay.py`）全部被拒绝或修好；`candidate_check --scope menu` 在 FI 的候选日志上通过；06 改过的步骤在副本里走一遍。

## 共同约束

照 `fix-brief-4.md`「共同约束」：在 guest 上构建和运行工具；不 commit，不碰真实安装，360 拦截就停下；accept 只在 `--tree` 副本里跑；没有 `xmake.lua` 的子目录要带 `-P .`；中间产物放 guest 的 `build/u1fi/`、`build/u1fj/`。

## 报告

写到 `fi-report.md` 或 `fj-report.md`：逐项写处理办法和证据；FI 附 19 项的办法表（检查或护栏、错值时的行为）、60 项的只读复核结果、新检查的覆盖表；FJ 附交用户审定的人工声明表、确认模板统计、成批声明前后的条数；改动文件；没做到的事；留给下一个代理的事项。

## FI 之后主线的决定（交给 FJ）

FI 的结果见 [fi-report.md](fi-report.md)，清单哈希 `9db9f39c…`，FJ 不改清单。

- **FI 复核出会影响写、没加人工声明的 4 项**（`ActorFloatSize`、`ActorIdSize`、`BattleIntSize`、`BuffGuidSize`）：FJ 给反汇编复核加一种「宽度」核对：在关联函数里找访问这个字段（偏移已经在运行时核对过的那个字段）的指令，按操作数大小（`mov` 的 32/64 位编码、`movss`/`movsd`、`inc dword` 等）判定宽度，等于清单的值才通过；换成邻近的宽度（2、4、8）时必须不通过，selftest 里加正反例。找不到合格指令的，写进报告交主线，不进人工声明。
- `StorageDeviceNameCap` 和 5 个 `Ugc*` 的人工声明保留：FI 加的护栏把后果限成「不可用、少加载」，理由照实写了。
- `EffectList*` 五项从清单删除：同意（不再依赖游戏读的项数，方向安全）。
- `GameTextCap` 不拆成 Instance 专用项：同意 FI 的建议，写进 08「U1 需要用户决定的事」第 2 项作为主线的建议，用户可以推翻。
- `InstSource`、`InstSourceData` 补 `DD_FUNC` 不在这一轮做（会让 FI 的游戏内记录作废），写进 08 的遗留项。
