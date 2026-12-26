// 早期 hook：DllMain 里定位 Darkest::CreateAppSystems 并打补丁，主线程进入时加载 DDCore。
// 本文件被 dllmain.cpp 包含一次，用到那边的 Log()、路径工具。
//
// 这里的代码尽量精简，协议处理全部在 DDCore 里：dbghelp.dll 是最难更新的文件。
// 与 DDCore 共享当前目标的 profile/signatures.inc。
// 加载器不读布局清单（layout.inc）：这里只用 CreateAppSystems 的特征码、偷取字节数和 DD_ENTRY，运行时的核对是下面的
// 「唯一命中 + 命中位置是函数入口 + 入口字节和 DD_ENTRY 一致」，偷取字节数在编译期核对，不成立时不装早期 hook（U1b，
// ADR 0036；函数入口和偷取字节数是 U1 修复 FA 加的，审核 A 的 S1、备注 4）。清单里唯一依赖 loader 的是 detour 的原型
// （ProtoCreateAppSystems，没有静态依据），加载器核对不了，ADR 0036 列为局限。

#include "../common/boot_abi.h"
#include "../common/pattern.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace dd_early {

// 只用 CreateAppSystems 这一项（特征码、偷取字节数和 DD_ENTRY 给出的入口字节）
#define DD_SIG(id, kind, req, steal, capture, pattern) \
    inline constexpr const char kPattern_##id[] = pattern; \
    inline constexpr unsigned kSteal_##id = steal;
#define DD_ENTRY(id, bytes) inline constexpr const char kEntry_##id[] = bytes;
#define DD_KNOWN_BUILD(sha, label)
#include <profile/signatures.inc>
#undef DD_SIG
#undef DD_ENTRY
#undef DD_KNOWN_BUILD

// 下面写入 5 字节的 jmp rel32；gate 在一页内，入口字节必须放得下。
static_assert(kSteal_CreateAppSystems >= 5 && kSteal_CreateAppSystems <= 0x1000 - 0x20 - 5,
    "CreateAppSystems 的入口长度不适合跳板");

// DD1 x86：调用点没有栈参，序言不读入参寄存器，裸 ret。不要从调用方的栈上读取不存在的参数。
#ifdef _WIN64
using CreateAppSystemsFn = void*(__fastcall*)(void*);
#elif defined(DD_BR_OBSERVER)
using CreateAppSystemsFn = void(__cdecl*)();
#else
using CreateAppSystemsFn = void*(__cdecl*)();
#endif

// 命中位置必须是函数入口（与 DDCore 的 check::CheckHookEntry 一致）。
// x64：异常目录里包含它的表项要从它开始，而且不是链式分块（UNW_FLAG_CHAININFO）或间接表项；不在任何表项里时不拦
// （和 Python 一样），只有入口字节的核对。
// x86：没有异常目录，改查命中位置前面是不是函数边界（.text 开头、对齐填充 int3/nop、ret / jmp 结尾，和
// DDCore check::PrecededByFunctionBoundary 同一规则）；不在 .text 里不装
#ifdef _WIN64
static bool IsFunctionEntry(const std::uint8_t* target, const std::uint8_t* textBegin) {
    (void)textBegin;
    DWORD64 imageBase = 0;
    const PRUNTIME_FUNCTION entry = RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(target), &imageBase, nullptr);
    if (!entry) {
        return true;
    }
    if (imageBase + entry->BeginAddress != reinterpret_cast<DWORD64>(target) || (entry->UnwindData & 1)) {
        return false;
    }
    const auto* unwind = reinterpret_cast<const std::uint8_t*>(imageBase + entry->UnwindData);
    return ((unwind[0] >> 3) & UNW_FLAG_CHAININFO) == 0;
}
#else
static bool IsFunctionEntry(const std::uint8_t* target, const std::uint8_t* textBegin) {
    if (target <= textBegin) {
        return target == textBegin;
    }
    const std::uint8_t* p = target;
    unsigned pad = 0;
    while (p > textBegin && pad < 16 && (p[-1] == 0xCC || p[-1] == 0x90)) {
        --p;
        ++pad;
    }
    if (p == textBegin || pad > 0) {
        return true;
    }
    if (target[-1] == 0xC3) {
        return true;  // ret
    }
    if (target - textBegin >= 3 && target[-3] == 0xC2) {
        return true;  // ret imm16
    }
    if (target - textBegin >= 5 && (target[-5] == 0xE9 || target[-5] == 0xE8)) {
        return true;  // jmp / call rel32（尾调用或 noreturn 调用之后就是下一个函数）
    }
    return target - textBegin >= 2 && target[-2] == 0xEB;  // jmp rel8
}
#endif

