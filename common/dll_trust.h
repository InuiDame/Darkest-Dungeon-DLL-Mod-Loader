#pragma once
// DLL 信任备注与 MD5 指纹：只读文件内容，给常见 DLL 加"这是什么"的备注，
// 并为每个 DLL 计算 MD5。可选的用户维护"信任名单"记录可信 DLL 的 MD5，
// 用于检测 DLL 是否被替换/篡改（版本升级导致的哈希变化也会命中，属预期行为）。
//
// 重要边界：MD5 是完整性指纹，不是杀毒判定，也不能防"故意构造的同哈希替换"。
// 它的用途是：让玩家把"我确认过的这份 DLL"记下来，日后若文件被改动能立刻发现。
//
// 不调用 LoadLibrary、不执行 DllMain。

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace dd::common {

enum class TrustKind {
    Unknown = 0,   // 不在名单里：既没说可信也没说可疑，保持中性
    Trusted = 1,   // MD5 命中信任名单：与用户确认过的版本一致
    Changed = 2,   // 文件名在名单里但 MD5 不符：可能被替换或升级了版本
};

struct KnownNote {
    std::wstring fileName;   // 匹配用的小写文件名
    std::wstring title;      // 简短标题，例如 "Python 3 运行库"
    std::wstring detail;     // 说明为什么它会命中某些风险规则
};

struct DllTrustInfo {
    std::string md5;         // 32 位小写十六进制，读取失败为空
    TrustKind kind = TrustKind::Unknown;
    std::wstring noteTitle;  // 命中的内置备注标题（无则空）
    std::wstring noteDetail; // 命中的内置备注说明（无则空）
    bool hasNote() const { return !noteTitle.empty(); }
};

namespace dll_trust_detail {

inline std::string LowerAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

inline std::wstring LowerWide(std::wstring s) {
    for (wchar_t& c : s) c = static_cast<wchar_t>(std::tolower(static_cast<wchar_t>(c)));
    return s;
}

// ---- 内置常见 DLL 备注表 ----
// 只按文件名匹配（不判断内容真伪）。目的是解释"为什么会看到风险提示"，
// 而不是宣称该文件一定安全；是否可信由 trust list / MD5 比对决定。
inline const std::vector<KnownNote>& BuiltinNotes() {
    static const std::vector<KnownNote> notes = {
        { L"python3.dll", L"Python 3 运行库",
          L"Python 官方解释器入口。会动态加载 python3xx.dll、读取注册表/环境变量，"
          L"并可能使用加密与网络 API——这是运行库自身能力，不代表 MOD 在联网或窃取数据。\r\n"
          L"常见随 MOD 附带，用于脚本支持。" },
        { L"python313.dll", L"Python 3.13 运行库",
          L"Python 3.13 的核心动态库。含加密、动态加载、文件读写等通用 API 属正常运行所需。" },
        { L"python312.dll", L"Python 3.12 运行库",
          L"Python 3.12 的核心动态库。含加密、动态加载、文件读写等通用 API 属正常运行所需。" },
        { L"python311.dll", L"Python 3.11 运行库",
          L"Python 3.11 的核心动态库。含加密、动态加载、文件读写等通用 API 属正常运行所需。" },
        { L"python310.dll", L"Python 3.10 运行库",
          L"Python 3.10 的核心动态库。含加密、动态加载、文件读写等通用 API 属正常运行所需。" },
        { L"python39.dll", L"Python 3.9 运行库",
          L"Python 3.9 的核心动态库。含加密、动态加载、文件读写等通用 API 属正常运行所需。" },
        { L"python38.dll", L"Python 3.8 运行库",
          L"Python 3.8 的核心动态库。含加密、动态加载、文件读写等通用 API 属正常运行所需。" },
        { L"libcrypto-3.dll", L"OpenSSL 加密库",
          L"OpenSSL 的通用加密库，提供 AES/RSA/SHA 等算法。命中加密 API 属其本职功能，"
          L"不含 ransomware 关键词时无需担心。" },
        { L"libssl-3.dll", L"OpenSSL SSL/TLS 库",
          L"OpenSSL 的 TLS 协议库，会命中网络与加密 API。若其宿主 MOD 需要联网更新属于正常。"
          L"若你并不期望该 MOD 联网，可进一步核查。" },
        { L"libcrypto-1_1.dll", L"OpenSSL 1.1 加密库",
          L"旧版 OpenSSL 加密库，提供 AES/RSA/SHA 等算法。命中加密 API 属其本职功能。" },
        { L"libssl-1_1.dll", L"OpenSSL 1.1 SSL/TLS 库",
          L"旧版 OpenSSL 的 TLS 协议库，会命中网络与加密 API。" },
        { L"vcruntime140.dll", L"Microsoft VC++ 运行库",
          L"微软 Visual C++ 2015-2022 运行库，几乎所有 C++ 程序都依赖。"
          L"命中动态加载、文件读写等通用 API 属正常。" },
        { L"vcruntime140_1.dll", L"Microsoft VC++ 运行库",
          L"微软 Visual C++ 运行库的异常处理模块，属操作系统常见组件。" },
        { L"msvcp140.dll", L"Microsoft C++ 标准库",
          L"微软 C++ 标准库运行组件，含文件流、字符串等通用 API，属正常。" },
        { L"fmod.dll", L"FMOD 音频引擎",
          L"Firelight Technologies 的音频引擎，暗黑地牢本体及大量 MOD 使用。命中文件/动态加载属正常。" },
        { L"fmod64.dll", L"FMOD 音频引擎 (64 位)",
          L"64 位 FMOD 音频引擎，属游戏常见音频组件。" },
        { L"fmodstudio.dll", L"FMOD Studio 音频引擎",
          L"FMOD Studio 运行库，属游戏常见音频组件。" },
        { L"fmodstudio64.dll", L"FMOD Studio 音频引擎 (64 位)",
          L"64 位 FMOD Studio 运行库，属游戏常见音频组件。" },
        { L"sdl2.dll", L"SDL2 多媒体库",
          L"Simple DirectMedia Layer 2，跨平台多媒体库，常随游戏与 MOD 附带。" },
        { L"dbghelp.dll", L"Windows 调试帮助库",
          L"微软调试帮助库，用于生成崩溃转储/符号解析。命中文件写入属其本职功能。" },
    };
    return notes;
}

inline KnownNote FindNote(const std::wstring& fileName) {
    const std::wstring lower = LowerWide(fileName);
    for (const auto& n : BuiltinNotes()) {
        if (n.fileName == lower) return n;
    }
    return {};
}

// ---- 纯 C++ MD5（RFC 1321），不依赖 CryptoAPI，便于离线单测 ----
class Md5 {
public:
    Md5() { Reset(); }

    void Reset() {
        state_[0] = 0x67452301u;
        state_[1] = 0xefcdab89u;
        state_[2] = 0x98badcfeu;
        state_[3] = 0x10325476u;
        bitLen_ = 0;
        bufLen_ = 0;
    }

    void Update(const std::uint8_t* data, std::size_t len) {
        while (len) {
            const std::size_t take = (std::min<std::size_t>)(64 - bufLen_, len);
            std::memcpy(buf_ + bufLen_, data, take);
            bufLen_ += take;
            data += take;
            len -= take;
            bitLen_ += static_cast<std::uint64_t>(take) * 8;
            if (bufLen_ == 64) { Transform(); bufLen_ = 0; }
        }
    }

    std::string FinishHex() {
        const std::uint64_t bits = bitLen_;
        const std::uint8_t pad = 0x80;
        Update(&pad, 1);
        const std::uint8_t zero = 0;
        while (bufLen_ != 56) Update(&zero, 1);
        std::uint8_t lenBytes[8];
        for (int i = 0; i < 8; ++i) lenBytes[i] = static_cast<std::uint8_t>((bits >> (i * 8)) & 0xff);
        Update(lenBytes, 8);

        static const char* kHex = "0123456789abcdef";
        std::string out;
        out.reserve(32);
        for (int i = 0; i < 4; ++i) {
            for (int b = 0; b < 4; ++b) {
                const std::uint8_t byte = static_cast<std::uint8_t>((state_[i] >> (b * 8)) & 0xff);
                out.push_back(kHex[byte >> 4]);
                out.push_back(kHex[byte & 0xf]);
            }
        }
        return out;
    }

private:
    static std::uint32_t Rotl(std::uint32_t x, int c) {
        return (x << c) | (x >> (32 - c));
    }

    void Transform() {
        static const std::uint32_t K[64] = {
            0xd76aa478u,0xe8c7b756u,0x242070dbu,0xc1bdceeeu,0xf57c0fafu,0x4787c62au,0xa8304613u,0xfd469501u,
            0x698098d8u,0x8b44f7afu,0xffff5bb1u,0x895cd7beu,0x6b901122u,0xfd987193u,0xa679438eu,0x49b40821u,
            0xf61e2562u,0xc040b340u,0x265e5a51u,0xe9b6c7aau,0xd62f105du,0x02441453u,0xd8a1e681u,0xe7d3fbc8u,
            0x21e1cde6u,0xc33707d6u,0xf4d50d87u,0x455a14edu,0xa9e3e905u,0xfcefa3f8u,0x676f02d9u,0x8d2a4c8au,
            0xfffa3942u,0x8771f681u,0x6d9d6122u,0xfde5380cu,0xa4beea44u,0x4bdecfa9u,0xf6bb4b60u,0xbebfbc70u,
            0x289b7ec6u,0xeaa127fau,0xd4ef3085u,0x04881d05u,0xd9d4d039u,0xe6db99e5u,0x1fa27cf8u,0xc4ac5665u,
            0xf4292244u,0x432aff97u,0xab9423a7u,0xfc93a039u,0x655b59c3u,0x8f0ccc92u,0xffeff47du,0x85845dd1u,
            0x6fa87e4fu,0xfe2ce6e0u,0xa3014314u,0x4e0811a1u,0xf7537e82u,0xbd3af235u,0x2ad7d2bbu,0xeb86d391u
        };
        static const int S[64] = {
            7,12,17,22, 7,12,17,22, 7,12,17,22, 7,12,17,22,
            5, 9,14,20, 5, 9,14,20, 5, 9,14,20, 5, 9,14,20,
            4,11,16,23, 4,11,16,23, 4,11,16,23, 4,11,16,23,
            6,10,15,21, 6,10,15,21, 6,10,15,21, 6,10,15,21
        };

        std::uint32_t m[16];
        for (int i = 0; i < 16; ++i) {
            m[i] = static_cast<std::uint32_t>(buf_[i * 4]) |
                   (static_cast<std::uint32_t>(buf_[i * 4 + 1]) << 8) |
                   (static_cast<std::uint32_t>(buf_[i * 4 + 2]) << 16) |
                   (static_cast<std::uint32_t>(buf_[i * 4 + 3]) << 24);
        }

        std::uint32_t a = state_[0], b = state_[1], c = state_[2], d = state_[3];
        for (int i = 0; i < 64; ++i) {
            std::uint32_t f;
            int g;
            if (i < 16)      { f = (b & c) | (~b & d); g = i; }
            else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) % 16; }
            else if (i < 48) { f = b ^ c ^ d;           g = (3 * i + 5) % 16; }
            else             { f = c ^ (b | ~d);        g = (7 * i) % 16; }
            const std::uint32_t tmp = d;
            d = c;
            c = b;
            b = b + Rotl(a + f + K[i] + m[g], S[i]);
            a = tmp;
        }
        state_[0] += a;
        state_[1] += b;
        state_[2] += c;
        state_[3] += d;
    }

    std::uint32_t state_[4];
    std::uint64_t bitLen_;
    std::uint8_t buf_[64];
    std::size_t bufLen_;
};

