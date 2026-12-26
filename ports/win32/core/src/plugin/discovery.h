#pragma once
#include <string>
#include <vector>

namespace ddc {

struct PluginCandidate {
    std::wstring path;
    std::wstring name;
    bool forced = false;
};

struct DiscoveryResult {
    std::vector<PluginCandidate> candidates;
    std::vector<std::wstring> notes;
};

// The bundled Win32 host: look only beside the supplied game binDir, never in Workshop or other mods.
DiscoveryResult DiscoverPlugins(const std::wstring& binDir);

}  // namespace ddc
