#pragma once
// DDModLoader.cfg 的解析与启用判定，加载器、DDCore 和配置工具共用。
// 格式：每行 "<0|1>|<DLL 完整路径>"，路径不区分大小写、斜杠等价。
//
// 安全约定：没有出现在配置里的 DLL 一律视为未启用，必须在 GUI 里勾选并保存
// （或从 GUI 启动游戏）才会加载。mods\DD Mod Lib 里的预制 DLL 不读这份配置。

#include <cstdio>
#include <cwctype>
#include <string>
#include <unordered_map>

namespace dd::common {

using DllConfig = std::unordered_map<std::wstring, bool>;

inline std::wstring NormalizeDllConfigPath(std::wstring path)
{
    for (auto& c : path) {
        if (c == L'/') c = L'\\';
        else c = static_cast<wchar_t>(std::towlower(c));
    }
    return path;
}

// 成功读到文件时返回 true；count 非空时写入规则条数。
inline bool LoadDllConfig(const std::wstring& path, DllConfig& out, std::size_t* count = nullptr)
{
    out.clear();
    if (count) *count = 0;

    FILE* file = nullptr;
    _wfopen_s(&file, path.c_str(), L"r, ccs=UTF-8");
    if (!file) return false;

    wchar_t line[4096];
    while (fgetws(line, 4096, file)) {
        std::wstring s = line;
        while (!s.empty() && (s.back() == L'\n' || s.back() == L'\r')) s.pop_back();
        if (s.size() < 3 || s[1] != L'|') continue;
        out[NormalizeDllConfigPath(s.substr(2))] = (s[0] == L'1');
        if (count) ++(*count);
    }
    fclose(file);
    return true;
}

// listed 返回配置里有没有这一条。没有规则时返回 false：新订阅的 DLL 不加载。
inline bool DllConfigEnabled(const DllConfig& config, const std::wstring& fullPath, bool& listed)
{
    const auto it = config.find(NormalizeDllConfigPath(fullPath));
    listed = it != config.end();
    return listed && it->second;
}

}  // namespace dd::common
