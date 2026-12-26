# Win32 原生移植 / Native x86 ports

这里是两个 **Steam Win32 源码预览版**，不是安装包。根目录的 Win64 工程、SDK 和构建入口保持独立。两个目标都只加载同次构建配套的中性示例，不扫描其他插件，不提供存档服务。尚未在实际游戏中验收。

| 构建目标 | 版本 | 内容 |
| --- | --- | --- |
| [win32](win32/) | 2026.12.12-preview.1 | DD1 加载器、核心、[C ABI](win32/sdk/include/dd/dd_api.h) 和[日志示例](win32/native/native_probe.c)。示例不读写游戏对象。 |
| [black-reliquary](black-reliquary/) | 2026.12.12-observer.1 | 黑圣物只读观察版：[26 个通知和枚举查询](black-reliquary/README.md)。不提供角色快照、战斗写入、存档或 DD1 插件兼容层。 |

The two previews share the x86 runtime, not the Win64 build. Each target has its own layout, signatures and example. The BR observer exposes only logging, read-only events and an enum catalog. These are developer builds, not installers. Game validation is pending.

## 构建和离线测试 / Build and test

需要 Python 3.10+、Visual Studio 2022 的 MSVC x86 工具与 Windows SDK（含 x86 库），以及 PATH 中的 LLVM `clang.exe`、`ld.lld.exe`。在 **x86 Native Tools Command Prompt** 中从仓库根目录运行：

```bat
python -I -B -X utf8 ports/tools/build.py win32 --test --out build/ports/dd1
python -I -B -X utf8 ports/tools/build.py black-reliquary --test --out build/ports/br
```

[构建脚本](tools/build.py)不读取或启动游戏，不安装文件。输出必须是**不存在的新目录**，再次构建请换目录。两个目标都生成同名的 `dbghelp.dll`，不可互相覆盖：

- DD1：`dbghelp.dll`、`DDCore32/DDCore.dll`、`DDCore32/DDNativeTest.dll`。
- 黑圣物：`dbghelp.dll`、`BRCoreDev/BRDDCore.dll`、`BRCoreDev/BRNativeTest.dll`。

`--test` 用独立程序检查 DD1 的效果调用栈、交换目标和前后快照，或检查 BR 的结果所有权、调用约定及九处流程入口的指令长度。测试不证明实机可用。游戏验证请使用独立测试副本，对照无示例时的原版行为，不要覆盖已有安装。报告问题时仅附脱敏后的错误摘要，不提交原始日志、路径、游戏文件或存档。

## 隔离与维护 / Isolation

- [版本表](versions.json)记录初始源码基线和支持的游戏指纹。构建顺序是示例 → 核心 → 加载器。配套指纹写入临时头文件；游戏、示例或核心缺失或错配时不启动该运行时。SHA-1 用于版本匹配，不代替发布者签名。
- 公共 x86 实现在 [win32/core](win32/core/) 和 [win32/loader](win32/loader/)。构建脚本只选择一套 [DD1 配置](win32/profile/) 或 [BR 配置](black-reliquary/profile/)，不会把 BR 文件复制到 DD1 源码中。不要在 `ports/` 顶层放 `xmake.lua`，否则根工程会自动包含它。
- DD1 配置有 297 项布局、117 条运行时依据。BR 启动只启用 14 项布局、23 条依据，其余 286 项显式停用。BR 不加入 DD1 已知版本列表；更新游戏时不能仅替换摘要，需重新核实布局和 ABI。
- 同步上游与移植更新请分开提交。在移植分支暂存文件后运行下列检查；基线应为本次移植改动之前的提交。检查对比的是 **Git 暂存区**，不会替代人工隐私审查和实机测试。

```bat
python -I -B -X utf8 ports/tools/check.py --base origin/main
```

移植沿用原工程的 [MIT 许可](../LICENSE)。仅提交源码、声明、测试和说明；不含游戏本体、模组内容或已编译文件。
