#include "core.h"

#include "../../common/pattern.h"
#include "candidate.h"
#include "combat/combat.h"
#include "events/access.h"
#include "events/system.h"
#include "game/actors.h"
#include "game/game.h"
#include "game/mods.h"
#include "game/phase_tracker.h"
#include "guard.h"
#include "hook/engine.h"
#include "log.h"
#include "logic/abi.h"
#include "logic/deps.h"
#include "persist/persist.h"
#include "plugin/discovery.h"
#include "runtime/lifecycle.h"
#include "runtime/task_queue.h"
#include "sha1.h"

#include <dd/dd_api.h>
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace ddc {

namespace {

constexpr const char kCoreVersion[] = "1.0.0";

enum class PluginState { Pending, Loading, Loaded, Failed, Crashed };

struct PluginRecord {
    std::uint32_t owner = 0;
    std::wstring path;
    std::string utf8Path;
    std::string name;
    std::uint32_t version = 0;
    std::uint32_t abi = 0;
    std::vector<PluginDep> deps;
    HMODULE module = nullptr;
    FARPROC loadProc = nullptr;
    std::atomic<PluginState> state{ PluginState::Pending };  // 服务函数可能在其他线程读取
    LogFile log;
    DDApi api{};
};

struct Core {
    std::wstring gameRoot;
    std::wstring binDir;
    std::wstring logDir;
    std::string utf8GameRoot;
    std::string utf8BinDir;
    std::string utf8ModsDir;
    std::string utf8LogDir;
    std::string exeSha1;
    std::string buildLabel = "unknown";
    std::string svnRevision;
    // 布局核对按哪种版本处理（U1 修复 FE）："known"、"candidate"（候选版本，ADR 0036）、"unknown"（含 DD_LAYOUT_ASSUME_UNKNOWN）
    std::string layoutMode = "unknown";
    bool candidate = false;
    std::string candidateLabel;
    // 运行标识：本地启动时间加进程 id，写进 DDCore.log 和每个插件日志的第一行，
    // 场景检查脚本用它确认几份日志属于同一次运行（审核 C-S3）
    std::string runId;
    HMODULE exe = nullptr;
    std::uint64_t imageSize = 0;
    DWORD mainThread = 0;

    game::Addresses addr;
    std::unique_ptr<PhaseTracker> tracker;
    hook::Engine hooks;
    TaskQueue tasks;
    std::unique_ptr<Lifecycle> lifecycle;
    std::unique_ptr<events::System> events;
    std::unique_ptr<combat::Combat> combat;  // events 初始化成功时才有
    std::unique_ptr<persist::Persist> persist;  // 存档旁路（P4c1）
    bool inFrameBody = false;                // UpdateStateDetour 正在执行 OnFrameBody（帧边界，游戏代码不在栈上）
    std::vector<game::EnabledMod> enabledMods;  // CampaignLoad 时读取，CampaignUnload 后清空

    std::mutex registryMutex;
    std::vector<std::unique_ptr<PluginRecord>> plugins;
    std::uint32_t nextOwner = 1;

    bool running = false;
    bool assetsFired = false;
    std::uint64_t frame = 0;
    void(__fastcall* origUpdateState)(void*) = nullptr;
    std::uint64_t frameHookHandle = 0;
};

Core& C()
{
    static auto* core = new Core();  // 不析构：进程退出时序不确定
    return *core;
}

// ---- 工具 ----

std::string ToUtf8(const std::wstring& text)
{
    if (text.empty()) {
        return {};
    }
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0,
        nullptr, nullptr);
    std::string out(static_cast<std::size_t>(size), 0);
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), size, nullptr, nullptr);
    return out;
}

std::wstring ToWide(const std::string& text)
{
    if (text.empty()) {
        return {};
    }
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(size), 0);
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), size);
    return out;
}

std::uint64_t NowMs()
{
    return GetTickCount64();
}

std::string PluginName(std::uint32_t owner)
{
    auto& c = C();
    std::lock_guard lock(c.registryMutex);
    for (const auto& p : c.plugins) {
        if (p->owner == owner) {
            return p->name;
        }
    }
    return owner == hook::kCoreOwner ? "DDCore" : "?";
}

const char* PhaseName(std::uint32_t phase)
{
    static const char* const kNames[] = { "Early", "AppReady", "AssetsReady", "CampaignLoad", "Tick", "CampaignUnload" };
    return phase < DD_PHASE_COUNT ? kNames[phase] : "?";
}

// 只接受已知且未回滚的句柄
PluginRecord* FromHandle(DDPluginHandle handle)
{
    if (!handle) {
        return nullptr;
    }
    auto& c = C();
    std::lock_guard lock(c.registryMutex);
    for (const auto& p : c.plugins) {
        if (reinterpret_cast<DDPluginHandle>(p.get()) == handle &&
            (p->state == PluginState::Loading || p->state == PluginState::Loaded)) {
            return p.get();
        }
    }
    return nullptr;
}

// ---- SEH 隔离的调用 ----

bool InvokeLifecycleCallback(DDPhaseFn fn, const DDPhaseEvent* event, void* user, std::uint32_t owner)
{
    struct Call {
        DDPhaseFn fn;
        const DDPhaseEvent* event;
        void* user;
    } call{ fn, event, user };
    Fault fault;
    const bool ok = GuardedInvoke(
        [](void* raw) {
            auto* c = static_cast<Call*>(raw);
            c->fn(c->event, c->user);
        },
        &call, &fault);
    if (!ok) {
        LogError("插件 %s 的 %s 回调崩溃：%s，该订阅已取消", PluginName(owner).c_str(), PhaseName(event->phase),
            DescribeFault(fault).c_str());
    }
    return ok;
}

void InvokeTask(DDTaskFn fn, void* user, std::uint32_t owner, std::uint64_t id)
{
    struct Call {
        DDTaskFn fn;
        void* user;
    } call{ fn, user };
    Fault fault;
    const bool ok = GuardedInvoke(
        [](void* raw) {
            auto* c = static_cast<Call*>(raw);
            c->fn(c->user);
        },
        &call, &fault);
    if (!ok) {
        LogError("插件 %s 的任务 %llu 崩溃：%s", PluginName(owner).c_str(), static_cast<unsigned long long>(id),
            DescribeFault(fault).c_str());
    }
}

bool InvokeEventCallback(DDEventFn fn, DDEvent* event, void* user, std::uint32_t owner)
{
    struct Call {
        DDEventFn fn;
        DDEvent* event;
        void* user;
    } call{ fn, event, user };
    Fault fault;
    const bool ok = GuardedInvoke(
        [](void* raw) {
            auto* c = static_cast<Call*>(raw);
            c->fn(c->event, c->user);
        },
        &call, &fault);
    if (!ok) {
        auto* payload = reinterpret_cast<events::Payload*>(event);
        LogError("插件 %s 的事件回调（主题 %s）崩溃：%s，该订阅已取消", PluginName(owner).c_str(),
            payload && payload->topic ? payload->topic->name.c_str() : "?", DescribeFault(fault).c_str());
    }
    return ok;
}

void InvokeEventEnd(DDEventEndFn fn, std::uint64_t id, void* user, std::uint32_t reason, std::uint32_t owner)
{
    struct Call {
        DDEventEndFn fn;
        std::uint64_t id;
        void* user;
        std::uint32_t reason;
    } call{ fn, id, user, reason };
    Fault fault;
    if (!GuardedInvoke(
            [](void* raw) {
                auto* c = static_cast<Call*>(raw);
                c->fn(c->id, c->user, c->reason);
            },
            &call, &fault)) {
        LogError("插件 %s 的订阅撤销通知（订阅 %llu）崩溃：%s", PluginName(owner).c_str(),
            static_cast<unsigned long long>(id), DescribeFault(fault).c_str());
    }
}

bool GuardedQuery(FARPROC proc, DDPluginInfo* info, bool* result, Fault* fault)
{
    struct Call {
        bool(DD_CALL* fn)(DDPluginInfo*);
        DDPluginInfo* info;
        bool result;
    } call{ reinterpret_cast<bool(DD_CALL*)(DDPluginInfo*)>(proc), info, false };
    const bool ok = GuardedInvoke(
        [](void* raw) {
            auto* c = static_cast<Call*>(raw);
            c->result = c->fn(c->info);
        },
        &call, fault);
    *result = call.result;
    return ok;
}

bool GuardedLoad(FARPROC proc, const DDApi* api, bool* result, Fault* fault)
{
    struct Call {
        bool(DD_CALL* fn)(const DDApi*);
        const DDApi* api;
        bool result;
    } call{ reinterpret_cast<bool(DD_CALL*)(const DDApi*)>(proc), api, false };
    const bool ok = GuardedInvoke(
        [](void* raw) {
            auto* c = static_cast<Call*>(raw);
            c->result = c->fn(c->api);
        },
        &call, fault);
    *result = call.result;
    return ok;
}

// ---- 服务实现 ----

// log ----------------------------------------------------------------------

void DD_CALL SvcLogWrite(DDPluginHandle plugin, int level, const char* message)
{
    auto* record = FromHandle(plugin);
    if (!record || !message) {
        return;
    }
    record->log.Write(level, message);
}

// task ---------------------------------------------------------------------

DDTaskId DD_CALL SvcTaskPost(DDPluginHandle plugin, DDTaskFn fn, void* user)
{
    auto* record = FromHandle(plugin);
    if (!record || !fn) {
        return 0;
    }
    return C().tasks.Post(record->owner, fn, user, NowMs(), 0);
}

DDTaskId DD_CALL SvcTaskPostDelayed(DDPluginHandle plugin, DDTaskFn fn, void* user, uint32_t delayMs)
{
    auto* record = FromHandle(plugin);
    if (!record || !fn) {
        return 0;
    }
    return C().tasks.Post(record->owner, fn, user, NowMs(), delayMs);
}

bool DD_CALL SvcTaskCancel(DDPluginHandle plugin, DDTaskId id)
{
    auto* record = FromHandle(plugin);
    return record && C().tasks.Cancel(record->owner, id);
}

bool DD_CALL SvcTaskIsMainThread()
{
    return GetCurrentThreadId() == C().mainThread;
}

// lifecycle ----------------------------------------------------------------

DDSubscriptionId DD_CALL SvcSubscribe(DDPluginHandle plugin, DDPhase phase, DDPhaseFn fn, void* user)
{
    auto* record = FromHandle(plugin);
    auto& c = C();
    if (!record || !fn || !c.lifecycle || static_cast<std::uint32_t>(phase) >= DD_PHASE_COUNT) {
        return 0;
    }
    return c.lifecycle->Subscribe(record->owner, static_cast<std::uint32_t>(phase), fn, user);
}

bool DD_CALL SvcUnsubscribe(DDPluginHandle plugin, DDSubscriptionId id)
{
    auto* record = FromHandle(plugin);
    auto& c = C();
    return record && c.lifecycle && c.lifecycle->Unsubscribe(record->owner, id);
}

uint32_t DD_CALL SvcCurrentPhase()
{
    auto& c = C();
    return c.lifecycle ? c.lifecycle->CurrentPhase() : static_cast<uint32_t>(DD_PHASE_COUNT);
}

bool DD_CALL SvcCampaignActive()
{
    auto& c = C();
    return c.lifecycle && c.lifecycle->CampaignActive();
}

// hook ---------------------------------------------------------------------

const char* DD_CALL SvcHookText(DDHookResult result)
{
    return hook::ResultText(static_cast<hook::Result>(result));
}

// 插件传来的指针在进入 hook 引擎之前先访问一遍：引擎持锁工作，访问冲突不能发生在锁内
struct HookSpecCopy {
    const DDHookSpec* spec;
    std::string name;
    std::uint8_t expected[32];
};

bool CopyHookSpec(HookSpecCopy& copy, Fault* fault)
{
    return GuardedInvoke(
        [](void* raw) {
            auto* c = static_cast<HookSpecCopy*>(raw);
            const DDHookSpec& spec = *c->spec;
            if (spec.name) {
                c->name = spec.name;
            }
            if (spec.kind == DD_HOOK_INLINE && spec.expected && spec.expected_len <= sizeof(c->expected)) {
                std::memcpy(c->expected, spec.expected, spec.expected_len);
            }
            if (spec.original) {
                // 原样写回，只确认可写。真正的写入留在引擎里，要早于 detour 生效
                auto* slot = const_cast<void* volatile*>(spec.original);
                *slot = *slot;
            }
        },
        &copy, fault);
}

// 内联补丁的写入不是原子的：只在主线程、且没有加载线程运行时修改
bool PatchTimingAllowed()
{
    auto& c = C();
    return GetCurrentThreadId() == c.mainThread && !(c.events && c.events->Loading());
}

