#pragma once
// DLL 静态风险提示：只读文件内容，解析导入表函数名 + 可打印字符串，
// 指出该 DLL 具备哪些能力（联网 / 注入 / 键盘钩子 / 自启动 / 加密等）。
//
// 重要：这是启发式提示，不是杀毒判定。导入 connect 可能只是正常的 MOD 更新，
// 动态加载 LoadLibrary+GetProcAddress 在插件里也很常见。结果只用于提醒玩家留意。
//
// 不调用 LoadLibrary、不执行 DllMain；只映射/读取文件字节，畸形 PE 一律安全返回。

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "pe_exports.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace dd::common {

enum class RiskLevel {
    None = 0,
    Info = 1,     // 常见于正常插件，仅提示
    Warning = 2,  // 值得留意（例如联网）
    High = 3,     // 高危倾向（注入、键盘钩子、勒索特征等）
};

struct RiskFinding {
    std::wstring category;   // 类别名（中文）
    std::wstring evidence;   // 命中的 API / 字符串，逗号分隔
    RiskLevel level = RiskLevel::Info;
};

struct DllRiskReport {
    std::vector<RiskFinding> findings;
    std::vector<std::string> importedDlls;
    std::size_t importedFuncCount = 0;
    bool analyzed = false;
    std::wstring error;

    RiskLevel Overall() const {
        RiskLevel r = RiskLevel::None;
        for (const auto& f : findings) {
            if (static_cast<int>(f.level) > static_cast<int>(r)) r = f.level;
        }
        return r;
    }
};

