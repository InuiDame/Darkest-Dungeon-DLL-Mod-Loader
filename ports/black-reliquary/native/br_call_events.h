#pragma once
#if !defined(DD_BR_OBSERVER) || !defined(_M_IX86)
#error Only the pinned BR Steam x86 playtest supports passive actor calls
#endif
#include <dd/br_observe.h>
#include "combat_abi.h"
#include <cmath>
#include <bit>
#include <type_traits>

namespace ddc::events {
// No actor, roster, effect or Battle reads here. Copy only scalar arguments
// and normal floating returns. The profile has no plugin-supplied detours.
class BrCallEvents {
    using Word = std::uint32_t;
    static inline constexpr const char* names[]{DD_BR_CALL_TOPICS};
    static constexpr size_t count = std::size(names);
    static_assert(count == 10 && count == std::size(dd_port::br_calls));
    static inline void* original[count]{}; // written once at AppReady, before the load workers
    static inline thread_local BrCallEvents* current = nullptr;
    Topic* topics[count]{};
    Hub& hub;
    std::function<bool()> eligible;
    bool busy = false;
#include "br_flow.inc"

    void Post(size_t i, Word bits, float returned) noexcept
    {
        try {
            const float input = i >= 8 ? 0 : std::bit_cast<float>(bits);
            auto* t = topics[i];
            if (!std::isfinite(input) || !std::isfinite(returned) || !eligible() || t->gated || !hub.SubscriberCount(t)) return;
            Slot fields[2]{};
            if (i >= 8) fields[0].v.i = bits;
            else fields[0].v.f = input;
            fields[1].v.f = returned;
            fields[0].set = fields[1].set = true;
            Payload e{t, fields, 0, GetCurrentThreadId()};
            ++t->dispatchCount;
            hub.Dispatch(t, e);
        } catch (...) {
            current = nullptr; // never re-enter plugin delivery after an observer failure
        }
    }

    // The original game pushes whole DWORDs, including nonzero high bytes on
    // boolean arguments. Forward all bits. Monster's hero-mode delegation is a
    // direct call, not another virtual dispatch. Never attach to both bodies.
    template<size_t I, class Result, class... Tail>
    static Result __thiscall Call(void* self, Word rng, Word amount, Tail... tail)
    {
        using Fn = Result(__thiscall*)(void*, Word, Word, Tail...);
        static_assert(dd_port::br_calls[I].words == 2 + sizeof...(tail));
        auto fn = reinterpret_cast<Fn>(original[I]);
        auto* ctx = current;
        if (!ctx || ctx->busy || ctx->hub.Depth()) return fn(self, rng, amount, tail...);
        struct Reset { bool& flag; ~Reset() { flag = false; } } reset{ctx->busy};
        ctx->busy = true;
        auto result = fn(self, rng, amount, tail...);
        if (current == ctx) {
            if constexpr (I >= 8) ctx->Post(I, result, 0);
            else if constexpr (std::is_same_v<Result, float>) ctx->Post(I, amount, result);
            else ctx->Post(I, amount, 0); // never expose or interpret damage EAX
        }
        return result;
    }

public:
    explicit BrCallEvents(Hub& h) : hub(h)
    {
        RegisterFlow();
        for (size_t i = 0; i < count; ++i) {
            std::vector<FieldDesc> fields{{"input", DD_FIELD_FLOAT}};
            if (i >= 8) fields = {{"guid", DD_FIELD_INT}};
            else if (i > 1) fields.push_back({"returned", DD_FIELD_FLOAT});
            topics[i] = h.AddTopic(names[i], TopicKind::Semantic, std::move(fields), false, false);
            if (topics[i]) topics[i]->hooked = true;
        }
    }
    void Retire()
    {
        if (current == this) current = nullptr;
        for (auto* topic : flows) if (topic && !topic->gated) hub.Gate(topic, "BR observer retired");
        for (auto* topic : topics) if (topic && !topic->gated) hub.Gate(topic, "BR observer retired");
    }
    ~BrCallEvents() { if (current == this) current = nullptr; }

