// 在主菜单左上角游戏版本下面追加一行加载器版本。
// 落点：FrontEndDisplay::PrePanelShowInternal 里把 str_build_number 格式化进 0x100 字节栈缓冲的调用。
// hook 的是格式化函数入口，用返回地址确认只有这一处调用追加文本，不改游戏文件、不改本地化表。
// 特征码在 Steam 和离线版各唯一命中一次；命中不唯一或入口字节不符时什么都不装，游戏照常运行。

#include "../common/pattern.h"
#include "loader_version.h"
#include "near_alloc.h"

#include <intrin.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

extern "C" char* __fastcall DDVersion_FormatDetour(void* localized, char* buffer, int size, int value);

namespace dd_version {

// 两条 lea + 两次 call 的骨架在两个已知版本里完全一致，只有 rip 位移和 call 相对位移不同。
inline constexpr const char kPattern[] =
    "48 8D 15 ?? ?? ?? ?? 48 8D 8D 30 01 00 00 E8 ?? ?? ?? ?? "
    "44 8B 0D ?? ?? ?? ?? 41 B8 00 01 00 00 48 8D 95 C0 01 00 00 "
    "48 8D 8D 30 01 00 00 E8 ?? ?? ?? ??";
inline constexpr std::size_t kCallOffset = 46;  // 第二条 E8 在特征码里的偏移（mov r9d 是 7 字节，mov r8d 是 6 字节）
inline constexpr std::size_t kSteal = 14;       // 入口三条指令，不含 rip 相对寻址

// mov [rsp+18],r8d / mov [rsp+20],r9 / sub rsp,38（Steam 和离线版一致）
inline constexpr std::uint8_t kEntry[kSteal] = {
    0x44, 0x89, 0x44, 0x24, 0x18,
    0x4C, 0x89, 0x4C, 0x24, 0x20,
    0x48, 0x83, 0xEC, 0x38,
};

using FormatFn = char*(__fastcall*)(void*, char*, int, int);

static FormatFn g_gate = nullptr;
static std::uintptr_t g_expectedReturn = 0;
static bool g_installed = false;

static bool Install() {
    HMODULE exe = GetModuleHandleW(nullptr);
    const std::uint8_t* text = nullptr;
    std::size_t textSize = 0;
    if (!dd::common::ModuleTextSection(exe, &text, &textSize)) {
        Log(L"[版本] 无法定位 Darkest.exe 的 .text 节，跳过加载器版本号");
        return false;
    }

    std::vector<int> pattern;
    if (!dd::common::ParsePattern(kPattern, pattern)) {
        Log(L"[版本] 特征码格式错误");
        return false;
    }
    const std::uint8_t* hit = nullptr;
    const std::size_t hits = dd::common::ScanPattern(text, textSize, pattern, &hit);
    if (hits != 1) {
        Log(L"[版本] 特征码未唯一命中（命中 " + std::to_wstring(hits) + L" 次），跳过加载器版本号");
        return false;
    }

    const auto* callSite = hit + kCallOffset;
    std::int32_t rel = 0;
    std::memcpy(&rel, callSite + 1, sizeof(rel));
    auto* target = const_cast<std::uint8_t*>(callSite + 5 + rel);
    for (std::size_t i = 0; i < kSteal; ++i) {
        if (target[i] != kEntry[i]) {
            Log(L"[版本] 格式化函数入口字节不符，跳过加载器版本号");
            return false;
        }
    }

    auto* page = dd_loader::AllocNear(reinterpret_cast<std::uintptr_t>(target), 0x1000);
    if (!page) {
        Log(L"[版本] 无法在 Darkest.exe 附近分配跳板页");
        return false;
    }

    // page+0x00：长跳到 C++ detour
    page[0] = 0xFF;
    page[1] = 0x25;
    std::memset(page + 2, 0, 4);
    void* detour = reinterpret_cast<void*>(&DDVersion_FormatDetour);
    std::memcpy(page + 6, &detour, sizeof(detour));

    // page+0x20：gate = 搬走的入口指令 + 跳回 target+kSteal
    auto* gate = page + 0x20;
    std::memcpy(gate, target, kSteal);
    gate[kSteal] = 0xE9;
    const auto backRel = static_cast<std::int32_t>(
        reinterpret_cast<std::intptr_t>(target + kSteal) - reinterpret_cast<std::intptr_t>(gate + kSteal + 5));
    std::memcpy(gate + kSteal + 1, &backRel, 4);
    FlushInstructionCache(GetCurrentProcess(), page, 0x40);

    DWORD old = 0;
    if (!VirtualProtect(target, kSteal, PAGE_EXECUTE_READWRITE, &old)) {
        Log(L"[版本] VirtualProtect 失败，不安装加载器版本号");
        return false;
    }
    const auto jumpRel = static_cast<std::int32_t>(
        reinterpret_cast<std::intptr_t>(page) - reinterpret_cast<std::intptr_t>(target + 5));
    target[0] = 0xE9;
    std::memcpy(target + 1, &jumpRel, 4);
    DWORD restored = 0;
    VirtualProtect(target, kSteal, old, &restored);
    FlushInstructionCache(GetCurrentProcess(), target, kSteal);

    g_gate = reinterpret_cast<FormatFn>(gate);
    g_expectedReturn = reinterpret_cast<std::uintptr_t>(callSite + 5);
    g_installed = true;
    return true;
}

static bool InstallGuarded() {
    __try {
        return Install();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}  // namespace dd_version

// 和格式化函数同一调用约定：rcx=LocalizedString*，rdx=输出缓冲，r8d=容量，r9d=游戏构建号。
extern "C" char* __fastcall DDVersion_FormatDetour(void* localized, char* buffer, int size, int value) {
    using namespace dd_version;
    const auto* returnSlot = reinterpret_cast<const std::uintptr_t*>(_AddressOfReturnAddress());
    const bool buildNumberSite = g_expectedReturn != 0 && *returnSlot == g_expectedReturn;

    char* result = g_gate ? g_gate(localized, buffer, size, value) : nullptr;
    if (!buildNumberSite || !buffer || size <= 0) return result;

    // 原函数已经把格式化结果写进 buffer；只在主菜单这一处追加。
    std::size_t len = 0;
    while (len < static_cast<std::size_t>(size) && buffer[len] != '\0') ++len;
    static const char kSuffix[] = "\n加载器版本：" DD_LOADER_VERSION;
    const std::size_t suffixLen = sizeof(kSuffix) - 1;
    if (len + suffixLen < static_cast<std::size_t>(size)) {
        std::memcpy(buffer + len, kSuffix, suffixLen + 1);
    } else {
        Log(L"[版本] 输出缓冲不足，未追加加载器版本号");
    }
    return result;
}