namespace dll_risk_detail {

inline std::string ReadAscii(const std::uint8_t* file, std::size_t size,
    std::size_t off, std::size_t maxLen = 512)
{
    if (off >= size) return {};
    const std::size_t limit = (std::min)(maxLen, size - off);
    std::size_t len = 0;
    while (len < limit && file[off + len] != 0) ++len;
    return std::string(reinterpret_cast<const char*>(file + off), len);
}

inline std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline bool Contains(const std::string& hay, const char* needle) {
    return hay.find(needle) != std::string::npos;
}

// 解析 PE 导入表：得到导入的 DLL 名与函数名。同时支持 PE32 / PE32+。
// 返回 false 表示这不是可解析的 PE（例如数据文件），调用方按"无导入信息"处理。
inline bool ParseImports(const std::uint8_t* file, std::size_t size,
    std::vector<std::string>& dlls, std::vector<std::string>& funcs)
{
    using namespace pe_detail;
    const auto* dos = At<IMAGE_DOS_HEADER>(file, size, 0);
    if (!dos || dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0) return false;
    const std::size_t ntOff = static_cast<std::size_t>(dos->e_lfanew);

    const auto* sig = At<DWORD>(file, size, ntOff);
    if (!sig || *sig != IMAGE_NT_SIGNATURE) return false;
    const std::size_t fhOff = ntOff + sizeof(DWORD);
    const auto* fh = At<IMAGE_FILE_HEADER>(file, size, fhOff);
    if (!fh) return false;

    const std::size_t optOff = fhOff + sizeof(IMAGE_FILE_HEADER);
    const WORD magic = *At<WORD>(file, size, optOff);
    const bool is64 = magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC;
    if (!is64 && magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC) return false;

    DWORD importRva = 0;
    std::size_t dirCount = 0;
    std::size_t dirBase = 0;
    if (is64) {
        const auto* opt = At<IMAGE_OPTIONAL_HEADER64>(file, size, optOff);
        if (!opt) return false;
        dirCount = opt->NumberOfRvaAndSizes;
        dirBase = optOff + offsetof(IMAGE_OPTIONAL_HEADER64, DataDirectory);
    } else {
        const auto* opt = At<IMAGE_OPTIONAL_HEADER32>(file, size, optOff);
        if (!opt) return false;
        dirCount = opt->NumberOfRvaAndSizes;
        dirBase = optOff + offsetof(IMAGE_OPTIONAL_HEADER32, DataDirectory);
    }
    if (dirCount <= IMAGE_DIRECTORY_ENTRY_IMPORT) return false;
    const auto* dir = At<IMAGE_DATA_DIRECTORY>(file, size, dirBase + IMAGE_DIRECTORY_ENTRY_IMPORT * sizeof(IMAGE_DATA_DIRECTORY));
    if (!dir) return false;
    importRva = dir->VirtualAddress;
    if (importRva == 0) return true;  // 合法 PE，但没有导入表

    const std::size_t secOff = optOff + fh->SizeOfOptionalHeader;
    const auto* sections = At<IMAGE_SECTION_HEADER>(file, size, secOff, fh->NumberOfSections);
    if (!sections || fh->NumberOfSections == 0) return false;

    std::size_t importOff = 0;
    if (!RvaToOffset(file, size, sections, fh->NumberOfSections, importRva, importOff)) return false;

    const std::uint64_t ordinalFlag = is64 ? IMAGE_ORDINAL_FLAG64 : IMAGE_ORDINAL_FLAG32;
    for (std::size_t guard = 0; guard < 4096; ++guard) {
        const auto* desc = At<IMAGE_IMPORT_DESCRIPTOR>(file, size, importOff);
        if (!desc || (desc->Name == 0 && desc->FirstThunk == 0)) break;

        std::size_t nameOff = 0;
        if (desc->Name != 0 &&
            RvaToOffset(file, size, sections, fh->NumberOfSections, desc->Name, nameOff)) {
            const std::string name = ReadAscii(file, size, nameOff, 260);
            if (!name.empty()) dlls.push_back(name);
        }

        const DWORD thunkRva = desc->OriginalFirstThunk != 0 ? desc->OriginalFirstThunk : desc->FirstThunk;
        std::size_t thunkOff = 0;
        if (thunkRva && RvaToOffset(file, size, sections, fh->NumberOfSections, thunkRva, thunkOff)) {
            for (std::size_t ti = 0; ti < 4096; ++ti) {
                std::uint64_t value = 0;
                if (is64) {
                    const auto* t = At<IMAGE_THUNK_DATA64>(file, size, thunkOff + ti * sizeof(IMAGE_THUNK_DATA64));
                    if (!t) break;
                    value = t->u1.AddressOfData;
                    if (value == 0) break;
                    if ((value & ordinalFlag) == 0) {
                        std::size_t byName = 0;
                        if (RvaToOffset(file, size, sections, fh->NumberOfSections,
                                static_cast<DWORD>(value), byName)) {
                            const auto* ibn = At<IMAGE_IMPORT_BY_NAME>(file, size, byName);
                            if (ibn) {
                                const std::string fn = ReadAscii(file, size, byName + offsetof(IMAGE_IMPORT_BY_NAME, Name), 256);
                                if (!fn.empty()) funcs.push_back(fn);
                            }
                        }
                    }
                } else {
                    const auto* t = At<IMAGE_THUNK_DATA32>(file, size, thunkOff + ti * sizeof(IMAGE_THUNK_DATA32));
                    if (!t) break;
                    value = t->u1.AddressOfData;
                    if (value == 0) break;
                    if ((value & ordinalFlag) == 0) {
                        std::size_t byName = 0;
                        if (RvaToOffset(file, size, sections, fh->NumberOfSections,
                                static_cast<DWORD>(value), byName)) {
                            const auto* ibn = At<IMAGE_IMPORT_BY_NAME>(file, size, byName);
                            if (ibn) {
                                const std::string fn = ReadAscii(file, size, byName + offsetof(IMAGE_IMPORT_BY_NAME, Name), 256);
                                if (!fn.empty()) funcs.push_back(fn);
                            }
                        }
                    }
                }
            }
        }
        importOff += sizeof(IMAGE_IMPORT_DESCRIPTOR);
    }
    return true;
}

struct ApiCategory {
    const wchar_t* category;
    RiskLevel level;
    const char* const* apis;
    std::size_t apiCount;
};

inline bool MatchApi(const std::string& funcLower, const char* const* apis, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        if (funcLower == apis[i]) return true;
    }
    return false;
}

inline void AppendEvidence(std::wstring& out, const std::string& value, std::size_t& count) {
    if (count >= 8) return;
    // 证据去重：同一 API / 字符串只记一次，避免 "hook" 这类宽泛线索刷屏
    const std::wstring w(value.begin(), value.end());
    if (out.find(w) != std::wstring::npos) return;
    if (!out.empty()) out += L", ";
    out += w;
    ++count;
}

inline std::wstring EvidenceFromStrings(const std::vector<std::string>& strs,
    const char* const* keywords, std::size_t kwCount, std::size_t& used)
{
    std::wstring out;
    std::size_t n = 0;
    for (const auto& s : strs) {
        if (n >= 8) break;
        for (std::size_t k = 0; k < kwCount; ++k) {
            if (Contains(s, keywords[k])) {
                std::string shown = s.size() > 160 ? s.substr(0, 160) + "..." : s;
                AppendEvidence(out, shown, n);
                break;
            }
        }
    }
    used = n;
    return out;
}

