#include "pch.h"
#include <windows.h>
#include <shlwapi.h>
#include <unordered_set>
#include <algorithm>
#define MiniDumpWriteDump MiniDumpWriteDump_Original
#include <dbghelp.h>
#undef MiniDumpWriteDump
#include <string>
#include <cstdio>
#include <unordered_map>
#include <vector>
#include <algorithm>

#include "../common/diag_text.h"
#include "../common/dll_config.h"
#include "../common/pe_exports.h"
#include "../common/pe_imports.h"
#include "seh_capture.h"

#pragma comment(lib, "shlwapi.lib")

// ===================== 日志 =====================
// DDModLoader.log 是加载器的统一诊断入口：
//   1. 每行都有时间、级别、模块，("[模块] " 前缀由老调用点自动识别)。
//   2. 追加写 + 每次启动把上一次的日志留成 DDModLoader.prev.log，崩溃后重启不会丢现场。
//   3. DDCore 和插件的 WARN/ERROR 也汇聚到这里（见 core/src/log.cpp）。
static HANDLE g_logFile = INVALID_HANDLE_VALUE;
static CRITICAL_SECTION g_logCs;
static bool g_logReady = false;
static std::wstring g_runId;

enum { DD_INFO = 2, DD_WARN = 3, DD_ERROR = 4 };

static const wchar_t* LevelText(int level) {
    return level >= DD_ERROR ? L"ERROR" : (level >= DD_WARN ? L"WARN " : L"INFO ");
}

static std::string ToUtf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
        nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(size > 0 ? size : 0), '\0');
    if (size > 0) {
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
            &out[0], size, nullptr, nullptr);
    }
    return out;
}

static std::wstring PrevLogPath(const std::wstring& logPath) {
    const std::size_t dot = logPath.find_last_of(L'.');
    if (dot == std::wstring::npos || dot < logPath.find_last_of(L'\\')) {
        return logPath + L".prev";
    }
    return logPath.substr(0, dot) + L".prev" + logPath.substr(dot);
}

static HANDLE OpenLogAppend(const std::wstring& logPath) {
    // 把上一次运行的日志留一份，再做本次启动的轮转。
    MoveFileExW(logPath.c_str(), PrevLogPath(logPath).c_str(), MOVEFILE_REPLACE_EXISTING);
    HANDLE file = CreateFileW(logPath.c_str(), FILE_APPEND_DATA | FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return INVALID_HANDLE_VALUE;
    BY_HANDLE_FILE_INFORMATION info{};
    if (GetFileInformationByHandle(file, &info) && info.nFileSizeLow == 0 && info.nFileSizeHigh == 0) {
        const unsigned char bom[] = { 0xEF, 0xBB, 0xBF };
        DWORD written = 0;
        WriteFile(file, bom, sizeof(bom), &written, nullptr);
    }
    return file;
}

// 优先写到 <游戏根目录>\DDModLoader\log，游戏目录不可写时退回用户目录和系统临时目录
static void LogInit(const std::wstring& logPath) {
    if (g_logReady) return;
    InitializeCriticalSection(&g_logCs);
    g_logReady = true;

    g_logFile = OpenLogAppend(logPath);
    if (g_logFile == INVALID_HANDLE_VALUE) {
        wchar_t localAppData[MAX_PATH] = {};
        if (GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH) > 0) {
            std::wstring dir = std::wstring(localAppData) + L"\\DDModLoader";
            CreateDirectoryW(dir.c_str(), nullptr);
            g_logFile = OpenLogAppend(dir + L"\\DDModLoader.log");
        }
    }
    if (g_logFile == INVALID_HANDLE_VALUE) {
        wchar_t temp[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, temp);
        g_logFile = OpenLogAppend(std::wstring(temp) + L"DDModLoader.log");
    }

    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t id[64] = {};
    _snwprintf_s(id, 64, L"%04d%02d%02d-%02d%02d%02d-%lu",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, GetCurrentProcessId());
    g_runId = id;
}

