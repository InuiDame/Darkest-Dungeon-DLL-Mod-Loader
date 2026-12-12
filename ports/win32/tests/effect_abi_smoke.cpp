// Owned Win32 fixture; the two naked adapter bodies come from the production source.
#include <cstdint>
#include <cstdio>

namespace {
using Word = std::uint32_t;
static_assert(sizeof(void*) == sizeof(Word));
Word object[7]{};
Word slots[11]{};
int originalCalls = 0;
bool detourOK = false;
bool originalOK = false;

Word WordOf(const void* p) { return reinterpret_cast<Word>(p); }
void EffectApplyForward(void*, void*, void*, void*, const void*, void*, float, bool, float,
    int, unsigned, void*, bool, bool);

void __fastcall NativeObserve(void* prng, void* performer, const Word* args)
{
    originalOK = prng == &object[0] && performer == &object[1];
    for (int i = 0; i != 11; ++i) {
        const Word mask = i == 4 || i == 9 || i == 10 ? 0xffu : 0xffffffffu;
        originalOK = originalOK && (args[i] & mask) == (slots[i] & mask);
    }
    ++originalCalls;
}

__declspec(naked) void NativeOriginal()
{
    __asm {
        lea eax, [esp + 4]
        push eax
        call NativeObserve
        ret
    }
}

void __fastcall EffectApplyDetour(void* prng, void* performer, void* target, const void* effect, void* item,
    float roll, bool crit, float scale, int source, unsigned data, void* result, bool b2, bool b3)
{
    detourOK = prng == &object[0] && performer == &object[1] && target == &object[2] &&
        effect == &object[3] && item == &object[4] && roll == 0.375f && crit == ((slots[4] & 0xff) != 0) &&
        scale == 1.25f && source == -313 && data == 0xa3c15487u && result == &object[5] &&
        b2 == ((slots[9] & 0xff) != 0) && b3 == ((slots[10] & 0xff) != 0);
    if (detourOK) EffectApplyForward(reinterpret_cast<void*>(&NativeOriginal), prng, performer, target, effect,
        item, roll, crit, scale, source, data, result, b2, b3);
}

void* const g_effectBody = reinterpret_cast<void*>(&EffectApplyDetour);
#include "dd1_effect_abi.inc"

// Save EBP/ESP independently so the bad adapter can fail cleanly in this owned process.
__declspec(naked) int NativeCaller()
{
    __asm {
        push ebp
        push ebx
        mov ebx, esp
        mov ebp, 0x62481537
        push 0x34567812
        mov eax, 10
    nextWord:
        push dword ptr [slots + eax*4]
        dec eax
        jns nextWord
        lea ecx, object[0]
        lea edx, object[4]
        call EffectApplyAdapter
        xor eax, eax
        lea ecx, [ebx - 48]
        cmp esp, ecx
        jne recover
        cmp ebp, 0x62481537
        jne recover
        cmp dword ptr [esp + 44], 0x34567812
        jne recover
        mov eax, 1
    recover:
        mov esp, ebx
        pop ebx
        pop ebp
        ret
    }
}
}

int main()
{
    const Word input[] = {WordOf(&object[2]), WordOf(&object[3]), WordOf(&object[4]), 0x3ec00000u, 0xabad0000u,
        0x3fa00000u, static_cast<Word>(-313), 0xa3c15487u, WordOf(&object[5]), 0xbace0001u, 0xcafe0000u};
    for (int i = 0; i != 11; ++i) slots[i] = input[i];
    for (int run = 1; run <= 2; ++run) {
        detourOK = originalOK = false;
        const bool frameOK = NativeCaller() == 1;
        if (!frameOK || !detourOK || !originalOK || originalCalls != run) {
            std::printf("FAIL: frame=%d detour=%d original=%d calls=%d\n", frameOK, detourOK, originalOK, originalCalls);
            return 1;
        }
        // Three bool slots have distinct two-run signatures (false/true, true/true, false/false).
        slots[4] ^= 1;
    }
    std::puts("PASS: DD1 Win32 effect detour and original received all slots; game caller retained ESP, EBP and canary.");
}
