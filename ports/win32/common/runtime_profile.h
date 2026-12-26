#pragma once
// One matching game, core and neutral SDK example per build. No mod search path.
#include "../core/src/sha1.h"
#include <runtime_pins.h>

#if !defined(_M_IX86)
#error This runtime requires the Win32 x86 ABI
#endif

#ifdef DD_BR_OBSERVER
#include <profile/br_observer.h>
#endif

namespace dd_port {

#ifdef DD_BR_OBSERVER
inline constexpr wchar_t data_leaf[] = L"\\BRCoreDev";
inline constexpr wchar_t core_path[] = L"\\BRCoreDev\\BRDDCore.dll";
inline constexpr wchar_t plugin_path[] = L"\\BRCoreDev\\BRNativeTest.dll";
inline constexpr wchar_t plugin_name[] = L"BRNativeTest.dll";

// The initial push/push-imm pair includes one relocated absolute pointer. Test
// the loaded operand against the exact RVA, not against wildcard or disk bytes.
inline bool BrStartupEntryMatches(std::uintptr_t base, const std::uint8_t* target, std::size_t available)
{
    static_assert(sizeof(void*) == 4 && br_create_app_rva < br_create_arg_rva);
    if (!base || !target || available < 6 || base > UINTPTR_MAX - br_create_arg_rva ||
        reinterpret_cast<std::uintptr_t>(target) != base + br_create_app_rva ||
        target[0] != 0x51 || target[1] != 0x68) {
        return false;
    }
    std::uint32_t va = 0;
    std::memcpy(&va, target + 2, sizeof(va));
    return va == base + br_create_arg_rva;
}
#else
inline constexpr wchar_t data_leaf[] = L"\\DDCore32";
inline constexpr wchar_t core_path[] = L"\\DDCore32\\DDCore.dll";
inline constexpr wchar_t plugin_path[] = L"\\DDCore32\\DDNativeTest.dll";
inline constexpr wchar_t plugin_name[] = L"DDNativeTest.dll";
#endif

inline bool MatchesPin(const std::wstring& path, const char* expected)
{
    return expected[0] && ddc::FileSha1(path) == expected;
}

inline bool HasPinnedRuntime(const std::wstring& binDir, const char* corePin)
{
    return !binDir.empty() && MatchesPin(binDir + core_path, corePin) &&
        MatchesPin(binDir + plugin_path, plugin_sha1);
}

inline std::string PinnedGameSha1(HMODULE exe, const std::wstring& binDir)
{
    if (!game_sha1[0] || !exe || binDir.empty()) {
        return {};
    }
    wchar_t exePath[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameW(exe, exePath, MAX_PATH);
    if (!len || len >= MAX_PATH || _wcsicmp(exePath, (binDir + L"\\Darkest.exe").c_str()) != 0) {
        return {};
    }
    const std::string hash = ddc::FileSha1(exePath);
    return hash == game_sha1 ? hash : std::string();
}

}  // namespace dd_port
