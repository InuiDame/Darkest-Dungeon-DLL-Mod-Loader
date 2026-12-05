#include "log.h"

#include <windows.h>

#include <cstdio>
#include <mutex>
#include <string>
#include <utility>

namespace ddc {

const char* LevelText(int level)
{
    switch (level) {
    case 0:
        return "TRACE";
    case 1:
        return "DEBUG";
    case 2:
        return "INFO";
    case 3:
        return "WARN";
    case 4:
        return "ERROR";
    default:
        return "?";
    }
}

struct LogFile::Impl {
    std::mutex mutex;
    HANDLE file = INVALID_HANDLE_VALUE;
    std::string source;
};

// DDCore 和插件的 WARN/ERROR 汇总到加载器日志，让 DDModLoader.log 成为单一排错入口。
// 用 FILE_APPEND_DATA 追加，和加载器那边的句柄互不干扰。
namespace {
std::mutex g_aggregateMutex;
HANDLE g_aggregate = INVALID_HANDLE_VALUE;
int g_aggregateCount = 0;
constexpr int kAggregateLimit = 200;

void AggregateToLoader(int level, std::string_view message, const std::string& source)
{
    if (level < 3 || g_aggregate == INVALID_HANDLE_VALUE) {
        return;
    }
    std::lock_guard lock(g_aggregateMutex);
    if (g_aggregateCount >= kAggregateLimit) {
        return;
    }

    // 和加载器那边的级别字段同宽，便于筛选：[INFO ] / [WARN ] / [ERROR]。
    const char* paddedLevel = level >= 4 ? "ERROR" : (level >= 3 ? "WARN " : "INFO ");
    std::string limitMessage;
    std::string_view finalMessage = message;
    if (g_aggregateCount == kAggregateLimit - 1) {
        limitMessage = "本次运行的 WARN/ERROR 汇聚已达上限（200 条），后续见 DDCore.log 和各插件日志。";
        finalMessage = limitMessage;
    }

    SYSTEMTIME st;
    GetLocalTime(&st);
    char prefix[160];
    const int n = std::snprintf(prefix, sizeof(prefix),
        "[%04d-%02d-%02d %02d:%02d:%02d.%03d] [%s] [%s] ",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
        paddedLevel, source.empty() ? "DDCore" : source.c_str());
    std::string line;
    line.assign(prefix, static_cast<std::size_t>(n > 0 ? n : 0));
    line.append(finalMessage);
    line.append("\r\n");
    DWORD written = 0;
    WriteFile(g_aggregate, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
    ++g_aggregateCount;
}
}  // namespace

LogFile::LogFile() : impl_(std::make_unique<Impl>()) {}

LogFile::~LogFile()
{
    if (impl_->file != INVALID_HANDLE_VALUE) {
        CloseHandle(impl_->file);
    }
}

bool LogFile::Open(const std::wstring& path)
{
    std::lock_guard lock(impl_->mutex);
    if (impl_->file != INVALID_HANDLE_VALUE) {
        return true;
    }
    impl_->file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (impl_->file == INVALID_HANDLE_VALUE) {
        return false;
    }
    static const unsigned char kBom[] = { 0xEF, 0xBB, 0xBF };
    DWORD written = 0;
    WriteFile(impl_->file, kBom, sizeof(kBom), &written, nullptr);
    return true;
}

void LogFile::SetSource(std::string source)
{
    std::lock_guard lock(impl_->mutex);
    impl_->source = std::move(source);
}

void LogFile::Write(int level, std::string_view message)
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    char prefix[64];
    const int n = std::snprintf(prefix, sizeof(prefix), "[%02d:%02d:%02d.%03d] [%s] ", st.wHour, st.wMinute,
        st.wSecond, st.wMilliseconds, LevelText(level));
    std::string line;
    line.reserve(static_cast<std::size_t>(n) + message.size() + 2);
    line.append(prefix, static_cast<std::size_t>(n));
    line.append(message);
    line.append("\r\n");

    {
        std::lock_guard lock(impl_->mutex);
        if (impl_->file != INVALID_HANDLE_VALUE) {
            DWORD written = 0;
            WriteFile(impl_->file, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
        }
    }
    AggregateToLoader(level, message, impl_->source);
}

namespace {

LogFile& CoreFile()
{
    static auto* file = new LogFile();  // 不析构，进程退出时其他线程可能还在写
    return *file;
}

}  // namespace

void CoreLogInit(const std::wstring& logDir)
{
    CoreFile().Open(logDir + L"\\DDCore.log");
    CoreFile().SetSource("DDCore");

    std::lock_guard lock(g_aggregateMutex);
    if (g_aggregate != INVALID_HANDLE_VALUE) {
        CloseHandle(g_aggregate);
        g_aggregate = INVALID_HANDLE_VALUE;
    }
    g_aggregate = CreateFileW((logDir + L"\\DDModLoader.log").c_str(),
        FILE_APPEND_DATA | FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    g_aggregateCount = 0;
    if (g_aggregate != INVALID_HANDLE_VALUE) {
        BY_HANDLE_FILE_INFORMATION info{};
        if (GetFileInformationByHandle(g_aggregate, &info) &&
            info.nFileSizeLow == 0 && info.nFileSizeHigh == 0) {
            const unsigned char bom[] = { 0xEF, 0xBB, 0xBF };
            DWORD written = 0;
            WriteFile(g_aggregate, bom, sizeof(bom), &written, nullptr);
        }
    }
}

void CoreLogV(int level, const char* format, va_list args)
{
    char message[2048];
    int n = std::vsnprintf(message, sizeof(message), format, args);
    if (n < 0) {
        n = 0;
    }
    if (n >= static_cast<int>(sizeof(message))) {
        n = static_cast<int>(sizeof(message)) - 1;
    }
    message[n] = 0;
    CoreFile().Write(level, std::string_view(message, static_cast<std::size_t>(n)));
    OutputDebugStringA((std::string("[DDCore] ") + message + "\n").c_str());
}

#define DDC_DEFINE_LOG(name, level)                                  \
    void name(const char* format, ...)                               \
    {                                                                \
        va_list args;                                                \
        va_start(args, format);                                      \
        CoreLogV(level, format, args);                               \
        va_end(args);                                                \
    }

DDC_DEFINE_LOG(LogInfo, 2)
DDC_DEFINE_LOG(LogWarn, 3)
DDC_DEFINE_LOG(LogError, 4)

#undef DDC_DEFINE_LOG

}  // namespace ddc
