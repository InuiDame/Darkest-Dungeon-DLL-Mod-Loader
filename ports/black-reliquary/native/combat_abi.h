#pragma once
#include <cstdint>

// Black Reliquary Steam Win32, checked_core.py: native ECX/EDX followed by eight
// dwords on the stack, with the game caller doing the cleanup. Do not use for DD1.
namespace ddc::game::br {
struct EffectResult {
    std::uint32_t opaque;
    std::uint32_t* first;
    std::uint32_t* last;
    std::uint32_t* capacity;
};
using GameDelete = void __cdecl(void*);
// For normal returns only. Supply the game's verified operator delete, never the plugin CRT.
std::uint32_t ReleaseEffectGuids(EffectResult& result, GameDelete& release);

void* __cdecl ApplyEffect(void* original, void* result, void* prng, void* performer, void* target,
    const void* effect, float roll, bool crit, float scale, int source, std::uint32_t sourceData);
// The request is the OUTER ApplyEffect contract. Only its caller owns the
// returned GUID vector. A borrowed inner callback never uses this function.
struct EffectRequest {
    void *prng, *performer, *target;
    const void* definition;
    float roll, scale;
    bool crit;
    int source;
    std::uint32_t sourceData;
};
bool ApplyOwnedEffect(void* apply, GameDelete* release, const EffectRequest& request,
                      bool exclusive, std::uint32_t& count);

void __cdecl ForwardEffectInternal(void* original, void* prng, void* performer, void* target,
    const void* effect, float roll, bool crit, float scale, int source, std::uint32_t sourceData, void* result);

// The event implementation supplies this typed body. The entry preserves the
// original caller-cleaned convention; the body has a normal MSVC fastcall ABI.
void __fastcall DispatchEffectInternal(void* prng, void* performer, void* target, const void* effect,
    float roll, bool crit, float scale, int source, std::uint32_t sourceData, void* result);
void EffectInternalEntry();

// Set once from the checked dispatcher return RVA before attaching. A different caller
// supplies nullptr for Battle; the typed observer must forward the native miss unchanged.
extern std::uintptr_t missCallerReturn;
void __fastcall DispatchApplyMiss(void* battle, void* unusedEdx, void* attack, void* targetRow);
void __stdcall ApplyMissEntry(void* attack, void* targetRow);
}
