#include "pch.h"
#include <shlwapi.h>

// Keep the legacy 32-bit declarations available under internal names. The proxy's
// exported names and calling conventions must match both games' import tables.
#define _IMAGEHLP_SOURCE_
#define MiniDumpWriteDump MiniDumpWriteDump_Original
#define SymSetOptions SymSetOptions_Original
#define SymGetLineFromAddr SymGetLineFromAddr_Original
#define SymFunctionTableAccess SymFunctionTableAccess_Original
#define SymGetModuleBase SymGetModuleBase_Original
#define StackWalk StackWalk_Original
#define SymInitialize SymInitialize_Original
#include <dbghelp.h>
#undef _IMAGEHLP_SOURCE_
#undef MiniDumpWriteDump
#undef SymSetOptions
#undef SymGetLineFromAddr
#undef SymFunctionTableAccess
#undef SymGetModuleBase
#undef StackWalk
#undef SymInitialize

#include "../common/runtime_profile.h"
#include "core_pin.h"

#include <cstdio>
#include <string>

#pragma comment(lib, "shlwapi.lib")

namespace {

FILE* g_logFile = nullptr;

void Log(const std::wstring& msg) {
    OutputDebugStringW((L"[DD32Loader] " + msg + L"\n").c_str());
    if (g_logFile) {
        fwprintf(g_logFile, L"[DD32Loader] %s\n", msg.c_str());
        fflush(g_logFile);
    }
}

void LogInit(const std::wstring& gameRoot) {
    const auto data = gameRoot + dd_port::data_leaf;
    CreateDirectoryW(data.c_str(), nullptr);
    const auto log = data + L"\\log";
    CreateDirectoryW(log.c_str(), nullptr);
#ifdef DD_BR_OBSERVER
    _wfopen_s(&g_logFile, (log + L"\\BRLoader.log").c_str(), L"w, ccs=UTF-8");
#else
    _wfopen_s(&g_logFile, (log + L"\\DD32Loader.log").c_str(), L"w, ccs=UTF-8");
#endif
}

HMODULE SystemDbghelp() {
    // Only on first forwarded call, never while attaching this DLL. An explicit
    // system path keeps this lookup from resolving back to the app-local proxy.
    static const HMODULE module = []() -> HMODULE {
        wchar_t sysDir[MAX_PATH] = {};
        const UINT len = GetSystemDirectoryW(sysDir, MAX_PATH);
        if (!len || len >= MAX_PATH) {
            return nullptr;
        }
        const std::wstring path = std::wstring(sysDir) + L"\\dbghelp.dll";
        return LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    }();
    return module;
}

template <class T>
T SystemProc(const char* name) {
    const auto module = SystemDbghelp();
    return module ? reinterpret_cast<T>(GetProcAddress(module, name)) : nullptr;
}

std::wstring GetModuleDirectory(HMODULE module) {
    wchar_t path[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameW(module, path, MAX_PATH);
    if (!len || len >= MAX_PATH || !PathRemoveFileSpecW(path)) {
        return {};
    }
    return path;
}

std::wstring GetGameRootFromBinDir(std::wstring binDir) {
    // DD1: <root>\_windows\win32. Black Reliquary: <root>\_windows.
    const auto leaf = [](const std::wstring& p) { return p.c_str() + (p.find_last_of(L'\\') + 1); };
    const auto up = [](std::wstring& p) {
        if (!PathRemoveFileSpecW(p.data())) {
            return false;
        }
        p.resize(wcslen(p.c_str()));
        return true;
    };
    if (binDir.empty() || (_wcsicmp(leaf(binDir), L"win32") == 0 && !up(binDir))) {
        return {};
    }
    if (_wcsicmp(leaf(binDir), L"_windows") != 0 && _wcsicmp(leaf(binDir), L"_windowsnosteam") != 0) {
        return {};
    }
    return up(binDir) ? binDir : std::wstring();
}

}  // namespace

extern "C" BOOL WINAPI MiniDumpWriteDump(HANDLE process, DWORD pid, HANDLE file, MINIDUMP_TYPE type,
    PMINIDUMP_EXCEPTION_INFORMATION exception, PMINIDUMP_USER_STREAM_INFORMATION streams,
    PMINIDUMP_CALLBACK_INFORMATION callback) {
    static const auto fn = SystemProc<decltype(&MiniDumpWriteDump_Original)>("MiniDumpWriteDump");
    return fn ? fn(process, pid, file, type, exception, streams, callback) : FALSE;
}

extern "C" DWORD WINAPI SymSetOptions(DWORD options) {
    static const auto fn = SystemProc<decltype(&SymSetOptions_Original)>("SymSetOptions");
    return fn ? fn(options) : 0;
}

extern "C" BOOL WINAPI SymGetLineFromAddr(HANDLE process, DWORD addr, PDWORD displacement, PIMAGEHLP_LINE line) {
    static const auto fn = SystemProc<decltype(&SymGetLineFromAddr_Original)>("SymGetLineFromAddr");
    return fn ? fn(process, addr, displacement, line) : FALSE;
}

extern "C" PVOID WINAPI SymFunctionTableAccess(HANDLE process, DWORD addr) {
    static const auto fn = SystemProc<decltype(&SymFunctionTableAccess_Original)>("SymFunctionTableAccess");
    return fn ? fn(process, addr) : nullptr;
}

extern "C" DWORD WINAPI SymGetModuleBase(HANDLE process, DWORD addr) {
    static const auto fn = SystemProc<decltype(&SymGetModuleBase_Original)>("SymGetModuleBase");
    return fn ? fn(process, addr) : 0;
}

extern "C" BOOL WINAPI StackWalk(DWORD machine, HANDLE process, HANDLE thread, LPSTACKFRAME frame,
    PVOID context, PREAD_PROCESS_MEMORY_ROUTINE readMemory, PFUNCTION_TABLE_ACCESS_ROUTINE functionTable,
    PGET_MODULE_BASE_ROUTINE moduleBase, PTRANSLATE_ADDRESS_ROUTINE translate) {
    static const auto fn = SystemProc<decltype(&StackWalk_Original)>("StackWalk");
    return fn ? fn(machine, process, thread, frame, context, readMemory, functionTable, moduleBase, translate) : FALSE;
}

extern "C" BOOL WINAPI SymInitialize(HANDLE process, PCSTR path, BOOL invade) {
    static const auto fn = SystemProc<decltype(&SymInitialize_Original)>("SymInitialize");
    return fn ? fn(process, path, invade) : FALSE;
}

#include "early_hook.h"

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        try {
            const auto binDir = GetModuleDirectory(module);
            if (dd_port::PinnedGameSha1(GetModuleHandleW(nullptr), binDir).empty()) {
                return TRUE;
            }
            const auto root = GetGameRootFromBinDir(binDir);
#ifdef DD_BR_OBSERVER
            if (binDir != root + dd_port::br_bin_leaf) {
                return TRUE;
            }
#else
            if (binDir != root + L"\\_windows\\win32") {
                return TRUE;
            }
#endif
            if (root.empty() || !dd_port::HasPinnedRuntime(binDir, dd_port::core_sha1)) {
                OutputDebugStringW(L"[DD32Loader] Bundled runtime missing or mismatched; forwarding only.\n");
                return TRUE;
            }
            LogInit(root);
            Log(dd_early::InstallGuarded(root, binDir) ? L"早期入口已安装" : L"早期入口未安装，保持原版行为");
        } catch (...) {
            OutputDebugStringW(L"[DD32Loader] Startup check failed.\n");
        }
    } else if (reason == DLL_PROCESS_DETACH && g_logFile) {
        fclose(g_logFile);
        g_logFile = nullptr;
    }
    return TRUE;
}