inline std::string Md5Bytes(const std::uint8_t* data, std::size_t size) {
    Md5 md5;
    md5.Update(data, size);
    return md5.FinishHex();
}

inline std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

inline std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string s(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}

}  // namespace dll_trust_detail

// ---- 信任名单条目：文件名 + MD5 + 备注（UTF-8 文本，逐行） ----
struct TrustEntry {
    std::wstring fileName;  // 原始文件名（小写保存）
    std::string md5;        // 32 位小写十六进制
    std::wstring note;      // 用户备注（可空）
};

// 读取信任名单。格式每行：md5|文件名|备注（备注可省略；以 # 开头为注释）。
inline std::vector<TrustEntry> LoadTrustList(const wchar_t* path) {
    std::vector<TrustEntry> out;
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return out;
    LARGE_INTEGER len{};
    if (!GetFileSizeEx(h, &len) || len.QuadPart <= 0 || len.QuadPart > 16LL * 1024 * 1024) {
        CloseHandle(h);
        return out;
    }
    std::vector<char> bytes(static_cast<std::size_t>(len.QuadPart) + 1, 0);
    DWORD read = 0;
    const bool ok = ReadFile(h, bytes.data(), static_cast<DWORD>(bytes.size() - 1), &read, nullptr);
    CloseHandle(h);
    if (!ok) return out;
    bytes[read] = 0;

    // 按行拆分（兼容 CRLF / LF）
    std::string all(bytes.data(), read);
    std::size_t start = 0;
    while (start <= all.size()) {
        std::size_t end = all.find('\n', start);
        if (end == std::string::npos) end = all.size();
        std::string line = all.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;

        const std::size_t p1 = line.find('|');
        if (p1 == std::string::npos) continue;
        const std::size_t p2 = line.find('|', p1 + 1);
        const std::string md5 = dll_trust_detail::LowerAscii(line.substr(0, p1));
        const std::string file = (p2 == std::string::npos)
            ? line.substr(p1 + 1)
            : line.substr(p1 + 1, p2 - p1 - 1);
        const std::string noteUtf8 = (p2 == std::string::npos) ? std::string() : line.substr(p2 + 1);
        if (md5.size() != 32 || file.empty()) continue;
        bool hexOk = true;
        for (char ch : md5) {
            if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) { hexOk = false; break; }
        }
        if (!hexOk) continue;

        TrustEntry e;
        e.md5 = md5;
        e.fileName = dll_trust_detail::LowerWide(dll_trust_detail::Utf8ToWide(file));
        e.note = dll_trust_detail::Utf8ToWide(noteUtf8);
        out.push_back(e);
    }
    return out;
}