DDHookResult DD_CALL SvcHookInstall(DDPluginHandle plugin, const DDHookSpec* spec, DDHookHandle* outHandle)
{
    auto* record = FromHandle(plugin);
    // 至少要覆盖当前用到的字段
    constexpr std::uint32_t kHookSpecV1Size = offsetof(DDHookSpec, original) + sizeof(void*);
    if (!record || !spec || spec->size < kHookSpecV1Size) {
        return DD_HOOK_E_BAD_ARGUMENT;
    }
    HookSpecCopy copy{ spec };
    Fault fault;
    if (!CopyHookSpec(copy, &fault)) {
        const std::string text = "hook 安装失败：参数中的指针不可访问（" + DescribeFault(fault) + "）";
        LogWarn("[%s] %s", record->name.c_str(), text.c_str());
        record->log.Write(DD_LOG_WARN, text);
        return DD_HOOK_E_BAD_ARGUMENT;
    }
    const char* name = copy.name.c_str();

    if (spec->kind == DD_HOOK_INLINE && !PatchTimingAllowed()) {
        const std::string text = std::string("hook 安装失败：") + name + "：" + hook::ResultText(hook::Result::BadTiming);
        LogWarn("[%s] %s", record->name.c_str(), text.c_str());
        record->log.Write(DD_LOG_WARN, text);
        return DD_HOOK_E_BAD_TIMING;
    }

    hook::InstallResult result;
    if (spec->kind == DD_HOOK_INLINE) {
        const hook::InlineRequest request{ name, spec->target, spec->expected ? copy.expected : nullptr,
            spec->expected_len, spec->priority, spec->detour, spec->original };
        result = C().hooks.InstallInline(record->owner, request);
    } else if (spec->kind == DD_HOOK_VTABLE) {
        const hook::VtableRequest request{ name, static_cast<void**>(spec->target), spec->expected_value,
            spec->priority, spec->detour, spec->original };
        result = C().hooks.InstallVtable(record->owner, request);
    } else {
        result.result = hook::Result::BadArgument;
        result.detail = "未知的 hook 类型";
    }

    if (result.result == hook::Result::Ok) {
        if (outHandle) {
            *outHandle = result.handle;
        }
        char text[512];
        std::snprintf(text, sizeof(text), "hook 已安装：%s，目标 %p，%s，链深度 %u", name, spec->target,
            result.freshPatch ? "新补丁" : "串入已有链", result.chainDepth);
        LogInfo("[%s] %s", record->name.c_str(), text);
        record->log.Write(DD_LOG_INFO, text);
    } else {
        char text[768];
        std::snprintf(text, sizeof(text), "hook 安装失败：%s，目标 %p：%s（%s）", name, spec->target,
            hook::ResultText(result.result), result.detail.c_str());
        LogWarn("[%s] %s", record->name.c_str(), text);
        record->log.Write(DD_LOG_WARN, text);
    }
    return static_cast<DDHookResult>(result.result);
}

DDHookResult DD_CALL SvcHookRemove(DDPluginHandle plugin, DDHookHandle handle)
{
    auto* record = FromHandle(plugin);
    if (!record) {
        return DD_HOOK_E_BAD_ARGUMENT;
    }
    if (!PatchTimingAllowed()) {
        const std::string text = std::string("hook 移除失败：") + hook::ResultText(hook::Result::BadTiming);
        LogWarn("[%s] %s", record->name.c_str(), text.c_str());
        record->log.Write(DD_LOG_WARN, text);
        return DD_HOOK_E_BAD_TIMING;
    }
    std::string detail;
    const auto result = C().hooks.Remove(record->owner, handle, &detail);
    if (result == hook::Result::Ok && !detail.empty()) {
        LogWarn("[%s] 移除 hook：%s", record->name.c_str(), detail.c_str());
        record->log.Write(DD_LOG_WARN, detail);
    }
    return static_cast<DDHookResult>(result);
}

bool DD_CALL SvcHookScan(const char* pattern, void** out)
{
    if (!pattern || !out) {
        return false;
    }
    std::vector<int> parsed;
    if (!dd::common::ParsePattern(pattern, parsed)) {
        return false;
    }
    const std::uint8_t* text = nullptr;
    std::size_t textSize = 0;
    if (!dd::common::ModuleTextSection(C().exe, &text, &textSize)) {
        return false;
    }
    // 在副本上扫描，并把 DDCore 自己打过补丁的入口还原成原始字节：
    // 先加载的插件 hook 过的函数，后加载的插件要能照样用特征码找到（第三方的补丁不还原）
    std::vector<std::uint8_t> view(text, text + textSize);
    C().hooks.RestoreOriginalBytes(text, view.data(), view.size());
    const std::uint8_t* first = nullptr;
    if (dd::common::ScanPattern(view.data(), view.size(), parsed, &first) != 1) {
        return false;
    }
    *out = const_cast<std::uint8_t*>(text) + (first - view.data());
    return true;
}

// game_info ----------------------------------------------------------------

const char* DD_CALL SvcCoreVersion() { return kCoreVersion; }
const char* DD_CALL SvcExeSha1() { return C().exeSha1.c_str(); }
const char* DD_CALL SvcBuildLabel() { return C().buildLabel.c_str(); }
const char* DD_CALL SvcSvnRevision() { return C().svnRevision.c_str(); }
const char* DD_CALL SvcGameRoot() { return C().utf8GameRoot.c_str(); }
const char* DD_CALL SvcExeDir() { return C().utf8BinDir.c_str(); }
const char* DD_CALL SvcModsDir() { return C().utf8ModsDir.c_str(); }
const char* DD_CALL SvcLogDir() { return C().utf8LogDir.c_str(); }
void* DD_CALL SvcImageBase() { return C().exe; }
uint64_t DD_CALL SvcImageSize() { return C().imageSize; }
// U1 修复 FE：候选版本的核对记录要绑定运行标识、清单哈希和模式（candidate.h）
#ifndef DD_MANIFEST_SHA256
#define DD_MANIFEST_SHA256 ""
#endif
const char* DD_CALL SvcRunId() { return C().runId.c_str(); }
const char* DD_CALL SvcManifestSha256() { return DD_MANIFEST_SHA256; }
const char* DD_CALL SvcLayoutMode() { return C().layoutMode.c_str(); }

const char* DD_CALL SvcPluginPath(DDPluginHandle plugin)
{
    auto* record = FromHandle(plugin);
    return record ? record->utf8Path.c_str() : "";
}

// events -------------------------------------------------------------------

