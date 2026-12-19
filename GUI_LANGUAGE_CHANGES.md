# GUI 多语言支持改动说明（韩 / 日 / 德 / 法）

本文档记录本次为 GUI 与安装包新增四种语言支持的改动，独立于 `CLAUDE.md`。

## 一、改动范围

### 1. GUI 本地化（`DDModLoaderGUI/DDModLoaderGUI/DDModLoaderGUI.cpp`）

- 原有中/英两套 `LocStrings`，现扩展为 **六套**：`kZh`、`kEn`、`kKo`（韩）、`kJa`（日）、`kDe`（德）、`kFr`（法）。
- 所有界面文案均已翻译：窗口标题、列标题、筛选按钮、全部功能按钮、右键菜单、消息框、风险详情面板、信任/MD5 相关提示、加载顺序提示等。
- 风险列的等级文本（`高危/留意/提示/无风险`）与分类文本（`网络通信/数据传输` 等）、扫描错误文本，也在显示层新增 `LocalizeRiskText` 映射，随界面语言切换。
  - **注意**：扫描逻辑本身仍使用 `dll_risk.h` 的原始中文分类名（例如「会联网」筛选依赖 category 原文），显示映射不会改变任何判定行为。
- CJK 语言自动选用系统字体（中文 Microsoft YaHei UI / 韩 Malgun Gothic / 日 Yu Gothic UI），英德法用 Segoe UI，避免缺字。
- 底部按钮宽度调整，避免德语/法语较长文案被截断。

### 2. 语言选择与持久化

- 新增全局 `[View] Language` 配置项，位于 `<GUI exe 目录>\ini\gui.ini`，值为稳定语言码：`zh` / `en` / `ko` / `ja` / `de` / `fr`。
- 启动顺序：优先读 ini 中的语言；未设置时按系统 UI 语言自动选择（中文→zh、韩→ko、日→ja、德→de、法→fr，其余→en）。
- 顶部右侧新增「语言」按钮，点击弹出菜单列出六种语言的本地名称，当前语言打勾。选择后：
  - 立即刷新窗口标题、所有控件文案、列标题、字体、风险详情；
  - 将选择写回 ini，下次启动保持。

### 3. 安装包本地化（`build/installer/DDModLoaderSetup.iss`）

- `[Languages]` 从 2 种扩展为 6 种，使用 Inno Setup 自带的语言文件（`Default.isl` 及 `ChineseSimplified/Korean/Japanese/German/French.isl`）。
- 每种语言补齐 10 条 `CustomMessages`（含游戏目录确认、无效目录、DLL 缺失、文件占用/杀毒拦截诊断、快捷方式与启动项名称）。
- `GetLocalizedAppName` 按安装语言返回对应的应用名称。
- 安装向导语言选择页会列出六语言。

## 二、验证情况

- GUI 用 xmake 重新编译通过；六语言逐一启动截图确认标题、列标题、按钮、风险列、详情面板文案正确。
- 运行时切换：从中文通过语言菜单切到日语，全控件文案即时刷新，ini 正确写入 `Language=ja`。
- 修复过程中发现并修复一处显示映射结构体字段错位导致的越界崩溃（法语启动时触发），已验证六语言均可稳定启动。
- 安装包用 ISCC 编译成功，输出 `Output/DDModLoader_Setup.exe`。
- GUI 测试用的 ini 改动已还原，验证截图/脚本为临时文件，不属于交付物。

## 三、部署与产物

- 新构建加载器版本：`2026.12.19.1`（计数器 +1）。
- Inno Setup 工作目录（打包素材目录）已更新：GUI、加载器 DLL、GPL LICENSE、预制功能说明为本次版本；ISS 含六语言。
- 真实安装已更新：`<游戏根>\DDModLoader\` 下的 GUI 与 DLL；`_windows\win64\dbghelp.dll` 与 `_windowsnosteam\win64\dbghelp.dll` 两处代理 DLL 同步为新版（旧文件均已备份为 `*.bak_prelang_20261219`）。
- DDCore 保持随包已有的 12.13 版本（其源码有未提交改动，未纳入本次发布，避免引入未验证变更）。
- 上述所有二进制的 MD5 在打包目录与真实安装之间逐一对齐。

## 四、边界说明

- 语言切换只影响「显示层」的文案；加载器日志、`DDModLoader.log`、风险扫描规则名仍按原实现记录，不随界面语言变化，便于跨语言排查问题。
- 已记录玩家的信任名单（`DDModLoader.trust.txt`）与折叠分组状态不受语言切换影响。
- 若 ini 里的语言码无效，会回退到系统语言检测，再兜底英文。
