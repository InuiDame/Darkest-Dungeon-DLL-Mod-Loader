# GUI 浅色现代化改造 + DLL 静态风险提示

本文单独记录本次改动。按此前约定，**未修改 CLAUDE.md**，也未改动其他 AI 工作文件。

- 日期：2026-12-18
- 范围：仅源码与 GUI 构建产物；**未重新打包安装包、未部署到真实安装**。
- 用户选择的实现路线：浅色现代化风格（非深色 RimSort 完全重绘）、保留全部既有功能、风险分析为"导入表 + 字符串扫描"、交付范围到"代码 + 构建 + 说明文件"。

---

## 1. 新增：DLL 静态风险扫描模块

**新文件**：`common/dll_risk.h`（header-only，无新增依赖）

能力：只读 DLL 文件内容（不加载、不执行、不触发 DllMain），做两类静态分析。

- **PE 导入表解析**：同时支持 PE32 / PE32+，提取导入的 DLL 名与函数名（含通过序号以外的具名导入）。
- **可打印字符串扫描**：扫描上限 96 MB，提取长度 5~512 的 ASCII 串，最多 20 万条。

识别的风险类别（每类给出等级 + 具体命中依据）：

| 类别 | 等级 | 依据示例 |
|---|---|---|
| 网络通信 / 数据传输 | 留意（有导入 API）/ 提示（仅字符串 URL） | `ws2_32.dll`、`connect`、`HttpSendRequest`、URL / IP 字面量 |
| 进程注入 / 内存篡改 | 高危 | `WriteProcessMemory`、`CreateRemoteThread`、VirtualAllocEx 等核心注入 API |
| 键盘记录 / 输入钩子 | 高危 | `SetWindowsHookEx`、`GetAsyncKeyState`、`GetRawInputData` |
| 注册表 / 开机自启动 | 留意；配合 Run 字符串升高危 | `RegSetValueEx` + `CurrentVersion\Run` 等 |
| 启动外部程序 | 留意 | `WinExec`、`ShellExecute`、`CreateProcess` |
| 加密 / 勒索特征 | 提示 / 高危（命中明确勒索词） | `CryptEncrypt`、`.locked`、`ransomware`、`stratum+tcp` |
| 反调试 / 反分析 | 提示 | `IsDebuggerPresent`、`OutputDebugString` |
| 动态加载 / 隐藏调用 | 提示（插件常见） | `LoadLibrary`、`GetProcAddress` |
| 文件读写 / 删除 | 提示 | `CreateFile`、`WriteFile`、`DeleteFile` |

对外接口：

- `AnalyzeDllBytes(file, size)` —— 纯内存分析，便于单测。
- `AnalyzeDllFile(path)` —— 用 `ReadFile` 读入内存后分析（不用文件映射，规避文件被截断的 SEH 问题）。
- `RiskLevelText(level)` —— 等级中文文案。
- `DllRiskReport` —— 含 `findings`、`importedDlls`、`importedFuncCount`、`Overall()`。

**误报抑制**（实测后收敛）：

- 系统库内嵌的证书吊销 / 架构 URL（microsoft.com/pkiops、oneocsp.microsoft.com、schemas.microsoft.com 等）不计为联网线索。
- `OpenProcess` 单独出现不算注入，必须命中核心注入 API 组合。
- `decrypt` / `encrypted` 在 OpenSSL 等库普遍存在，不作为勒索特征；只保留明确恶意词。
- 纯字符串 URL 只给"提示"，只有导入表命中才升"留意"。
- 版本号（如 `2026.12.18.5`）不会被误判为 IP。

**重要边界**：这是启发式提示，不是杀毒判定。联网与动态加载在 MOD 中很常见；UI 内已显示免责声明。

---

## 2. GUI 浅色现代化改造

**改动文件**：`DDModLoaderGUI/DDModLoaderGUI/DDModLoaderGUI.cpp`

### 保留的既有功能（全部未删）

- cfg 行序驱动的加载顺序；上移 / 下移按钮。
- 同一文件夹 DLL 按 MOD 归类（分组视图）+ 平铺视图切换。
- 勾选启用 / 禁用、全启用 / 全禁用、右键菜单（单 DLL / 整 MOD）。
- 额外 MOD 目录的添加 / 移除。
- 选择游戏目录、自动探测、Steam / 离线版启动（64/32 位选择）。
- 保存配置到 `DDModLoader.cfg`。

### 新增的界面元素

- 顶部筛选按钮：`全部 / 已启用 / 有风险 / 会联网`；右侧搜索框（MOD 名 / DLL 名 / 路径）。
- 列表新增"风险"列，按等级着色（蓝=提示、黄=留意、红=高危、绿=无风险），显示等级 + 项数。
- 右侧风险详情面板：选中 DLL 后显示路径、导入统计、每类风险的等级 / 类别 / 命中依据，以及免责声明。
- 浅色主题配色：窗口背景 `#F5F6F8`，列表白底深灰字，统一 Segoe UI 9 字体。

### 保证数据正确性的重构

搜索 / 筛选会改变列表可见行，若仍用行号直接索引数据会串行。为此引入：

- `g_rows`：ListView 行号 → `g_entries` 数据下标的映射。
- `g_enabledState`：勾选状态的唯一真相源（按规范化路径），过滤切换不丢失隐藏项状态。

`SaveConfigFromList` 按 `g_entries` 全量顺序写盘；`MoveSelected` 交换的是数据下标对应的真实项；分组头统计、`SetModAll`、右键菜单、勾选回写均改用 `g_rows` 映射。

### 构建配置

- `gui_build/xmake.lua`：GUI target 增加 `gdi32` 系统链接（CreateFontIndirect / CreateSolidBrush 需要）。
- `gdi32` 只加在 GUI 构建工程，不改仓库内其他 xmake 配置。

---

## 3. 验证结果

- GUI 编译通过；最终产物 `gui_build/build/windows/x64/releasedbg/DDModLoaderGUI.exe`，561,664 字节，sha256 `4e8a1b5b1d6a0ad933f79d19f7344917d8f42b358b7516d3ddb8ff8c7afba2f5`。
- 二进制内核对：comctl32 v6 manifest 仍内嵌（分组功能未受影响）、InuiDame / GNU GPL v3 版权信息保留、Segoe UI 字体与风险文案已写入。
- 实机截图（`C:\Users\Admin\WorkBuddy\2026-12-02-17-32-04\` 下）：
  - `gui_modern_screenshot.png`：初始布局（分组、勾选、风险列、底部操作栏）。
  - `gui_final_screenshot.png`：选中 DLL 后详情面板显示完整分析。
  - `gui_filter_screenshot.png`：`有风险`筛选生效，仅显示留意 / 高危项。
- 风险模块实测：`DDShield.dll`、`libcrypto-3.dll`、`python3.dll` 等均正确识别，误报经两轮收敛后消除。

---

## 4. 未做 / 后续可选

- 未打包、未部署真实安装（按交付范围约定）。
- 未写针对 `dll_risk.h` 的正式单元测试（目前靠编译冒烟 + 真实 DLL 手工验证）；若要纳入 CI，可在 `tests/unit` 增加构造 PE 字节的用例。
- 详情面板路径较长时会按编辑框宽度折行，属正常显示行为。
