#include "combat_abi.h"
#include <cstdio>

namespace br = ddc::game::br;
using Word = std::uint32_t;
static_assert(sizeof(void*) == sizeof(Word));

namespace {
Word tokens[7]{};
Word regs[2]{}, words[8]{};
int calls = 0;
bool received = false;
int effectCase = 0;
Word resultGuids[]{0, 13, 13};

Word WordOf(const void* p) { return reinterpret_cast<Word>(p); }

void* __fastcall Capture(void* ecxValue, void* edxValue, const Word* slots)
{
    regs[0] = WordOf(ecxValue);
    regs[1] = WordOf(edxValue);
    for (int i = 0; i != 8; ++i) words[i] = slots[i];
    ++calls;
    if (effectCase) {
        auto& out = *static_cast<br::EffectResult*>(ecxValue);
        if (effectCase != 2) out = {0, resultGuids, resultGuids + 3, resultGuids + (effectCase == 4 ? 2 : 3)};
        if (effectCase != 3) return ecxValue;
    }
    return &tokens[6];
}

// Owned native endpoint: exposes its raw incoming slots and uses plain ret.
__declspec(naked) void* NativeTarget()
{
    __asm {
        lea eax, [esp + 4]
        push eax
        call Capture
        ret
    }
}

bool CheckWords(int count, void* ecxValue, void* edxValue, const Word (&expected)[8], int boolSlot)
{
    if (calls != count || regs[0] != WordOf(ecxValue) || regs[1] != WordOf(edxValue)) return false;
    for (int i = 0; i != 8; ++i) {
        // The bool is a byte in a dword slot; upper bytes are not part of its value.
        if ((i == boolSlot ? words[i] & 0xffu : words[i]) != expected[i]) return false;
    }
    return true;
}

bool RunNativeEntry()
{
    using br::EffectInternalEntry;
    Word before, after, canary;
    __asm {
        mov before, esp
        push 13579246h               // caller-owned sentinel above all arguments
        lea eax, tokens[0]
        push eax                     // result
        push 0a3c15487h               // source data
        push -313                    // source
        push 3fa00000h                // scale: 1.25f
        push 0badf000h                // low byte false, upper bytes nonzero
        push 3ec00000h                // roll: 0.375f
        lea eax, tokens[16]
        push eax                     // effect
        lea eax, tokens[12]
        push eax                     // target
        lea ecx, tokens[4]            // PRNG
        lea edx, tokens[8]            // performer
        call EffectInternalEntry
        mov after, esp
        mov eax, [esp + 32]
        mov canary, eax
        add esp, 36                  // the native caller owns all eight slots
    }
    return before - after == 36 && canary == 0x13579246u;
}

void* deleted = nullptr;
int deletes = 0;
br::EffectResult* duringDelete = nullptr;
bool detached = false;
void __cdecl RecordDelete(void* p)
{
    ++deletes;
    deleted = p;
    if (duringDelete) {
        auto* active = duringDelete;
        duringDelete = nullptr;
        detached = !active->first && !active->last && !active->capacity;
        if (detached) br::ReleaseEffectGuids(*active, RecordDelete);
    }
}

bool RunResultCleanup()
{
    br::EffectResult empty{};
    if (br::ReleaseEffectGuids(empty, RecordDelete) != 0 || deletes != 0) return false;

    Word guids[]{4, 16, 27, 0};
    br::EffectResult full{19, guids, guids + 3, guids + 4};
    duringDelete = &full;
    if (br::ReleaseEffectGuids(full, RecordDelete) != 3 || !detached || deleted != guids || deletes != 1 ||
        full.first || full.last || full.capacity || full.opaque != 19) return false;
    if (br::ReleaseEffectGuids(full, RecordDelete) != 0 || deletes != 1) return false;

    br::EffectResult invalid{0, guids, guids + 3, guids + 2};
    return br::ReleaseEffectGuids(invalid, RecordDelete) == 0 && deletes == 2 && deleted == guids && !invalid.first;
}

void* missBattle = nullptr;
void* missAttack = nullptr;
void* missTarget = nullptr;
int misses = 0;

__declspec(naked) void CallMiss(bool)
{
    using br::ApplyMissEntry;
    using br::missCallerReturn;
    __asm {
        sub esp, 28
        lea eax, tokens[20]
        mov [esp + 24], eax          // the saved Battle* in the known dispatcher
        lea ecx, tokens[24]          // wrong Battle* on entry; verify it is not used
        mov [esp + 20], ecx          // distinguish an off-by-one slot from the real one
        lea eax, tokens[12]
        push eax                     // target row
        lea eax, tokens[8]
        push eax                     // attack
        cmp byte ptr [esp + 40], 0   // this fixture's cdecl bool after 28+8 bytes
        je otherSite
        call pinAndEnter
        jmp cleanup
    otherSite:
        call ApplyMissEntry          // a different return address with the same poison/slots
    cleanup:
        add esp, 28                  // callee must have cleaned the two slots
        ret
    pinAndEnter:
        mov eax, [esp]
        mov missCallerReturn, eax
        jmp ApplyMissEntry
    }
}

bool CheckMiss(bool pinned, int count)
{
    Word before, after;
    __asm mov before, esp
    CallMiss(pinned);
    __asm mov after, esp
    return before == after && misses == count && missBattle == (pinned ? &tokens[5] : nullptr) &&
        missAttack == &tokens[2] && missTarget == &tokens[3];
}
}

