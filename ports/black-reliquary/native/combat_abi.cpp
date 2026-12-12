#include "combat_abi.h"
#include <cstddef>
#include <cmath>

#if !defined(_M_IX86)
#error Black Reliquary combat ABI requires MSVC x86
#endif

namespace ddc::game::br {

static_assert(sizeof(EffectResult) == 0x10 && offsetof(EffectResult, first) == 4);

std::uint32_t ReleaseEffectGuids(EffectResult& result, GameDelete& release)
{
    const auto begin = reinterpret_cast<std::uintptr_t>(result.first);
    const auto end = reinterpret_cast<std::uintptr_t>(result.last);
    const auto capacity = reinterpret_cast<std::uintptr_t>(result.capacity);
    constexpr auto width = sizeof(std::uint32_t);
    const auto count = begin && begin <= end && end <= capacity && (begin | end | capacity) % width == 0
        ? (end - begin) / width : 0;
    // The normal return owns first, not the result field or the end pointer.
    // Detach before the deallocator: a reentrant release must see an empty vector.
    auto* const owned = result.first;
    result.first = result.last = result.capacity = nullptr;
    if (owned) release(owned);
    return count;
}

bool ApplyOwnedEffect(void* apply, GameDelete* release, const EffectRequest& r, bool exclusive, std::uint32_t& count)
{
    static thread_local bool busy = false;
    count = 0;
    if (busy || !exclusive || !apply || !release || !r.prng || !r.performer || !r.target || !r.definition ||
        !std::isfinite(r.roll) || !std::isfinite(r.scale) || static_cast<unsigned>(r.source) >= 34) return false;
    struct Done { bool& flag; ~Done() { flag = false; } } done{busy};
    busy = true;
    EffectResult out{};
    // A caller-owned result exists only after the verified wrapper returns
    // normally with EAX == &out. Never touch borrowed or partially built data.
    if (ApplyEffect(apply, &out, r.prng, r.performer, r.target, r.definition, r.roll, r.crit, r.scale,
                    r.source, r.sourceData) != &out) return false;
    const auto start = reinterpret_cast<std::uintptr_t>(out.first);
    const auto last = reinterpret_cast<std::uintptr_t>(out.last);
    const auto cap = reinterpret_cast<std::uintptr_t>(out.capacity);
    if ((start | last | cap) % 4 || (!start && cap) || start > last || last > cap) return false;
    count = ReleaseEffectGuids(out, *release);
    return true;
}

__declspec(naked) void* __cdecl ApplyEffect(void*, void*, void*, void*, void*, const void*,
    float, bool, float, int, std::uint32_t)
{
    __asm {
        mov eax, [esp + 4]           // original
        mov ecx, [esp + 8]           // result
        mov edx, [esp + 12]          // PRNG
        // Copy arguments 8..1. Each push advances to the next source word.
        push dword ptr [esp + 44]
        push dword ptr [esp + 44]
        push dword ptr [esp + 44]
        push dword ptr [esp + 44]
        push dword ptr [esp + 44]
        push dword ptr [esp + 44]
        push dword ptr [esp + 44]
        push dword ptr [esp + 44]
        call eax
        add esp, 32                 // native callee returns with plain ret
        ret                         // leave the typed cdecl arguments for our caller
    }
}

__declspec(naked) void __cdecl ForwardEffectInternal(void*, void*, void*, void*, const void*,
    float, bool, float, int, std::uint32_t, void*)
{
    // Identical machine ABI: original, ECX, EDX, eight stack words. Only their roles differ.
    __asm jmp ApplyEffect
}

__declspec(naked) void EffectInternalEntry()
{
    __asm {
        // Leave the caller's return address and arguments intact. The C++ fastcall
        // body pops the eight copies; the native caller still pops the originals.
        push dword ptr [esp + 32]
        push dword ptr [esp + 32]
        push dword ptr [esp + 32]
        push dword ptr [esp + 32]
        push dword ptr [esp + 32]
        push dword ptr [esp + 32]
        push dword ptr [esp + 32]
        push dword ptr [esp + 32]
        call DispatchEffectInternal
        ret
    }
}

std::uintptr_t missCallerReturn = 0;

__declspec(naked) void __stdcall ApplyMissEntry(void*, void*)
{
    __asm {
        xor ecx, ecx
        mov eax, [esp]
        cmp eax, missCallerReturn
        jne dispatch
        mov ecx, [esp + 36]         // dispatcher local + 8 bytes of arguments + return address
    dispatch:
        jmp DispatchApplyMiss       // same two stack arguments, ret 8
    }
}

}
