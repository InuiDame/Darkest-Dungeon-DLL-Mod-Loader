#pragma once
// 主菜单版本号 hook 的跳板页（U1 第四轮修复 FG，审核 D 的 D3-S2、D3-N1）。只做字节布局和 rel32 的范围核对，不碰游戏，
// 加载器（version_ui.h）和单元测试（tests/unit/test_main.cpp 的「加载器跳板」）用同一份。
//
// 页的布局：
//   page+0x00  FF 25 00000000 <detour 的 8 字节地址>    被改的 call 的 rel32 指向这里，间接跳到 C++ detour（detour 在 dbghelp.dll 里，
//                                                       和游戏的距离可能超出 rel32）
//   page+0x20  E9 <rel32 到原函数>                       gate：detour 像普通函数一样 call 它，它直接 jmp 进原函数，原函数 ret 回 detour。
//                                                       原函数入口处的 rsp 就是 detour 那次 call 压完返回地址之后的 rsp，
//                                                       rsp % 16 == 8，和游戏直接调用时一样（x64 ABI）。审核 D 的 D3-S2：原来的
//                                                       gate 是「call 原函数; ret」，多压了一次返回地址，原函数入口 rsp % 16 == 0

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace dd_loader {

inline constexpr std::size_t kVersionGateOffset = 0x20;
inline constexpr std::size_t kVersionPageBytes = 0x40;  // 写到的范围（FlushInstructionCache 用）

// next 是 rel32 所在指令的下一条指令的地址（rel32 从这里算），to 是目标。差值在 int32 范围里时写 out、返回 true
// （审核 D 的 D3-N1：原来直接 static_cast<int32_t>，超出范围时静默截断、跳到错的地址）
inline bool Rel32(const void* next, const void* to, std::int32_t* out)
{
    const auto diff = static_cast<std::int64_t>(reinterpret_cast<std::intptr_t>(to) - reinterpret_cast<std::intptr_t>(next));
    if (diff < INT32_MIN || diff > INT32_MAX) {
        return false;
    }
    *out = static_cast<std::int32_t>(diff);
    return true;
}

// 写跳板页。target 离 gate 超出 rel32 时什么都不写、返回 false
inline bool WriteVersionPage(std::uint8_t* page, const void* detour, const void* target)
{
    std::uint8_t* gate = page + kVersionGateOffset;
    std::int32_t gateRel = 0;
    if (!Rel32(gate + 5, target, &gateRel)) {
        return false;
    }
    page[0] = 0xFF;
    page[1] = 0x25;
    std::memset(page + 2, 0, 4);
    std::memcpy(page + 6, &detour, sizeof(detour));
    gate[0] = 0xE9;
    std::memcpy(gate + 1, &gateRel, 4);
    return true;
}

inline void* VersionGate(std::uint8_t* page)
{
    return page + kVersionGateOffset;
}

}  // namespace dd_loader
