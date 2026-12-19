#pragma once
// 新协议插件的发现：目录顺序、启用状态和同名去重都和加载器的旧式路径一致。
// 只读 PE 导出表判断协议，不加载 DLL。
//
// 调用在游戏主线程上（CreateAppSystems 的 hook 里），所以不逐级枚举 mods 和创意工坊：除了强制目录 mods\DD Mod Lib，要加载的 DLL
// 都在 DDModLoader.cfg 里写着 1，只看那些路径。路径要落在加载器会扫描的目录（mods、创意工坊、extra_mods.cfg）里才算。
// 没启用的 DLL 在这里看不到，「跳过（未启用）」由加载器的日志写（它在自己的线程上扫描同样的目录）。

#include <string>
#include <vector>

namespace ddc {

struct PluginCandidate {
    std::wstring path;      // 完整路径
    std::wstring name;      // 文件名
    bool forced = false;    // 来自 DD Mod Lib
};

struct DiscoveryResult {
    std::vector<PluginCandidate> candidates;
    std::vector<std::wstring> notes;  // 跳过等信息，写日志用
};

// 加载器定义的排除名单，复制一份，保持一致
bool IsExcludedDllName(const std::wstring& lowerName);

DiscoveryResult DiscoverPlugins(const std::wstring& gameRoot);

}  // namespace ddc