// 把插件传来的选项读出来，指针非法时返回 false。按 size 读认识的字段：不含 on_end 的结构照样读 priority 和 scope
bool ReadEventOptions(const DDEventOptions* options, std::int32_t* priority, std::uint32_t* scope, DDEventEndFn* onEnd)
{
    __try {
        if (options && options->size >= offsetof(DDEventOptions, scope) + sizeof(options->scope)) {
            *priority = options->priority;
            *scope = options->scope;
        }
        if (options && options->size >= offsetof(DDEventOptions, on_end) + sizeof(options->on_end)) {
            *onEnd = options->on_end;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::string ReadPluginString(const char* text)
{
    struct Call {
        const char* text;
        std::string out;
    } call{ text, {} };
    Fault fault;
    if (!GuardedInvoke(
            [](void* raw) {
                auto* c = static_cast<Call*>(raw);
                if (c->text) {
                    c->out = c->text;
                }
            },
            &call, &fault)) {
        return {};
    }
    return call.out;
}

DDEventSubId DD_CALL SvcEvSubscribe(DDPluginHandle plugin, const char* topic, DDEventFn fn, void* user,
    const DDEventOptions* options)
{
    auto* record = FromHandle(plugin);
    auto& c = C();
    if (!record || !fn || !c.events) {
        return 0;
    }
    std::int32_t priority = 0;
    std::uint32_t scope = DD_EVENT_SCOPE_PLUGIN;
    DDEventEndFn onEnd = nullptr;
    if (!ReadEventOptions(options, &priority, &scope, &onEnd)) {
        LogWarn("[%s] events.subscribe：options 指针不可访问", record->name.c_str());
        return 0;
    }
    const std::string name = ReadPluginString(topic);
    std::string reason;
    const auto id = c.events->hub().Subscribe(record->owner, name, fn, user, priority, scope, &reason, false, onEnd);
    if (id == 0) {
        const std::string text = "订阅失败：主题 " + name + " —— " + reason;
        LogWarn("[%s] %s", record->name.c_str(), text.c_str());
        record->log.Write(DD_LOG_WARN, text);
    }
    return id;
}

bool DD_CALL SvcEvUnsubscribe(DDPluginHandle plugin, DDEventSubId id)
{
    auto* record = FromHandle(plugin);
    auto& c = C();
    return record && c.events && c.events->hub().Unsubscribe(record->owner, id);
}

void FillTopicInfo(const events::Topic& topic, DDEventTopicInfo* out)
{
    out->name = topic.name.c_str();
    out->kind = static_cast<std::uint32_t>(topic.kind);
    out->field_count = static_cast<std::uint32_t>(topic.fields.size());
    out->writable = topic.writable;
    out->cancellable = topic.cancellable;
    out->available = topic.available;
}

uint32_t DD_CALL SvcEvTopicCount()
{
    auto& c = C();
    return c.events ? c.events->hub().TopicCount() : 0;
}

bool DD_CALL SvcEvTopicAt(uint32_t index, DDEventTopicInfo* out)
{
    auto& c = C();
    if (!c.events || !out) {
        return false;
    }
    auto* topic = c.events->hub().TopicAt(index);
    if (!topic) {
        return false;
    }
    FillTopicInfo(*topic, out);
    return true;
}

bool DD_CALL SvcEvTopicInfo(const char* name, DDEventTopicInfo* out)
{
    auto& c = C();
    if (!c.events || !name || !out) {
        return false;
    }
    auto* topic = c.events->hub().Find(name);
    if (!topic) {
        return false;
    }
    FillTopicInfo(*topic, out);
    return true;
}

bool DD_CALL SvcEvTopicAvailable(const char* name, const char** reason)
{
    auto& c = C();
    if (!c.events || !name) {
        return false;
    }
    auto* topic = c.events->hub().Find(name);
    if (!topic) {
        if (reason) {
            *reason = "主题不存在";
        }
        return false;
    }
    if (reason) {
        *reason = topic->available ? "" : topic->unavailableReason.c_str();
    }
    return topic->available;
}

bool DD_CALL SvcEvFieldAt(const char* name, uint32_t index, DDEventFieldInfo* out)
{
    auto& c = C();
    if (!c.events || !name || !out) {
        return false;
    }
    auto* topic = c.events->hub().Find(name);
    if (!topic || index >= topic->fields.size()) {
        return false;
    }
    const auto& field = topic->fields[index];
    out->name = field.name.c_str();
    out->type = field.type;
    out->access = field.access;
    return true;
}

bool IsReservedTopic(const std::string& name)
{
    static const char* const kReserved[] = { "native.", "query.", "damage.", "effect.", "skill.", "hit.", "stress.",
        "heal.", "battle.", "actor.", "raid.", "town.", "hero.", "inventory.", "estate.", "app.", "campaign.", "spine.",
        "buff." };
    for (const char* prefix : kReserved) {
        if (name.rfind(prefix, 0) == 0) {
            return true;
        }
    }
    return name.empty();
}

bool DD_CALL SvcEvRegisterTopic(DDPluginHandle plugin, const char* name, const DDEventFieldInfo* fields, uint32_t count)
{
    auto* record = FromHandle(plugin);
    auto& c = C();
    if (!record || !c.events || (!fields && count)) {
        return false;
    }
    struct Call {
        const char* name;
        const DDEventFieldInfo* fields;
        uint32_t count;
        std::string nameCopy;
        std::vector<events::FieldDesc> copy;
    } call{ name, fields, count, {}, {} };
    Fault fault;
    if (!GuardedInvoke(
            [](void* raw) {
                auto* c = static_cast<Call*>(raw);
                if (c->name) {
                    c->nameCopy = c->name;
                }
                for (uint32_t i = 0; i < c->count; ++i) {
                    events::FieldDesc desc;
                    desc.name = c->fields[i].name ? c->fields[i].name : "";
                    desc.type = static_cast<DDEventFieldType>(c->fields[i].type);
                    desc.access = c->fields[i].access;
                    c->copy.push_back(std::move(desc));
                }
            },
            &call, &fault)) {
        LogWarn("[%s] register_topic：参数不可访问", record->name.c_str());
        return false;
    }
    if (IsReservedTopic(call.nameCopy)) {
        record->log.Write(DD_LOG_WARN, "register_topic 失败：名字为空或使用了保留前缀：" + call.nameCopy);
        return false;
    }
    const bool writable = call.nameCopy.size() >= 4 && call.nameCopy.compare(call.nameCopy.size() - 4, 4, ".pre") == 0;
    for (auto& field : call.copy) {
        if (!writable) {
            field.access &= ~static_cast<std::uint32_t>(DD_FIELD_WRITE);
        }
    }
    auto* topic = c.events->hub().AddTopic(call.nameCopy, events::TopicKind::Custom, call.copy, writable, writable);
    if (!topic) {
        record->log.Write(DD_LOG_WARN, "register_topic 失败：主题已存在：" + call.nameCopy);
        return false;
    }
    return true;
}

bool DD_CALL SvcEvPublish(DDPluginHandle plugin, const char* name, DDEventValue* values, uint32_t count, bool* outCancelled)
{
    auto* record = FromHandle(plugin);
    auto& c = C();
    if (!record || !c.events || GetCurrentThreadId() != c.mainThread || (!values && count)) {
        return false;
    }
    auto& hub = c.events->hub();
    auto* topic = hub.Find(name);
    if (!topic || topic->kind != events::TopicKind::Custom) {
        return false;
    }
    std::vector<events::Slot> slots(topic->fields.size());
    std::vector<std::string> strings;
    strings.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        std::uint32_t index = 0;
        if (!events::Hub::FindField(topic, values[i].name, &index) || topic->fields[index].type != static_cast<DDEventFieldType>(values[i].type)) {
            record->log.Write(DD_LOG_WARN, "publish：字段不存在或类型不符：" + std::string(values[i].name ? values[i].name : "?"));
            return false;
        }
        auto& slot = slots[index];
        slot.set = true;
        switch (values[i].type) {
        case DD_FIELD_INT:
            slot.v.i = values[i].v.i;
            break;
        case DD_FIELD_FLOAT:
            slot.v.f = values[i].v.f;
            break;
        case DD_FIELD_BOOL:
            slot.v.b = values[i].v.b;
            break;
        case DD_FIELD_STRING:
            strings.push_back(values[i].v.s ? values[i].v.s : "");
            slot.v.s = strings.back().c_str();
            break;
        default:
            slot.v.p = values[i].v.p;
            break;
        }
    }
    events::Payload payload;
    payload.slots = slots.data();
    payload.originThread = GetCurrentThreadId();
    payload.allowWrite = topic->writable;
    payload.flags = topic->phase;
    if (!hub.Dispatch(topic, payload)) {
        return false;
    }
    if (outCancelled) {
        *outCancelled = payload.cancelled;
    }
    if (topic->writable) {
        for (uint32_t i = 0; i < count; ++i) {
            std::uint32_t index = 0;
            if (!events::Hub::FindField(topic, values[i].name, &index) || values[i].type == DD_FIELD_STRING) {
                continue;
            }
            auto& slot = slots[index];
            switch (values[i].type) {
            case DD_FIELD_INT:
                values[i].v.i = slot.v.i;
                break;
            case DD_FIELD_FLOAT:
                values[i].v.f = slot.v.f;
                break;
            case DD_FIELD_BOOL:
                values[i].v.b = slot.v.b;
                break;
            default:
                values[i].v.p = slot.v.p;
                break;
            }
        }
    }
    return true;
}

DDEventResult DD_CALL SvcEvGetInt(const DDEvent* event, const char* field, int64_t* out)
{
    return events::access::GetInt(event, field, out);
}

DDEventResult DD_CALL SvcEvGetFloat(const DDEvent* event, const char* field, double* out)
{
    return events::access::GetFloat(event, field, out);
}

DDEventResult DD_CALL SvcEvGetBool(const DDEvent* event, const char* field, bool* out)
{
    return events::access::GetBool(event, field, out);
}

DDEventResult DD_CALL SvcEvGetString(const DDEvent* event, const char* field, const char** out)
{
    return events::access::GetString(event, field, out);
}

DDEventResult DD_CALL SvcEvGetPointer(const DDEvent* event, const char* field, void** out)
{
    return events::access::GetPointer(event, field, out);
}

DDEventResult DD_CALL SvcEvSetInt(DDEvent* event, const char* field, int64_t value)
{
    return events::access::SetInt(event, field, value);
}

DDEventResult DD_CALL SvcEvSetFloat(DDEvent* event, const char* field, double value)
{
    return events::access::SetFloat(event, field, value);
}

DDEventResult DD_CALL SvcEvSetBool(DDEvent* event, const char* field, bool value)
{
    return events::access::SetBool(event, field, value);
}

DDEventResult DD_CALL SvcEvSetString(DDEvent* event, const char* field, const char* value)
{
    return events::access::SetString(event, field, value);
}

DDEventResult DD_CALL SvcEvSetPointer(DDEvent* event, const char* field, void* value)
{
    return events::access::SetPointer(event, field, value);
}

DDEventResult DD_CALL SvcEvCancel(DDEvent* event)
{
    return events::access::Cancel(event);
}

uint32_t DD_CALL SvcEvFlags(const DDEvent* event)
{
    return events::access::Flags(event);
}

const char* DD_CALL SvcEvTopic(const DDEvent* event)
{
    return events::access::TopicName(event);
}

uint32_t DD_CALL SvcEvOriginThread(const DDEvent* event)
{
    return events::access::OriginThread(event);
}

uint32_t DD_CALL SvcEvSubscriptionCount(DDPluginHandle plugin)
{
    auto* record = FromHandle(plugin);
    auto& c = C();
    return record && c.events ? static_cast<uint32_t>(c.events->hub().OwnerCount(record->owner)) : 0;
}

// 布局清单运行时核对停用的能力（ADR 0036）。开关在 CoreBoot 里填好之后只读，任何线程都可以查
using game::check::Dep;

bool Gated(Dep dep)
{
    return C().addr.gate.Off(dep);
}

// game ---------------------------------------------------------------------

bool DD_CALL SvcGameModsAvailable()
{
    auto& c = C();
    return GetCurrentThreadId() == c.mainThread && c.addr.userServices && c.addr.appliedUgcVector && !Gated(Dep::GameMods);
}

uint32_t DD_CALL SvcGameModCount()
{
    auto& c = C();
    return GetCurrentThreadId() == c.mainThread ? static_cast<uint32_t>(c.enabledMods.size()) : 0;
}

bool DD_CALL SvcGameModAt(uint32_t index, DDModEntry* out)
{
    auto& c = C();
    if (GetCurrentThreadId() != c.mainThread || !out || out->size < sizeof(DDModEntry) || index >= c.enabledMods.size()) {
        return false;
    }
    const auto& mod = c.enabledMods[index];
    out->name = mod.name.c_str();
    out->source = mod.source.c_str();
    out->dir = mod.dir.c_str();
    out->found = mod.found;
    return true;
}

// 取样当前战斗，维护战斗序号（审核 B-B1）。每帧的状态机取样和每次 actor 服务调用时各一次：
// battle.start 回调里的服务调用发生在下一次每帧取样之前，靠服务调用这一次拿到新序号
void ObserveBattle(const char* where)
{
    auto& c = C();
    if (!c.tracker || !c.addr.raidCurrent || Gated(Dep::GameBattle)) {
        return;
    }
    const BattleSample sample = game::ReadBattleSample(c.addr.raidCurrent);
    if (c.tracker->ObserveBattle(sample)) {
        LogInfo("新战斗：战斗序号 %u（探索序号 %u，状态 %d，怪物 %u 个，guid 计数 %u，帧 %llu，%s发现）", c.tracker->BattleSerial(),
            c.tracker->RaidSerial(), sample.state, sample.monsters, sample.guidCounter, static_cast<unsigned long long>(c.frame), where);
    }
}

game::ActorEnv ActorEnvNow()
{
    auto& c = C();
    ObserveBattle("actor 服务调用时");
    game::ActorEnv env;
    // game.actor 停用时不给任何句柄；怪物句柄还要求战斗序号有效（game.battle）
    const bool actorsOff = Gated(Dep::GameActor);
    env.heroVtable = actorsOff ? nullptr : c.addr.heroVtable;
    env.monsterVtable = actorsOff || Gated(Dep::GameBattle) ? nullptr : c.addr.monsterVtable;
    env.campaignCurrent = c.addr.campaignCurrent;
    env.raidCurrent = c.addr.raidCurrent;
    env.maxStat = c.addr.actorMaxStat;
    if (c.tracker) {
        env.campaignActive = c.tracker->CampaignActive();
        env.campaignSerial = c.tracker->CampaignSerial();
        env.raidSerial = c.tracker->RaidSerial();
        env.battleSerial = c.tracker->BattleSerial();
    }
    return env;
}

bool OnMainThread()
{
    return GetCurrentThreadId() == C().mainThread;
}

uint32_t DD_CALL SvcGameActorKinds()
{
    return OnMainThread() ? game::ActorKinds(ActorEnvNow()) : 0;
}

uint32_t DD_CALL SvcGameRaidSerial()
{
    auto& c = C();
    return OnMainThread() && c.tracker ? c.tracker->RaidSerial() : 0;
}

bool DD_CALL SvcGameActorFromPointer(const void* actor, DDActorRef* out)
{
    return OnMainThread() && game::ActorFromPointer(ActorEnvNow(), actor, out);
}

bool DD_CALL SvcGameActorFind(uint32_t kind, uint32_t id, DDActorRef* out)
{
    return OnMainThread() && game::ActorFind(ActorEnvNow(), kind, id, out);
}

void* DD_CALL SvcGameActorResolve(const DDActorRef* ref)
{
    return OnMainThread() && ref ? game::ActorResolve(ActorEnvNow(), *ref) : nullptr;
}

bool DD_CALL SvcGameActorInfo(const DDActorRef* ref, DDActorInfo* out)
{
    return OnMainThread() && ref && !Gated(Dep::GameActorInfo) && game::ActorReadInfo(ActorEnvNow(), *ref, out);
}

uint32_t DD_CALL SvcGameBattleSerial()
{
    return OnMainThread() && !Gated(Dep::GameBattle) ? ActorEnvNow().battleSerial : 0;
}

bool LoadingNow();

// 枚举和战斗状态（F5）：主线程、存档里、没有加载线程在跑（加载线程在新建 Raid、重建怪物表，见 LoadingNow）
bool EnumReady()
{
    auto& c = C();
    return OnMainThread() && c.tracker && c.tracker->CampaignActive() && !LoadingNow();
}

bool ListActors(bool party, DDActorRef* out, uint32_t capacity, uint32_t* outCount)
{
    if (outCount) {
        *outCount = 0;
    }
    if (!EnumReady() || Gated(Dep::GameActorList)) {
        return false;
    }
    const game::ActorEnv env = ActorEnvNow();
    const std::uint32_t n = party ? game::ActorListParty(env, out, capacity) : game::ActorListMonsters(env, out, capacity);
    if (outCount) {
        *outCount = n;
    }
    return true;
}

bool DD_CALL SvcGamePartyHeroes(DDActorRef* out, uint32_t capacity, uint32_t* outCount)
{
    return ListActors(true, out, capacity, outCount);
}

bool DD_CALL SvcGameBattleMonsters(DDActorRef* out, uint32_t capacity, uint32_t* outCount)
{
    return ListActors(false, out, capacity, outCount);
}

int32_t DD_CALL SvcGameBattleState()
{
    auto& c = C();
    if (!EnumReady() || Gated(Dep::GameBattle)) {
        return -1;
    }
    ObserveBattle("actor 服务调用时");
    const BattleSample sample = game::ReadBattleSample(c.addr.raidCurrent);
    return sample.raid ? sample.state : 0;
}

const DDGameService kGameService = { { sizeof(DDGameService), DD_SERVICE_GAME_VERSION }, &SvcGameModsAvailable,
    &SvcGameModCount, &SvcGameModAt, &SvcGameActorKinds, &SvcGameRaidSerial, &SvcGameActorFromPointer, &SvcGameActorFind,
    &SvcGameActorResolve, &SvcGameActorInfo, &SvcGameBattleSerial, &SvcGamePartyHeroes, &SvcGameBattleMonsters, &SvcGameBattleState };

// combat -------------------------------------------------------------------
// 插件传来的结构和字符串先在 SEH 下复制，再交给 combat 模块（它会调用游戏函数，访问冲突不能发生在那里）

bool CopyIn(const void* src, void* dst, std::size_t size)
{
    if (!src) {
        return false;
    }
    __try {
        std::memcpy(dst, src, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool CopyActorRef(const DDActorRef* src, DDActorRef* out)
{
    return CopyIn(src, out, sizeof(DDActorRef)) && out->size >= sizeof(DDActorRef);
}

// 只认识 size 以内的字段，其余按 0
template <class T>
bool CopySized(const T* src, T* out)
{
    std::uint32_t size = 0;
    if (!CopyIn(src, &size, sizeof(size)) || size < sizeof(std::uint32_t)) {
        return false;
    }
    std::memset(out, 0, sizeof(T));
    return CopyIn(src, out, (std::min)(static_cast<std::size_t>(size), sizeof(T)));
}

std::uint32_t CombatReject(DDCombatOpResult* out, std::uint32_t kind, std::uint32_t code, const char* message = nullptr)
{
    if (out && out->size >= sizeof(DDCombatOpResult)) {
        out->kind = kind;
        out->op = 0;
        out->result = code;
        out->guid = 0;
        out->count = 0;
        out->message = message ? message : combat::Combat::ResultText(code);
    }
    return code;
}

// combat 写操作被布局核对停用时的说明（停用的是这项能力本身，或者它的前提 PvP 判定）。返回 nullptr 表示没有停用
const char* CombatWriteGated(Dep dep)
{
    if (Gated(dep)) {
        return "布局核对停用了这项能力（ADR 0036），详情见 DDCore.log 的「布局核对」";
    }
    if (Gated(Dep::Pvp)) {
        return "布局核对停用了 PvP 判定（ADR 0036），写操作不可用，详情见 DDCore.log 的「布局核对」";
    }
    return nullptr;
}

const char* DD_CALL SvcCombatResultText(uint32_t result)
{
    return combat::Combat::ResultText(result);
}

bool DD_CALL SvcCombatSetOpHandler(DDPluginHandle plugin, DDCombatOpFn fn, void* user)
{
    auto* record = FromHandle(plugin);
    auto& c = C();
    return record && c.combat && c.combat->SetOpHandler(record->owner, fn, user);
}

bool DD_CALL SvcCombatSafePoint()
{
    auto& c = C();
    return c.combat && c.combat->SafePoint();
}

bool DD_CALL SvcCombatReadReady()
{
    auto& c = C();
    return c.combat && c.combat->ReadReady();
}

uint32_t DD_CALL SvcCombatEnumCount(uint32_t table)
{
    return Gated(Dep::CombatEnum) ? 0 : combat::EnumCount(table);
}

const char* DD_CALL SvcCombatEnumName(uint32_t table, int32_t value)
{
    return Gated(Dep::CombatEnum) ? nullptr : combat::EnumName(table, value);
}

int32_t DD_CALL SvcCombatEnumValue(uint32_t table, const char* name)
{
    return name && !Gated(Dep::CombatEnum) ? combat::EnumValue(table, ReadPluginString(name)) : -1;
}

uint32_t DD_CALL SvcCombatSourceFlags(int32_t source)
{
    return Gated(Dep::CombatEnum) ? 0 : combat::SourceFlags(source);
}

bool DD_CALL SvcCombatBuffList(const DDActorRef* actor, uint32_t* guids, uint32_t capacity, uint32_t* count)
{
    auto& c = C();
    DDActorRef ref{};
    return c.combat && !Gated(Dep::CombatBuffRead) && CopyActorRef(actor, &ref) && c.combat->BuffList(ref, guids, capacity, count);
}

bool DD_CALL SvcCombatBuffGet(const DDActorRef* actor, uint32_t guid, DDBuffInfo* out)
{
    auto& c = C();
    DDActorRef ref{};
    return c.combat && !Gated(Dep::CombatBuffRead) && CopyActorRef(actor, &ref) && c.combat->BuffGet(ref, guid, out);
}

bool DD_CALL SvcCombatBuffDefGet(const char* id, DDBuffDef* out)
{
    auto& c = C();
    return c.combat && id && !Gated(Dep::CombatBuffRead) && c.combat->BuffDefGet(ReadPluginString(id), out);
}

uint32_t DD_CALL SvcCombatBuffAdd(DDPluginHandle plugin, const DDActorRef* actor, const char* id, const DDBuffAddOptions* options,
    DDCombatOpResult* out)
{
    auto* record = FromHandle(plugin);
    auto& c = C();
    if (!record || !c.combat) {
        return CombatReject(out, DD_COMBAT_OP_BUFF_ADD, !record ? DD_COMBAT_E_INVALID : DD_COMBAT_E_UNAVAILABLE);
    }
    if (const char* why = CombatWriteGated(Dep::CombatBuffAdd)) {
        return CombatReject(out, DD_COMBAT_OP_BUFF_ADD, DD_COMBAT_E_UNAVAILABLE, why);
    }
    combat::AddRequest request;
    if (!CopyActorRef(actor, &request.actor) || !id || (options && !CopySized(options, &request.options))) {
        return CombatReject(out, DD_COMBAT_OP_BUFF_ADD, DD_COMBAT_E_INVALID);
    }
    request.options.size = sizeof(DDBuffAddOptions);
    request.id = ReadPluginString(id);
    request.tag = request.options.tag ? ReadPluginString(request.options.tag) : std::string();
    request.options.tag = nullptr;
    return c.combat->BuffAdd(record->owner, std::move(request), out);
}

uint32_t DD_CALL SvcCombatBuffRemove(DDPluginHandle plugin, const DDActorRef* actor, const DDBuffRemoveSpec* spec, DDCombatOpResult* out)
{
    auto* record = FromHandle(plugin);
    auto& c = C();
    if (!record || !c.combat) {
        return CombatReject(out, DD_COMBAT_OP_BUFF_REMOVE, !record ? DD_COMBAT_E_INVALID : DD_COMBAT_E_UNAVAILABLE);
    }
    if (const char* why = CombatWriteGated(Dep::CombatBuffRemove)) {
        return CombatReject(out, DD_COMBAT_OP_BUFF_REMOVE, DD_COMBAT_E_UNAVAILABLE, why);
    }
    combat::RemoveRequest request;
    if (!CopyActorRef(actor, &request.actor) || !CopySized(spec, &request.spec)) {
        return CombatReject(out, DD_COMBAT_OP_BUFF_REMOVE, DD_COMBAT_E_INVALID);
    }
    request.text = request.spec.text ? ReadPluginString(request.spec.text) : std::string();
    request.spec.text = nullptr;
    return c.combat->BuffRemove(record->owner, std::move(request), out);
}

uint32_t DD_CALL SvcCombatBuffDefine(DDPluginHandle plugin, const DDBuffDef* def, DDCombatOpResult* out)
{
    auto* record = FromHandle(plugin);
    auto& c = C();
    if (!record || !c.combat) {
        return CombatReject(out, DD_COMBAT_OP_BUFF_DEFINE, !record ? DD_COMBAT_E_INVALID : DD_COMBAT_E_UNAVAILABLE);
    }
    if (const char* why = CombatWriteGated(Dep::CombatBuffDefine)) {
        return CombatReject(out, DD_COMBAT_OP_BUFF_DEFINE, DD_COMBAT_E_UNAVAILABLE, why);
    }
    DDBuffDef copy{};
    if (!CopyIn(def, &copy, sizeof(copy)) || copy.size < sizeof(DDBuffDef)) {
        return CombatReject(out, DD_COMBAT_OP_BUFF_DEFINE, DD_COMBAT_E_INVALID);
    }
    return c.combat->BuffDefine(record->owner, copy, out);
}

bool DD_CALL SvcCombatEffectGet(const char* name, DDEffectInfo* out)
{
    auto& c = C();
    return c.combat && name && !Gated(Dep::CombatEffectGet) && c.combat->EffectGet(ReadPluginString(name), out);
}

uint32_t DD_CALL SvcCombatEffectApply(DDPluginHandle plugin, const char* name, const DDActorRef* performer, const DDActorRef* target,
    DDCombatOpResult* out)
{
    auto* record = FromHandle(plugin);
    auto& c = C();
    if (!record || !c.combat) {
        return CombatReject(out, DD_COMBAT_OP_EFFECT_APPLY, !record ? DD_COMBAT_E_INVALID : DD_COMBAT_E_UNAVAILABLE);
    }
    if (const char* why = CombatWriteGated(Dep::CombatEffectApply)) {
        return CombatReject(out, DD_COMBAT_OP_EFFECT_APPLY, DD_COMBAT_E_UNAVAILABLE, why);
    }
    combat::EffectRequest request;
    if (!name || !CopyActorRef(performer, &request.performer) || (target && !CopyActorRef(target, &request.target))) {
        return CombatReject(out, DD_COMBAT_OP_EFFECT_APPLY, DD_COMBAT_E_INVALID);
    }
    request.hasTarget = target != nullptr;
    request.name = ReadPluginString(name);
    return c.combat->EffectApply(record->owner, std::move(request), out);
}

uint32_t DD_CALL SvcCombatEffectDefine(DDPluginHandle plugin, const char* text, DDCombatOpResult* out)
{
    auto* record = FromHandle(plugin);
    auto& c = C();
    if (!record || !c.combat) {
        return CombatReject(out, DD_COMBAT_OP_EFFECT_DEFINE, !record ? DD_COMBAT_E_INVALID : DD_COMBAT_E_UNAVAILABLE);
    }
    if (const char* why = CombatWriteGated(Dep::CombatEffectDefine)) {
        return CombatReject(out, DD_COMBAT_OP_EFFECT_DEFINE, DD_COMBAT_E_UNAVAILABLE, why);
    }
    if (!text) {
        return CombatReject(out, DD_COMBAT_OP_EFFECT_DEFINE, DD_COMBAT_E_INVALID);
    }
    return c.combat->EffectDefine(record->owner, ReadPluginString(text), out);
}

DDRuleId DD_CALL SvcCombatRuleRegister(DDPluginHandle plugin, const char* name, DDRuleFn fn, void* user)
{
    auto* record = FromHandle(plugin);
    auto& c = C();
    if (record && CombatWriteGated(Dep::CombatRule)) {
        LogWarn("插件 %s 注册规则被拒绝：%s", record->name.c_str(), CombatWriteGated(Dep::CombatRule));
        return 0;
    }
    return record && c.combat && name && fn ? c.combat->RuleRegister(record->owner, ReadPluginString(name), fn, user) : 0;
}

bool DD_CALL SvcCombatRuleUnregister(DDPluginHandle plugin, DDRuleId id)
{
    auto* record = FromHandle(plugin);
    auto& c = C();
    return record && c.combat && c.combat->RuleUnregister(record->owner, id);
}

bool DD_CALL SvcCombatRuleStats(DDRuleStats* out)
{
    auto& c = C();
    return c.combat && c.combat->RuleStats(out);
}

bool DD_CALL SvcCombatSkillFromPointer(const void* performer, const void* skill, DDSkillRef* out)
{
    auto& c = C();
    return c.combat && !Gated(Dep::CombatSkill) && c.combat->SkillFromPointer(performer, skill, out);
}

bool DD_CALL SvcCombatSkillInfo(const DDSkillRef* ref, DDSkillInfo* out)
{
    auto& c = C();
    DDSkillRef copy{};
    return c.combat && !Gated(Dep::CombatSkill) && CopyIn(ref, &copy, sizeof(copy)) && copy.size >= sizeof(DDSkillRef) &&
        copy.actor.size >= sizeof(DDActorRef) && c.combat->SkillInfo(copy, out);
}

const DDCombatService kCombatService = { { sizeof(DDCombatService), DD_SERVICE_COMBAT_VERSION }, &SvcCombatResultText,
    &SvcCombatSetOpHandler, &SvcCombatSafePoint, &SvcCombatReadReady, &SvcCombatEnumCount, &SvcCombatEnumName, &SvcCombatEnumValue, &SvcCombatSourceFlags, &SvcCombatBuffList,
    &SvcCombatBuffGet, &SvcCombatBuffDefGet, &SvcCombatBuffAdd, &SvcCombatBuffRemove, &SvcCombatBuffDefine, &SvcCombatEffectGet,
    &SvcCombatEffectApply, &SvcCombatEffectDefine, &SvcCombatRuleRegister, &SvcCombatRuleUnregister, &SvcCombatRuleStats,
    &SvcCombatSkillFromPointer, &SvcCombatSkillInfo };

// SEH 隔离的回调（combat 模块用）
bool InvokeCombatOp(DDCombatOpFn fn, const DDCombatOpResult* result, void* user, std::uint32_t owner)
{
    struct Call {
        DDCombatOpFn fn;
        const DDCombatOpResult* result;
        void* user;
    } call{ fn, result, user };
    Fault fault;
    const bool ok = GuardedInvoke(
        [](void* raw) {
            auto* c = static_cast<Call*>(raw);
            c->fn(c->result, c->user);
        },
        &call, &fault);
    if (!ok) {
        LogError("插件 %s 的操作回调崩溃：%s", PluginName(owner).c_str(), DescribeFault(fault).c_str());
    }
    return ok;
}

// 规则回调在 buff 遍历里，次数很多：这里不写日志，崩溃由 combat 模块记一次并停用这条规则
bool InvokeRule(DDRuleFn fn, const DDRuleContext* context, void* user, std::uint32_t* result)
{
    __try {
        *result = fn(context, user);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool LoadingNow()
{
    auto& c = C();
    const int last = *c.addr.stateLast;
    const int next = *c.addr.stateNext;
    const auto& s = c.addr.states;
    return last == next && (last == s.loadCampaign || last == s.raidStart || last == s.townVisitStart);
}

void CreateCombat()
{
    auto& c = C();
    combat::CombatDeps deps;
    deps.addr = &c.addr;
    deps.events = c.events.get();
    deps.mainThread = c.mainThread;
    deps.gameRoot = c.utf8GameRoot;
    deps.log = [](int level, const std::string& text) {
        (level >= DD_LOG_WARN ? (level >= DD_LOG_ERROR ? LogError : LogWarn) : LogInfo)("%s", text.c_str());
    };
    deps.pluginName = [](std::uint32_t owner) { return PluginName(owner); };
    deps.actorEnv = [] { return ActorEnvNow(); };
    deps.inFrameBody = [] { return C().inFrameBody; };
    deps.campaignActive = [] { return C().tracker && C().tracker->CampaignActive(); };
    deps.loadingNow = [] { return LoadingNow(); };
    deps.invokeOp = &InvokeCombatOp;
    deps.invokeRule = &InvokeRule;
    // persist 的保存回调期间按事件回调处理写操作（排队），见 dd_api.h 的 persist 一节
    deps.extraDepth = [] { return C().persist && C().persist->InSaveCallback() ? 1 : 0; };
    struct Args {
        combat::CombatDeps* deps;
        std::unique_ptr<combat::Combat>* out;
    } args{ &deps, &c.combat };
    Fault fault;
    if (!GuardedInvoke(
            [](void* raw) {
                auto* a = static_cast<Args*>(raw);
                *a->out = std::make_unique<combat::Combat>(std::move(*a->deps));
            },
            &args, &fault)) {
        LogError("combat 模块初始化崩溃：%s，combat 服务不可用", DescribeFault(fault).c_str());
        c.combat.reset();
    }
}

// persist -------------------------------------------------------------------

const char* DD_CALL SvcPersistStatusText(uint32_t status)
{
    return persist::Persist::StatusText(status);
}

uint32_t DD_CALL SvcPersistDeclare(DDPluginHandle plugin, DDPersistSaveFn onSave, DDPersistVerifyFn onVerify, void* user)
{
    auto* record = FromHandle(plugin);
    auto& c = C();
    if (!record) {
        return DD_PERSIST_E_INVALID;
    }
    return c.persist ? c.persist->Declare(record->owner, onSave, onVerify, user) : DD_PERSIST_E_UNAVAILABLE;
}

bool WriteOut(void* dst, const void* src, std::size_t size)
{
    __try {
        std::memcpy(dst, src, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint32_t DD_CALL SvcPersistLoad(DDPluginHandle plugin, const char* key, DDPersistData* out)
{
    auto* record = FromHandle(plugin);
    auto& c = C();
    if (!record || !key) {
        return DD_PERSIST_E_INVALID;
    }
    if (!c.persist) {
        return DD_PERSIST_E_UNAVAILABLE;
    }
    std::uint32_t size = 0;
    if (!CopyIn(out, &size, sizeof(size)) || size < sizeof(DDPersistData)) {
        return DD_PERSIST_E_INVALID;
    }
    DDPersistData copy{};
    copy.size = sizeof(copy);
    const std::uint32_t result = c.persist->Load(record->owner, ReadPluginString(key), &copy);
    if (result == DD_PERSIST_OK && !WriteOut(out, &copy, sizeof(copy))) {
        return DD_PERSIST_E_INVALID;
    }
    return result;
}

uint32_t DD_CALL SvcPersistSave(DDPluginHandle plugin, const char* key, const void* data, uint32_t size, const char* version)
{
    auto* record = FromHandle(plugin);
    auto& c = C();
    if (!record || !key || (!data && size) || size > DD_PERSIST_MAX_DATA) {
        return DD_PERSIST_E_INVALID;
    }
    if (!c.persist) {
        return DD_PERSIST_E_UNAVAILABLE;
    }
    // 插件的数据先在 SEH 下复制
    std::string bytes(size, '\0');
    if (size && !CopyIn(data, bytes.data(), size)) {
        return DD_PERSIST_E_INVALID;
    }
    return c.persist->Save(record->owner, ReadPluginString(key), std::move(bytes), version ? ReadPluginString(version) : std::string());
}

bool DD_CALL SvcPersistInfo(DDPersistInfo* out)
{
    auto& c = C();
    std::uint32_t size = 0;
    if (!c.persist || !CopyIn(out, &size, sizeof(size)) || size < sizeof(DDPersistInfo)) {
        return false;
    }
    DDPersistInfo copy{};
    copy.size = sizeof(copy);
    return c.persist->Info(&copy) && WriteOut(out, &copy, sizeof(copy));
}

const DDPersistService kPersistService = { { sizeof(DDPersistService), DD_SERVICE_PERSIST_VERSION }, &SvcPersistStatusText,
    &SvcPersistDeclare, &SvcPersistLoad, &SvcPersistSave, &SvcPersistInfo };

bool InvokePersistSave(DDPersistSaveFn fn, const DDPersistSaveInfo* info, void* user, std::uint32_t owner)
{
    struct Call {
        DDPersistSaveFn fn;
        const DDPersistSaveInfo* info;
        void* user;
    } call{ fn, info, user };
    Fault fault;
    const bool ok = GuardedInvoke(
        [](void* raw) {
            auto* c = static_cast<Call*>(raw);
            c->fn(c->info, c->user);
        },
        &call, &fault);
    if (!ok) {
        LogError("插件 %s 的 persist 保存回调崩溃：%s", PluginName(owner).c_str(), DescribeFault(fault).c_str());
    }
    return ok;
}

bool InvokePersistVerify(DDPersistVerifyFn fn, const DDPersistVerify* verify, void* user, std::uint32_t owner)
{
    struct Call {
        DDPersistVerifyFn fn;
        const DDPersistVerify* verify;
        void* user;
    } call{ fn, verify, user };
    Fault fault;
    const bool ok = GuardedInvoke(
        [](void* raw) {
            auto* c = static_cast<Call*>(raw);
            c->fn(c->verify, c->user);
        },
        &call, &fault);
    if (!ok) {
        LogError("插件 %s 的 persist 核对回调崩溃：%s", PluginName(owner).c_str(), DescribeFault(fault).c_str());
    }
    return ok;
}

void CreatePersist()
{
    auto& c = C();
    if (Gated(Dep::Persist)) {
        LogWarn("persist 服务被布局核对停用（%s），persist 服务和 campaign.save 主题不可用", c.addr.gate.Reason(Dep::Persist).c_str());
        return;
    }
    persist::PersistDeps deps;
    deps.addr = &c.addr;
    deps.events = c.events.get();
    deps.hooks = &c.hooks;
    deps.combat = c.combat.get();
    deps.mainThread = c.mainThread;
    deps.gameRoot = c.gameRoot;
    deps.buildLabel = c.buildLabel;
    deps.log = [](int level, const std::string& text) {
        (level >= DD_LOG_WARN ? (level >= DD_LOG_ERROR ? LogError : LogWarn) : LogInfo)("%s", text.c_str());
    };
    deps.pluginName = [](std::uint32_t owner) { return PluginName(owner); };
    deps.ownerOf = [](const std::string& name, bool* found) -> std::uint32_t {
        auto& core = C();
        std::lock_guard lock(core.registryMutex);
        for (const auto& p : core.plugins) {
            if (p->name == name && p->state == PluginState::Loaded) {
                *found = true;
                return p->owner;
            }
        }
        *found = false;
        return 0;
    };
    deps.campaignActive = [] { return C().tracker && C().tracker->CampaignActive(); };
    deps.loadingNow = [] { return LoadingNow(); };
    deps.campaignSerial = [] { return C().tracker ? C().tracker->CampaignSerial() : 0u; };
    deps.actorEnv = [] { return ActorEnvNow(); };
    deps.invokeSave = &InvokePersistSave;
    deps.invokeVerify = &InvokePersistVerify;
    struct Args {
        persist::PersistDeps* deps;
        std::unique_ptr<persist::Persist>* out;
    } args{ &deps, &c.persist };
    Fault fault;
    if (!GuardedInvoke(
            [](void* raw) {
                auto* a = static_cast<Args*>(raw);
                *a->out = std::make_unique<persist::Persist>(std::move(*a->deps));
            },
            &args, &fault)) {
        LogError("persist 模块初始化崩溃：%s，persist 服务不可用", DescribeFault(fault).c_str());
        c.persist.reset();
    }
}

// 进入存档时读一次启用 Mod 列表，复制成自己的字符串
void ReadEnabledModList()
{
    auto& c = C();
    c.enabledMods.clear();
    if (!c.addr.userServices || !c.addr.appliedUgcVector) {
        LogWarn("启用 Mod 列表不可用：特征码 UserServices / AppliedUgcVector 缺失");
        return;
    }
    if (Gated(Dep::GameMods)) {
        LogWarn("启用 Mod 列表不可用：布局核对停用了 game.mods（%s）", c.addr.gate.Reason(Dep::GameMods).c_str());
        return;
    }
    auto result = game::ReadEnabledMods(c.addr.userServices, c.addr.appliedUgcVector, c.utf8GameRoot);
    if (!result.ok) {
        LogWarn("启用 Mod 列表读取失败：%s", result.error.c_str());
        return;
    }
    std::size_t found = 0;
    for (const auto& mod : result.mods) {
        found += mod.found ? 1 : 0;
    }
    LogInfo("启用 Mod 列表 %zu 项（已安装 %zu 个），找到目录 %zu 项", result.mods.size(), result.installedCount, found);
    for (std::size_t i = 0; i < result.mods.size(); ++i) {
        const auto& mod = result.mods[i];
        if (!mod.found) {
            LogInfo("  [%zu] name='%s' source='%s' 没有找到目录%s%s", i, mod.name.c_str(), mod.source.c_str(),
                mod.rawPath.empty() ? "（未安装）" : "，记录的路径 ", mod.rawPath.c_str());
        }
    }
    c.enabledMods = std::move(result.mods);
}

const DDLogService kLogService = { { sizeof(DDLogService), DD_SERVICE_LOG_VERSION }, &SvcLogWrite };

const DDTaskService kTaskService = { { sizeof(DDTaskService), DD_SERVICE_TASK_VERSION }, &SvcTaskPost,
    &SvcTaskPostDelayed, &SvcTaskCancel, &SvcTaskIsMainThread };

const DDLifecycleService kLifecycleService = { { sizeof(DDLifecycleService), DD_SERVICE_LIFECYCLE_VERSION },
    &SvcSubscribe, &SvcUnsubscribe, &SvcCurrentPhase, &SvcCampaignActive };

const DDHookService kHookService = { { sizeof(DDHookService), DD_SERVICE_HOOK_VERSION }, &SvcHookInstall,
    &SvcHookRemove, &SvcHookText, &SvcHookScan };

const DDGameInfoService kGameInfoService = { { sizeof(DDGameInfoService), DD_SERVICE_GAME_INFO_VERSION },
    &SvcCoreVersion, &SvcExeSha1, &SvcBuildLabel, &SvcSvnRevision, &SvcGameRoot, &SvcExeDir, &SvcModsDir, &SvcLogDir,
    &SvcPluginPath, &SvcImageBase, &SvcImageSize, &SvcRunId, &SvcManifestSha256, &SvcLayoutMode };

const DDEventsService kEventsService = { { sizeof(DDEventsService), DD_SERVICE_EVENTS_VERSION }, &SvcEvSubscribe,
    &SvcEvUnsubscribe, &SvcEvTopicCount, &SvcEvTopicAt, &SvcEvTopicInfo, &SvcEvTopicAvailable, &SvcEvFieldAt,
    &SvcEvRegisterTopic, &SvcEvPublish, &SvcEvGetInt, &SvcEvGetFloat, &SvcEvGetBool, &SvcEvGetString, &SvcEvGetPointer,
    &SvcEvSetInt, &SvcEvSetFloat, &SvcEvSetBool, &SvcEvSetString, &SvcEvSetPointer, &SvcEvCancel, &SvcEvFlags,
    &SvcEvTopic, &SvcEvOriginThread, &SvcEvSubscriptionCount };

const void* DD_CALL ServiceQuery(const char* service, uint32_t minVersion)
{
    if (!service) {
        return nullptr;
    }
    const struct {
        const char* name;
        const void* table;
        std::uint32_t version;
    } kServices[] = {
        { DD_SERVICE_LOG, &kLogService, DD_SERVICE_LOG_VERSION },
        { DD_SERVICE_TASK, &kTaskService, DD_SERVICE_TASK_VERSION },
        { DD_SERVICE_LIFECYCLE, &kLifecycleService, DD_SERVICE_LIFECYCLE_VERSION },
        { DD_SERVICE_HOOK, &kHookService, DD_SERVICE_HOOK_VERSION },
        { DD_SERVICE_GAME_INFO, &kGameInfoService, DD_SERVICE_GAME_INFO_VERSION },
        { DD_SERVICE_EVENTS, &kEventsService, DD_SERVICE_EVENTS_VERSION },
        { DD_SERVICE_GAME, &kGameService, DD_SERVICE_GAME_VERSION },
        { DD_SERVICE_COMBAT, &kCombatService, DD_SERVICE_COMBAT_VERSION },
        { DD_SERVICE_PERSIST, &kPersistService, DD_SERVICE_PERSIST_VERSION },
    };
    for (const auto& entry : kServices) {
        if (std::strcmp(entry.name, service) == 0) {
            if (entry.table == &kEventsService && !C().events) {
                return nullptr;  // 事件系统没有初始化成功
            }
            if (entry.table == &kCombatService && !C().combat) {
                return nullptr;  // combat 模块依赖事件系统
            }
            if (entry.table == &kPersistService && !C().persist) {
                return nullptr;
            }
            return minVersion <= entry.version ? entry.table : nullptr;
        }
    }
    return nullptr;  // 未实现的服务
}

// ---- hook 报告 ----

void HookReport(const char* title)
{
    auto& c = C();
    const auto targets = c.hooks.Snapshot();
    LogInfo("======== hook 报告（%s），共 %zu 个目标 ========", title, targets.size());
    int index = 0;
    for (const auto& target : targets) {
        ++index;
        const auto log = target.intact ? &LogInfo : &LogWarn;  // 补丁失效要能用 WARN 搜到
        log("#%d %s %s 偷取 %u 字节，状态 %s", index, target.isInline ? "内联" : "虚表",
            DescribeAddress(target.address).c_str(), target.stealLength,
            target.orphaned ? "已停用（恢复不了原始字节，只保留直通）" : (target.intact ? "正常" : "补丁已被他人覆盖！"));
        for (const auto& node : target.chain) {
            LogInfo("    %s: %s（优先级 %d）", PluginName(node.owner).c_str(), node.name.c_str(), node.priority);
        }
    }
    if (c.events) {
        LogInfo("%s", c.events->HookReportSummary().c_str());
    }
    if (c.combat) {
        LogInfo("%s", c.combat->Summary().c_str());
    }
    if (c.persist) {
        LogInfo("%s", c.persist->Summary().c_str());
    }
    LogInfo("======== 报告结束 ========");
}

// ---- 每帧逻辑 ----

void OnFrameBody()
{
    auto& c = C();
    ++c.frame;

    GameSample sample;
    sample.campaign = c.addr.campaignCurrent ? *c.addr.campaignCurrent : nullptr;
    sample.nextState = *c.addr.stateNext;
    sample.lastState = *c.addr.stateLast;
    const std::uint32_t raidBefore = c.tracker->RaidSerial();
    const PhaseEvents events = c.tracker->Step(sample);
    const std::uint32_t serial = c.tracker->CampaignSerial();
    if (c.tracker->RaidSerial() != raidBefore) {
        LogInfo("进入 as_raid_start（新建 Raid），探索序号 %u，帧 %llu", c.tracker->RaidSerial(),
            static_cast<unsigned long long>(c.frame));
    }
    ObserveBattle("每帧取样时");

    if (events.assetsReady) {
        LogInfo("阶段 AssetsReady，帧 %llu，线程 %lu", static_cast<unsigned long long>(c.frame), GetCurrentThreadId());
        c.assetsFired = true;
        c.lifecycle->Fire(DD_PHASE_ASSETS_READY, c.frame, serial);
        if (c.events) {
            c.events->LogOrderSummary("AssetsReady");
        }
        // 再核对一次补丁是否还在。旧式 DLL 这时不一定加载完，所以 CampaignLoad 还会报告
        HookReport("AssetsReady");
    }
    if (events.campaignUnload) {
        LogInfo("阶段 CampaignUnload，帧 %llu，存档序号 %u，线程 %lu%s",
            static_cast<unsigned long long>(c.frame), serial, GetCurrentThreadId(),
            events.unloadAfterDestroy ? "（销毁之后才发现，异常路径）" : "");
        // 最后一组存档还没派发 campaign.save 的先派发（Campaign 还在时）
        if (c.persist) {
            c.persist->BeforeCampaignUnload(!events.unloadAfterDestroy);
        }
        c.lifecycle->SetCampaignActive(false);
        c.lifecycle->Fire(DD_PHASE_CAMPAIGN_UNLOAD, c.frame, serial);
        if (c.events) {
            c.events->OnCampaignUnload(serial);
        }
        if (c.combat) {
            c.combat->OnCampaignUnload();
        }
        if (c.persist) {
            c.persist->OnCampaignUnload();  // 等后台写完
        }
        c.enabledMods.clear();
    }
    if (events.campaignLoad) {
        void* buff = c.addr.buffLibrary ? *c.addr.buffLibrary : nullptr;
        LogInfo("阶段 CampaignLoad，帧 %llu，存档序号 %u，线程 %lu，Campaign=%p，Buff::Library=%p，状态 last=%d next=%d%s",
            static_cast<unsigned long long>(c.frame), serial, GetCurrentThreadId(), sample.campaign, buff,
            sample.lastState, sample.nextState, events.loadWasFallback ? "（兜底路径）" : "");
        ReadEnabledModList();
        {
            const std::uint32_t kinds = game::ActorKinds(ActorEnvNow());
            LogInfo("actor 句柄：英雄%s，怪物%s，最大生命%s；探索序号 %u，战斗序号 %u", (kinds & (1u << DD_ACTOR_HERO)) ? "可用" : "不可用",
                (kinds & (1u << DD_ACTOR_MONSTER)) ? "可用" : "不可用", c.addr.actorMaxStat ? "可用" : "不可用（特征码 ActorMaxStat 缺失）",
                c.tracker->RaidSerial(), c.tracker->BattleSerial());
        }
        c.lifecycle->SetCampaignActive(true);
        if (c.combat) {
            c.combat->OnCampaignLoad();
        }
        // 读档的一致性依据（名册在这之前已经读完），恢复 DDCore 的标签（英雄）；插件在 CAMPAIGN_LOAD 回调里 load
        if (c.persist) {
            c.persist->OnCampaignLoad();
        }
        c.lifecycle->Fire(DD_PHASE_CAMPAIGN_LOAD, c.frame, serial);
        if (c.events) {
            c.events->OnCampaignLoad(serial);
        }
        HookReport("CampaignLoad");
    }

    // 上一帧写完的一组存档：在任务、延迟事件、定时器之前派发 campaign.save，快照和刚写的存档对应（P4-0B 0B-13）
    if (c.persist) {
        c.persist->OnFrameBoundary();
    }
    c.lifecycle->ProcessLate(c.frame, serial);
    c.tasks.Drain(NowMs(), &InvokeTask);
    if (c.events) {
        c.events->FrameBoundary(sample, c.frame, serial, c.assetsFired);
    }
    // 上一帧事件回调里排队的写操作（hook 已经同步、延迟事件已经派发，这里是安全点）
    if (c.combat) {
        c.combat->OnFrameBoundary();
    }

    if (c.assetsFired) {
        c.lifecycle->Fire(DD_PHASE_TICK, c.frame, serial);
    }
}

// 每帧 hook 的原型和 layout.inc 的 ProtoUpdateStateInternal 绑定（U1 修复 FA）
void __fastcall UpdateStateDetour(void* app);
static_assert(game::layout::kArgs<decltype(&UpdateStateDetour)> == game::layout::kProtoUpdateStateInternal,
    "每帧 hook 的原型和 layout.inc 的 ProtoUpdateStateInternal 不一致");

void __fastcall UpdateStateDetour(void* app)
{
    auto& c = C();
    if (c.running) {
        Fault fault;
        c.inFrameBody = true;
        const bool ok = GuardedInvoke([](void*) { OnFrameBody(); }, nullptr, &fault);
        c.inFrameBody = false;
        if (!ok) {
            static bool logged = false;  // 每帧崩溃时只记一次，避免刷屏
            if (!logged) {
                logged = true;
                LogError("每帧逻辑崩溃：%s", DescribeFault(fault).c_str());
            }
        }
    }
    c.origUpdateState(app);
    // 候选版本的核对记录（U1 修复 FE）：每帧 hook 按 1 个参数转发了 600 次，游戏照常推进（同一个 App、状态在状态名表范围内）
    if (cand::Active()) {
        static void* firstApp = app;
        static std::uint64_t calls = 0;
        if (++calls == 600) {
            const int last = *c.addr.stateLast;
            const int next = *c.addr.stateNext;
            const int names = static_cast<int>(c.addr.stateNames.size());
            const bool ok = app == firstApp && last >= 0 && last < names && next >= 0 && next < names;
            char text[200];
            std::snprintf(text, sizeof(text), "转发 1 个参数调用了 600 次：rcx 一直是同一个 App（%s），last=%d、next=%d，状态名表 %d 项",
                app == firstApp ? "是" : "否", last, next, names);
            cand::Record("ProtoUpdateStateInternal", "frame_hook_forwards", text, ok);
        }
    }
}

// ---- 插件加载和回滚 ----

void Rollback(PluginRecord& record)
{
    auto& c = C();
    const auto lifecycleRemoved = c.lifecycle ? c.lifecycle->RemoveOwner(record.owner) : 0;
    const auto tasksRemoved = c.tasks.RemoveOwner(record.owner);
    std::vector<std::string> details;
    const auto eventsRemoved = c.events ? c.events->hub().RemoveOwner(record.owner) : 0;
    if (c.combat) {
        c.combat->OnPluginRollback(record.owner);
    }
    if (c.persist) {
        c.persist->OnPluginRollback(record.owner);
    }
    const auto hooksRemoved = c.hooks.RemoveOwner(record.owner, &details);
    LogInfo("回滚插件 %s：移除回调 %zu 个、任务 %zu 个、事件订阅 %zu 个、hook %zu 个", record.name.c_str(), lifecycleRemoved,
        tasksRemoved, eventsRemoved, hooksRemoved);
    for (const auto& detail : details) {
        LogInfo("  %s", detail.c_str());
    }
}

bool LoadOnePlugin(PluginRecord& record)
{
    auto& c = C();
    record.api.size = sizeof(DDApi);
    record.api.abi_version = DD_ABI_VERSION;
    record.api.query = &ServiceQuery;
    record.api.plugin = reinterpret_cast<DDPluginHandle>(&record);

    record.state = PluginState::Loading;
    bool result = false;
    Fault fault;
    if (!GuardedLoad(record.loadProc, &record.api, &result, &fault)) {
        record.state = PluginState::Crashed;
        LogError("插件 %s 的 DDPlugin_Load 崩溃：%s。回滚并隔离，模块保持映射但不再调用", record.name.c_str(),
            DescribeFault(fault).c_str());
        record.log.Write(DD_LOG_ERROR, "DDPlugin_Load 崩溃，已被隔离");
        Rollback(record);
        return false;
    }
    if (!result) {
        record.state = PluginState::Failed;
        LogWarn("插件 %s 的 DDPlugin_Load 返回失败，回滚已注册的回调和 hook", record.name.c_str());
        record.log.Write(DD_LOG_WARN, "DDPlugin_Load 返回 false，已回滚");
        Rollback(record);
        return false;
    }
    record.state = PluginState::Loaded;
    LogInfo("插件 %s 加载成功（版本 %u.%u.%u）", record.name.c_str(), record.version >> 24,
        (record.version >> 12) & 0xFFF, record.version & 0xFFF);
    return true;
}

void LoadPlugins(const std::vector<PluginCandidate>& candidates)
{
    auto& c = C();
    std::vector<PluginRecord*> queried;

    for (const auto& candidate : candidates) {
        const std::string utf8Path = ToUtf8(candidate.path);
        LogInfo("加载插件 %s", utf8Path.c_str());

        // LOAD_WITH_ALTERED_SEARCH_PATH 让插件的依赖从它自己的目录解析，不碰全局的 SetDllDirectory，
        // 旧式加载线程可能正在用 SetDllDirectory。LoadLibrary 放在 SEH 里，防止插件的 DllMain 崩溃
        struct LoadCall {
            const wchar_t* path;
            HMODULE module;
            DWORD error;
        } loadCall{ candidate.path.c_str(), nullptr, 0 };
        Fault loadFault;
        const bool loadOk = GuardedInvoke(
            [](void* raw) {
                auto* c = static_cast<LoadCall*>(raw);
                c->module = LoadLibraryExW(c->path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
                if (!c->module) {
                    c->error = GetLastError();
                }
            },
            &loadCall, &loadFault);
        if (!loadOk) {
            LogError("加载插件 %s 时 DllMain 崩溃：%s", utf8Path.c_str(), DescribeFault(loadFault).c_str());
            continue;
        }
        HMODULE module = loadCall.module;
        if (!module) {
            LogError("插件加载失败（LoadLibrary 错误码 %lu）：%s", loadCall.error, utf8Path.c_str());
            continue;
        }

        FARPROC queryProc = GetProcAddress(module, "DDPlugin_Query");
        FARPROC loadProc = GetProcAddress(module, "DDPlugin_Load");
        if (!queryProc || !loadProc) {
            LogError("插件缺少必要导出（Query/Load）：%s", utf8Path.c_str());
            FreeLibrary(module);
            continue;
        }

        // 多留空间，容纳未来版本插件结构里追加的字段
        alignas(DDPluginInfo) char buffer[512] = {};
        auto* info = reinterpret_cast<DDPluginInfo*>(buffer);
        info->size = sizeof(DDPluginInfo);

        bool queryResult = false;
        Fault fault;
        if (!GuardedQuery(queryProc, info, &queryResult, &fault)) {
            LogError("插件 %s 的 DDPlugin_Query 崩溃：%s。已跳过", utf8Path.c_str(), DescribeFault(fault).c_str());
            continue;  // 不 FreeLibrary：崩溃后插件状态未知
        }
        if (!queryResult) {
            LogError("插件 %s 的 DDPlugin_Query 返回失败，已跳过", utf8Path.c_str());
            FreeLibrary(module);
            continue;
        }

        // 校验和复制都在 SEH 里：Query 写进来的指针可能是坏的
        struct ValidateCall {
            DDPluginInfo* info;
            std::string reason;
            std::string name;
            std::vector<PluginDep> deps;
            bool ok;
        } validateCall{ info, {}, {}, {}, false };
        Fault validateFault;
        const bool validateOk = GuardedInvoke(
            [](void* raw) {
                auto* c = static_cast<ValidateCall*>(raw);
                if (!ValidatePluginInfo(*c->info, DD_ABI_VERSION, &c->reason)) {
                    return;
                }
                c->name = c->info->name;
                for (std::uint32_t i = 0; i < c->info->dep_count; ++i) {
                    c->deps.push_back({ c->info->deps[i].name, c->info->deps[i].min_version });
                }
                c->ok = true;
            },
            &validateCall, &validateFault);
        if (!validateOk) {
            LogError("拒绝加载 %s：DDPlugin_Query 写入的结构无效（%s）", utf8Path.c_str(), DescribeFault(validateFault).c_str());
            continue;
        }
        if (!validateCall.ok) {
            LogError("拒绝加载 %s：%s", utf8Path.c_str(), validateCall.reason.c_str());
            FreeLibrary(module);
            continue;
        }

        const std::string name = validateCall.name;
        bool duplicate = false;
        {
            std::lock_guard lock(c.registryMutex);
            for (const auto& existing : c.plugins) {
                if (existing->name == name && existing->state != PluginState::Failed &&
                    existing->state != PluginState::Crashed) {
                    duplicate = true;
                    break;
                }
            }
        }
        if (duplicate) {
            LogError("拒绝加载 %s：插件名 %s 已被其他 DLL 使用", utf8Path.c_str(), name.c_str());
            FreeLibrary(module);
            continue;
        }

        auto record = std::make_unique<PluginRecord>();
        record->owner = c.nextOwner++;
        record->path = candidate.path;
        record->utf8Path = utf8Path;
        record->name = name;
        record->version = info->version;
        record->abi = info->abi_version;
        record->module = module;
        record->loadProc = loadProc;
        record->deps = std::move(validateCall.deps);
        record->log.Open(c.logDir + L"\\" + ToWide(name) + L".log");
        record->log.SetSource(name);
        record->log.Write(DD_LOG_INFO, "日志开始，DDCore " + std::string(kCoreVersion) + "，运行标识 " + c.runId + "，插件路径 " + utf8Path);

        auto* raw = record.get();
        {
            std::lock_guard lock(c.registryMutex);
            c.plugins.push_back(std::move(record));
        }
        queried.push_back(raw);
    }

    // 依赖排序
    std::vector<PluginNode> nodes;
    for (const auto* record : queried) {
        nodes.push_back({ record->name, record->version, record->deps });
    }
    const DepResult deps = ResolveDependencies(nodes);
    for (const auto& rejected : deps.rejected) {
        auto* record = queried[rejected.index];
        record->state = PluginState::Failed;
        LogError("拒绝加载插件 %s：%s", record->name.c_str(), rejected.reason.c_str());
        record->log.Write(DD_LOG_ERROR, "加载被拒绝：" + rejected.reason);
    }

    std::string orderText;
    for (std::size_t index : deps.order) {
        orderText += queried[index]->name + " ";
    }
    LogInfo("加载顺序：%s", orderText.empty() ? "（无）" : orderText.c_str());

    for (std::size_t index : deps.order) {
        auto* record = queried[index];
        // 依赖在本轮可能已经失败（Load 崩溃或返回 false）
        std::string failedDep;
        for (const auto& dep : record->deps) {
            bool ok = false;
            for (const auto* other : queried) {
                if (other->name == dep.name && other->state == PluginState::Loaded) {
                    ok = true;
                    break;
                }
            }
            if (!ok) {
                failedDep = dep.name;
                break;
            }
        }
        if (!failedDep.empty()) {
            record->state = PluginState::Failed;
            LogError("拒绝加载插件 %s：依赖 %s 没有加载成功", record->name.c_str(), failedDep.c_str());
            record->log.Write(DD_LOG_ERROR, "依赖 " + failedDep + " 加载失败");
            continue;
        }
        LoadOnePlugin(*record);
    }
}

// 布局清单的运行时核对（U1b，ADR 0036）：Resolve 已经求值了 layout.inc 的全部运行时依据，这里按版本是否已知生成停用开关、
// 写日志。返回 false 表示必需项不成立（依赖表里有 core），DDCore 整体停用（ADR 0006）
bool ApplyLayoutCheck(const game::ResolveReport& report, bool knownBuild)
{
    namespace check = game::check;
    auto& c = C();
    std::vector<check::PolicyLine> lines;
    c.addr.gate = check::BuildGate(report.check, report.sigs, knownBuild, &lines, c.candidate);

    const auto& evidence = check::Evidence();
    // 起点是 DDCore 不扫描的 LOADER 特征码的依据（主菜单版本号，加载器自己求值；U1 第四轮修复 FG）：没法求值是常态，不算、不记警告
    const auto onLoaderSig = [&](std::size_t i) {
        const int si = check::FindSig(evidence[i].sig);
        return si >= 0 && static_cast<std::size_t>(si) < report.sigs.size() && !report.sigs[static_cast<std::size_t>(si)].scanned &&
            report.check.evidence[i].status == check::EvStatus::Blocked;
    };
    std::size_t evOk = 0, evFail = 0, evBlocked = 0, evLoader = 0;
    for (std::size_t i = 0; i < report.check.evidence.size() && i < evidence.size(); ++i) {
        const auto& r = report.check.evidence[i];
        if (onLoaderSig(i)) {
            ++evLoader;
            continue;
        }
        (r.status == check::EvStatus::Ok ? evOk : (r.status == check::EvStatus::Fail ? evFail : evBlocked)) += 1;
    }
    std::size_t counts[5] = {};
    for (const auto state : report.check.items) {
        counts[static_cast<std::size_t>(state)] += 1;
    }
    // 组规则（U1 修复 FD）：不成立的组各有一行错误（BuildGate 的说明），这里只记个数
    const std::size_t groupsFailed = static_cast<std::size_t>(
        std::count_if(report.check.groups.begin(), report.check.groups.end(), [](const check::GroupResult& g) { return !g.ok; }));
    // 函数表在解析特征码之前建（HOOK 的入口检查要用），耗时算在扫描里
    LogInfo("布局核对：特征码 %zu 条扫描 %.1f ms（含函数表 %.1f ms）；运行时依据 %zu 条（成立 %zu、不成立 %zu、没法求值 %zu、加载器自己求值 %zu），求值 %.1f ms；"
            "清单项 %zu 个（运行时核对通过 %zu、不成立 %zu、没法求值 %zu、只能离线核对 %zu、没有静态依据 %zu）；组 %zu 个（不成立 %zu），%s",
        report.sigs.size(), report.resolveMicros / 1000.0, report.check.tableMicros / 1000.0, evidence.size(), evOk, evFail, evBlocked,
        evLoader, report.check.micros / 1000.0, report.check.items.size(), counts[static_cast<std::size_t>(check::ItemState::Ok)],
        counts[static_cast<std::size_t>(check::ItemState::Fail)], counts[static_cast<std::size_t>(check::ItemState::Blocked)],
        counts[static_cast<std::size_t>(check::ItemState::Offline)], counts[static_cast<std::size_t>(check::ItemState::Unverified)],
        report.check.groups.size(), groupsFailed, c.candidate ? "候选版本（按已知版本处理，仅限测试目录）" : (knownBuild ? "已知版本" : "未知版本"));
    for (std::size_t i = 0; i < evidence.size(); ++i) {
        const auto& r = report.check.evidence[i];
        if (r.status == check::EvStatus::Ok || onLoaderSig(i)) {
            continue;
        }
        (r.status == check::EvStatus::Fail ? LogError : LogWarn)("布局核对：%s 的依据 %u（%s）%s：%s", evidence[i].item,
            evidence[i].index, check::Describe(evidence[i]).c_str(), r.status == check::EvStatus::Fail ? "不成立" : "没法求值",
            r.detail.c_str());
    }
    for (const auto& line : lines) {
        (line.level >= 2 ? LogError : (line.level == 1 ? LogWarn : LogInfo))("布局核对：%s", line.text.c_str());
    }
    if (!c.addr.gate.Any()) {
        LogInfo("布局核对：全部通过，没有停用任何能力");
        return true;
    }
    std::string words;
    for (std::size_t i = 0; i < static_cast<std::size_t>(check::Dep::Count); ++i) {
        if (c.addr.gate.Off(static_cast<check::Dep>(i))) {
            words += std::string(words.empty() ? "" : " ") + check::InfoOf(static_cast<check::Dep>(i)).word;
        }
    }
    // 主题规则：依据不成立的整条停用（全部列出），不能核对的只停「写」的主题（可写、可取消、背后装 hook 或改虚表槽；
    // 只记条数，实际停用的主题由 ApplyTopicGate 逐个记）
    std::string topics;
    std::size_t writeOnly = 0;
    for (const auto& rule : c.addr.gate.TopicRules()) {
        if (rule.writeOnly) {
            ++writeOnly;
        } else {
            topics += std::string(topics.empty() ? "" : " ") + rule.pattern;
        }
    }
    LogWarn("布局核对：停用的能力 [%s]；整条停用的主题 [%s]；只停写主题的规则 %zu 条", words.c_str(), topics.c_str(), writeOnly);
    if (c.addr.gate.Off(check::Dep::Core)) {
        LogError("布局核对：必需项不成立（%s）", c.addr.gate.Reason(check::Dep::Core).c_str());
        return false;
    }
    return true;
}

// 布局核对按主题停用（topic:<主题>）：事件系统、combat、persist 的主题都注册完之后调用一次。插件自定义的主题不受影响
void ApplyTopicGate()
{
    auto& c = C();
    if (!c.events || c.addr.gate.TopicRules().empty()) {
        return;
    }
    auto& hub = c.events->hub();
    std::size_t gated = 0;
    for (auto* topic : hub.Topics()) {
        if (topic->kind == events::TopicKind::Custom) {
            continue;
        }
        std::string reason;
        // 「写」的主题：可写、可取消，或者背后装内联 hook、改虚表槽（ADR 0036，U1 修复 FA；归类见 events::GatedAsWrite）
        if (c.addr.gate.TopicOff(topic->name, events::GatedAsWrite(*topic), &reason)) {
            hub.Gate(topic, reason);
            ++gated;
            LogWarn("布局核对：主题 %s 停用（%s）", topic->name.c_str(), reason.c_str());
        }
    }
    LogInfo("布局核对：按主题停用 %zu 个", gated);
}

// ---- 候选版本（U1 修复 FE，审核 C 的阻断 1；ADR 0036「候选版本」）----

bool EnvFlagSet(const wchar_t* name)
{
    wchar_t flag[8] = {};
    return GetEnvironmentVariableW(name, flag, 8) == 1 && flag[0] == L'1';
}

// exe 文件的实际路径（解开联接、符号链接）。取不到时为空
std::wstring FinalPathOf(const std::wstring& path)
{
    const HANDLE file = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return {};
    }
    std::wstring out(1024, L'\0');
    const DWORD n = GetFinalPathNameByHandleW(file, out.data(), static_cast<DWORD>(out.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    CloseHandle(file);
    if (n == 0 || n >= out.size()) {
        return {};
    }
    out.resize(n);
    return out;
}

// 记录写在哪里：DDCore.log，INFO 级别（行首是时间和级别，tools/ddupdate/records.py 按标签找）
void CandidateSink(const std::string& line)
{
    LogInfo("%s", line.c_str());
}

// 记录时在哪里：主菜单、城镇、地牢、战斗。读游戏的全局（SEH 保护），读不出来时写空
const char* CandidateScene()
{
    auto& c = C();
    __try {
        if (!c.addr.campaignCurrent || !*c.addr.campaignCurrent) {
            return "menu";
        }
        if (!c.addr.raidCurrent || !*c.addr.raidCurrent) {
            return "town";
        }
        const auto* raid = static_cast<const std::uint8_t*>(*c.addr.raidCurrent);
        const std::int32_t state = *reinterpret_cast<const std::int32_t*>(raid + game::layout::kRaidBattle + game::layout::kBattleState);
        return state != 0 ? "battle" : "dungeon";
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return "";
    }
}

// 启动时判定候选开关（在任何别的事之前，横幅要在日志开头）。只在设了 DD_LAYOUT_CANDIDATE 时算 SHA1
void CandidateBoot()
{
    auto& c = C();
    wchar_t value[64] = {};
    const DWORD length = GetEnvironmentVariableW(L"DD_LAYOUT_CANDIDATE", value, 64);
    if (length == 0) {
        return;
    }
    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(c.exe, exePath, MAX_PATH);
    c.exeSha1 = FileSha1(exePath);
    game::CandidateInput in;
    in.envSet = true;
    in.envValue = length < 64 ? ToUtf8(value) : std::string("（太长）");
    in.exeSha1 = c.exeSha1;
    in.exePath = exePath;
    in.finalExePath = FinalPathOf(exePath);
    in.knownLabel = game::BuildLabel(c.exeSha1);
    in.candidateLabel = game::CandidateLabel(c.exeSha1);
    in.assumeUnknown = EnvFlagSet(L"DD_LAYOUT_ASSUME_UNKNOWN");
    const auto decision = game::DecideCandidate(in);
    if (!decision.active) {
        for (const auto& why : decision.ignored) {
            LogWarn("候选开关 DD_LAYOUT_CANDIDATE 被忽略：%s", why.c_str());
        }
        return;
    }
    c.candidate = true;
    c.candidateLabel = decision.label;
    LogWarn("==================== 候选版本 %s，仅限测试目录 ====================", decision.label.c_str());
    LogWarn("候选版本：exe SHA1 %s，记录 %s；布局核对按已知版本处理（不因「未知版本上不能核对」停用），没有静态依据的项写结构化核对记录"
            "（%s）", c.exeSha1.c_str(), decision.record.c_str(), cand::kTag);
    LogWarn("候选版本：exe %s（实际路径 %s），清单哈希 %s", ToUtf8(in.exePath).c_str(), ToUtf8(in.finalExePath).c_str(), DD_MANIFEST_SHA256);
    cand::Configure(cand::Identity{ c.runId, c.exeSha1, DD_MANIFEST_SHA256, decision.label }, &CandidateSink, &CandidateScene);
}

bool InstallFrameHook()
{
    auto& c = C();
    std::vector<std::uint8_t> expected;
    if (!game::HookEntryBytes("UpdateStateInternal", expected)) {
        LogError("每帧 hook 的入口字节无法从特征码得出");
        return false;
    }
    hook::InlineRequest request{};
    request.name = "per_frame(UpdateStateInternal)";
    request.target = c.addr.updateState;
    request.expected = expected.data();
    request.expectedLength = static_cast<std::uint32_t>(expected.size());
    request.priority = -1000;  // 排在最前，保证在别的插件之前看到状态
    request.detour = reinterpret_cast<void*>(&UpdateStateDetour);
    request.original = reinterpret_cast<void**>(&c.origUpdateState);
    auto result = c.hooks.InstallInline(hook::kCoreOwner, request);
    if (result.result != hook::Result::Ok) {
        LogError("每帧 hook 安装失败：%s（%s）", hook::ResultText(result.result), result.detail.c_str());
        return false;
    }
    c.frameHookHandle = result.handle;
    LogInfo("每帧 hook 已安装：UpdateStateInternal=%p", c.addr.updateState);
    return true;
}

}  // namespace

int CoreBoot(const dd::common::CoreBootInfo* info)
{
    auto& c = C();
    // 至少要覆盖当前用到的字段。开发期不保证新旧版本搭配（ADR 0018）
    constexpr std::uint32_t kBootInfoV1Size = offsetof(dd::common::CoreBootInfo, createAppSystems) + sizeof(void*);
    if (!info || info->size < kBootInfoV1Size || info->version != dd::common::kCoreBootVersion) {
        OutputDebugStringA("[DDCore] 启动信息版本不匹配，DDCore 停用\n");
        return dd::common::kCoreBootDisabled;
    }
    c.mainThread = GetCurrentThreadId();
    c.exe = GetModuleHandleW(nullptr);
    {
        SYSTEMTIME now{};
        GetLocalTime(&now);
        char id[48];
        std::snprintf(id, sizeof(id), "%04u%02u%02u-%02u%02u%02u-%lu", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute,
            now.wSecond, GetCurrentProcessId());
        c.runId = id;
    }
    c.gameRoot = info->gameRoot ? info->gameRoot : L"";
    c.binDir = info->binDir ? info->binDir : L"";
    c.logDir = c.gameRoot + L"\\DDModLoader\\log";
    c.utf8GameRoot = ToUtf8(c.gameRoot);
    c.utf8BinDir = ToUtf8(c.binDir);
    c.utf8ModsDir = c.utf8GameRoot + "\\mods";
    c.utf8LogDir = ToUtf8(c.logDir);
    CreateDirectoryW((c.gameRoot + L"\\DDModLoader").c_str(), nullptr);
    CreateDirectoryW(c.logDir.c_str(), nullptr);
    CoreLogInit(c.logDir);

    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(c.exe);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(reinterpret_cast<const std::uint8_t*>(c.exe) + dos->e_lfanew);
    c.imageSize = nt->OptionalHeader.SizeOfImage;

    {
        FILE* revision = nullptr;
        if (_wfopen_s(&revision, (c.gameRoot + L"\\svn_revision.txt").c_str(), L"rb") == 0 && revision) {
            unsigned char buffer[64] = {};
            const size_t got = fread(buffer, 1, sizeof(buffer), revision);
            fclose(revision);
            // 文件内容是 16 字节的二进制，不是文本，转成十六进制
            char hex[3];
            for (size_t i = 0; i < got; ++i) {
                std::snprintf(hex, sizeof(hex), "%02x", buffer[i]);
                c.svnRevision += hex;
            }
        }
    }

    LogInfo("DDCore %s 启动，运行标识 %s，主线程 %lu，游戏根目录 %s", kCoreVersion, c.runId.c_str(), c.mainThread, c.utf8GameRoot.c_str());
    CandidateBoot();

    DiscoveryResult found = DiscoverPlugins(c.gameRoot);
    for (const auto& note : found.notes) {
        LogInfo("%s", ToUtf8(note).c_str());
    }
    if (found.candidates.empty()) {
        LogInfo("未发现新协议插件，DDCore 保持休眠，未安装任何 hook");
        return dd::common::kCoreBootDormant;
    }

    if (c.exeSha1.empty()) {  // 设了候选开关时 CandidateBoot 已经算过
        wchar_t exePath[MAX_PATH] = {};
        GetModuleFileNameW(c.exe, exePath, MAX_PATH);
        c.exeSha1 = FileSha1(exePath);
    }

    game::ResolveReport report;
    if (!game::Resolve(c.exe, c.addr, report)) {
        for (const auto& missing : report.missing) {
            LogError("缺少特征码：%s", missing.c_str());
        }
        for (const auto& error : report.layoutErrors) {
            LogError("布局校验失败：%s", error.c_str());
        }
        LogError("DDCore 已整体停用（exe SHA1 %s），下列新协议插件不会加载：", c.exeSha1.c_str());
        for (const auto& candidate : found.candidates) {
            LogError("  %s", ToUtf8(candidate.path).c_str());
        }
        return dd::common::kCoreBootDisabled;
    }
    for (const auto& note : report.notes) {
        LogWarn("%s", note.c_str());
    }

    const char* label = game::BuildLabel(c.exeSha1);
    if (label) {
        c.buildLabel = label;
    } else if (c.candidate) {
        c.buildLabel = "unknown";
        LogWarn("未知的 Darkest.exe 版本（SHA1 %s），按候选版本 %s 运行（见日志开头）", c.exeSha1.c_str(), c.candidateLabel.c_str());
    } else {
        c.buildLabel = "unknown";
        LogWarn("未知的 Darkest.exe 版本（SHA1 %s），特征码全部命中；按 ADR 0036 停用依赖不能运行时核对的布局项的写能力", c.exeSha1.c_str());
    }
    LogInfo("Darkest.exe %s，SHA1 %s，svn_revision=%s", c.buildLabel.c_str(), c.exeSha1.c_str(), c.svnRevision.c_str());

    // 测试用：环境变量 DD_LAYOUT_ASSUME_UNKNOWN=1 时布局核对按未知版本处理（只会更严，用来在已知版本上验证未知版本的停用路径）。
    // 候选版本（CandidateBoot 判定生效）按已知版本处理（ADR 0036「候选版本」），ASSUME_UNKNOWN 加候选开关就是在已知版本上模拟候选运行
    bool knownForLayout = label != nullptr;
    if (knownForLayout && EnvFlagSet(L"DD_LAYOUT_ASSUME_UNKNOWN")) {
        knownForLayout = false;
        LogWarn("环境变量 DD_LAYOUT_ASSUME_UNKNOWN=1：布局核对按未知版本处理（只用于测试）");
    }
    if (c.candidate) {
        knownForLayout = true;
        LogWarn("候选版本 %s：布局核对按已知版本处理（候选模式）", c.candidateLabel.c_str());
    }
    c.layoutMode = c.candidate ? "candidate" : (knownForLayout ? "known" : "unknown");
    if (!ApplyLayoutCheck(report, knownForLayout)) {
        LogError("DDCore 已整体停用（exe SHA1 %s），下列新协议插件不会加载：", c.exeSha1.c_str());
        for (const auto& candidate : found.candidates) {
            LogError("  %s", ToUtf8(candidate.path).c_str());
        }
        return dd::common::kCoreBootDisabled;
    }

    c.tracker = std::make_unique<PhaseTracker>(c.addr.states);
    c.lifecycle = std::make_unique<Lifecycle>(&InvokeLifecycleCallback);

    if (c.addr.eventManager && c.addr.eventTypeCount && c.addr.eventClassNames && c.addr.listenerAdd) {
        events::SystemDeps deps;
        deps.addr = &c.addr;
        deps.hooks = &c.hooks;
        deps.mainThread = c.mainThread;
        deps.exe = c.exe;
        deps.invoke = &InvokeEventCallback;
        deps.log = [](int level, const std::string& text) {
            (level >= DD_LOG_WARN ? (level >= DD_LOG_ERROR ? LogError : LogWarn) : LogInfo)("%s", text.c_str());
        };
        Fault fault;
        struct InitArgs {
            events::SystemDeps* deps;
            std::unique_ptr<events::System>* out;
        } args{ &deps, &c.events };
        if (!GuardedInvoke(
                [](void* raw) {
                    auto* a = static_cast<InitArgs*>(raw);
                    *a->out = std::make_unique<events::System>(std::move(*a->deps));
                },
                &args, &fault)) {
            LogError("事件系统初始化崩溃：%s，events 服务不可用", DescribeFault(fault).c_str());
            c.events.reset();
        }
        if (c.events) {
            c.events->hub().SetEndInvoke(&InvokeEventEnd);
            // combat 的主题和 hook 挂在事件系统上，要在插件 Load（可能订阅 buff.*）之前创建
            CreateCombat();
        }
    }
    // persist 不依赖事件系统（没有时 campaign.save 主题不可用、标签不保存），要在插件 Load（declare）之前创建
    CreatePersist();
    // 全部主题注册完之后按布局核对停用（插件 Load 里订阅之前）
    ApplyTopicGate();

    if (!InstallFrameHook()) {
        LogError("每帧 hook 不可用，DDCore 已整体停用");
        return dd::common::kCoreBootDisabled;
    }

    LoadPlugins(found.candidates);

    std::size_t loaded = 0;
    {
        std::lock_guard lock(c.registryMutex);
        for (const auto& plugin : c.plugins) {
            if (plugin->state == PluginState::Loaded) {
                ++loaded;
            }
        }
    }
    if (loaded == 0) {
        std::string detail;
        c.hooks.Remove(hook::kCoreOwner, c.frameHookHandle, &detail);
        LogInfo("没有插件加载成功，DDCore 保持休眠，每帧 hook 已移除 %s", detail.c_str());
        return dd::common::kCoreBootDormant;
    }

    c.running = true;
    LogInfo("阶段 Early，%zu 个插件已加载", loaded);
    c.lifecycle->Fire(DD_PHASE_EARLY, c.frame, 0);
    return dd::common::kCoreBootRunning;
}

void CoreAppSystemsCreated()
{
    auto& c = C();
    if (!c.running) {
        return;
    }
    LogInfo("阶段 AppReady，线程 %lu", GetCurrentThreadId());
    // 候选版本的核对记录（U1 修复 FE）：加载器的 detour 按 1 个参数转发 CreateAppSystems，原函数返回后到了这里（主线程）
    cand::Record("ProtoCreateAppSystems", "early_hook_returns",
        GetCurrentThreadId() == c.mainThread ? "CreateAppSystems 经加载器的 detour 返回，AppReady 在主线程" : "AppReady 不在主线程",
        GetCurrentThreadId() == c.mainThread);
    if (c.events) {
        struct Args {
            events::System* system;
        } args{ c.events.get() };
        Fault fault;
        if (!GuardedInvoke([](void* raw) { static_cast<Args*>(raw)->system->OnAppReady(); }, &args, &fault)) {
            LogError("事件系统 OnAppReady 崩溃：%s", DescribeFault(fault).c_str());
        }
    }
    // 有插件声明持久化时装观察 hook（存档的读取早于 CAMPAIGN_LOAD，不能按需安装）
    if (c.persist) {
        struct Args {
            persist::Persist* persist;
        } args{ c.persist.get() };
        Fault fault;
        if (!GuardedInvoke([](void* raw) { static_cast<Args*>(raw)->persist->OnAppReady(); }, &args, &fault)) {
            LogError("persist OnAppReady 崩溃：%s", DescribeFault(fault).c_str());
        }
    }
    c.lifecycle->Fire(DD_PHASE_APP_READY, c.frame, 0);
    HookReport("AppReady");
}

}  // namespace ddc
