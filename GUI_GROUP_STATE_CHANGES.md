# GUI 分组折叠状态记忆改动说明

## 需求

玩家在 GUI 里折叠某些 MOD 文件夹分组后，下次打开仍保持这些分组的折叠状态，不再每次都全部展开。

## 改动内容

只修改了 `DDModLoaderGUI/DDModLoaderGUI/DDModLoaderGUI.cpp`：

1. **捕获折叠/展开操作**：处理 ListView 的分组状态通知 `LVN_FIRST - 88`（SDK 未公开定义，WinForms / AutoIt 等均使用该通知），从 `NMLVGROUP` 的 `iGroupId`、`uNewState` 判断哪个 MOD 分组被折叠或展开。
2. **按 MOD 名记录，而不是按组 ID**：搜索、筛选会重建列表并改变组 ID，因此内部统一用规范化（忽略大小写）的 MOD 名作为键。
3. **写入 gui.ini**：在游戏配置同级的 `<GUI exe 目录>\ini\gui.ini` 的 `[View]` 段新增 `CollapsedGroups` 键。
   - 值格式：`十六进制(UTF-16 名1);十六进制(UTF-16 名2);...`
   - 每个 UTF-16 单元编码为 4 个小写十六进制字符，避免中文 MOD 名受系统代码页影响。
   - 例如 `arena bosses` 记录为 `006100720065006e0061002000200062006f0073007300650073`。
4. **启动时恢复**：`LoadCollapsedGroups()` 在启动时读取名单，重建分组时把已记录的 MOD 分组初始化为 `LVGS_COLLAPSIBLE | LVGS_COLLAPSED`。
5. **避免误写**：列表刷新/筛选/搜索重建期间（`g_suppressGroupUpdate`）不处理折叠通知，防止把程序自己设置的状态当成玩家操作写回去。

## 默认值与边界

- 没有 `CollapsedGroups` 键、值为空、或该 MOD 未记录在名单里：分组默认展开，与旧行为一致。
- 删除 `CollapsedGroups` 键或删除 `gui.ini`：所有分组恢复默认展开。
- 玩家改了 MOD 文件夹名：旧记录不再匹配，该分组回到默认展开；原记录仍留在 ini 里，可手工删除。
- 折叠状态是 GUI 的视图偏好，与 `DDModLoader.cfg` 的启用状态、加载顺序完全无关。
- 该通知码属于未公开但长期稳定的 ListView 行为；若将来系统变更导致通知不再发出，最坏情况是状态不被记住，不影响正常加载。

## 验证

- GUI 重新编译通过（`gui_build/xmake.lua`，releasedbg）。
- 用临时进程内自测钩子验证：折叠某组后 `gui.ini` 立即写入 `CollapsedGroups`；关闭并重开 GUI 后该组状态为 `LVGS_COLLAPSIBLE | LVGS_COLLAPSED`（0x9），其余组仍为 0x8（仅可折叠、展开）。验证钩子已从代码和产物中移除，测试留下的 ini 与临时文件也已恢复/清理。
- 按此前约定：只交付代码改动、GUI 构建产物和本说明文件，未打包、未部署到真实安装。

## 相关文件

- 修改：`DDModLoaderGUI/DDModLoaderGUI/DDModLoaderGUI.cpp`
- 新增说明：`GUI_GROUP_STATE_CHANGES.md`
- 未修改 `CLAUDE.md`。