// 写入信任名单（UTF-8，覆盖）。写临时文件再替换，避免半截写入损坏名单。
inline bool SaveTrustList(const wchar_t* path, const std::vector<TrustEntry>& list) {
    std::string content;
    content += "# DDModLoader 信任名单：每行 md5|文件名|备注。注释以 # 开头。\r\n";
    content += "# 命中表示：该 DLL 的 MD5 与你确认过的版本一致；文件名相同但 MD5 不同会标记为「已变更」。\r\n";
    for (const auto& e : list) {
        content += e.md5;
        content += "|";
        content += dll_trust_detail::WideToUtf8(e.fileName);
        content += "|";
        content += dll_trust_detail::WideToUtf8(e.note);
        content += "\r\n";
    }
    const std::wstring tmp = std::wstring(path) + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool ok = WriteFile(h, content.data(), static_cast<DWORD>(content.size()), &written, nullptr) &&
        written == content.size();
    CloseHandle(h);
    if (!ok) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    DeleteFileW(path);
    if (!MoveFileW(tmp.c_str(), path)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

// 在名单里查某个 DLL 的信任状态。
inline TrustKind ClassifyTrust(const std::vector<TrustEntry>& list,
    const std::string& md5, const std::wstring& fileName)
{
    if (md5.empty()) return TrustKind::Unknown;
    const std::wstring lower = dll_trust_detail::LowerWide(fileName);
    bool nameSeen = false;
    for (const auto& e : list) {
        if (e.fileName == lower) {
            nameSeen = true;
            if (e.md5 == md5) return TrustKind::Trusted;
        }
    }
    return nameSeen ? TrustKind::Changed : TrustKind::Unknown;
}

// 计算文件 MD5（分块读，不整块载入）。失败返回空串。
inline std::string Md5File(const wchar_t* path) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    std::uint8_t buffer[64 * 1024];
    dll_trust_detail::Md5 md5;
    DWORD read = 0;
    bool ok = true;
    for (;;) {
        if (!ReadFile(h, buffer, sizeof(buffer), &read, nullptr)) { ok = false; break; }
        if (read == 0) break;  // 同步读取到文件末尾
        md5.Update(buffer, read);
    }
    CloseHandle(h);
    return ok ? md5.FinishHex() : std::string();
}

}  // namespace dd::common