static void LogLine(int level, const std::wstring& module, const std::wstring& text) {
    if (!g_logReady) return;
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t stamp[64] = {};
    _snwprintf_s(stamp, 64, L"[%04d-%02d-%02d %02d:%02d:%02d.%03d] [%s] [%s] ",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
        LevelText(level), module.c_str());

    const std::wstring wide = std::wstring(stamp) + text;
    EnterCriticalSection(&g_logCs);
    OutputDebugStringW((L"[DDModLoader] " + wide + L"\n").c_str());
    if (g_logFile != INVALID_HANDLE_VALUE) {
        const std::string bytes = ToUtf8(wide + L"\n");
        DWORD written = 0;
        WriteFile(g_logFile, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
    }
    LeaveCriticalSection(&g_logCs);
}

// 老调用点保持源码不变：从 "[DDCore] xxx" 自动取模块标签，级别默认 INFO。
static void Log(const std::wstring& msg) {
    std::wstring module = L"加载器";
    std::wstring text;
    dd::common::SplitLogTag(msg, module, text, L"加载器");
    LogLine(DD_INFO, module, text);
}

static void LogInfo(const std::wstring& module, const std::wstring& text) {
    LogLine(DD_INFO, module, text);
}
static void LogWarn(const std::wstring& module, const std::wstring& text) {
    LogLine(DD_WARN, module, text);
}
static void LogError(const std::wstring& module, const std::wstring& text) {
    LogLine(DD_ERROR, module, text);
}
// 给 SEH 函数用：字面量版本，调用方不会构造临时 std::wstring（__try 里不允许对象展开）。
static void LogErrorRaw(const wchar_t* module, const wchar_t* text) {
    LogLine(DD_ERROR, module, text);
}

static void LogClose() {
    if (!g_logReady) return;
    if (g_logFile != INVALID_HANDLE_VALUE) {
        CloseHandle(g_logFile);
        g_logFile = INVALID_HANDLE_VALUE;
    }
    DeleteCriticalSection(&g_logCs);
    g_logReady = false;
}

// ===================== 诊断状态与异常定位 =====================
struct DiagState {
    int loaded = 0;
    int failed = 0;
    int skipped = 0;
    std::vector<std::wstring> failures;
    std::wstring earlyHook = L"未安装";
    std::wstring versionHook = L"未安装";
    std::wstring core = L"未触发";
    bool configMissing = false;
};
static DiagState g_diag;

// 异常地址所在的模块名 + 偏移。崩溃现场只用 kernel32/ntdll 调用，失败就退回纯地址。
static std::wstring DescribeFaultAddress(const void* address) {
    if (!address) return L"(空地址)";
    HMODULE owner = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(address), &owner)) {
        wchar_t raw[32] = {};
        _snwprintf_s(raw, 32, L"%p", address);
        return std::wstring(L"地址 ") + raw + L"（无法定位模块）";
    }
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(owner, path, MAX_PATH);
    const std::wstring full = path;
    const std::size_t slash = full.find_last_of(L"\\/");
    const std::wstring name = slash == std::wstring::npos ? full : full.substr(slash + 1);
    const auto offset = reinterpret_cast<std::uintptr_t>(address) -
        reinterpret_cast<std::uintptr_t>(owner);
    wchar_t suffix[48] = {};
    _snwprintf_s(suffix, 48, L"+0x%llX", static_cast<unsigned long long>(offset));
    return name + suffix;
}

