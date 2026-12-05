#pragma once
// 在目标模块附近申请可执行页，供 ±2GB 内的 jmp rel32 跳板共用。

#include <cstddef>
#include <cstdint>
#include <windows.h>

namespace dd_loader {

inline std::uint8_t* AllocNear(std::uintptr_t target, std::size_t size) {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    const std::uintptr_t gran = si.dwAllocationGranularity;
    const std::uintptr_t floor = target > 0x7FFF0000 ? target - 0x7FFF0000 : gran;
    const std::uintptr_t ceil = target + 0x7FFF0000;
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

}  // namespace dd_loader
