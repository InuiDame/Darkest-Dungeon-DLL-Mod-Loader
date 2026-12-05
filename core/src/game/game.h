#pragma once
// 把 signatures.inc 的特征码解析成进程内地址，并做布局校验（layout.inc 的运行时核对见 layout_check.h、ADR 0036）。

#include "layout_check.h"
#include "phase_tracker.h"

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ddc::game {

struct Addresses {
    std::uint8_t* createAppSystems = nullptr;
    std::uint8_t* updateState = nullptr;
    volatile int* stateLast = nullptr;
    volatile int* stateNext = nullptr;
    void* volatile* campaignCurrent = nullptr;
    void* volatile* buffLibrary = nullptr;  // 可选，可能为空
    std::vector<const char*> stateNames;    // 下标是状态序号
    StateIds states;

    // 事件总线（必需）
    void** eventManager = nullptr;
    const int* eventTypeCount = nullptr;
    const char* eventClassNames = nullptr;  // 0x80 字节一项
    void* listenerAdd = nullptr;            // ListenerListData::Add
    // Query（可选，全部解析到才可用）
    void** queryDispatcher = nullptr;
    const char* queryClassNames = nullptr;  // 运行时按内容选定
    int queryTypeCount = 0;                 // 类名表项数
    void* queryListenerAdd = nullptr;
    // 语义 hook（可选）
    void* const* heroVtable = nullptr;
    void* const* monsterVtable = nullptr;
    void** raidCurrent = nullptr;
    std::uint8_t* combatStartTurn = nullptr;
    std::uint8_t* applyHit = nullptr;
    std::uint8_t* applyMiss = nullptr;
    std::uint8_t* doAttackSkill = nullptr;
    std::uint8_t* doSkillFriendly = nullptr;
    std::uint8_t* advanceRound = nullptr;
    std::uint8_t* effectApply = nullptr;
    // 启用 Mod 列表（可选，P3）
    void* const* userServices = nullptr;    // UserServicesInterface* 全局
    const void* appliedUgcVector = nullptr; // 当前存档启用列表的 vector<UGCId>
    // actor 句柄（可选，P3c）：最大生命的计算函数
    const void* actorMaxStat = nullptr;
    // combat 服务和 buff.*、damage.final（可选，P4a）
    std::uint8_t* buffGroupAdd = nullptr;
    std::uint8_t* buffGroupErase = nullptr;
    std::uint8_t* buffDurationUpkeep = nullptr;
    std::uint8_t* buffRuleActive = nullptr;
    std::uint8_t* consumeBlock = nullptr;
    const std::uint8_t* monsterBlockReturn = nullptr;  // 怪物受伤里 480400 的返回点（A-S2）
    const std::uint8_t* monsterImmuneTable = nullptr;  // 伤害类型 -> 对 .can_be_damaged_directly 为假的怪物是否免疫（DEB7D0）
    void* buffInstanceCopy = nullptr;
    void* vectorDtor64 = nullptr;
    void* vectorDtor64b = nullptr;
    void* ehVectorDtor = nullptr;
    void* buffLibraryIndex = nullptr;
    void* effectLookup = nullptr;
    void* applyEffect = nullptr;
    void* prngFloat = nullptr;
    void* freeU32Vector = nullptr;
    void* parseEffectFile = nullptr;
    void* gamePrng = nullptr;           // prng_minstd 对象
    void* effectMap = nullptr;          // std::map<uint32, Effect*>（head 指针、size）
    const std::uint8_t* altRosterFlag = nullptr;
    // 只用来比对调用栈里的函数起始地址（buff.remove 的原因）
    const void* updateBuffsInternal = nullptr;
    const void* onStartTownVisit = nullptr;
    const void* buffBurnDecay = nullptr;
    const void* buffRemoveByGuid = nullptr;
    const void* actorResetStats = nullptr;
    const void* inventoryBuffRemove = nullptr;
    const void* skillInstantBuffs = nullptr;
    const void* updateTrinketBuffs = nullptr;
    // persist 服务的观察 hook（可选，P4c1）
    std::uint8_t* storageQueueWrite = nullptr;
    std::uint8_t* storageReadFile = nullptr;
    std::uint8_t* saveSlotBackup = nullptr;
    std::uint8_t* appShutdown = nullptr;
    void* const volatile* storageManager = nullptr;  // StorageManager* 全局；+0x38 是槽 5（当前 profile）的设备，设备 +0x20 是名字

    // 布局清单运行时核对的停用开关（ADR 0036）。CoreBoot 在 Resolve 之后按核对结果填，之后各服务只读
    check::Gate gate;
};

struct ResolveReport {
    std::vector<std::string> missing;      // 必需特征码缺失的说明
    std::vector<std::string> layoutErrors; // 布局校验失败的说明
    std::vector<std::string> notes;        // 可选特征码缺失等提示
    std::vector<check::SigResult> sigs;    // 按 check::Signatures() 的顺序（RVA）
    check::CheckReport check;              // layout.inc 全部运行时依据的求值结果
    double resolveMicros = 0;              // 特征码扫描（含 PE 解析）的耗时
};

// 在 exe 中解析全部特征码、求值 layout.inc 的运行时依据，并校验状态名表。同一性依据不成立的特征码不给地址
// （按缺失处理）。返回 false 时 report 写明缺了什么
bool Resolve(HMODULE exe, Addresses& out, ResolveReport& report);

// HOOK 类特征码的前 steal 字节，就是安装 hook 时要比对的入口字节。id 不存在或含通配时返回 false
bool HookEntryBytes(const char* id, std::vector<std::uint8_t>& out);

// 已知版本的名字（"steam"/"nosteam"），未知返回 nullptr
const char* BuildLabel(const std::string& sha1);

// ---- 候选版本（U1 修复 FE，审核 C 的阻断 1；ADR 0036「候选版本」）----

// signatures.inc 的 DD_CANDIDATE_BUILD 里这个 SHA1 的版本名，没有时 nullptr
const char* CandidateLabel(const std::string& sha1);

// exe 是否在测试目录里：路径是 …\steamapps\common\DarkestDungeon_<字母、数字、下划线、减号>\_windows（或 _windowsnosteam）
// \win64\Darkest.exe（目录名照 tools/rig.py 的 RIG_NAME_PATTERN，大小写不敏感）。真实安装是 …\common\DarkestDungeon，不符合。
// 允许 \\?\ 前缀（GetFinalPathNameByHandleW 的输出）。不符合时 why 写明哪一段不对
bool IsTestRigExe(const std::wstring& exePath, std::string* why);

struct CandidateInput {
    bool envSet = false;           // 设了环境变量 DD_LAYOUT_CANDIDATE
    std::string envValue;          // 它的值（期望是正在运行的 exe 的 SHA1）
    std::string exeSha1;           // 正在运行的 exe 的 SHA1（小写十六进制）
    std::wstring exePath;          // GetModuleFileNameW 的路径
    std::wstring finalExePath;     // 打开 exe 文件后 GetFinalPathNameByHandleW 的路径（解开联接、符号链接）；取不到时为空
    const char* knownLabel = nullptr;      // BuildLabel(exeSha1)
    const char* candidateLabel = nullptr;  // CandidateLabel(exeSha1)
    bool assumeUnknown = false;    // DD_LAYOUT_ASSUME_UNKNOWN=1（已知版本按未知版本处理的测试开关）
};

struct CandidateDecision {
    bool active = false;             // 三个条件都满足：按候选版本运行
    std::string label;               // 候选的版本名
    std::string record;              // 用到的那条记录（说明文字）
    std::vector<std::string> ignored;  // 没生效时每个不满足的条件一条（设了开关才有）
};

// 候选开关的判定（纯函数，单元测试直接调）。三个条件同时满足才生效：
//   1. 开关的值等于 exeSha1（不区分大小写）；
//   2. exePath 和 finalExePath 都是测试目录里的 exe（IsTestRigExe；finalExePath 取不到也算不满足）；
//   3. 构建里有这个 SHA1 的候选记录：DD_CANDIDATE_BUILD。DD_LAYOUT_ASSUME_UNKNOWN=1 时已知版本的 DD_KNOWN_BUILD 也算
//      （在已知版本上模拟「未知版本被当作候选运行」；这时候选模式的停用开关和不带开关时的已知版本相同，不会更宽）。
// 已知版本、没有 ASSUME_UNKNOWN 时开关没有意义，按不满足处理（照旧是已知版本）
CandidateDecision DecideCandidate(const CandidateInput& in);

}  // namespace ddc::game