// noinline：SEH 的 __try 函数里不能出现需要展开的 C++ 对象，异常格式化必须留在函数外。
// 只用过滤表达式里复制下来的值（seh_capture.h）：处理块里异常记录所在的栈已经展开，再读原来的指针会读到被覆盖的内容
// （审核 D 的 D3-S3：原来在这里读 GetExceptionInformation() 的指针，记出来的是「异常码 0x00000000，位置 (空地址)」）
__declspec(noinline) static void LogCapturedException(int level, const wchar_t* module, const wchar_t* what,
    const dd_loader::CapturedException& captured) {
    if (!captured.valid) {
        LogLine(level, module, std::wstring(what) + L"：没有异常记录");
        return;
    }
    wchar_t text[512] = {};
    _snwprintf_s(text, 512, L"%s：异常码 0x%08X，位置 %s，线程 %lu",
        what, captured.code, DescribeFaultAddress(captured.address).c_str(), captured.thread);
    std::wstring line = text;
    if (captured.code == EXCEPTION_ACCESS_VIOLATION && captured.infoCount == 2) {
        wchar_t detail[96] = {};
        _snwprintf_s(detail, 96, L"，%s地址 0x%llX", captured.info[0] == 0 ? L"读" : (captured.info[0] == 8 ? L"执行" : L"写"),
            static_cast<unsigned long long>(captured.info[1]));
        line += detail;
    }
    LogLine(level, module, line);
}

// 崩溃转储时异常还在分发（MiniDumpWriteDump 由游戏的未处理异常过滤器调用），指针有效，复制一份再按同样的格式写
static void LogException(int level, const wchar_t* module, const wchar_t* what, EXCEPTION_POINTERS* pointers) {
    dd_loader::CapturedException captured;
    dd_loader::CaptureException(pointers, &captured);
    LogCapturedException(level, module, what, captured);
}

// 诊断用 SEH 的过滤表达式把异常信息复制到这里，处理块只读这一份（dd_loader::CaptureException）。DllMain 和 CreateAppSystems 的
// detour 都在启动阶段、各只进一次，不会并发
static dd_loader::CapturedException g_lastException;

// ===================== MiniDumpWriteDump 转发 =====================
typedef BOOL(WINAPI* MiniDumpWriteDump_t)(
    HANDLE hProcess, DWORD ProcessId, HANDLE hFile,
    MINIDUMP_TYPE DumpType,
    PMINIDUMP_EXCEPTION_INFORMATION ExceptionParam,
    PMINIDUMP_USER_STREAM_INFORMATION UserStreamParam,
    PMINIDUMP_CALLBACK_INFORMATION CallbackParam);

static HMODULE g_hSysDbghelp = nullptr;
static MiniDumpWriteDump_t g_pfnMiniDumpWriteDump = nullptr;

static bool InitMiniDumpForwarder() {
    if (g_pfnMiniDumpWriteDump) return true;
    wchar_t sysDir[MAX_PATH] = {};
    if (!GetSystemDirectoryW(sysDir, MAX_PATH)) return false;
    std::wstring dllPath = std::wstring(sysDir) + L"\\dbghelp.dll";
    g_hSysDbghelp = LoadLibraryW(dllPath.c_str());
    if (!g_hSysDbghelp) return false;
    g_pfnMiniDumpWriteDump = (MiniDumpWriteDump_t)
        GetProcAddress(g_hSysDbghelp, "MiniDumpWriteDump");
    return g_pfnMiniDumpWriteDump != nullptr;
}

extern "C" __declspec(dllexport) BOOL WINAPI MiniDumpWriteDump(
    HANDLE hProcess, DWORD ProcessId, HANDLE hFile,
    MINIDUMP_TYPE DumpType,
    PMINIDUMP_EXCEPTION_INFORMATION ExceptionParam,
    PMINIDUMP_USER_STREAM_INFORMATION UserStreamParam,
    PMINIDUMP_CALLBACK_INFORMATION CallbackParam)
{
    // 游戏崩溃时这里是最后一条可靠日志：把异常码和“崩在哪个模块”写进 DDModLoader.log。
    if (ExceptionParam && ExceptionParam->ExceptionPointers) {
        LogException(DD_ERROR, L"崩溃", L"游戏崩溃", ExceptionParam->ExceptionPointers);
        if (hFile && hFile != INVALID_HANDLE_VALUE) {
            wchar_t dumpPath[MAX_PATH] = {};
            const DWORD n = GetFinalPathNameByHandleW(hFile, dumpPath, MAX_PATH, FILE_NAME_NORMALIZED);
            if (n > 0 && n < MAX_PATH) {
                LogError(L"崩溃", std::wstring(L"dump 文件：") + dumpPath);
            }
        }
    }
    else {
        LogWarn(L"崩溃", L"收到 dump 请求，但没有异常上下文");
    }
    if (!InitMiniDumpForwarder()) return FALSE;
    return g_pfnMiniDumpWriteDump(hProcess, ProcessId, hFile, DumpType,
        ExceptionParam, UserStreamParam, CallbackParam);
}

