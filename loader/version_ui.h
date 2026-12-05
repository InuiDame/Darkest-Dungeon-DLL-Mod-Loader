// 在主菜单左上角游戏版本下面追加一行加载器版本。
// 落点：FrontEndDisplay::PrePanelShowInternal 里把 str_build_number 格式化进 0x100 字节栈缓冲的那一条 call。
//
// 【重要】只 hook 这一条 call 指令，不 hook 目标函数入口。
// 目标函数（VA 0x140444CB0，LocalizedString 格式化）被全游戏 200+ 处调用；
// 早期版本 hook 入口并用 _AddressOfReturnAddress() 猜"是不是主菜单这次"，
// 一旦误命中就拿别的调用点的 buffer/size 追加，编译器把扫描循环优化成 strnlen，
// 坏 buffer 直接崩在 ucrtbase!strnlen（加载存档时读 MOD 字符串必现）。
// 现在改为替换那一条 call 的 rel32：只有这一处进 detour，其余 200+ 调用点毫不受影响。
//
// 特征码在 Steam 和离线版各唯一命中一次；命中不唯一或 call 字节不符时什么都不装，游戏照常运行。

#include "../common/pattern.h"
#include "loader_version.h"
#include "near_alloc.h"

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
inline constexpr std::size_t kCallOffset = 46;  // 第二条 E8 在特征码里的偏移（要 hook 的那条 call）

// 目标函数入口字节（只用于确认命中的是被验证过的格式化函数）
inline constexpr std::uint8_t kEntry[] = {
    0x44, 0x89, 0x44, 0x24, 0x18,
    0x4C, 0x89, 0x4C, 0x24, 0x20,
    0x48, 0x83, 0xEC, 0x38,
};

using FormatFn = char*(__fastcall*)(void*, char*, int, int);

static FormatFn g_gate = nullptr;
static bool g_installed = false;

static bool Install() {
    HMODULE exe = GetModuleHandleW(nullptr);
    const std::uint8_t* text = nullptr;
    std::size_t textSize = 0;
    if (!dd::common::ModuleTextSection(exe, &text, &textSize)) {
        LogWarn(L"版本", L"无法定位 Darkest.exe 的 .text 节，跳过加载器版本号");
        return false;
    }

    std::vector<int> pattern;
    if (!dd::common::ParsePattern(kPattern, pattern)) {
        LogWarn(L"版本", L"特征码格式错误");
        return false;
    }
    const std::uint8_t* hit = nullptr;
    const std::size_t hits = dd::common::ScanPattern(text, textSize, pattern, &hit);
    if (hits != 1) {
        LogWarn(L"版本", L"特征码未唯一命中（命中 " + std::to_wstring(hits) + L" 次），跳过加载器版本号");
        return false;
    }

    // 要改的是那一条 E8 call（callSite），不是函数入口。
    auto* callSite = const_cast<std::uint8_t*>(hit + kCallOffset);
    if (callSite[0] != 0xE8) {
        LogWarn(L"版本", L"目标位置不是 E8 call，跳过加载器版本号");
        return false;
    }
    std::int32_t callRel = 0;
    std::memcpy(&callRel, callSite + 1, sizeof(callRel));
    auto* target = const_cast<std::uint8_t*>(callSite + 5 + callRel);

    bool entryOk = true;
    for (std::size_t i = 0; i < sizeof(kEntry); ++i) {
        if (target[i] != kEntry[i]) { entryOk = false; break; }
    }
    if (!entryOk) {
        LogWarn(L"版本", L"格式化函数入口字节不符，跳过加载器版本号");
        return false;
    }

    auto* page = dd_loader::AllocNear(reinterpret_cast<std::uintptr_t>(target), 0x1000);
    if (!page) {
        LogWarn(L"版本", L"无法在 Darkest.exe 附近分配跳板页");
        return false;
    }

    // page+0x00：FF 25 间接跳到 C++ detour。callSite 的 E8 改跳这里。
    // 用间接跳是因为 detour 在 dbghelp.dll 里，和 callSite 的距离可能超出 rel32 范围。
    page[0] = 0xFF;
    page[1] = 0x25;
    std::memset(page + 2, 0, 4);
    void* detour = reinterpret_cast<void*>(&DDVersion_FormatDetour);
    std::memcpy(page + 6, &detour, sizeof(detour));

    // page+0x20：gate = E8 call 原函数 + ret。
    // detour 通过普通 call 调 gate，gate 调原函数后 ret 回 detour；原函数自己的 prologue/epilogue
    // 完整执行（这次没有偷字节），栈 cookie 与栈平衡全部保持原样。
    auto* gate = page + 0x20;
    gate[0] = 0xE8;
    const auto gateRel = static_cast<std::int32_t>(
        reinterpret_cast<std::intptr_t>(target) - reinterpret_cast<std::intptr_t>(gate + 5));
    std::memcpy(gate + 1, &gateRel, 4);
    gate[5] = 0xC3;
    FlushInstructionCache(GetCurrentProcess(), page, 0x40);

    // 只改 callSite 的 rel32：E8 rel32 -> page。
    DWORD old = 0;
    if (!VirtualProtect(callSite, 5, PAGE_EXECUTE_READWRITE, &old)) {
        LogWarn(L"版本", L"VirtualProtect 失败（" + FormatWinError(GetLastError()) + L"），不安装加载器版本号");
        return false;
    }
    const auto newRel = static_cast<std::int32_t>(
        reinterpret_cast<std::intptr_t>(page) - reinterpret_cast<std::intptr_t>(callSite + 5));
    callSite[0] = 0xE8;
    std::memcpy(callSite + 1, &newRel, 4);
    DWORD restored = 0;
    VirtualProtect(callSite, 5, old, &restored);
    FlushInstructionCache(GetCurrentProcess(), callSite, 5);

    g_gate = reinterpret_cast<FormatFn>(gate);
    g_installed = true;
    return true;
}

static bool InstallGuarded() {
    __try {
        return Install();
    } __except ((g_lastException = GetExceptionInformation(), EXCEPTION_EXECUTE_HANDLER)) {
        LogException(DD_ERROR, L"版本", L"安装版本号 hook", g_lastException);
        return false;
    }
}

}  // namespace dd_version

// 只有主菜单那一处 call 会进这里。rcx=LocalizedString*，rdx=输出缓冲，r8d=容量，r9d=游戏构建号。
extern "C" char* __fastcall DDVersion_FormatDetour(void* localized, char* buffer, int size, int value) {
    char* result = dd_version::g_gate ? dd_version::g_gate(localized, buffer, size, value) : nullptr;
    if (!buffer || size <= 0) return result;

    // 这一处调用点固定传 0x100 字节栈缓冲；原函数已写入以 '\0' 结尾的版本号。
    std::size_t len = 0;
    while (len < static_cast<std::size_t>(size) && buffer[len] != '\0') ++len;
    static const char kSuffix[] = "\n加载器版本：" DD_LOADER_VERSION;
    const std::size_t suffixLen = sizeof(kSuffix) - 1;
    if (len + suffixLen < static_cast<std::size_t>(size)) {
        std::memcpy(buffer + len, kSuffix, suffixLen + 1);
    }
    return result;
}
