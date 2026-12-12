#pragma once
// 诊断用 SEH 的异常信息（U1 第四轮修复 FG，审核 D 的 D3-S3）。
//
// GetExceptionInformation() 给的指针只在过滤表达式里有效：它指向的 EXCEPTION_POINTERS、EXCEPTION_RECORD 在异常分发器的栈帧上，
// 进入 __except 处理块时栈已经展开，处理块里再调用函数（格式化日志的局部数组）就会把那片栈覆盖掉，读出来的是 0 或垃圾，
// 解引用垃圾指针还会在处理块里二次访问违例。所以在过滤表达式里调用 CaptureException，把要记的值复制出来，处理块只用复制的值：
//
//   __try { ... } __except (dd_loader::CaptureException(GetExceptionInformation(), &captured)) { 用 captured 写日志 }
//
// 加载器（dllmain.cpp、early_hook.h、version_ui.h）和单元测试（tests/unit/test_main.cpp 的「SEH 的异常信息」）用同一份。

#include <windows.h>

namespace dd_loader {

struct CapturedException {
    bool valid = false;           // 过滤时有异常记录
    DWORD code = 0;               // ExceptionCode
    const void* address = nullptr;  // ExceptionAddress
    ULONG_PTR info[2] = {};       // 访问违例的读写标志和地址（ExceptionInformation[0..1]，没有时为 0）
    DWORD infoCount = 0;
    DWORD thread = 0;
};

// 过滤表达式里调用，只复制、不分配、不写日志；总是返回 EXCEPTION_EXECUTE_HANDLER
inline int CaptureException(const EXCEPTION_POINTERS* pointers, CapturedException* out)
{
    *out = CapturedException{};
    out->thread = GetCurrentThreadId();
    if (pointers && pointers->ExceptionRecord) {
        const EXCEPTION_RECORD* record = pointers->ExceptionRecord;
        out->valid = true;
        out->code = record->ExceptionCode;
        out->address = record->ExceptionAddress;
        out->infoCount = record->NumberParameters < 2 ? record->NumberParameters : 2;
        for (DWORD i = 0; i < out->infoCount; ++i) {
            out->info[i] = record->ExceptionInformation[i];
        }
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

}  // namespace dd_loader