// ===================== 路径工具 =====================
static std::wstring GetModuleDirectory(HMODULE hModule) {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(hModule, path, MAX_PATH);
    PathRemoveFileSpecW(path);
    return path;
}

static std::wstring GetGameRootFromBinDir(const std::wstring& binDir) {
    std::wstring root = binDir;
    PathRemoveFileSpecW(root.data());
    root.resize(wcslen(root.c_str()));
    PathRemoveFileSpecW(root.data());
    root.resize(wcslen(root.c_str()));
    return root;
}

// 配置和日志统一放在 <游戏根目录>\DDModLoader 的 cfg、log 子目录，与 GUI 保持一致
static std::wstring GetDataDir(const std::wstring& gameRoot, const wchar_t* subDir) {
    std::wstring dir = gameRoot + L"\\DDModLoader";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\";
    dir += subDir;
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

static bool DirectoryExists(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
}

// ===================== 失败原因描述 =====================
static std::wstring FormatWinError(DWORD error) {
    wchar_t* buffer = nullptr;
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
        FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, error, 0,
        reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
    std::wstring text;
    if (buffer && n > 0) text.assign(buffer, n);
    if (buffer) LocalFree(buffer);
    while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n')) text.pop_back();
    return text;
}

// path 的导入表里的 name 能不能找到。查找范围和加载它时（SetDllDirectoryW 指向它所在的目录）系统会找的一样：已经载入进程的同名
// 模块，然后按顺序找 exe 所在目录、它自己的目录、System32、Windows 目录、PATH。只用来给错误码 126 补充说明，宁可漏报不误报
static bool ImportCanBeFound(const std::wstring& name, const std::wstring& dllDir) {
    // API Set（api-ms-win-*、ext-ms-*）由系统映射到真正的 DLL，磁盘上多半没有同名文件
    if (_wcsnicmp(name.c_str(), L"api-ms-win-", 11) == 0 || _wcsnicmp(name.c_str(), L"ext-ms-", 7) == 0) return true;
    if (GetModuleHandleW(name.c_str())) return true;

    wchar_t systemDir[MAX_PATH] = {};
    wchar_t windowsDir[MAX_PATH] = {};
    GetSystemDirectoryW(systemDir, MAX_PATH);
    GetWindowsDirectoryW(windowsDir, MAX_PATH);
    std::wstring dirs = GetModuleDirectory(GetModuleHandleW(nullptr)) + L";" + dllDir + L";" + systemDir + L";" + windowsDir;
    const DWORD envSize = GetEnvironmentVariableW(L"PATH", nullptr, 0);
    if (envSize > 1) {
        std::wstring env(envSize, L'\0');
        env.resize(GetEnvironmentVariableW(L"PATH", &env[0], envSize));
        dirs += L";" + env;
    }
    wchar_t found[MAX_PATH] = {};
    return SearchPathW(dirs.c_str(), name.c_str(), L".dll", MAX_PATH, found, nullptr) != 0;
}

// 错误码 126 最常见的原因是依赖 DLL 缺失。只读 PE 导入表，不运行 DLL。
static std::vector<std::wstring> FindMissingImports(const std::wstring& path) {
    std::vector<std::wstring> missing;
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"rb") != 0 || !file) return missing;
    std::fseek(file, 0, SEEK_END);
    const long size = std::ftell(file);
    std::fseek(file, 0, SEEK_SET);
    if (size <= 0 || size > 64 * 1024 * 1024) { std::fclose(file); return missing; }
    std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
    if (std::fread(bytes.data(), 1, bytes.size(), file) != bytes.size()) {
        std::fclose(file);
        return missing;
    }
    std::fclose(file);

    std::wstring dir = path;
    const std::size_t slash = dir.find_last_of(L"\\/");
    if (slash != std::wstring::npos) dir.resize(slash);
    for (const std::string& import : dd::common::PeImportNames(bytes.data(), bytes.size())) {
        std::wstring name;
        for (const char c : import) name.push_back(static_cast<unsigned char>(c));
        if (!ImportCanBeFound(name, dir)) missing.push_back(name);
    }
    return missing;
}

