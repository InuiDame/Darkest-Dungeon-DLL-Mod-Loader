# GUI 加载顺序调整：改动说明

日期：2026-12-18
范围：`D:\workplace\DD.ModLoader`
说明：本次改动未写入 `CLAUDE.md`。

## 目标

让配置工具可以调整非内置 DLL 的加载顺序，并且这个顺序在加载器和 DDCore 里真正生效。

## 设计

`DDModLoader.cfg` 的行序就是加载顺序。每行格式仍是 `<0|1>|<DLL 完整路径>`，没有新增配置文件或字段：

- GUI「上移 / 下移」交换选中项与相邻项，按交换后的行序重写 cfg。
- 加载器扫描完所有 DLL 后，按 cfg 行序统一加载。
- DDCore 发现新协议插件后，按同一份 cfg 行序排序再加载。
- `mods\DD Mod Lib` 里的预制 DLL 仍最先强制加载，不受 cfg 控制。

安全语义不变：没有出现在 cfg 里的 DLL 默认不加载；显式 `0|` 是禁用；顺序表与启用表同源。

## 改动文件

| 文件 | 改动 |
| --- | --- |
| `common/dll_config.h` | 新增 `DllConfigOrder`：按 cfg 行序保存规范化路径，重复行保留首次位置；`LoadDllConfigOrder` 与 `LoadDllConfig` 读同一份文件。 |
| `DDModLoaderGUI/DDModLoaderGUI/DDModLoaderGUI.cpp` | 列表按 cfg 行序显示，新增「顺序」列和「上移 / 下移」按钮；移动时先按原索引取勾选状态再交换、重写 cfg、刷新列表；底部按钮区改为三行。 |
| `loader/dllmain.cpp` | 新增 `PendingDll` 与 `LoadPendingDlls`：普通 DLL 先收集，扫描结束后按 cfg 行序加载；预制 DLL 仍走原来的立即强制加载路径。 |
| `core/src/plugin/discovery.cpp` | 新协议插件候选按 cfg 行序排序，强制目录插件仍在最前。 |
| `tests/unit/guard_tests.cpp` | 对照枚举同步按 cfg 行序排序，保持与 `DiscoverPlugins` 的严格顺序比对有效。 |
| `tests/unit/test_main.cpp` | 新增 `TestDllConfigOrder`，覆盖行序、规范化、去重和未列出返回 max。 |

## 使用方式

1. 打开配置工具，列表里新增的「顺序」列显示当前加载序号。
2. 选中一行，点「上移」或「下移」；改动会立即写入 cfg，并刷新列表。
3. 点「保存」可把当前勾选状态与顺序一并写入 cfg；从 GUI 启动游戏也会自动保存。
4. 预制 DLL（`DD Mod Lib`）不出现在列表里，无法调整顺序。

## 验证

- `dd_core_tests`：2747 项检查，失败 0，跳过 1 组。
- `dd_loader_tests`：638 项检查，失败 0，跳过 0 组。
- 三个发布目标均构建成功：GUI、加载器 DLL、DDCore DLL。

## 备注

- 本文件只记录本次改动；项目的架构、约定与工作说明仍以原有文档为准。
- 尚未重新打包安装包，也未部署到真实安装目录；需要发布时再单独执行。
