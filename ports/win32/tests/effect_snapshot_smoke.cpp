// The fixture includes the actual DD1 EffectApplyDetour body (either source tree).
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {
struct Actor { float hp, stress; };
struct Effect { char name[64]; std::uint8_t swap; float stress, heal; };
constexpr auto kActorHp = offsetof(Actor, hp), kActorStress = offsetof(Actor, stress);
constexpr auto kEffectName = offsetof(Effect, name), kEffectNameCap = sizeof(Effect::name);
constexpr auto kEffectSwap = offsetof(Effect, swap), kEffectStress = offsetof(Effect, stress), kEffectHeal = offsetof(Effect, heal);
enum { EF_performer, EF_target, EF_effect, EF_item, EF_source, EF_stressAmt, EF_healAmt, EF_stress, EF_hp,
    EF_name, EF_stressAfter, EF_hpAfter, EF_cancelled, kMaxFields };
enum { DD_EVENT_F_PRE, DD_EVENT_F_POST };
struct Slot { union {void* p; int i; float f; bool b; const char* s;} v; bool set; };
struct Payload { Slot* slots{}; int flags{}; unsigned originThread{}; bool allowWrite{}, cancelled{}; };
struct Topic { bool enabled; };
struct Hub {
    int pre{}, post{};
    bool cancel{};
    Slot observed[kMaxFields]{};
    void Dispatch(Topic*, Payload& p) {
        if (p.flags == DD_EVENT_F_PRE) { ++pre; p.cancelled = cancel; }
        else { ++post; std::memcpy(observed, p.slots, sizeof(observed)); }
    }
};
using EffectFn = void (__fastcall*)(void*, void*, void*, const void*, void*, float, bool, float, int, unsigned, void*, bool, bool);
struct Context { struct { EffectFn effect; } orig; Topic* effectPre; Topic* effectPost; Hub* hub; };
Context* g_ctx;
int calls;
bool lateSubscribe;

bool IsMain() { return true; }
void LogNonMainOnce(const char*) {}
bool Dispatchable(Topic* topic) { return topic && topic->enabled; }
bool PreAllowed(Topic* topic) { return Dispatchable(topic); }
float ReadFloat(const void* p, std::size_t offset) {
    float value;
    std::memcpy(&value, static_cast<const std::uint8_t*>(p) + offset, sizeof(value));
    return value;
}
unsigned GetCurrentThreadId() { return 1; }

void __fastcall Original(void*, void* performer, void* target, const void* effect, void*, float, bool, float,
    int, unsigned, void*, bool, bool)
{
    auto* actor = static_cast<Actor*>(static_cast<const Effect*>(effect)->swap ? performer : target);
    actor->hp += 5.0f;
    actor->stress += 6.0f;
    if (lateSubscribe) g_ctx->effectPost->enabled = true;
    ++calls;
}

// Win32 transport is checked separately with the real naked thunks; only the detour's logic is isolated here.
#define DD_EFFECT_ORIG(fn, ...) (fn)(__VA_ARGS__)
#include "effect_snapshot_body.inc"
#undef DD_EFFECT_ORIG

bool Check(bool before, bool after, bool swap, bool cancel, bool late)
{
    Actor target{10.0f, 40.0f}, performer{10.0f, 40.0f};
    Effect effect{"test", static_cast<std::uint8_t>(swap), 6.0f, 5.0f};
    Topic pre{before}, post{after};
    Hub hub{};
    hub.cancel = cancel;
    calls = 0; lateSubscribe = late;
    Context context{{Original}, &pre, &post, &hub};
    g_ctx = &context;
    EffectApplyDetour(nullptr, &performer, &target, &effect, nullptr, 0.5f, false, 1.0f, 3, 0, nullptr, false, false);
    const bool expectPost = after || (late && !cancel);
    if (hub.pre != static_cast<int>(before) || hub.post != static_cast<int>(expectPost) ||
        calls != static_cast<int>(!cancel)) return false;
    if (!expectPost) return true;
    const Slot* s = hub.observed;
    const bool ok = s[EF_target].v.p == (swap ? &performer : &target) &&
        s[EF_hp].set && s[EF_hpAfter].set && s[EF_stress].set && s[EF_stressAfter].set &&
        s[EF_hp].v.f == 10.0f && s[EF_hpAfter].v.f == (cancel ? 10.0f : 15.0f) &&
        s[EF_stress].v.f == 40.0f && s[EF_stressAfter].v.f == (cancel ? 40.0f : 46.0f) && s[EF_cancelled].v.b == cancel;
    if (!ok) std::printf("FAIL: reported HP %.0f/%.0f, stress %.0f/%.0f (before/after)\n",
                        s[EF_hp].v.f, s[EF_hpAfter].v.f, s[EF_stress].v.f, s[EF_stressAfter].v.f);
    return ok;
}
}

int main()
{
    if (!Check(false, true, false, false, false)) return 1; // reported defect: only effect.post
    if (!Check(true, true, true, false, false)) return 3;
    if (!Check(true, true, false, true, false)) return 4;
    if (!Check(false, false, false, false, false)) return 5;
    if (!Check(false, false, true, false, true)) return 6; // first observer subscribes inside the original
    std::puts("PASS: effect snapshots before/after, swapped actors, cancellation and late post subscription.");
}