inline bool IsLikelyIpLiteral(const std::string& s) {
    // 必须是 a.b.c.d 四段、每段 1~3 位且 0~255，避免把 2026.12.18.5 这类版本号误报
    int part = 0;
    int partLen = 0;
    int seg = 0;
    for (char c : s) {
        if (c == '.') {
            if (partLen == 0 || partLen > 3 || part > 255) return false;
            ++seg;
            part = 0;
            partLen = 0;
        } else if (std::isdigit(static_cast<unsigned char>(c))) {
            ++partLen;
            if (partLen > 3) return false;
            part = part * 10 + (c - '0');
        } else {
            return false;
        }
    }
    return seg == 3 && partLen > 0 && part <= 255;
}

}  // namespace dll_risk_detail

// 核心分析：只吃原始字节，便于单元测试与 GUI 共用。
inline DllRiskReport AnalyzeDllBytes(const std::uint8_t* file, std::size_t size) {
    using namespace dll_risk_detail;
    DllRiskReport report;

    std::vector<std::string> dlls;
    std::vector<std::string> funcs;
    const bool isPe = ParseImports(file, size, dlls, funcs);
    report.importedDlls = dlls;
    report.importedFuncCount = funcs.size();
    if (!isPe) {
        report.error = L"不是有效的 PE 文件";
        report.analyzed = true;
        return report;
    }

    std::vector<std::string> funcLower;
    funcLower.reserve(funcs.size());
    for (const auto& f : funcs) funcLower.push_back(Lower(f));

    std::vector<std::string> dllLower;
    dllLower.reserve(dlls.size());
    for (const auto& d : dlls) dllLower.push_back(Lower(d));

    // 提取可打印字符串（跳过超长段，避免把资源区整块吞掉）
    std::vector<std::string> strings;
    const std::size_t scanLimit = (std::min<std::size_t>)(size, 96u * 1024u * 1024u);
    std::string cur;
    cur.reserve(256);
    for (std::size_t i = 0; i < scanLimit; ++i) {
        const unsigned char c = file[i];
        if (c >= 0x20 && c <= 0x7e) {
            cur.push_back(static_cast<char>(c));
        } else {
            if (cur.size() >= 5 && cur.size() <= 512 && strings.size() < 200000) {
                strings.push_back(cur);
            }
            cur.clear();
        }
    }

    // ---- 规则定义 ----
    static const char* const kNetApis[] = {
        "socket", "connect", "wsastartup", "send", "recv", "wsasend", "wsarecv",
        "getaddrinfo", "gethostbyname", "inet_addr", "internetopen", "internetopenurl",
        "internetconnect", "httpopenrequest", "httpsendrequest", "httpreadfile",
        "internetreadfile", "urldownloadtofilea", "urldownloadtofilew",
        "winhttpopen", "winhttpconnect", "winhttpopenrequest", "winhttpsendrequest",
        "winhttpreceive", "wsasocketa", "wsasocketw", "accept", "bind", "listen",
        "getnetworkparams", "getadaptersinfo"
    };
    static const char* const kNetDlls[] = {
        "ws2_32.dll", "wsock32.dll", "wininet.dll", "winhttp.dll", "urlmon.dll",
        "mswsock.dll", "httpapi.dll", "netapi32.dll"
    };
    // 注入判定：OpenProcess/ResumeThread 太常见，必须和内存写入类组合才算高危。
    // 这里只列“核心”注入 API；OpenProcess 单独不进规则。
    static const char* const kInjectApis[] = {
        "writeprocessmemory", "createremotethread", "createremotethreadex",
        "virtualallocex", "virtualprotectex", "ntcreatethreadex",
        "ntwriteprocessmemory", "queueuserapc", "setthreadcontext",
        "rtlcreateuserthread", "ntmapviewofsection"
    };
    static const char* const kKeyApis[] = {
        "setwindowshookexa", "setwindowshookexw", "getasynckeystate", "getkeystate",
        "getkeyboardstate", "getrawinputdata", "getclipboarddata", "setclipboardviewer",
        "unhookwindowshookex"
    };
    static const char* const kPersistApis[] = {
        "regsetvalueexa", "regsetvalueexw", "regcreatekeyexa", "regcreatekeyexw",
        "regopenkeyexa", "regopenkeyexw", "regdeletevaluea", "regdeletevaluew"
    };
    static const char* const kExecApis[] = {
        "winexec", "shellexecutea", "shellexecutew", "shellexecuteexa", "shellexecuteexw",
        "createprocessa", "createprocessw", "createprocessasa", "createprocessasw", "system"
    };
    static const char* const kCryptoApis[] = {
        "cryptencrypt", "cryptdecrypt", "cryptgenkey", "cryptacquirecontexta",
        "cryptacquirecontextw", "cryptimportkey", "cryptexportkey", "cryptstringtobinarya",
        "bcryptencrypt", "bcryptdecrypt", "bcryptderivekey"
    };
    static const char* const kAntiDebugApis[] = {
        "isdebuggerpresent", "checkremotedebuggerpresent", "outputdebugstringa",
        "outputdebugstringw", "ntqueryinformationprocess", "gettickcount"
    };
    static const char* const kDynamicApis[] = {
        "loadlibrarya", "loadlibraryw", "loadlibraryexa", "loadlibraryexw", "getprocaddress",
        "freelibrary"
    };
    static const char* const kFileApis[] = {
        "deletefilea", "deletefilew", "movefileexa", "movefileexw", "copyfilea", "copyfilew",
        "createfilea", "createfilew", "writefile"
    };

    static const char* const kUrlKeywords[] = { "http://", "https://", "www." };
    // 只保留明确的勒索/挖矿词；decrypt/encrypted 在 OpenSSL 等库里普遍存在，不能算特征
    static const char* const kRansomKeywords[] = {
        ".locked", "ransomware", "ransom note", "bitcoin address", "pay the ransom",
        "your files have been", "wallet.dat", "stratum+tcp", "payment wallet",
        "勒索", "赎金"
    };
    static const char* const kPersistKeywords[] = {
        "currentversion\\run", "currentversion\\runonce", "schtasks", "win.ini",
        "system.ini", "startup", "taskkill"
    };
    static const char* const kKeyKeywords[] = { "keylogger", "keylog", "keyboard hook" };

    auto addApiFinding = [&](const wchar_t* category, RiskLevel level,
        const char* const* apis, std::size_t count) {
        std::wstring ev;
        std::size_t n = 0;
        for (const auto& f : funcLower) {
            if (MatchApi(f, apis, count)) {
                const auto& orig = funcs[&f - funcLower.data()];
                AppendEvidence(ev, orig, n);
            }
        }
        if (n) report.findings.push_back({ category, ev, level });
    };

    // 1) 联网通信
    {
        std::wstring ev;
        std::size_t n = 0;
        for (const auto& d : dllLower) {
            for (const char* nd : kNetDlls) {
                if (d == nd) { AppendEvidence(ev, d, n); break; }
            }
        }
        for (const auto& f : funcLower) {
            if (MatchApi(f, kNetApis, std::size(kNetApis))) {
                const auto& orig = funcs[&f - funcLower.data()];
                AppendEvidence(ev, orig, n);
            }
        }
        // 字符串里的 URL / IP 也算线索。忽略系统库常见的证书吊销 / 架构命名空间 URL，
        // 否则 libcrypto / python 这类运行库会被误报成联网。
        static const char* const kIgnoreUrlHosts[] = {
            "microsoft.com/pkiops", "oneocsp.microsoft.com", "ocsp.microsoft.com",
            "schemas.microsoft.com", "schemas.xmlsoap.org",
            "www.w3.org", "purl.org", "apache.org", "openssl.org", "python.org",
            "creativecommons.org", "docs.oasis-open.org"
        };
        for (const auto& s : strings) {
            if (n >= 8) break;
            const std::string sl = Lower(s);
            bool hasUrl = Contains(sl, "http://") || Contains(sl, "https://") || Contains(sl, "www.");
            bool ipOnly = !hasUrl && s.size() >= 7 && s.size() <= 15 && IsLikelyIpLiteral(s);
            if (!hasUrl && !ipOnly) continue;
            bool benign = false;
            for (const char* host : kIgnoreUrlHosts) {
                if (Contains(sl, host)) { benign = true; break; }
            }
            if (benign) continue;
            std::string shown = s.size() > 120 ? s.substr(0, 120) + "..." : s;
            AppendEvidence(ev, shown, n);
        }
        // 只有导入表命中才升 Warning；纯字符串 URL 只给 Info（可能是资源/注释）
        const bool hasImportHit = [&]() {
            for (const auto& d : dllLower) {
                for (const char* nd : kNetDlls) if (d == nd) return true;
            }
            for (const auto& f : funcLower) {
                if (MatchApi(f, kNetApis, std::size(kNetApis))) return true;
            }
            return false;
        }();
        if (n) report.findings.push_back({ L"网络通信 / 数据传输", ev,
            hasImportHit ? RiskLevel::Warning : RiskLevel::Info });
    }

    // 2) 进程注入与内存篡改
    addApiFinding(L"进程注入 / 内存篡改", RiskLevel::High, kInjectApis, std::size(kInjectApis));

    // 3) 键盘 / 输入钩子
    addApiFinding(L"键盘记录 / 输入钩子", RiskLevel::High, kKeyApis, std::size(kKeyApis));

    // 4) 注册表持久化（导入 API 本身只是 Warning，配合 Run 字符串才升 High）
    {
        std::wstring ev;
        std::size_t n = 0;
        for (const auto& f : funcLower) {
            if (MatchApi(f, kPersistApis, std::size(kPersistApis))) {
                const auto& orig = funcs[&f - funcLower.data()];
                AppendEvidence(ev, orig, n);
            }
        }
        std::size_t unused = 0;
        const std::wstring strEv = EvidenceFromStrings(strings, kPersistKeywords, std::size(kPersistKeywords), unused);
        if (unused && !ev.empty()) ev += L", " + strEv;
        else if (unused) ev = strEv;
        if (n || unused) {
            const bool high = unused > 0 && n > 0;
            report.findings.push_back({ L"注册表 / 开机自启动", ev,
                high ? RiskLevel::High : RiskLevel::Warning });
        }
    }

    // 5) 启动外部进程
    addApiFinding(L"启动外部程序", RiskLevel::Warning, kExecApis, std::size(kExecApis));

    // 6) 加密 / 勒索特征
    {
        std::wstring ev;
        std::size_t n = 0;
        for (const auto& f : funcLower) {
            if (MatchApi(f, kCryptoApis, std::size(kCryptoApis))) {
                const auto& orig = funcs[&f - funcLower.data()];
                AppendEvidence(ev, orig, n);
            }
        }
        std::size_t unused = 0;
        const std::wstring strEv = EvidenceFromStrings(strings, kRansomKeywords, std::size(kRansomKeywords), unused);
        if (unused && !ev.empty()) ev += L", " + strEv;
        else if (unused) ev = strEv;
        if (n || unused) {
            const bool high = unused > 0;
            report.findings.push_back({ L"加密 / 勒索特征", ev,
                high ? RiskLevel::High : RiskLevel::Info });
        }
    }

    // 7) 反调试 / 反分析
    addApiFinding(L"反调试 / 反分析", RiskLevel::Info, kAntiDebugApis, std::size(kAntiDebugApis));

    // 8) 动态加载（正常插件常见，只做 Info 提示）
    addApiFinding(L"动态加载 / 隐藏调用", RiskLevel::Info, kDynamicApis, std::size(kDynamicApis));

    // 9) 文件读写与删除（Info，配合勒索关键词才在上一类体现）
    addApiFinding(L"文件读写 / 删除", RiskLevel::Info, kFileApis, std::size(kFileApis));

    // 10) 键盘相关字符串线索
    {
        std::size_t used = 0;
        const std::wstring ev = EvidenceFromStrings(strings, kKeyKeywords, std::size(kKeyKeywords), used);
        if (used) report.findings.push_back({ L"键盘 / 钩子字符串线索", ev, RiskLevel::Warning });
    }

    report.analyzed = true;
    return report;
}

