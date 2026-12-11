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
// U1 第四轮修复 FG（审核 D 的 D3-S1）：这一处依赖的游戏布局全部登记在清单里，和 DDCore、tools/dd_update.py 同一份：
//   signatures.inc  BuildNumberCall（调用序列，LOADER，解析结果是第一条 lea 引用的本地化键）、BuildNumberFormat（格式化函数的入口）
//   layout.inc      BuildNumberCall 的同一性依据（键是 "str_build_number"）、BuildNumberCallOffset（要改的 call 在序列里的偏移，
//                   依据核对它是 E8、目标是格式化函数）、BuildNumberBufferSize（容量）、ProtoBuildNumberFormat（detour 的原型）
// 安装前用 DDCore 的 layout_check.cpp（同一份源码）只解析这两条特征码、求值这些依据，全部成立才装；任何一条不成立（特征码不唯一、
// 键换了、call 的目标不是格式化函数……）都什么都不改、写一条 WARN，游戏照常运行，只是不显示加载器版本号。
// verify、基线、repair 也照这些条目核对（依赖表 loader.version_ui）。
//
// 跳板页和 gate 的字节布局在 version_gate.h（审核 D 的 D3-S2：gate 直接 jmp 进原函数，栈对齐和直接调用时一样；D3-N1：rel32 先核对
// 范围再写）。

#include "../common/pattern.h"
#include "layout_check.h"
#include "layout.h"
#include "loader_version.h"
#include "near_alloc.h"
#include "version_check.h"
#include "version_gate.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

extern "C" char* __fastcall DDVersion_FormatDetour(void* localized, char* buffer, int size, int value);

namespace dd_version {

namespace chk = ddc::game::check;

using FormatFn = char*(__fastcall*)(void*, char*, int, int);
// detour 按 4 个整数寄存器转发（layout.inc 的 ProtoBuildNumberFormat；DD_PROTO 写的是游戏函数的变参原型）
static_assert(ddc::game::layout::kArgs<FormatFn> == ddc::game::layout::kProtoBuildNumberFormat,
    "版本号 detour 的参数个数和 layout.inc 的 ProtoBuildNumberFormat 不一致");
static_assert(ddc::game::layout::kArgs<decltype(&DDVersion_FormatDetour)> == ddc::game::layout::kProtoBuildNumberFormat,
    "版本号 detour 的参数个数和 layout.inc 的 ProtoBuildNumberFormat 不一致");

static FormatFn g_gate = nullptr;
static bool g_installed = false;

static std::wstring Wide(const std::string& text) {
    if (text.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &out[0], n);
    return out;
}

// 按清单核对（version_check.h），成立时给出要改的 call 和格式化函数的地址。不成立时 why 写明原因
static bool Locate(const std::uint8_t* base, std::uint8_t** callSite, std::uint8_t** target, std::wstring* why) {
    chk::ImageView view;
    std::string error;
    if (!chk::DescribeImage(base, reinterpret_cast<std::uintptr_t>(base), &view, &error)) {
        *why = L"无法解析 Darkest.exe 的 PE 头：" + Wide(error);
        return false;
    }
    dd_loader::VersionSite site;
    if (!dd_loader::LocateBuildNumberCall(view, &site, &error)) {
        *why = Wide(error);
        return false;
    }
    *callSite = const_cast<std::uint8_t*>(base + site.callRva);
    *target = const_cast<std::uint8_t*>(base + site.targetRva);
    return true;
}

static bool Install() {
    const auto* base = reinterpret_cast<const std::uint8_t*>(GetModuleHandleW(nullptr));
    std::uint8_t* callSite = nullptr;
    std::uint8_t* target = nullptr;
    std::wstring why;
    if (!Locate(base, &callSite, &target, &why)) {
        LogWarn(L"版本", L"清单核对不成立，不显示加载器版本号：" + why);
        return false;
    }

    // 跳板页放在 callSite 附近（被改的是 callSite 的 rel32；审核 D 的 D3-N1）。gate 要 jmp 到 target，两处都核对 rel32 的范围
    auto* page = dd_loader::AllocNear(reinterpret_cast<std::uintptr_t>(callSite), 0x1000);
    if (!page) {
        LogWarn(L"版本", L"无法在 Darkest.exe 附近分配跳板页");
        return false;
    }
    std::int32_t newRel = 0;
    void* detour = reinterpret_cast<void*>(&DDVersion_FormatDetour);
    if (!dd_loader::Rel32(callSite + 5, page, &newRel) || !dd_loader::WriteVersionPage(page, detour, target)) {
        VirtualFree(page, 0, MEM_RELEASE);
        LogWarn(L"版本", L"跳板页离 call 或格式化函数超出 rel32 范围，不显示加载器版本号");
        return false;
    }
    FlushInstructionCache(GetCurrentProcess(), page, dd_loader::kVersionPageBytes);
    g_gate = reinterpret_cast<FormatFn>(dd_loader::VersionGate(page));

    // 只改 callSite 的 rel32：E8 rel32 -> page。
    DWORD old = 0;
    if (!VirtualProtect(callSite, 5, PAGE_EXECUTE_READWRITE, &old)) {
        g_gate = nullptr;
        VirtualFree(page, 0, MEM_RELEASE);
        LogWarn(L"版本", L"VirtualProtect 失败（" + FormatWinError(GetLastError()) + L"），不安装加载器版本号");
        return false;
    }
    std::memcpy(callSite + 1, &newRel, 4);
    DWORD restored = 0;
    VirtualProtect(callSite, 5, old, &restored);
    FlushInstructionCache(GetCurrentProcess(), callSite, 5);

    g_installed = true;
    return true;
}

static bool InstallGuarded() {
    __try {
        return Install();
    } __except (dd_loader::CaptureException(GetExceptionInformation(), &g_lastException)) {
        LogCapturedException(DD_ERROR, L"版本", L"安装版本号 hook", g_lastException);
        return false;
    }
}

}  // namespace dd_version

// 只有主菜单那一处 call 会进这里。rcx=LocalizedString*，rdx=输出缓冲，r8d=容量，r9d=游戏构建号。
// gate 直接 jmp 进原函数：原函数看到的调用帧就是这次 call（返回地址、home 区），和游戏直接调用时一样。
extern "C" char* __fastcall DDVersion_FormatDetour(void* localized, char* buffer, int size, int value) {
    char* result = dd_version::g_gate ? dd_version::g_gate(localized, buffer, size, value) : nullptr;
    if (!buffer || size <= 0) return result;

    // 这一处调用点固定传 0x100 字节栈缓冲（BuildNumberBufferSize）；原函数已写入以 '\0' 结尾的版本号。
    std::size_t len = 0;
    while (len < static_cast<std::size_t>(size) && buffer[len] != '\0') ++len;
    static const char kSuffix[] = "\n加载器版本：" DD_LOADER_VERSION;
    const std::size_t suffixLen = sizeof(kSuffix) - 1;
    if (len + suffixLen < static_cast<std::size_t>(size)) {
        std::memcpy(buffer + len, kSuffix, suffixLen + 1);
    }
    return result;
}
