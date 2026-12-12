#include "discovery.h"
#include "../../../common/runtime_profile.h"

namespace ddc {

DiscoveryResult DiscoverPlugins(const std::wstring& binDir)
{
    DiscoveryResult result;
    const auto path = binDir + dd_port::plugin_path;
    if (binDir.empty() || !dd_port::MatchesPin(path, dd_port::plugin_sha1)) {
        result.notes.emplace_back(L"[DDPort] Bundled plugin missing or mismatched; no plugin selected.");
        return result;
    }
    result.candidates.push_back({path, dd_port::plugin_name, true});
    return result;
}

}  // namespace ddc
