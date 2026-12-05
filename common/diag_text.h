#pragma once
// 日志诊断用的纯文本逻辑，不依赖 Windows API，加载器和离线单测共用。

#include <cstdint>
#include <cstdio>
#include <cwctype>
#include <string>

namespace dd::common {

// 从 "[模块] 正文" 里拆出模块标签。老的日志调用点都带 [DDCore] / [版本] / [优先]，
// 统一在这里识别，没标签的用 fallback。
inline void SplitLogTag(const std::wstring& line, std::wstring& module,
    std::wstring& text, const std::wstring& fallback)
{
    module = fallback;
    text = line;
    if (line.size() < 3 || line[0] != L'[') {
        return;
    }
    const std::size_t close = line.find(L']');
    if (close == std::wstring::npos || close <= 1 || close + 1 >= line.size()) {
        return;
    }
    if (line[close + 1] != L' ') {
        return;
    }
    module = line.substr(1, close - 1);
    text = line.substr(close + 2);
}

// 常见 LoadLibrary 失败码的口语化说明；其余交给 FormatMessage。
inline const wchar_t* LoadErrorHint(std::uint32_t error)
{
    switch (error) {
    case 2:    return L"文件不存在";
    case 3:    return L"路径不存在";
    case 5:    return L"拒绝访问（权限或杀软拦截）";
    case 32:   return L"文件被占用（共享冲突）";
    case 48:   return L"同名 DLL 已加载，但路径不同";
    case 126:  return L"DLL 或它的依赖找不到";
    case 127:  return L"找不到入口点";
    case 193:  return L"不是有效的 64 位 DLL（位数不符或文件损坏）";
    case 1114: return L"DLL 初始化例程失败（DllMain 返回 FALSE）";
    default:   return L"";
    }
}

// 只看文件头就能判断的低级错误，用于加载失败时给出更具体的线索。
// 返回空串表示头部看起来正常（不代表依赖齐全）。
inline std::wstring CheckPeHeader(const std::wstring& path)
{
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"rb") != 0 || !file) {
        return L"打不开文件（不存在、被占用或无权限）";
    }

    unsigned char head[0x200] = {};
    const std::size_t got = std::fread(head, 1, sizeof(head), file);
    std::fclose(file);
    if (got < 0x40) {
        return L"文件太小，不是 DLL";
    }
    if (head[0] != L'M' || head[1] != L'Z') {
        return L"文件头不是 MZ，不是 DLL";
    }

    std::uint32_t peOffset = 0;
    for (int i = 0; i < 4; ++i) {
        peOffset |= static_cast<std::uint32_t>(head[0x3c + i]) << (8 * i);
    }
    if (peOffset < 0x40 || peOffset + 24 > got) {
        return L"DOS 头里的 PE 偏移无效";
    }
    if (head[peOffset] != L'P' || head[peOffset + 1] != L'E' ||
        head[peOffset + 2] != 0 || head[peOffset + 3] != 0) {
        return L"找不到 PE\\0\\0 签名";
    }

    std::uint32_t machine = 0;
    for (int i = 0; i < 2; ++i) {
        machine |= static_cast<std::uint32_t>(head[peOffset + 4 + i]) << (8 * i);
    }
    if (machine != 0x8664) {
        return L"不是 x64 DLL（机器码 " + std::to_wstring(machine) + L"）";
    }
    return L"";
}

}  // namespace dd::common
