#include <dd/br_observe.h>
/* No CRT imports. Limit numeric formatting to a small signed range. */
int _fltused = 0;
static const char *const calls[] = {DD_BR_CALL_TOPICS};
static const char *const flows[] = {DD_BR_FLOW_TOPICS};
static void DD_CALL observed_flow(DDEvent *event, void *ctx) {
    const char *topic = ctx, *name = 0;
    void *raw = 0;
    bool accepted = false;
    const bool retreat = equal(topic, "br.flow.retreat.post");
    if (!equal(events->event_topic(event), topic) || events->event_flags(event) != DD_EVENT_F_POST ||
        !events->event_origin_thread(event) || events->get_pointer(event, "raw", &raw) != DD_EV_E_NOT_FOUND ||
        events->get_string(event, "name", &name) != DD_EV_OK || !equal(topic, name) ||
        events->get_bool(event, "accepted", &accepted) != (retreat ? DD_EV_OK : DD_EV_E_NOT_FOUND) ||
        events->set_string(event, "name", "test") != DD_EV_E_READ_ONLY || events->cancel(event) != DD_EV_E_NOT_CANCELLABLE) {
        log_service->write(plugin, DD_LOG_ERROR, "BR flow contract failed"); return;
    }
    log_service->write(plugin, DD_LOG_INFO, retreat ? (accepted ? "br.flow.retreat.post accepted=1" : "br.flow.retreat.post accepted=0") : topic);
}
static char *append_text(char *p, const char *s) {
    while (*s) *p++ = *s++;
    return p;
}
static char *append_amount(char *p, double n) {
    if (!(n >= -999999.0 && n <= 999999.0)) return append_text(p, "range");
    if (n < 0) { *p++ = '-'; n = -n; }
    unsigned v = (unsigned)(n * 100.0 + 0.5);
    unsigned div = 10000000;
    while (div > 100 && div > v) div /= 10;
    do {
        if (div == 10) *p++ = '.';
        *p++ = (char)('0' + v / div);
        v %= div;
        div /= 10;
    } while (div);
    return p;
}
static void DD_CALL observed_call(DDEvent *e, void *ctx) {
    const char *topic = ctx;
    const bool damage = equal(topic, calls[0]) || equal(topic, calls[1]);
    void *raw = 0;
    double input, result;
    if (equal(topic, calls[8]) || equal(topic, calls[9])) {
        int64_t guid;
        if (!equal(events->event_topic(e), topic) || events->event_flags(e) != DD_EVENT_F_POST ||
            !events->event_origin_thread(e) || events->get_int(e, "guid", &guid) != DD_EV_OK ||
            guid < 0 || guid > UINT32_MAX || events->get_pointer(e, "target", &raw) != DD_EV_E_NOT_FOUND ||
            events->cancel(e) != DD_EV_E_NOT_CANCELLABLE) {
            log_service->write(plugin, DD_LOG_ERROR, "BR buff call contract failed"); return;
        }
        log_service->write(plugin, DD_LOG_INFO, topic); // do not log actor-local IDs
        return;
    }
    if (!equal(events->event_topic(e), topic) || events->event_flags(e) != DD_EVENT_F_POST ||
        !events->event_origin_thread(e) || events->get_pointer(e, "target", &raw) != DD_EV_E_NOT_FOUND ||
        events->get_float(e, "input", &input) != DD_EV_OK ||
        events->get_float(e, "returned", &result) != (damage ? DD_EV_E_NOT_FOUND : DD_EV_OK) ||
        events->set_float(e, "input", 0) != DD_EV_E_READ_ONLY || events->cancel(e) != DD_EV_E_NOT_CANCELLABLE) {
        log_service->write(plugin, DD_LOG_ERROR, "BR call SDK contract failed");
        return;
    }
    char text[128]; /* fixed topic literals below 40 bytes, two bounded numbers */
    char *p = append_amount(append_text(append_text(text, topic), " input="), input);
    if (!damage) p = append_amount(append_text(p, " returned="), result);
    *p = 0;
    log_service->write(plugin, DD_LOG_INFO, text);
}