static std::wstring DescribeLoadFailure(const std::wstring& path, DWORD error) {
    std::wstring text = L"错误码 " + std::to_wstring(error) + L"（" + FormatWinError(error) + L"）";
    const wchar_t* hint = dd::common::LoadErrorHint(error);
    if (hint && *hint) { text += L"；"; text += hint; }
    const std::wstring peIssue = dd::common::CheckPeHeader(path);
    if (!peIssue.empty()) text += L"；文件头：" + peIssue;
    if (error == ERROR_MOD_NOT_FOUND) {
        const auto missing = FindMissingImports(path);
        if (!missing.empty()) {
            text += L"；导入表里找不到：";
            for (std::size_t i = 0; i < missing.size(); ++i) {
                if (i) text += L"、";
                text += missing[i];
            }
        }
    }
    return text;
}

// ===================== MOD 扫描加载 =====================
static const std::wstring kForceLoadFolderName = L"DD Mod Lib";

static int g_loadedCount = 0;
static int g_failedCount = 0;

// 前置目录中已成功加载的 DLL 文件名（小写）。其他目录的同名 DLL 不再加载，
// 兼容仍在使用独立版的创意工坊玩家，避免同一个插件被按不同路径加载两次
static std::unordered_set<std::wstring> g_forceLoadedNames;

static std::wstring ToLowerName(std::wstring name) {
    std::transform(name.begin(), name.end(), name.begin(), ::towlower);
    return name;
}

static const std::unordered_set<std::wstring> kExcludedDlls = {
    L"dbghelp.dll",
    L"fmod.dll",
    L"fmod64.dll",
    L"fmodstudio.dll",
    L"fmodstudio64.dll",
    L"sdl2.dll",
    L"glew32.dll",
    L"glew64.dll",
    L"steam_api.dll",
    L"steam_api64.dll",
    L"vcruntime140.dll",
    L"vcruntime140_1.dll",
    L"msvcp140.dll"
};

static bool IsExcludedDll(const std::wstring& fileName) {
    std::wstring lower = fileName;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
    return kExcludedDlls.count(lower) > 0;
}

// ---------- 配置文件 ----------
static dd::common::DllConfig g_dllConfig;
// 行序 = GUI 调整后的加载顺序。未列出的 DLL 一律不加载，所以顺序表与启用表同源。
static dd::common::DllConfigOrder g_dllOrder;

static void LoadConfig(const std::wstring& path) {
    std::size_t count = 0;
    if (!dd::common::LoadDllConfig(path, g_dllConfig, &count)) {
        g_diag.configMissing = true;
        LogWarn(L"配置", L"未找到 " + path + L"，所有非内置 DLL 默认不加载（需在 GUI 中启用）。");
        return;
    }
    dd::common::LoadDllConfigOrder(path, g_dllOrder);
    LogInfo(L"配置", L"读取 " + std::to_wstring(count) + L" 条启用规则：" + path +
        L"，加载顺序 " + std::to_wstring(g_dllOrder.paths.size()) + L" 项（按 cfg 行序）");
}

// 待加载项：先收集、后按 cfg 行序排序。directory 用于还原 SetDllDirectory。
struct PendingDll {
    std::wstring fullPath;
    std::wstring directory;
    std::wstring fileName;
};
static std::vector<PendingDll> g_pending;

