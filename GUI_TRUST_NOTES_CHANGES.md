# GUI 常见 DLL 备注 + MD5 指纹 + 信任名单

本文单独记录本次改动。按此前约定，**未修改 CLAUDE.md**，也未改动其他 AI 工作文件。

- 日期：2026-12-18
- 范围：源码 + GUI 构建产物；**未重新打包安装包、未部署到真实安装**。
- 用户需求：给 `python3.dll` 这类常见 DLL 加"这是什么"的备注，并用 MD5 校验辅助判断安全性。
- 实现路线（用户选定）：内置常见 DLL 备注 + 计算 MD5 + 可编辑信任名单作为比对基准；不伪造"官方权威哈希"，基准由使用者自己确认后锁定。

---

## 1. 为什么这样做（MD5 的正确定位）

单独一串 MD5 值**不能证明安全**——它只是一个 128 位指纹。MD5 能发挥作用的前提是"和一个你认可的基准比对"：

- 你把某个 DLL 记为可信 → 程序把它的 MD5 存进名单。
- 日后该文件被替换、改动或换了版本 → MD5 变化 → 立即告警。

因此本次实现不内置任何"官方哈希白名单"（Python 运行库版本众多，本机样本也不算权威），而是把基准的决定权交给使用者。这是"锁定你确认过的那份"的完整性校验，不是杀毒判定。

---

## 2. 新增模块 `common/dll_trust.h`（header-only，无新依赖）

### MD5
- 纯 C++ 实现（RFC 1321），不依赖 CryptoAPI，便于离线单测。
- `Md5Bytes(data, size)` / `Md5File(path)`（分块读，失败返回空串）。
- 已用标准测试向量（空串 / `a` / `abc` / `message digest` / 字母表等）核对全部正确；真实 DLL 的 MD5 与系统 `md5sum` 逐字节一致（示例：`python3.dll` = `c460c13c3fa9038cf9c5e379b6d91281`）。

### 内置常见 DLL 备注表
按文件名匹配，给出"标题 + 说明"，解释它为什么会命中风险规则。覆盖：

| 文件名 | 备注要点 |
|---|---|
| `python3.dll` / `python3{8,9,10,11,12,13}.dll` | Python 运行库；动态加载、加密、网络 API 属运行库自身能力 |
| `libcrypto-3.dll` / `libssl-3.dll` / `libcrypto-1_1.dll` / `libssl-1_1.dll` | OpenSSL 加密/SSL/TLS 库；命中加密、网络 API 属本职功能 |
| `vcruntime140.dll` / `vcruntime140_1.dll` / `msvcp140.dll` | 微软 VC++ 运行库；通用 API 命中属正常 |
| `fmod*.dll` / `fmodstudio*.dll` / `sdl2.dll` / `dbghelp.dll` | 音频、多媒体、调试帮助库等游戏常见组件 |

匹配不到的 DLL（如 `libffi-8.dll`、`sqlite3.dll`）显示"（无内置备注）"，不强行解释。

### 信任名单
- `TrustEntry { fileName, md5, note }`。
- `LoadTrustList(path)` / `SaveTrustList(path, list)`：UTF-8 文本，每行 `md5|文件名|备注`（`#` 开头为注释，备注可省略）；写入走临时文件 + 替换，避免半截写入损坏名单。
- `ClassifyTrust(list, md5, fileName)` 返回三态：
  - `Unknown`（未记录，中性）
  - `Trusted`（MD5 命中名单）
  - `Changed`（文件名在名单但 MD5 不符 → 可能替换/篡改/版本升级）

---

## 3. GUI 集成 `DDModLoaderGUI/DDModLoaderGUI/DDModLoaderGUI.cpp`

- 新增"信任"列（风险列右侧），按三态着色：绿=已验证、红=已变更、灰=未记录。
- 详情面板顶部（先看"是谁、可信否"）：信任状态、MD5、内置组件备注；其后才是原有的导入统计与风险分析。
- 底部新增三个按钮：
  - **记为可信**：把选中 DLL 的 MD5 写入名单（同名不同哈希会替换，起到"重新确认版本"作用）。
  - **移除信任**：从名单删除该 DLL。
  - **导出名单**：在游戏根目录生成带时间戳的 `DDModLoader.trust-YYYYMMDD-HHMMSS.txt` 副本，便于备份/分享。
- 名单文件位置：游戏根目录 `DDModLoader.trust.txt`（可用记事本直接编辑）。
- 数据正确性：信任信息按规范化路径懒加载 + 全局缓存（`g_trustCache`），名单变更后 `RefreshTrustStates()` 统一失效；勾选状态 `g_enabledState` 与行映射 `g_rows` 逻辑未改。

---

## 4. 验证结果

- GUI 编译通过，产物 `gui_build/build/windows/x64/releasedbg/DDModLoaderGUI.exe`，599,552 字节，sha256 `8c73195b94fc1e0eb113eada1defa1b745bbc15967035e0944b563781013e742`。
- 二进制内核对：新增文案（Python 3 运行库 / 信任状态 / 记为可信 / DDModLoader.trust / MD5）均以 UTF-16 写入。
- 实机截图（工作区 `C:\Users\Admin\WorkBuddy\2026-12-02-17-32-04\`）：
  - `gui_trust_screenshot.png`：整体布局，4 个筛选按钮 + 风险列 + 信任列（python3.dll 绿"已验证✓"）+ 底部 3 个信任按钮。
  - `gui_trust_add_result.png`：点"记为可信"后的成功消息框 + 信任列变绿。
  - `gui_trust_changed2.png`：名单写入错误 MD5 后，信任列红色"已变更⚠" + 详情面板同步显示。
- 离线测试：`notecheck` 验证三态分类（Trusted=1 / Changed=2 / Unknown=0）与备注命中均正确。

> 验证用的 `DDModLoader.trust.txt` 已从真实游戏目录删除，未留下测试残留。

---

## 5. 边界与未做

- **MD5 不是防篡改强保证**：故意构造的同哈希替换无法检测；本功能用于发现"意外改动/版本变化/普通替换"，足够日常使用。若需更强保证可后续扩展 SHA-256。
- 信任名单按**文件名**匹配：不同目录的同名 DLL 会共用一条记录。当前 MOD 结构下文件名基本唯一，如日后再现同名冲突可扩展为"路径 + 文件名"键。
- **未打包、未部署真实安装**（按交付范围约定）。
- 未写正式单元测试到 `tests/`（目前靠离线测试程序 + 实机验证）；若纳入 CI 可在 `tests/unit` 增加 MD5 向量与 `ClassifyTrust` 用例。
