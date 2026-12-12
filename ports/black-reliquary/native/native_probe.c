/* Neutral SDK observer. Only the two startup topics are mandatory. */
#include <dd/dd_api.h>

static const DDLogService *log_service;
static const DDEventsService *events;
static DDPluginHandle plugin;
static const char *const topics[] = {"native.LocalizationAvailableEvent", "native.BattleCreatedEvent"};

static bool equal(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

#include "call_probe.inc"

static void DD_CALL observe(DDEvent *event, void *user) {
    const char *topic = user;
    const char *name = 0;
    void *payload = 0;
    if (!equal(events->event_topic(event), topic) || events->event_flags(event) != 0 ||
        !events->event_origin_thread(event) || events->get_pointer(event, "raw", &payload) != DD_EV_E_NOT_FOUND ||
        events->set_string(event, "name", "test") != DD_EV_E_READ_ONLY ||
        events->cancel(event) != DD_EV_E_NOT_CANCELLABLE ||
        events->get_string(event, "name", &name) != DD_EV_OK || !equal(name, topic + 7)) {
        log_service->write(plugin, DD_LOG_ERROR, "BR native event did not satisfy the read-only SDK contract");
        return;
    }
    log_service->write(plugin, DD_LOG_INFO, topic);
}

DD_EXPORT bool DD_CALL DDPlugin_Query(DDPluginInfo *info) {
    if (!info || info->size < sizeof(*info)) return false;
    info->abi_version = DD_ABI_VERSION;
    info->name = "BRNativeTest";
    info->version = DD_VERSION_MAKE(0, 1, 0);
    info->dep_count = 0;
    info->deps = 0;
    return true;
}

DD_EXPORT bool DD_CALL DDPlugin_Load(const DDApi *api) {
    if (!api || api->size < sizeof(*api) || api->abi_version != DD_ABI_VERSION || !api->query || !api->plugin) return false;
    plugin = api->plugin;
    log_service = api->query(DD_SERVICE_LOG, DD_SERVICE_LOG_VERSION);
    events = api->query(DD_SERVICE_EVENTS, DD_SERVICE_EVENTS_VERSION);
    if (!log_service || log_service->header.size < sizeof(*log_service) || !log_service->write ||
        !events || events->header.size < sizeof(*events) || !events->subscribe || !events->unsubscribe ||
        !events->event_topic || !events->get_string || !events->event_flags || !events->event_origin_thread ||
        !events->get_pointer || !events->set_string || !events->cancel ||
        api->query(DD_SERVICE_TASK, DD_SERVICE_TASK_VERSION) || api->query(DD_SERVICE_LIFECYCLE, DD_SERVICE_LIFECYCLE_VERSION) ||
        api->query(DD_SERVICE_GAME_INFO, DD_SERVICE_GAME_INFO_VERSION) ||
        api->query(DD_SERVICE_HOOK, DD_SERVICE_HOOK_VERSION) || api->query(DD_SERVICE_GAME, DD_SERVICE_GAME_VERSION) ||
        api->query(DD_SERVICE_COMBAT, DD_SERVICE_COMBAT_VERSION) || api->query(DD_SERVICE_PERSIST, DD_SERVICE_PERSIST_VERSION)) return false;
    DDEventOptions opt = {sizeof(opt), 0, DD_EVENT_SCOPE_CAMPAIGN, 0};
    for (; opt.scope <= DD_EVENT_SCOPE_BATTLE; ++opt.scope) {
        const DDEventSubId rejected = events->subscribe(plugin, topics[0], observe, (void*)topics[0], &opt);
        if (rejected) {
            events->unsubscribe(plugin, rejected);
            return false; // Non-plugin scopes need lifecycle events not supplied by BR yet.
        }
    }
    const DDEventSubId first = events->subscribe(plugin, topics[0], observe, (void*)topics[0], 0);
    if (!first) return false;
    if (!events->subscribe(plugin, topics[1], observe, (void*)topics[1], 0)) {
        events->unsubscribe(plugin, first);
        return false;
    }
    const DDBrCatalog *catalog = api->query(DD_SERVICE_BR_CATALOG, DD_SERVICE_BR_CATALOG_VERSION);
    if (!catalog || catalog->header.size < sizeof(*catalog) || !catalog->count || !catalog->name ||
        api->query(DD_SERVICE_BR_CATALOG, DD_SERVICE_BR_CATALOG_VERSION + 1) ||
        catalog->count(DD_ENUM_STAT) != 88 || catalog->count(DD_ENUM_SOURCE) != 34 ||
        catalog->count(DD_ENUM_RULE) != 48 || catalog->count(DD_ENUM_DURATION) != 11 ||
        !equal(catalog->name(DD_ENUM_RULE, 40), "is_actor_status") || !equal(catalog->name(DD_ENUM_DURATION, 10), "after_round") ||
        catalog->name(DD_ENUM_STAT, 88) || catalog->name(DD_ENUM_RULE, 48) || catalog->count(4) || catalog->name(4, 0)) return false;
    log_service->write(plugin, DD_LOG_INFO, "BR catalog 88/34/11/48");
    static const char *const extra[] = {DD_BR_EXTRA_TOPICS};
    if (!events->get_int || !events->get_float || !events->set_float || !events->get_bool) return false;
    for (unsigned i = 0; i < sizeof(flows) / sizeof(*flows); ++i) {
        if (!events->subscribe(plugin, flows[i], observed_flow, (void*)flows[i], 0))
            log_service->write(plugin, DD_LOG_WARN, "BR optional flow unavailable");
    }
    for (unsigned i = 0; i < sizeof(extra) / sizeof(*extra); ++i) {
        if (!events->subscribe(plugin, extra[i], observe, (void*)extra[i], 0))
            log_service->write(plugin, DD_LOG_WARN, "BR optional native topic unavailable");
    }
    for (unsigned i = 0; i < sizeof(calls) / sizeof(*calls); ++i) {
        if (!events->subscribe(plugin, calls[i], observed_call, (void*)calls[i], 0))
            log_service->write(plugin, DD_LOG_WARN, "BR optional call unavailable");
    }
    return true;
}
