// Included inside BrCallEvents. Normal-return markers, not inferred gameplay
// outcomes. The SDK cannot access a raw pointer, select a target or cancel.
    enum Flow : unsigned { Skill, Hit, Miss, Round, QueueScan, Restore, Retreat, Skip, Effect, FlowCount };
    static inline constexpr const char* flowNames[]{DD_BR_FLOW_TOPICS};
    static_assert(FlowCount == std::size(flowNames) && FlowCount == std::size(dd_port::br_flow));
    static inline void* forward[FlowCount]{};
    Topic* flows[FlowCount]{};
    unsigned rounds = 0;

    void RegisterFlow()
    {
        for (unsigned i = 0; i < FlowCount; ++i) {
            std::vector<FieldDesc> fields{{"name", DD_FIELD_STRING}};
            if (i == Retreat) fields.push_back({"accepted", DD_FIELD_BOOL});
            flows[i] = hub.AddTopic(flowNames[i], TopicKind::Semantic, std::move(fields), false, false);
            if (flows[i]) flows[i]->hooked = true;
        }
    }

    static void Marker(Flow id, bool accepted = false) noexcept
    {
        auto* ctx = current;
        if (!ctx || ctx->hub.Depth()) return;
        if (id == Round) ++ctx->rounds;
        try {
            auto* t = ctx->flows[id];
            if (!t || t->gated || !ctx->eligible() || !ctx->hub.SubscriberCount(t)) return;
            Slot fields[2]{};
            fields[0].v.s = flowNames[id];
            fields[1].v.b = accepted;
            fields[0].set = fields[1].set = true;
            Payload event{t, fields, 0, GetCurrentThreadId()};
            ++t->dispatchCount;
            ctx->hub.Dispatch(t, event);
        } catch (...) { current = nullptr; }
    }

    template<Flow F, class... Args>
    static void __thiscall Process(void* battle, Args... args)
    {
        static_assert(dd_port::br_flow[F].cleanup == sizeof...(Args) * sizeof(Word));
        auto* ctx = current;
        const auto prior = ctx ? ctx->rounds : 0;
        reinterpret_cast<void(__thiscall*)(void*, Args...)>(forward[F])(battle, args...);
        if (ctx && current == ctx && battle && (F != QueueScan || ctx->rounds == prior)) Marker(F);
    }
    static bool __thiscall TryRetreat(void* battle)
    {
        const auto result = reinterpret_cast<bool(__thiscall*)(void*)>(forward[Retreat])(battle);
        if (battle) Marker(Retreat, result);
        return result;
    }
    static void __stdcall SkipSkill(void* actor)
    {
        reinterpret_cast<void(__stdcall*)(void*)>(forward[Skip])(actor);
        if (actor) Marker(Skip);
    }
public:
    static void ApplyMiss(void* battle, void* attack, void* row)
    {
        reinterpret_cast<void(__stdcall*)(void*, void*)>(forward[Miss])(attack, row);
        if (battle && attack && row) Marker(Miss);
    }
    static void ApplyEffect(void* rng, void* performer, void* target, const void* def, float roll,
                            bool crit, float scale, int source, Word data, void* result)
    {
        game::br::ForwardEffectInternal(forward[Effect], rng, performer, target, def, roll, crit, scale, source, data, result);
        if (def && result) Marker(Effect); // borrowed result: never free or read this vector
    }
private:
    void StartFlow(SystemDeps& deps, const game::check::ImageView& view, std::uint8_t* base)
    {
        using namespace game::br;
        void* const bodies[]{reinterpret_cast<void*>(&Process<Skill, Word, Word, Word, Word>),
            reinterpret_cast<void*>(&Process<Hit, Word, Word>), reinterpret_cast<void*>(&ApplyMissEntry),
            reinterpret_cast<void*>(&Process<Round>), reinterpret_cast<void*>(&Process<QueueScan>),
            reinterpret_cast<void*>(&Process<Restore, Word>), reinterpret_cast<void*>(&TryRetreat),
            reinterpret_cast<void*>(&SkipSkill), reinterpret_cast<void*>(&EffectInternalEntry)};
        static_assert(std::size(bodies) == FlowCount);
        for (unsigned i = 0; i < FlowCount; ++i) {
            auto* t = flows[i];
            if (!t || t->gated) continue;
            if (!hub.SubscriberCount(t)) { hub.Gate(t, "BR flow requires a startup subscriber"); continue; }
            const auto& pin = dd_port::br_flow[i];
            bool ok = !forward[i] && pin.size >= 5 && pin.size <= sizeof(pin.entry) && view.InText(pin.body) &&
                view.InText(pin.body + pin.size - 1) && !std::memcmp(base + pin.body, pin.entry, pin.size) &&
                view.InText(pin.end) && (pin.cleanup ? (view.InText(pin.end + 2) && base[pin.end] == 0xc2 &&
                base[pin.end + 1] == pin.cleanup && !base[pin.end + 2]) : base[pin.end] == 0xc3);
            if (i == Miss) {
                constexpr auto ret = dd_port::br_miss_return;
                std::int32_t distance{};
                ok = ok && view.InText(ret) && view.InText(ret - 5) && base[ret - 5] == 0xe8;
                if (ok) {
                    std::memcpy(&distance, base + ret - 4, 4);
                    ok = static_cast<std::int64_t>(ret) + distance == pin.body;
                    if (ok) missCallerReturn = reinterpret_cast<std::uintptr_t>(base + ret);
                }
            }
            if (i == QueueScan && !forward[Round]) ok = false;
            if (ok) {
                hook::InlineRequest req{flowNames[i], base + pin.body, pin.entry, pin.size, 0, bodies[i], &forward[i], false};
                ok = deps.hooks->InstallInline(hook::kCoreOwner, req).result == hook::Result::Ok;
            }
            if (!ok) hub.Gate(t, "BR flow identity, ABI or required boundary unavailable");
            deps.log(ok ? DD_LOG_INFO : DD_LOG_WARN, std::string(ok ? "[BR-FLOW] READY " : "[BR-FLOW] UNAVAILABLE ") + flowNames[i]);
        }
    }
