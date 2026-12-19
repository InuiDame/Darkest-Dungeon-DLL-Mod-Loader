#include "discovery.h"

#include "../../../common/dll_config.h"
#include "../../../common/pe_exports.h"

#include <windows.h>
#include <shlwapi.h>

#include <algorithm>
#include <cwctype>
#include <cstdio>
#include <string>
#include <unordered_set>

#pragma comment(lib, "shlwapi.lib")

namespace ddc {

namespace {

const wchar_t* const kForceFolder = L"DD Mod Lib";

std::wstring Lower(std::wstring text)
{
    std::transform(text.begin(), text.end(), text.begin(), ::towlower);
    return text;
}

bool DirectoryExists(const std::wstring& path)
{
    const DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
}

bool IsPluginDll(const std::wstring& path, const std::wstring& lowerName)
{
    return lowerName != L"ddcore.dll" && dd::common::DllIsNewProtocol(path.c_str());
}

// 强制目录：里面的 DLL 不读 cfg，全部算；names 收下它们的文件名（小写），别处的同名 DLL 不再加载
void ScanForced(const std::wstring& directory, DiscoveryResult& result, std::unordered_set<std::wstring>& names)
{
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW((directory + L"\\*").c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
            continue;
        }
        const std::wstring fullPath = directory + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            ScanForced(fullPath, result, names);
            continue;
        }
        const std::wstring lowerName = Lower(fd.cFileName);
        if (!PathMatchSpecW(fd.cFileName, L"*.dll") || IsExcludedDllName(lowerName)) {
            continue;
        }
        if (IsPluginDll(fullPath, lowerName)) {
            result.candidates.push_back({ fullPath, fd.cFileName, true });
            result.notes.push_back(L"发现新协议插件 -> " + fullPath);
        }
        names.insert(lowerName);
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
}

std::vector<std::wstring> ReadExtraDirs(const std::wstring& gameRoot)
{
    std::vector<std::wstring> dirs;
    const std::wstring path = gameRoot + L"\\DDModLoader\\cfg\\extra_mods.cfg";
    FILE* file = nullptr;
    _wfopen_s(&file, path.c_str(), L"r, ccs=UTF-8");
    if (!file) {
        return dirs;
    }
    wchar_t line[4096];
    while (fgetws(line, 4096, file)) {
        std::wstring s = line;
        while (!s.empty() && (s.back() == L'\n' || s.back() == L'\r')) {
            s.pop_back();
        }
        size_t begin = 0;
        while (begin < s.size() && (s[begin] == L' ' || s[begin] == L'\t')) {
            ++begin;
        }
        s = s.substr(begin);
        while (!s.empty() && (s.back() == L'\\' || s.back() == L'/')) {
            s.pop_back();
        }
        if (!s.empty()) {
            dirs.push_back(s);
        }
    }
    fclose(file);
    return dirs;
}

std::vector<std::wstring> SplitPath(const std::wstring& path)
{
    std::vector<std::wstring> parts;
    std::size_t begin = 0;
    while (begin <= path.size()) {
        const std::size_t end = (std::min)(path.find(L'\\', begin), path.size());
        parts.push_back(path.substr(begin, end - begin));
        begin = end + 1;
    }
    return parts;
}

// 逐级枚举目录时的先后：NTFS 按名字不分大小写排序，文件和子目录混在一起
bool ScanOrderLess(const std::vector<std::wstring>& a, const std::vector<std::wstring>& b)
{
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(), [](const std::wstring& x, const std::wstring& y) {
        return CompareStringOrdinal(x.c_str(), static_cast<int>(x.size()), y.c_str(), static_cast<int>(y.size()), TRUE) == CSTR_LESS_THAN;
    });
}

// cfg 里的路径是小写的，逐级查出磁盘上的真名，拼在 directory 后面。有一级不存在、和磁盘上的名字不是同一个（通配符、. 和 ..、短文件名、
// 结尾的点和空格），或者最后不是文件时返回 false：逐级枚举目录时也不会得到这样的路径
bool ResolveOnDisk(const std::wstring& directory, const std::vector<std::wstring>& parts, std::wstring* fullPath, std::wstring* name)
{
    *fullPath = directory;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (parts[i].empty() || parts[i] == L"." || parts[i] == L".." || parts[i].find_first_of(L"*?<>\"|:/") != std::wstring::npos) {
            return false;
        }
        WIN32_FIND_DATAW fd;
        HANDLE hFind = FindFirstFileW((*fullPath + L"\\" + parts[i]).c_str(), &fd);
        if (hFind == INVALID_HANDLE_VALUE) {
            return false;
        }
        FindClose(hFind);
        const bool isDirectory = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (Lower(fd.cFileName) != parts[i] || isDirectory != (i + 1 < parts.size())) {
            return false;
        }
        *fullPath += L"\\";
        *fullPath += fd.cFileName;
        *name = fd.cFileName;
    }
    return !parts.empty();
}

}  // namespace

