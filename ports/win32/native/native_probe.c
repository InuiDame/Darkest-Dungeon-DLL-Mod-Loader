/* Minimal DD1 SDK example. No game access, subscriptions or save operations. */
#include <dd/dd_api.h>

DD_EXPORT bool DD_CALL DDPlugin_Query(DDPluginInfo *info) {
    if (!info || info->size < sizeof(*info)) return false;
    info->abi_version = DD_ABI_VERSION;
    info->name = "DDNativeTest";
    info->version = DD_VERSION_MAKE(0, 1, 0);
    info->dep_count = 0;
    info->deps = 0;
    return true;
}

DD_EXPORT bool DD_CALL DDPlugin_Load(const DDApi *api) {
    if (!api || api->size < sizeof(*api) || api->abi_version != DD_ABI_VERSION || !api->query || !api->plugin)
        return false;
    const DDLogService *log = api->query(DD_SERVICE_LOG, DD_SERVICE_LOG_VERSION);
    if (!log || log->header.size < sizeof(*log) || !log->write) return false;
    log->write(api->plugin, DD_LOG_INFO, "DD1 Win32 SDK example loaded");
    return true;
}