// 实际加载一个 DLL；forceLoad=true 是 DD Mod Lib 的预制 DLL，保持原有的立即加载语义。
static void LoadOneDll(const std::wstring& fullPath, const std::wstring& directory,
    const std::wstring& fileName, bool forceLoad)
{
    std::wstring oldDir;
    DWORD oldDirLen = GetDllDirectoryW(0, nullptr);
    if (oldDirLen > 0) {
        oldDir.resize(oldDirLen);
        GetDllDirectoryW(oldDirLen, &oldDir[0]);
    }

    SetDllDirectoryW(directory.c_str());
    HMODULE hMod = LoadLibraryW(fullPath.c_str());
    DWORD err = GetLastError();

    if (oldDir.empty()) SetDllDirectoryW(nullptr);
    else SetDllDirectoryW(oldDir.c_str());

    if (hMod) {
        g_loadedCount++;
        if (forceLoad) g_forceLoadedNames.insert(ToLowerName(fileName));
        LogInfo(L"加载", L"加载成功 -> " + fullPath);
    }
    else {
        g_failedCount++;
        const std::wstring detail = DescribeLoadFailure(fullPath, err);
        LogError(L"加载", L"加载失败 -> " + fullPath + L"（" + detail + L"）");
        g_diag.failures.push_back(fileName + L"：" + detail);
    }
}

// 按 cfg 行序加载收集到的普通 DLL。未在 cfg 里的不会进 g_pending（扫描时已跳过）。
static void LoadPendingDlls()
{
    std::stable_sort(g_pending.begin(), g_pending.end(),
        [](const PendingDll& a, const PendingDll& b) {
            return g_dllOrder.Find(a.fullPath) < g_dllOrder.Find(b.fullPath);
        });
    for (const auto& p : g_pending) {
        LoadOneDll(p.fullPath, p.directory, p.fileName, false);
    }
    LogInfo(L"加载", L"按 DDModLoader.cfg 行序加载 " + std::to_wstring(g_pending.size()) + L" 个 DLL");
    g_pending.clear();
}

// ===================== 扫描加载（修改）=====================
// forceLoad=true 时忽略配置文件，强制加载
// skipDirectSubDir 非空时，跳过当前目录下直接子文件夹（不递归到该子文件夹），用于跳过 mods\DD Mod Lib
static void ScanAndLoadDLLs(const std::wstring& directory,
    bool forceLoad = false,
    const std::wstring& skipDirectSubDir = L"") {
    if (!DirectoryExists(directory)) {
        LogWarn(L"扫描", L"目录不存在，跳过: " + directory);
        return;
    }

    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW((directory + L"\\*").c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        LogError(L"扫描", L"无法枚举目录: " + directory + L"（" + FormatWinError(err) + L"）");
        return;
    }

    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
            continue;

        std::wstring fullPath = directory + L"\\" + fd.cFileName;

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!skipDirectSubDir.empty() &&
                _wcsicmp(fd.cFileName, skipDirectSubDir.c_str()) == 0) {
                Log(L"跳过前置 MOD 目录（已优先加载）: " + fullPath);
                continue;
            }
            ScanAndLoadDLLs(fullPath, forceLoad, L"");
        }
        else {
            if (!PathMatchSpecW(fd.cFileName, L"*.dll")) continue;
            if (IsExcludedDll(fd.cFileName)) continue;

            if (!forceLoad) {
                if (g_forceLoadedNames.count(ToLowerName(fd.cFileName))) {
                    Log(L"跳过（前置目录已加载同名 DLL）-> " + fullPath);
                    continue;
                }

                bool listed = false;
                if (!dd::common::DllConfigEnabled(g_dllConfig, fullPath, listed)) {
                    const std::wstring reason = listed ? L"配置已禁用" : L"未在 GUI 中启用";
                    LogInfo(L"扫描", L"跳过（" + reason + L"）-> " + fullPath);
                    ++g_diag.skipped;
                    continue;
                }
            }

            // 新协议插件和 DDCore 本身由 DDCore 加载。判断靠解析 PE 导出表，不运行 DLL 的 DllMain。
            // 强制目录里的同名 DLL 仍然按“已加载”去重，语义和旧式 DLL 一致
            const std::wstring lowerName = ToLowerName(fd.cFileName);
            if (lowerName == L"ddcore.dll") {
                Log(L"[DDCore] 跳过 DDCore 自身 -> " + fullPath);
                if (forceLoad) g_forceLoadedNames.insert(lowerName);
                continue;
            }
            if (dd::common::DllIsNewProtocol(fullPath.c_str())) {
                Log(L"[DDCore] 跳过（新协议插件，由 DDCore 加载）-> " + fullPath);
                if (forceLoad) g_forceLoadedNames.insert(lowerName);
                continue;
            }

            if (forceLoad) {
                Log(L"强制加载前置 DLL -> " + fullPath);
                LoadOneDll(fullPath, directory, fd.cFileName, true);
            }
            else {
                // 非内置 DLL 不在扫描现场加载：先收集，所有目录扫完后按 cfg 行序统一加载
                g_pending.push_back({ fullPath, directory, fd.cFileName });
            }
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
}