bool IsExcludedDllName(const std::wstring& lowerName)
{
    static const std::unordered_set<std::wstring> kExcluded = {
        L"dbghelp.dll", L"fmod.dll", L"fmod64.dll", L"fmodstudio.dll", L"fmodstudio64.dll", L"sdl2.dll",
        L"glew32.dll", L"glew64.dll", L"steam_api.dll", L"steam_api64.dll", L"vcruntime140.dll",
        L"vcruntime140_1.dll", L"msvcp140.dll",
    };
    return kExcluded.count(lowerName) > 0;
}

DiscoveryResult DiscoverPlugins(const std::wstring& gameRoot)
{
    DiscoveryResult result;
    const std::wstring mods = gameRoot + L"\\mods";
    std::unordered_set<std::wstring> forcedNames;
    ScanForced(mods + L"\\" + kForceFolder, result, forcedNames);

    const std::wstring cfgPath = gameRoot + L"\\DDModLoader\\cfg\\DDModLoader.cfg";
    dd::common::DllConfig config;
    dd::common::LoadDllConfig(cfgPath, config);
    dd::common::DllConfigOrder order;
    dd::common::LoadDllConfigOrder(cfgPath, order);
    std::vector<std::wstring> enabled;  // 规范化过的路径，按 cfg 行序（GUI 的上移/下移结果）
    for (const auto& path : order.paths) {
        const auto it = config.find(path);
        if (it != config.end() && it->second) {
            enabled.push_back(path);
        }
    }

    // 加载器扫描的几个目录，顺序也一样。cfg 里启用、但不在这些目录里的 DLL 加载器不加载，这里也不算
    std::vector<std::wstring> roots = { mods };
    std::wstring steamApps = gameRoot;
    for (int i = 0; i < 2; ++i) {
        const auto pos = steamApps.find_last_of(L"\\/");
        if (pos == std::wstring::npos) {
            break;
        }
        steamApps.resize(pos);
    }
    roots.push_back(steamApps + L"\\workshop\\content\\262060");
    for (const auto& dir : ReadExtraDirs(gameRoot)) {
        roots.push_back(dir);
    }

    std::unordered_set<std::wstring> covered;
    for (std::size_t r = 0; r < roots.size(); ++r) {
        if (enabled.empty() || !DirectoryExists(roots[r])) {
            continue;
        }
        const std::wstring prefix = dd::common::NormalizeDllConfigPath(roots[r]) + L"\\";
        std::vector<std::vector<std::wstring>> found;
        for (const auto& path : enabled) {
            if (path.compare(0, prefix.size(), prefix) != 0) {
                continue;
            }
            auto parts = SplitPath(path.substr(prefix.size()));
            if (r == 0 && parts.size() > 1 && parts[0] == Lower(kForceFolder)) {
                covered.insert(path);  // 强制目录里的上面已经算过
                continue;
            }
            found.push_back(std::move(parts));
        }
        std::sort(found.begin(), found.end(), &ScanOrderLess);
        for (const auto& parts : found) {
            std::wstring fullPath, name;
            if (!ResolveOnDisk(roots[r], parts, &fullPath, &name)) {
                continue;
            }
            covered.insert(dd::common::NormalizeDllConfigPath(fullPath));
            const std::wstring lowerName = Lower(name);
            if (!PathMatchSpecW(name.c_str(), L"*.dll") || IsExcludedDllName(lowerName)) {
                continue;
            }
            if (forcedNames.count(lowerName)) {
                result.notes.push_back(L"跳过（前置目录已有同名 DLL）-> " + fullPath);
                continue;
            }
            if (IsPluginDll(fullPath, lowerName)) {
                result.candidates.push_back({ fullPath, name, false });
                result.notes.push_back(L"发现新协议插件 -> " + fullPath);
            }
        }
    }
    // 非强制插件按 cfg 行序排列；强制目录里的插件保持在最前面，与加载器“先预制、后普通”一致。
    std::stable_sort(result.candidates.begin(), result.candidates.end(),
        [&](const PluginCandidate& a, const PluginCandidate& b) {
            if (a.forced != b.forced) return a.forced;
            if (a.forced) return false;
            return order.Find(a.path) < order.Find(b.path);
        });

    for (const auto& path : enabled) {
        if (!covered.count(path)) {
            result.notes.push_back(L"跳过（cfg 里启用了，但文件不存在，或者不在 mods、创意工坊、extra_mods.cfg 的目录里）-> " + path);
        }
    }
    return result;
}

}  // namespace ddc