// 从磁盘文件分析。读进内存后解析，不用文件映射，避免读取期间文件被截断的 SEH 问题。
// 文件打不开、过大都安全返回 error，不抛异常。
inline DllRiskReport AnalyzeDllFile(const wchar_t* path) {
    DllRiskReport report;
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        report.error = L"无法打开文件";
        report.analyzed = true;
        return report;
    }
    LARGE_INTEGER len{};
    if (!GetFileSizeEx(h, &len) || len.QuadPart <= 0 || len.QuadPart > 256LL * 1024 * 1024) {
        report.error = L"文件过大或长度异常";
        CloseHandle(h);
        report.analyzed = true;
        return report;
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(len.QuadPart));
    DWORD read = 0;
    const bool ok = ReadFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr) &&
        read == bytes.size();
    CloseHandle(h);
    if (!ok) {
        report.error = L"读取文件失败";
        report.analyzed = true;
        return report;
    }
    report = AnalyzeDllBytes(bytes.data(), bytes.size());
    report.analyzed = true;
    return report;
}

inline const wchar_t* RiskLevelText(RiskLevel level) {
    switch (level) {
    case RiskLevel::High: return L"高危";
    case RiskLevel::Warning: return L"留意";
    case RiskLevel::Info: return L"提示";
    default: return L"无风险";
    }
}

}  // namespace dd::common