    void Start(SystemDeps& deps, std::function<bool()> gate)
    {
        if (!deps.hooks || !deps.exe || current || GetCurrentThreadId() != deps.mainThread) return Retire();
        auto* base = reinterpret_cast<std::uint8_t*>(deps.exe);
        game::check::ImageView view;
        std::string error;
        if (!game::check::DescribeImage(base, reinterpret_cast<std::uintptr_t>(base), &view, &error)) return Retire();
        void* const entries[]{
            reinterpret_cast<void*>(&Call<0, void*, Word, Word, Word, Word, Word>),
            reinterpret_cast<void*>(&Call<1, void*, Word, Word, Word, Word, Word>),
            reinterpret_cast<void*>(&Call<2, float, Word, Word, Word, Word>),
            reinterpret_cast<void*>(&Call<3, float, Word, Word, Word, Word>),
            reinterpret_cast<void*>(&Call<4, float, Word, Word>), reinterpret_cast<void*>(&Call<5, float, Word, Word>),
            reinterpret_cast<void*>(&Call<6, float, Word, Word>), reinterpret_cast<void*>(&Call<7, float, Word, Word>),
            reinterpret_cast<void*>(&Call<8, Word, Word>), reinterpret_cast<void*>(&Call<9, Word, Word>)};
        static_assert(std::size(entries) == count);
        eligible = std::move(gate);
        for (size_t i = 0; i < count; ++i) {
            auto* t = topics[i];
            if (!t || t->gated) continue;
            if (!hub.SubscriberCount(t)) { hub.Gate(t, "BR calls require a startup subscriber"); continue; }
            const auto& pin = dd_port::br_calls[i];
            const auto* section = view.SectionOf(pin.slot);
            const bool valid = !original[i] && !(pin.slot & 3) && pin.slot + 4 <= view.size && section &&
                !std::strcmp(section, ".rdata") && view.InText(pin.body) && view.InText(pin.body + 4) &&
                !std::memcmp(base + pin.body, pin.prefix, 5) && view.InText(pin.exit) && view.InText(pin.exit + 2) &&
                base[pin.exit] == 0xc2 && base[pin.exit + 1] == 4 * pin.words && base[pin.exit + 2] == 0;
            if (!valid || *reinterpret_cast<void* const*>(base + pin.slot) != base + pin.body) {
                hub.Gate(t, "BR actor call identity/ABI mismatch");
                deps.log(DD_LOG_WARN, std::string("[BR-CALL] MISMATCH ") + names[i]);
                continue;
            }
            hook::VtableRequest req{names[i], reinterpret_cast<void**>(base + pin.slot), base + pin.body, 0, entries[i], &original[i]};
            const auto result = deps.hooks->InstallVtable(hook::kCoreOwner, req);
            if (result.result != hook::Result::Ok) {
                hub.Gate(t, "BR actor call unavailable");
                deps.log(DD_LOG_WARN, std::string("[BR-CALL] UNAVAILABLE ") + names[i]);
                continue;
            }
            deps.log(DD_LOG_INFO, std::string("[BR-CALL] READY ") + names[i]);
        }
        StartFlow(deps, view, base);
        current = this;
    }
};
} // namespace ddc::events

namespace ddc::game::br {
void __fastcall DispatchApplyMiss(void* battle, void*, void* attack, void* row)
{
    events::BrCallEvents::ApplyMiss(battle, attack, row);
}
void __fastcall DispatchEffectInternal(void* rng, void* performer, void* target, const void* def, float roll,
    bool crit, float scale, int source, std::uint32_t data, void* result)
{
    events::BrCallEvents::ApplyEffect(rng, performer, target, def, roll, crit, scale, source, data, result);
}
} // namespace ddc::game::br