static CreateAppSystemsFn g_gate = nullptr;
static std::wstring g_gameRoot;
static std::wstring g_binDir;
static void* g_createAppSystems = nullptr;
static bool g_installed = false;

static HMODULE g_core = nullptr;
static dd::common::CoreBootFn g_coreBoot = nullptr;
static dd::common::CoreAppSystemsCreatedFn g_coreAfter = nullptr;

// ---- 跳板 ----

static std::uint8_t* AllocNear(std::uintptr_t target, std::size_t size) {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    const std::uintptr_t gran = si.dwAllocationGranularity;
    const std::uintptr_t floor = target > 0x7FFF0000 ? target - 0x7FFF0000 : gran;
#ifdef _WIN64
    const std::uintptr_t ceil = target + 0x7FFF0000;
#else
    // x86：用户地址空间顶部是 lpMaximumApplicationAddress（约 0x7ffeffff），向上搜索别越过它
    const std::uintptr_t maximum = reinterpret_cast<std::uintptr_t>(si.lpMaximumApplicationAddress);
    const std::uintptr_t ceilRaw = target + 0x7FFF0000;
    const std::uintptr_t ceil = ceilRaw < target || ceilRaw > maximum ? maximum : ceilRaw;
#endif
    for (int direction = 0; direction < 2; ++direction) {
        std::uintptr_t p = (target & ~(gran - 1)) + (direction ? gran : 0);
        while (p > floor && p < ceil) {
            MEMORY_BASIC_INFORMATION mbi{};
            if (VirtualQuery(reinterpret_cast<void*>(p), &mbi, sizeof(mbi)) &&
                mbi.State == MEM_FREE && mbi.RegionSize >= size) {
                void* block = VirtualAlloc(reinterpret_cast<void*>(p), size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
                if (block) return static_cast<std::uint8_t*>(block);
            }
            p += direction ? gran : (std::uintptr_t)0 - gran;
        }
    }
    return nullptr;
}

#ifdef _WIN64
extern "C" void* __fastcall DDEarly_CreateAppSystemsDetour(void* a1);
#elif defined(DD_BR_OBSERVER)
extern "C" void __cdecl DDEarly_CreateAppSystemsDetour();
#else
extern "C" void* __cdecl DDEarly_CreateAppSystemsDetour();
#endif

// 返回 true 表示已安装。失败时写明原因，不做任何修改，保持原版行为。
static bool Install(const std::wstring& gameRoot, const std::wstring& binDir) {
    HMODULE exe = GetModuleHandleW(nullptr);
    const std::uint8_t* text = nullptr;
    std::size_t textSize = 0;
    if (!dd::common::ModuleTextSection(exe, &text, &textSize)) {
        Log(L"[DDCore] 无法定位 Darkest.exe 的 .text 节，新协议功能不可用");
        return false;
    }

    std::vector<int> pattern;
    if (!dd::common::ParsePattern(kPattern_CreateAppSystems, pattern)) {
        Log(L"[DDCore] 特征码格式错误，新协议功能不可用");
        return false;
    }
    const std::uint8_t* hit = nullptr;
    const std::size_t hits = dd::common::ScanPattern(text, textSize, pattern, &hit);
    if (hits != 1) {
        Log(L"[DDCore] 特征码 CreateAppSystems 未唯一命中（命中 " + std::to_wstring(hits) +
            L" 次），不安装早期 hook，DDCore 不启动，新协议插件不可用");
        return false;
    }

    auto* target = const_cast<std::uint8_t*>(hit);
    if (!IsFunctionEntry(target, text)) {
        Log(L"[DDCore] 特征码 CreateAppSystems 命中的位置不是函数入口，不安装早期 hook，DDCore 不启动，新协议插件不可用");
        return false;
    }

    // Validate complete entry instructions before copying the loaded bytes.
    const unsigned steal = kSteal_CreateAppSystems;
    const std::size_t available = textSize - static_cast<std::size_t>(target - text);
#ifdef DD_BR_OBSERVER
    static_assert(kSteal_CreateAppSystems == 6);
    const bool entryOk = dd_port::BrStartupEntryMatches(reinterpret_cast<std::uintptr_t>(exe), target, available);
#else
    std::vector<int> entry;
    bool entryOk = steal <= available &&
        dd::common::ParsePattern(kEntry_CreateAppSystems, entry) && entry.size() == steal;
    for (std::size_t i = 0; entryOk && i < entry.size(); ++i) {
        entryOk = entry[i] >= 0 && target[i] == static_cast<std::uint8_t>(entry[i]);
    }
#endif
    if (!entryOk) {
        Log(L"[DDCore] CreateAppSystems 入口字节不符，不安装早期 hook");
        return false;
    }

    auto* page = AllocNear(reinterpret_cast<std::uintptr_t>(target), 0x1000);
    if (!page) {
        Log(L"[DDCore] 无法在 Darkest.exe 附近分配跳板页，不安装早期 hook");
        return false;
    }

    // page+0x00：长跳到 C++ detour。
    // x64：FF 25 00 00 00 00 是 jmp [rip]，目标放在 +6 的 8 字节槽。
    // x86：FF 25 是绝对寻址的 jmp [disp32]，disp32 指向 +6 的 4 字节槽（两个架构这条指令的机器码形状不同）
#ifdef _WIN64
    page[0] = 0xFF;
    page[1] = 0x25;
    std::memset(page + 2, 0, 4);
    void* detour = reinterpret_cast<void*>(&DDEarly_CreateAppSystemsDetour);
    std::memcpy(page + 6, &detour, sizeof(detour));
#else
    page[0] = 0xFF;
    page[1] = 0x25;
    void* slot = page + 6;
    std::memcpy(page + 2, &slot, 4);
    void* detour = reinterpret_cast<void*>(&DDEarly_CreateAppSystemsDetour);
    std::memcpy(page + 6, &detour, sizeof(detour));
#endif

    // page+0x20：gate = 搬走的入口指令 + 跳回 target+steal
    auto* gate = page + 0x20;
    std::memcpy(gate, target, steal);
    gate[steal] = 0xE9;
    const auto backRel = static_cast<std::uint32_t>(
        reinterpret_cast<std::uintptr_t>(target + steal) - reinterpret_cast<std::uintptr_t>(gate + steal + 5));
    std::memcpy(gate + steal + 1, &backRel, sizeof(backRel));
    FlushInstructionCache(GetCurrentProcess(), page, 0x20 + steal + 5);
    g_gate = reinterpret_cast<CreateAppSystemsFn>(gate);
    g_gameRoot = gameRoot;
    g_binDir = binDir;
    g_createAppSystems = target;

    DWORD old = 0;
    if (!VirtualProtect(target, steal, PAGE_EXECUTE_READWRITE, &old)) {
        Log(L"[DDCore] VirtualProtect 失败，不安装早期 hook");
        VirtualFree(page, 0, MEM_RELEASE);
        g_gate = nullptr;
        return false;
    }
    const auto rel = static_cast<std::uint32_t>(
        reinterpret_cast<std::uintptr_t>(page) - reinterpret_cast<std::uintptr_t>(target + 5));
    target[0] = 0xE9;
    std::memcpy(target + 1, &rel, sizeof(rel));
    std::memset(target + 5, 0x90, steal - 5);
    DWORD restored = 0;
    VirtualProtect(target, steal, old, &restored);
    FlushInstructionCache(GetCurrentProcess(), target, steal);

    g_installed = true;
    return true;
}

// DllMain 里调用：SEH 兜底，任何异常都不能阻止游戏启动
static bool InstallGuarded(const std::wstring& gameRoot, const std::wstring& binDir) {
    __try {
        return Install(gameRoot, binDir);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// ---- 主线程上加载 DDCore ----

struct BootOutcome {
    HMODULE core = nullptr;
    DWORD loadError = 0;
    int result = dd::common::kCoreBootDisabled;
    bool crashed = false;
};

static void LoadCoreRaw(const wchar_t* path, BootOutcome& outcome, const dd::common::CoreBootInfo& info) {
    __try {
        HMODULE core = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!core) {
            outcome.loadError = GetLastError();
            return;
        }
        outcome.core = core;
        g_coreBoot = reinterpret_cast<dd::common::CoreBootFn>(GetProcAddress(core, dd::common::kCoreBootExport));
        g_coreAfter = reinterpret_cast<dd::common::CoreAppSystemsCreatedFn>(
            GetProcAddress(core, dd::common::kCoreAppSystemsCreatedExport));
        if (!g_coreBoot || !g_coreAfter) {
            outcome.loadError = ERROR_PROC_NOT_FOUND;
            return;
        }
        outcome.result = g_coreBoot(&info);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outcome.crashed = true;
    }
}

static void AfterCoreRaw(bool* crashed) {
    __try {
        g_coreAfter();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *crashed = true;
    }
}

}  // namespace dd_early

// hook 触发时已在主线程，不再受加载器锁约束
#ifdef _WIN64
extern "C" void* __fastcall DDEarly_CreateAppSystemsDetour(void* a1)
#elif defined(DD_BR_OBSERVER)
extern "C" void __cdecl DDEarly_CreateAppSystemsDetour()
#else
extern "C" void* __cdecl DDEarly_CreateAppSystemsDetour()
#endif
{
    using namespace dd_early;
    Log(L"[DDCore] CreateAppSystems 命中，线程 " + std::to_wstring(GetCurrentThreadId()) + L"，启动 DDCore");

    const std::wstring path = g_binDir + dd_port::core_path;
    dd::common::CoreBootInfo info{};
    info.size = sizeof(info);
    info.version = dd::common::kCoreBootVersion;
    info.gameRoot = g_gameRoot.c_str();
    info.binDir = g_binDir.c_str();
    info.createAppSystems = g_createAppSystems;

    BootOutcome outcome;
    if (dd_port::MatchesPin(path, dd_port::core_sha1)) {
        LoadCoreRaw(path.c_str(), outcome, info);
    } else {
        outcome.loadError = ERROR_INVALID_DATA;
    }

    const bool usable = g_coreBoot && g_coreAfter && !outcome.crashed && outcome.result != dd::common::kCoreBootDisabled;
    if (outcome.crashed) {
        Log(L"[DDCore] DDCore 启动时发生异常，已隔离，游戏继续运行");
    } else if (!outcome.core) {
        Log(L"[DDCore] 未加载配套核心（错误码 " + std::to_wstring(outcome.loadError) + L"），新协议功能不可用");
    } else if (!usable) {
        Log(L"[DDCore] DDCore 启动失败或已停用，游戏继续运行，详情见 DDCore.log");
    } else {
        Log(outcome.result == dd::common::kCoreBootRunning ? L"[DDCore] DDCore 已启动" : L"[DDCore] DDCore 休眠（没有新协议插件）");
    }

#ifdef _WIN64
    void* result = g_gate(a1);
#elif defined(DD_BR_OBSERVER)
    g_gate();
#else
    void* result = g_gate();
#endif

    if (usable) {
        bool crashed = false;
        AfterCoreRaw(&crashed);
        if (crashed) {
            Log(L"[DDCore] DDCore 的 AppSystemsCreated 发生异常，已隔离");
        }
    }
#ifndef DD_BR_OBSERVER
    return result;
#endif
}