// ===================== 额外 MOD 目录 =====================
// 与 GUI 共用：<游戏根目录>\DDModLoader\cfg\extra_mods.cfg，每行一个绝对路径。
static std::vector<std::wstring> LoadExtraDirs(const std::wstring& gameRoot) {
    std::vector<std::wstring> dirs;
    std::wstring p = GetDataDir(gameRoot, L"cfg") + L"\\extra_mods.cfg";
    FILE* f = nullptr;
    _wfopen_s(&f, p.c_str(), L"r, ccs=UTF-8");
    if (!f) return dirs;

    wchar_t line[4096];
    while (fgetws(line, 4096, f)) {
        std::wstring s = line;
        while (!s.empty() && (s.back() == L'\n' || s.back() == L'\r')) s.pop_back();

        size_t b = 0;
        while (b < s.size() && (s[b] == L' ' || s[b] == L'\t')) ++b;
        s = s.substr(b);
        while (!s.empty() && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();

        if (!s.empty()) dirs.push_back(s);
    }
    fclose(f);
    return dirs;
}

// ===================== MOD 加载线程（修改）=====================
static DWORD WINAPI ModLoaderThread(LPVOID lpParam) {
    HMODULE hSelf = (HMODULE)lpParam;

    // 系统 dbghelp.dll 在这里加载，DllMain 持有加载器锁，不做这件事。
    // 这条线程在 DllMain 返回后才开始运行，导出函数本身也会在需要时补做
    if (!InitMiniDumpForwarder()) {
        LogError(L"诊断", L"无法加载系统 dbghelp.dll，崩溃时无法写 dump");
    }

    Sleep(1500);

    std::wstring binDir = GetModuleDirectory(hSelf);
    std::wstring gameRoot = GetGameRootFromBinDir(binDir);

    LogInfo(L"诊断", L"代理 DLL 目录: " + binDir);
    LogInfo(L"诊断", L"游戏根目录: " + gameRoot);

    std::wstring localMods = gameRoot + L"\\mods";
    std::wstring forceDir = localMods + L"\\" + kForceLoadFolderName;

    // 1. 优先加载前置 MOD（DD Mod Lib），强制启用
    if (DirectoryExists(forceDir)) {
        LogInfo(L"扫描", L"加载前置 MOD 目录: " + forceDir);
        ScanAndLoadDLLs(forceDir, true);
    }
    else {
        LogError(L"扫描", L"未找到前置 MOD 目录: " + forceDir + L"，内置 DLL 不会加载");
    }

    // 2. 再加载本地 mods 下其余 DLL（跳过 DD Mod Lib）
    LogInfo(L"扫描", L"开始扫描本地 MOD: " + localMods);
    ScanAndLoadDLLs(localMods, false, kForceLoadFolderName);

    std::wstring steamApps = gameRoot;
    PathRemoveFileSpecW(steamApps.data());
    steamApps.resize(wcslen(steamApps.c_str()));
    PathRemoveFileSpecW(steamApps.data());
    steamApps.resize(wcslen(steamApps.c_str()));
    std::wstring workshop = steamApps + L"\\workshop\\content\\262060";
    if (DirectoryExists(workshop)) {
        LogInfo(L"扫描", L"开始扫描创意工坊 MOD: " + workshop);
        ScanAndLoadDLLs(workshop);
    }
    else {
        LogInfo(L"扫描", L"创意工坊目录不存在，跳过: " + workshop);
    }

    auto extraDirs = LoadExtraDirs(gameRoot);
    for (auto& d : extraDirs) {
        LogInfo(L"扫描", L"开始扫描额外 MOD 目录: " + d);
        ScanAndLoadDLLs(d);
    }

    // 扫描完成，按 GUI 保存的 cfg 行序加载非内置 DLL
    LoadPendingDlls();

    const std::wstring summary = L"旧式 DLL 扫描完成：成功 " + std::to_wstring(g_loadedCount) +
        L"，失败 " + std::to_wstring(g_failedCount) + L"，未启用 " + std::to_wstring(g_diag.skipped);
    if (g_diag.failures.empty()) {
        LogInfo(L"摘要", summary);
    }
    else {
        LogError(L"摘要", summary);
        for (const auto& failure : g_diag.failures) {
            LogError(L"摘要", L"  加载失败：" + failure);
        }
    }
    return 0;
}

#include "early_hook.h"
#include "version_ui.h"

// ===================== DllMain（修改改名调用）=====================
BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        // 静态 CRT 依赖线程通知，这里不能调用 DisableThreadLibraryCalls
        std::wstring binDir = GetModuleDirectory(hModule);
        std::wstring gameRoot = GetGameRootFromBinDir(binDir);
        LogInit(GetDataDir(gameRoot, L"log") + L"\\DDModLoader.log");
        LogInfo(L"诊断", L"========== DDModLoader 启动 ==========");
        // 两处字符串字面量不保证是同一个地址（没有开字符串合并的构建里不是），区间的首尾要取自同一个数组
        static const char version[] = DD_LOADER_VERSION;
        LogInfo(L"诊断", L"运行标识 " + g_runId + L"，加载器版本 " + std::wstring(version, version + sizeof(version) - 1));
        LoadConfig(GetDataDir(gameRoot, L"cfg") + L"\\DDModLoader.cfg");

        // DllMain 持有加载器锁，这里只做内存补丁，加载 DDCore 等主线程进入 CreateAppSystems 时再做
        if (dd_early::InstallGuarded(gameRoot, binDir)) {
            g_diag.earlyHook = L"已安装";
            LogInfo(L"DDCore", L"早期 hook 已安装（CreateAppSystems）");
        } else if (!dd_early::g_installed) {
            LogError(L"DDCore", L"早期 hook 未安装，DDCore 不会启动，旧式 DLL 不受影响");
        }

        if (dd_version::InstallGuarded()) {
            g_diag.versionHook = L"已安装";
            LogInfo(L"版本", L"加载器版本号 hook 已安装");
        } else {
            LogWarn(L"版本", L"加载器版本号 hook 未安装，游戏版本显示不受影响");
        }

        HANDLE hThread = CreateThread(nullptr, 0, ModLoaderThread, hModule, 0, nullptr);
        if (hThread) {
            CloseHandle(hThread);
        }
        else {
            LogError(L"诊断", L"无法创建 MOD 加载线程（" + FormatWinError(GetLastError()) + L"）");
        }
    }
    else if (reason == DLL_PROCESS_DETACH) {
        LogInfo(L"摘要", L"运行 " + g_runId + L" 结束：旧式 DLL 成功 " +
            std::to_wstring(g_loadedCount) + L" / 失败 " + std::to_wstring(g_failedCount) +
            L" / 未启用 " + std::to_wstring(g_diag.skipped) + L"；早期 hook " + g_diag.earlyHook +
            L"；版本 hook " + g_diag.versionHook + L"；DDCore " + g_diag.core +
            (g_diag.configMissing ? L"；DDModLoader.cfg 缺失" : L""));
        LogInfo(L"诊断", L"========== DDModLoader 退出 ==========");
        LogClose();
    }
    return TRUE;
}