void __fastcall br::DispatchApplyMiss(void* battle, void*, void* attack, void* targetRow)
{
    ++misses;
    missBattle = battle;
    missAttack = attack;
    missTarget = targetRow;
}

void __fastcall br::DispatchEffectInternal(void* prng, void* performer, void* target, const void* effect,
    float roll, bool crit, float scale, int source, Word sourceData, void* result)
{
    received = prng == &tokens[1] && performer == &tokens[2] && target == &tokens[3] && effect == &tokens[4] &&
        roll == 0.375f && !crit && scale == 1.25f && source == -313 && sourceData == 0xa3c15487u && result == &tokens[0];
    // Also exercise the complete incoming -> typed observer -> outgoing native path.
    br::ForwardEffectInternal(reinterpret_cast<void*>(&NativeTarget), prng, performer, target, effect,
        roll, crit, scale, source, sourceData, result);
}

int main()
{
    auto* fn = reinterpret_cast<void*>(&NativeTarget);
    Word before, after;
    __asm mov before, esp
    auto* output = br::ApplyEffect(fn, &tokens[0], &tokens[1], &tokens[2], &tokens[3], &tokens[4],
        0.375f, true, 1.25f, -313, 0xa3c15487u);
    __asm mov after, esp
    if (before != after || output != &tokens[6] || !CheckWords(1, &tokens[0], &tokens[1], {
        WordOf(&tokens[2]), WordOf(&tokens[3]), WordOf(&tokens[4]), 0x3ec00000u, 1, 0x3fa00000u,
        static_cast<Word>(-313), 0xa3c15487u}, 4)) return 1;

    __asm mov before, esp
    br::ForwardEffectInternal(fn, &tokens[1], &tokens[2], &tokens[3], &tokens[4],
        0.375f, true, 1.25f, -313, 0xa3c15487u, &tokens[0]);
    __asm mov after, esp
    Word internal[] = {WordOf(&tokens[3]), WordOf(&tokens[4]), 0x3ec00000u, 1, 0x3fa00000u,
        static_cast<Word>(-313), 0xa3c15487u, WordOf(&tokens[0])};
    if (before != after || !CheckWords(2, &tokens[1], &tokens[2], internal, 3)) return 2;

    internal[3] = 0;
    if (!RunNativeEntry() || !received || !CheckWords(3, &tokens[1], &tokens[2], internal, 3)) return 3;
    if (!RunResultCleanup()) return 4;
    if (!CheckMiss(true, 1)) return 5;
    if (!CheckMiss(false, 2)) return 6;

    const br::EffectRequest request{&tokens[1], &tokens[2], &tokens[3], &tokens[4], 0.375f, 1.25f, true, 7, 1234};
    Word count = 99;
    if (br::ApplyOwnedEffect(fn, RecordDelete, request, false, count) || count || calls != 3 ||
        br::ApplyOwnedEffect(fn, nullptr, request, true, count) || calls != 3) return 7;
    effectCase = 1;
    if (!br::ApplyOwnedEffect(fn, RecordDelete, request, true, count) || count != 3 || deletes != 3 || deleted != resultGuids ||
        calls != 4 || words[6] != 7 || words[7] != 1234) return 8;
    effectCase = 2;
    if (!br::ApplyOwnedEffect(fn, RecordDelete, request, true, count) || count || deletes != 3 || calls != 5) return 9;
    for (effectCase = 3; effectCase <= 4; ++effectCase) {
        if (br::ApplyOwnedEffect(fn, RecordDelete, request, true, count) || count || deletes != 3) return 10;
    }
    if (calls != 7) return 11;
    std::puts("PASS: owned outer effect: empty/zero/duplicate GUIDs, bad EAX and capacity, no borrowed or duplicate release.");

    std::puts("PASS: BR effect wrapper, direct and nested internal calls, ECX/EDX, eight words, EAX, caller ESP/canary.");
    std::puts("PASS: BR GUID count and game-deallocator handoff; miss caller pin, null context fallback and ret 8.");
    return 0;
}
