// 护栏和候选版本判断规则的单元测试，产品和测试用同一份代码：
//   - 测试插件写核对记录的规则（tests/plugins/judge.h、buff_data.h），用真实数据里的数值：哈希、空指针、不规范的 Mod 数据；
//   - 事件桥 _Do_call 的护栏和 Query 可写字段的核对：用假的 listener 列表跑真的 events::System；
//   - 删除谓词的护栏：用假的 actor 和虚表槽跑真的 combat::Combat::BuffRemove；
//   - RTTI 检查（真实 exe 按映像载入，全部事件和 Query 类型）、PutText、设备名截断、启用列表的唯一性、命中伤害的核对；
//   - 插件发现：和逐级枚举目录的做法对照。

#include "guard_tests.h"

#include "../plugins/buff_data.h"
#include "../plugins/judge.h"

#include "../../common/dll_config.h"
#include "../../common/pe_exports.h"
#include "../../core/src/candidate.h"
#include "../../core/src/combat/combat.h"
#include "../../core/src/combat/logic.h"
#include "../../core/src/events/access.h"
#include "../../core/src/events/system.h"
#include "../../core/src/game/actors.h"
#include "../../core/src/game/game.h"
#include "../../core/src/game/layout.h"
#include "../../core/src/game/layout_check.h"
#include "../../core/src/game/mods.h"
#include "../../core/src/hook/engine.h"
#include "../../core/src/persist/persist.h"
#include "../../core/src/persist/store.h"
#include "../../core/src/plugin/discovery.h"

#include <windows.h>
#include <shlwapi.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

namespace guardtest {

namespace {

using namespace ddc::game::layout;

int g_checks = 0;
int g_failures = 0;
int g_skipped = 0;

#define CHECK(cond)                                                       \
    do {                                                                  \
        ++g_checks;                                                       \
        if (!(cond)) {                                                    \
            ++g_failures;                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                 \
    } while (false)

const wchar_t* const kGameDir = L"D:\\Program Files (x86)\\Steam\\steamapps\\common\\DarkestDungeon";
const wchar_t* const kExes[] = { L"\\_windows\\win64\\Darkest.exe", L"\\_windowsnosteam\\win64\\Darkest.exe" };

bool FileExists(const std::wstring& path)
{
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

template <class T>
void Put(std::uint8_t* buffer, std::size_t offset, const T& value)
{
    std::memcpy(buffer + offset, &value, sizeof(T));
}

void PutString(std::uint8_t* buffer, std::size_t offset, std::size_t cap, const std::string& text)
{
    const std::size_t n = (std::min)(text.size(), cap - 1);
    std::memset(buffer + offset, 0, cap);
    std::memcpy(buffer + offset, text.data(), n);
}

std::uintptr_t Addr(const void* p)
{
    return reinterpret_cast<std::uintptr_t>(p);
}

// MSVC 的 std::map 对象：头节点指针在最前（迭代器调试打开时前面多一个代理指针），节点布局和游戏的相同
template <class M>
std::uintptr_t MapAddr(const M& map)
{
    return Addr(&map) + (_ITERATOR_DEBUG_LEVEL == 0 ? 0 : sizeof(void*));
}

// ---- 收候选版本的核对记录 ----

std::vector<std::string> g_lines;

struct CandidateMode {
    CandidateMode()
    {
        g_lines.clear();
        ddc::cand::ResetForTest();
        ddc::cand::Configure({ "run", "sha1", "manifest", "label" }, [](const std::string& line) { g_lines.push_back(line); },
            [] { return "menu"; });
    }
    ~CandidateMode() { ddc::cand::ResetForTest(); }
};

// 收到的记录里这一项、这个检查、这个结论有几条
int Records(const char* item, const char* check, bool pass)
{
    int count = 0;
    for (const auto& line : g_lines) {
        count += line.find("\"item\":\"" + std::string(item) + "\"") != std::string::npos &&
                line.find("\"check\":\"" + std::string(check) + "\"") != std::string::npos &&
                line.find(std::string("\"verdict\":\"") + (pass ? "pass" : "fail") + "\"") != std::string::npos ? 1 : 0;
    }
    return count;
}

// ================================================================ 判断规则：事件负载

using judge::PayloadJudge;
using judge::Verdict;

void TestPayloadJudge()
{
    CHECK(judge::GameHash("gold") == 15651954u);  // 真实日志里的 currency=15651954
    CHECK(judge::GameHash("bar") == 280537u);
    CHECK(judge::GameHash("MH_FLY") == 2718740583u);
    CHECK(judge::GameHash("brigand_cutthroat_A") == 1049327824u);

    PayloadJudge p;
    // 读档时的真实数值
    CHECK(p.Int("EvEstateCurrencyChange_currency", "currency", 15651954).verdict == Verdict::Pass);
    CHECK(p.Int("EvEstateCurrencyChange_delta", "delta", 151149524).verdict == Verdict::Pass);
    CHECK(p.Int("EvEstateCurrencyChange_delta", "delta", -2147483647 - 1).verdict == Verdict::Pass);
    // 哈希字段按 I32 读时可以是负数
    CHECK(p.Int("EvMonsterDeath_class_field_cc", "class_field_cc", 1049327824).verdict == Verdict::Pass);
    CHECK(p.Int("EvMonsterDeath_class_field_d0", "class_field_d0", -1576226713).verdict == Verdict::Pass);
    CHECK(p.Int("EvMonsterDeath_attacker_id", "attacker_id", 1049327824).verdict == Verdict::Pass);
    CHECK(p.Int("EvHeroReachedDeathsDoor_source_id", "source_id", 1049327824).verdict == Verdict::Pass);
    for (const char* item : { "QyInventoryReplacementEffectId_item_id", "QyInventoryReplacementEffectId_arg", "QyInventoryReplacementEffectId_effect_id",
             "QyInventoryExtraStackingLimit_item_id", "QyInventoryExtraStackingLimit_arg", "QyLootDarknessBuff_arg" }) {
        CHECK(p.Int(item, std::string(item).find("_id") != std::string::npos ? "item_id" : "arg", 2718740583LL).verdict == Verdict::Pass);
        CHECK(ddc::game::check::FindItem(item) >= 0);  // 规则按清单项名匹配，改名要跟着改
    }
    // 全部已知的名字
    for (const char* name : judge::kCurrencyNames) {
        PayloadJudge q;
        CHECK(q.Int("EvEstateCurrencyChange_currency", "currency", judge::GameHash(name)).verdict == Verdict::Pass);
    }
    for (const char* name : judge::kActivityNames) {
        PayloadJudge q;
        CHECK(q.Int("EvActivityFinished_activity_id", "activity_id", static_cast<std::int32_t>(judge::GameHash(name))).verdict == Verdict::Pass);
    }
    // 名字哈希对不上：先不下结论，偏移错了时每次都对不上，攒够次数判不通过。错位读到的例子：delta 的值、小整数、0
    {
        PayloadJudge q;
        for (int i = 1; i < PayloadJudge::kMaxUnknownHashes; ++i) {
            CHECK(q.Int("EvEstateCurrencyChange_currency", "currency", i % 2 ? 151149524 : 0).verdict == Verdict::Skip);
        }
        CHECK(q.Int("EvEstateCurrencyChange_currency", "currency", 3).verdict == Verdict::Fail);
    }
    {
        PayloadJudge q;  // 见过一次认识的，之后 Mod 自己的名字不算错
        CHECK(q.Int("EvActivityFinished_activity_id", "activity_id", 280537).verdict == Verdict::Pass);
        for (int i = 0; i < 2 * PayloadJudge::kMaxUnknownHashes; ++i) {
            CHECK(q.Int("EvActivityFinished_activity_id", "activity_id", 777).verdict == Verdict::Skip);
        }
    }
    // 不是哈希的整数照旧按范围查，读到哈希就是错位
    CHECK(p.Int("EvBuildingStateChanged_value", "value", 0).verdict == Verdict::Pass && p.Int("EvBuildingStateChanged_value", "value", 1).verdict == Verdict::Pass);
    CHECK(p.Int("EvBuildingStateChanged_value", "value", 1049327824).verdict == Verdict::Fail);
    CHECK(p.Int("QyIsDisabled_disable_type", "disable_type", 0).verdict == Verdict::Pass && p.Int("QyIsDisabled_disable_type", "disable_type", 1).verdict == Verdict::Pass);
    CHECK(p.Int("QyIsDisabled_disable_type", "disable_type", 15651954).verdict == Verdict::Fail);
    CHECK(p.Int("EvHeroDeath_hero_id", "hero_id", 137).verdict == Verdict::Pass && p.Int("EvHeroDeath_hero_id", "hero_id", 1049327824).verdict == Verdict::Fail);
    CHECK(p.Int("EvMonsterDeath_monster_guid", "monster_guid", 4500).verdict == Verdict::Pass);
    CHECK(p.Int("EvMonsterDeath_monster_guid", "monster_guid", -1576226713).verdict == Verdict::Fail);
    CHECK(p.Int("EvHeroReachedDeathsDoor_damage_type", "damage_type", 1049327824).verdict == Verdict::Fail);
    CHECK(p.Int("QyCampingPointBuff_points", "points", 12).verdict == Verdict::Pass && p.Int("QyCampingPointBuff_points", "points", 15651954).verdict == Verdict::Fail);
    CHECK(p.Float("EvTorchModified_torch_after", "torch_after", 100.0).verdict == Verdict::Pass);
    CHECK(p.Float("EvTorchModified_torch_after", "torch_after", 1.2e9).verdict == Verdict::Fail);
    CHECK(p.Float("QyLootDarknessBuff_light", "light", std::numeric_limits<double>::quiet_NaN()).verdict == Verdict::Fail);
    CHECK(p.Float("EvTorchModified_delta", "delta", -6.0).verdict == Verdict::Pass && p.Float("EvTorchModified_delta", "delta", 1e30).verdict == Verdict::Fail);

    // 指针：延迟派发的、本来就会是空的不下结论，别的空指针、读不了的算不通过
    int object = 0;
    {
        PayloadJudge q;
        for (int i = 0; i < 100; ++i) {  // 读档线程加物品：延迟派发的不占名额
            CHECK(q.Pointer("EvInventoryAddItem_item", nullptr, true, false).verdict == Verdict::Skip);
        }
        CHECK(q.Wants("EvInventoryAddItem_item"));
        CHECK(q.Pointer("EvInventoryAddItem_item", &object, false, true).verdict == Verdict::Pass);
        CHECK(q.Pointer("EvInventoryAddItem_item", nullptr, false, false).verdict == Verdict::Fail);
    }
    for (const char* item : { "QyProvisionSupplyBuff_items_first", "QyLootDarknessBuff_result" }) {
        CHECK(p.Pointer(item, nullptr, false, false).verdict == Verdict::Skip);
        CHECK(p.Pointer(item, &object, false, true).verdict == Verdict::Pass);
        CHECK(p.Pointer(item, &object, false, false).verdict == Verdict::Fail);  // 非空就要可读
        CHECK(ddc::game::check::FindItem(item) >= 0);
    }
    // 名额只数判过的
    {
        PayloadJudge q;
        for (int i = 0; i < PayloadJudge::kMaxChecks; ++i) {
            CHECK(q.Wants("EvHeroDeath_hero_id"));
            q.Int("EvHeroDeath_hero_id", "hero_id", i);
        }
        CHECK(!q.Wants("EvHeroDeath_hero_id") && q.Wants("EvMonsterDeath_monster_guid"));
    }
    // 字符串
    char text[0x40] = "abbey";
    CHECK(p.Text("EvBuildingStateChanged_name", text, sizeof(text)).verdict == Verdict::Pass);
    CHECK(p.Text("EvBuildingStateChanged_name", "", 0x40).verdict == Verdict::Fail);
    CHECK(p.Text("EvBuildingStateChanged_name", "a\x01" "b", 0x40).verdict == Verdict::Fail);
    std::memset(text, 'a', sizeof(text));
    CHECK(p.Text("EvBuildingStateChanged_name", text, sizeof(text)).verdict == Verdict::Fail);  // 没有结尾的 0
    CHECK(p.Text("EvBuildingStateChanged_name", nullptr, 0x40).verdict == Verdict::Fail);
    for (const char* item : { "EvEstateCurrencyChange_currency", "EvActivityFinished_activity_id", "EvEstateCurrencyChange_delta",
             "EvInventoryAddItem_value", "EvBuildingStateChanged_value", "QyIsDisabled_disable_type" }) {
        CHECK(ddc::game::check::FindItem(item) >= 0);
    }
}

// ================================================================ 判断规则：Buff 库、effect map、技能表、Battle 状态

struct alignas(8) Instance {
    std::uint8_t b[kBuffInstanceSize];
};

// 内存里的一条 Buff：按清单的偏移写。shift 让某个字段写到别处，模拟清单的偏移错了
struct Shift {
    std::size_t amount = kInstAmount;
    std::size_t id = kInstId;
    std::size_t idHash = kInstIdHash;
    std::size_t subHash = kInstSubHash;
    std::size_t removeInactive = kInstRemoveInactive;
    std::size_t removeBattle = kInstRemoveBattle;
    std::size_t stat = kInstStat;
};

struct Row {
    std::string id;
    std::int32_t stat = 0;
    std::string sub;
    float amount = 0;
    bool removeInactive = false;
    bool removeBattle = false;
};

Instance MakeInstance(const Row& r, const Shift& s = {})
{
    Instance i{};
    PutString(i.b, s.id, kGameTextCap, r.id);  // 游戏用 strncpy_s 截到 0x40，哈希按完整的 id 算
    Put(i.b, s.idHash, judge::GameHash(r.id));
    PutString(i.b, kInstSubType, kGameTextCap, r.sub);
    Put(i.b, s.subHash, judge::GameHash(r.sub));
    Put(i.b, s.stat, r.stat);
    Put(i.b, s.amount, r.amount);
    Put(i.b, kInstDuration, std::int32_t{ 3 });
    Put(i.b, kInstTarget, std::uint32_t{ 0 });
    i.b[s.removeInactive] = r.removeInactive ? 1 : 0;
    i.b[s.removeBattle] = r.removeBattle ? 1 : 0;
    return i;
}

constexpr std::int32_t kStatUnknown = static_cast<std::int32_t>(kEnumStat);
constexpr std::int32_t kStatAdd = IndexOf(kEnumStatNames, "combat_stat_add");
constexpr std::int32_t kStatStress = IndexOf(kEnumStatNames, "stress_dmg_percent");
constexpr std::int32_t kStatHealReceived = IndexOf(kEnumStatNames, "hp_heal_received_percent");
constexpr std::int32_t kStatSide = IndexOf(kEnumStatNames, "activity_side_effect_chance");
constexpr std::int32_t kStatResist = IndexOf(kEnumStatNames, "resistance");
constexpr std::int32_t kStatAttribute = IndexOf(kEnumStatNames, "disable_combat_skill_attribute");
// 不用 sub_type 的一个 stat
const std::int32_t kStatPlain = [] {
    std::int32_t stat = 0;
    while (std::any_of(std::begin(judge::kSubTypeTables), std::end(judge::kSubTypeTables), [&](const judge::SubTypeTable& t) {
        return std::find(std::begin(t.stats), std::end(t.stats), stat) != std::end(t.stats);
    })) {
        ++stat;
    }
    return stat;
}();

// 照本体数据的样子造 2019 条：combat 1037、resistance 358、side effect 4、attribute 2、stress 173（多数是空串）、heal 103（全是空串）；
// remove_if_not_active 为 true 的 1 条，remove_on_battle_complete 为 true 的 12 条
std::vector<Row> BaseRows()
{
    std::vector<Row> rows;
    const auto add = [&](int count, std::int32_t stat, const char* const* names, std::size_t n) {
        for (int i = 0; i < count; ++i) {
            rows.push_back({ "base_buff_" + std::to_string(rows.size()), stat, n ? names[static_cast<std::size_t>(i) % n] : "",
                0.05f * static_cast<float>(i % 40 + 1), false, false });
        }
    };
    add(1037, kStatAdd, kSubStatCombatNames, std::size(kSubStatCombatNames));
    add(358, kStatResist, kSubStatResistanceNames, std::size(kSubStatResistanceNames));
    add(4, kStatSide, kSubStatSideEffectNames, std::size(kSubStatSideEffectNames));
    add(2, kStatAttribute, kSubStatSkillAttributeNames, std::size(kSubStatSkillAttributeNames));
    add(173, kStatStress, nullptr, 0);
    add(103, kStatHealReceived, nullptr, 0);
    add(342, kStatPlain, nullptr, 0);
    rows[900].removeInactive = true;
    for (std::size_t i = 0; i < 12; ++i) {
        rows[100 + 37 * i].removeBattle = true;
    }
    return rows;
}

judge::BaseBuffs BaseData(const std::vector<Row>& rows)
{
    judge::BaseBuffs base;
    for (const auto& r : rows) {
        judge::BaseBuff b;
        b.id = r.id;
        b.hasAmount = b.hasSub = true;
        b.amount = r.amount;
        b.sub = r.sub;
        b.removeInactive = r.removeInactive ? 1 : 0;
        b.removeBattle = r.removeBattle ? 1 : -1;  // 本体数据里为 false 的这一项没有写
        base.emplace(judge::GameHash(r.id), std::move(b));
    }
    return base;
}

using Library = std::map<std::uint32_t, Instance>;

judge::Findings JudgeLibrary(const Library& library, const judge::BaseBuffs& base)
{
    judge::BuffLibraryJudge j(base);
    CHECK(judge::WalkMap(MapAddr(library), judge::kMaxMapNodes, [&](std::uint32_t key, std::uintptr_t inst) { j.Add(key, inst); }) == judge::Walk::Ok);
    return j.Finish();
}

// 1 通过、0 不通过、-1 没有这条
int Find(const judge::Findings& findings, const char* item, const char* check)
{
    for (const auto& f : findings) {
        if (f.item == item && f.check == check) {
            return f.pass ? 1 : 0;
        }
    }
    return -1;
}

int Failures(const judge::Findings& findings, bool print)
{
    int n = 0;
    for (const auto& f : findings) {
        if (!f.pass) {
            ++n;
            if (print) {
                std::printf("  不通过：%s/%s %s\n", f.item.c_str(), f.check.c_str(), f.observed.c_str());
            }
        }
    }
    return n;
}

// 用户常用存档（193 个 Mod）的规模和不规范的数据（审核 E2-B1 按真实文件数出来的）
std::vector<Row> ModRows()
{
    std::vector<Row> rows;
    for (int i = 0; i < 25243 - 2019 - 18; ++i) {
        rows.push_back({ "mod_buff_" + std::to_string(i), kStatAdd, kSubStatCombatNames[static_cast<std::size_t>(i) % std::size(kSubStatCombatNames)], 1.0f, false, false });
    }
    rows.push_back({ "", kStatPlain, "", 0, false, false });                    // 空 id，键是 0
    rows.push_back({ std::string(90, 'x'), kStatPlain, "", 0, false, false });  // 放不下的 id：截断，哈希按完整的算
    rows.push_back({ "中文的id", kStatPlain, "", 0, false, false });
    for (int i = 0; i < 8; ++i) {
        rows.push_back({ "mod_bad_stat_" + std::to_string(i), kStatUnknown, "", 1.0f, false, false });
    }
    for (int i = 0; i < 3; ++i) {
        rows.push_back({ "mod_bad_stress_" + std::to_string(i), kStatStress, "death_blow", 1.0f, false, false });
        rows.push_back({ "mod_bad_heal_" + std::to_string(i), kStatHealReceived, "MH_FLY", 1.0f, false, false });
    }
    rows.push_back({ "mod_bad_combat", kStatAdd, "damage", 1.0f, false, false });
    return rows;
}

Library MakeLibrary(const std::vector<Row>& base, const std::vector<Row>& mods, const Shift& shift = {})
{
    Library library;
    for (const auto* rows : { &base, &mods }) {
        for (const auto& r : *rows) {
            library[judge::GameHash(r.id)] = MakeInstance(r, shift);
        }
    }
    return library;
}

void TestBuffLibrary()
{
    const auto baseRows = BaseRows();
    const auto base = BaseData(baseRows);
    const auto mods = ModRows();
    CHECK(baseRows.size() == 2019 && base.size() == 2019);

    // 正确的布局、真实规模和真实的不规范数据：没有一条不通过，该有的都有
    {
        const Library library = MakeLibrary(baseRows, mods);
        CHECK(library.size() == 25243);  // 真实的条数，原来的上限 20000 走不完
        const auto f = JudgeLibrary(library, base);
        CHECK(Failures(f, true) == 0);
        for (const char* item : { "SubStatCombat", "SubStatResistance", "SubStatSideEffect", "SubStatSkillAttribute", "SubStatStressSource", "SubStatHealSource" }) {
            CHECK(Find(f, item, "buff_library_sub_types") == 1);
        }
        for (const char* item : { "InstAmount", "InstSubType", "InstRemoveInactive", "InstRemoveBattle" }) {
            CHECK(Find(f, item, "buff_library_matches_data") == 1);
        }
        CHECK(Find(f, "InstStat", "buff_library_stat") == 1 && Find(f, "InstId", "buff_library_id_hash") == 1 && Find(f, "GameTextCap", "buff_library_keys") == 1);
        for (const auto& x : f) {  // 每条记录的项都在清单里
            CHECK(ddc::game::check::FindItem(x.item) >= 0);
        }
        // 走到上限时不下结论
        std::size_t seen = 0;
        CHECK(judge::WalkMap(MapAddr(library), 20000, [&](std::uint32_t, std::uintptr_t) { ++seen; }) == judge::Walk::Limit && seen == 20000);
    }
    // Mod 覆盖本体的 buff：改了数值和 sub_type 的不拿标志去比，也不按本体的算 sub_type
    {
        auto overridden = baseRows;
        overridden[100].removeBattle = false;
        overridden[100].amount = 99.0f;
        overridden[900].removeInactive = false;
        overridden[900].sub = "not_a_stat";
        const auto f = JudgeLibrary(MakeLibrary(overridden, mods), base);
        CHECK(Failures(f, true) == 0);
        CHECK(Find(f, "InstRemoveInactive", "buff_library_matches_data") == -1);  // 唯一为 true 的被覆盖了：看不出，不记
        CHECK(Find(f, "InstRemoveBattle", "buff_library_matches_data") == 1 && Find(f, "SubStatCombat", "buff_library_sub_types") == 1);
    }
    // 读不了本体的数据文件：sub_type 按比例，不和数据对照
    {
        const judge::BaseBuffs none;
        const auto f = JudgeLibrary(MakeLibrary(baseRows, mods), none);
        CHECK(Find(f, "InstAmount", "buff_library_matches_data") == -1 && Find(f, "SubStatCombat", "buff_library_sub_types") == 1);
        CHECK(Find(f, "InstId", "buff_library_id_hash") == 1);
    }
    // 偏移错了都要抓到
    const auto wrong = [&](const Shift& s) { return JudgeLibrary(MakeLibrary(baseRows, {}, s), base); };
    {
        Library library;  // 内存里的 amount 在别处，清单的偏移读到一个整数
        for (const auto& r : baseRows) {
            Instance i = MakeInstance(r);
            Put(i.b, kInstAmount, std::int32_t{ 3 });
            library[judge::GameHash(r.id)] = i;
        }
        CHECK(Find(JudgeLibrary(library, base), "InstAmount", "buff_library_matches_data") == 0);
    }
    {
        Shift s;
        std::swap(s.removeInactive, s.removeBattle);
        const auto f = wrong(s);
        CHECK(Find(f, "InstRemoveInactive", "buff_library_matches_data") == 0 && Find(f, "InstRemoveBattle", "buff_library_matches_data") == 0);
        s = {};
        s.removeBattle = kInstRemoveBattle + 1;  // 清单的偏移落在总是 0 的填充上
        CHECK(Find(wrong(s), "InstRemoveBattle", "buff_library_matches_data") == 0);
    }
    {
        Shift s;
        s.id = kInstId + 1;  // 清单的 InstId 指向前一个字节（0）：读到空串
        const auto f = wrong(s);
        CHECK(Find(f, "InstId", "buff_library_id_hash") == 0 && Find(f, "GameHashMul", "buff_library_keys") == 0);
        s = {};
        s.idHash = kInstIdHash + 4;
        CHECK(Find(wrong(s), "InstIdHash", "buff_library_id_hash_field") == 0);
        s = {};
        s.subHash = kInstRuleHash;
        CHECK(Find(wrong(s), "InstSubHash", "buff_library_sub_hash") == 0);
    }
    // 本体的 id 一条都不许错：容量比真实的小时，只有长的 id 读不出
    {
        auto rows = baseRows;
        rows[5].id = std::string(60, 'a');
        auto library = MakeLibrary(rows, mods);
        library[judge::GameHash(rows[5].id)].b[kInstId + 40] = 1;  // 中间读到别的东西
        CHECK(Find(JudgeLibrary(library, BaseData(rows)), "GameTextCap", "buff_library_keys") == 0);
    }
    // 枚举值越界（不是 102）只能是布局错，一条也算
    {
        auto library = MakeLibrary(baseRows, mods);
        Put(library.begin()->second.b, kInstStat, kStatUnknown + 1);
        CHECK(Find(JudgeLibrary(library, base), "InstStat", "buff_library_stat") == 0);
        Put(library.begin()->second.b, kInstStat, std::int32_t{ 1049327824 });
        CHECK(Find(JudgeLibrary(library, base), "InstStat", "buff_library_stat") == 0);
    }
    // 本体数据自己用了表外的名字（新版本加了一个）：表要更新，一条也算
    {
        auto rows = baseRows;
        rows[10].sub = "new_combat_stat";
        CHECK(Find(JudgeLibrary(MakeLibrary(rows, mods), BaseData(rows)), "SubStatCombat", "buff_library_sub_types") == 0);
    }
    // 走不通和空的
    {
        const Library empty;
        CHECK(Find(JudgeLibrary(empty, base), "GameHashMul", "buff_library_keys") == 0);
        const std::uintptr_t nowhere = 0;
        CHECK(judge::WalkMap(Addr(&nowhere), 10, [](std::uint32_t, std::uintptr_t) {}) == judge::Walk::Broken);
        CHECK(judge::WalkMap(0x20, 10, [](std::uint32_t, std::uintptr_t) {}) == judge::Walk::Broken);
    }
    // 游戏本体的数据文件（有的话）：读得出，造成内存的样子之后全部通过
    judge::BaseBuffs real;
    const int files = judge::LoadBaseBuffs(kGameDir, &real);
    if (files == 0) {
        ++g_skipped;
        std::printf("  （跳过：没有 %ls\\shared\\buffs 的数据文件）\n", kGameDir);
        return;
    }
    CHECK(files == 2 && real.size() > 1900);
    Library library;
    std::size_t inactive = 0, battle = 0;
    for (const auto& [key, b] : real) {
        Row r;
        r.id = b.id;
        r.sub = b.sub;
        r.amount = b.amount;
        r.removeInactive = b.removeInactive == 1;
        r.removeBattle = b.removeBattle == 1;
        inactive += r.removeInactive ? 1 : 0;
        battle += r.removeBattle ? 1 : 0;
        library[key] = MakeInstance(r);
    }
    CHECK(inactive == 1 && battle == 12);
    const auto f = JudgeLibrary(library, real);
    CHECK(Failures(f, true) == 0 && Find(f, "InstRemoveInactive", "buff_library_matches_data") == 1 && Find(f, "InstRemoveBattle", "buff_library_matches_data") == 1);
}

struct alignas(8) Effect {
    std::uint8_t b[kEffectReadSize];
};

void TestEffectMap()
{
    // 51 个 Mod 的 1203 个 effect 的 .chance 超过 1000%，放不下的名字、认不出的 .target 各几个
    std::vector<std::unique_ptr<Effect>> storage;
    std::map<std::uint32_t, Effect*> effects;
    const auto add = [&](const std::string& name, float chance, std::uint32_t target) {
        storage.push_back(std::make_unique<Effect>());
        Effect* e = storage.back().get();
        PutString(e->b, kEffectName, kEffectNameCap, name);
        Put(e->b, kEffectChance, chance);
        Put(e->b, kEffectTarget, target);
        effects[judge::GameHash(name)] = e;
        return e;
    };
    for (int i = 0; i < 12000; ++i) {
        add("effect_" + std::to_string(i), i < 1203 ? (i % 2 ? 100.0f : 50.0f) : 1.0f, static_cast<std::uint32_t>(i) % kEffectTargets);
    }
    add(std::string(80, 'e'), 1.0f, 0);
    add("MH_FLY", 1.0f, 0xFFFFFFFF);
    const auto run = [&] {
        judge::EffectMapJudge j;
        CHECK(judge::WalkMap(MapAddr(effects), judge::kMaxMapNodes,
                  [&](std::uint32_t key, std::uintptr_t at) { j.Add(key, judge::RdOr<std::uintptr_t>(at)); }) == judge::Walk::Ok);
        return j.Finish();
    };
    auto f = run();
    CHECK(Failures(f, true) == 0);
    CHECK(Find(f, "EffectScalarSize", "effect_scalars") == 1 && Find(f, "EffectNameCap", "effect_map_keys") == 1 && Find(f, "EffectTargets", "effect_target_range") == 1);
    for (auto& e : storage) {  // 偏移错了读到别的东西
        Put(e->b, kEffectChance, std::uint32_t{ 0xFFFFFFFF });
        e->b[kEffectOnHit] = 7;
    }
    f = run();
    CHECK(Find(f, "EffectScalarSize", "effect_scalars") == 0 && Find(f, "EffectFlagSize", "effect_flags") == 0);
    effects.clear();
    effects[5] = nullptr;  // 读不了的指针
    f = run();
    CHECK(Find(f, "EffectName", "effect_map_keys") == 0 && Find(f, "EffectReadSize", "effect_prefix_readable") == 0);
}

struct Vec3 {
    std::uintptr_t first = 0, last = 0, end = 0;
};

Vec3 VecOf(const void* data, std::size_t bytes)
{
    return bytes ? Vec3{ Addr(data), Addr(data) + bytes, Addr(data) + bytes } : Vec3{};
}

void TestSkillTablesAndIdle()
{
    const auto skill = [](std::uint8_t* at, const char* id, std::int32_t level) {
        PutString(at, kSkillId, kGameTextCap, id);
        PutString(at, kSkillType, kGameTextCap, "melee");
        Put(at, kSkillLevel, level);
        at[kSkillFriendly] = 0;
    };
    std::vector<std::uint8_t> levels(5 * kHeroSkillSize), moves(kHeroSkillSize), cls(0x1000);
    for (int i = 0; i < 5; ++i) {
        skill(levels.data() + static_cast<std::size_t>(i) * kHeroSkillSize, "smite", i);
    }
    skill(moves.data(), "move", 0);
    std::vector<Vec3> groups = { VecOf(levels.data(), levels.size()), VecOf(levels.data(), levels.size()) };
    const auto run = [&](const Vec3& combatVec, const Vec3& moveVec) {
        Put(cls.data(), kHeroClassSkills, combatVec);
        Put(cls.data(), kHeroClassMoveSkills, moveVec);
        judge::SkillTable combat, move;
        judge::AddHeroClass(Addr(cls.data()), &combat, &move);
        return judge::FinishHeroClasses(combat, move);
    };
    const Vec3 combatOk = VecOf(groups.data(), groups.size() * sizeof(Vec3)), moveOk = VecOf(moves.data(), moves.size());
    auto f = run(combatOk, moveOk);
    CHECK(f.size() == 8 && Failures(f, true) == 0);
    f = run(combatOk, Vec3{});  // 移动技能的偏移读到空表：只有战斗技能不够
    CHECK(Find(f, "HeroClassSkills", "hero_class_skills") == 1 && Find(f, "HeroClassMoveSkills", "hero_class_skills") == 0 &&
        Find(f, "HeroSkillSize", "hero_class_skills") == 0);
    f = run(Vec3{}, moveOk);
    CHECK(Find(f, "HeroClassSkills", "hero_class_skills") == 0 && Find(f, "HeroClassMoveSkills", "hero_class_skills") == 1);
    f = run(Vec3{ 0x20000, 0x10000, 0x20000 }, moveOk);  // last 小于 first
    CHECK(Find(f, "HeroClassSkills", "hero_class_skills") == 0);
    Put(levels.data(), kSkillLevel, std::int32_t{ 1049327824 });
    CHECK(Find(run(combatOk, moveOk), "SkillLevel", "hero_class_skills") == 0);

    // Battle 的状态
    using judge::BattleIdle;
    {
        BattleIdle idle;  // 走廊里：状态一直是 0
        CHECK(idle.Poll(true, 0) == Verdict::Skip && idle.Poll(true, 0) == Verdict::Skip && idle.Poll(true, 0) == Verdict::Pass);
    }
    {
        BattleIdle idle;  // 读档直接进战斗：怪物表还空、状态已经非零，接着打完回到走廊
        CHECK(idle.Poll(true, 1) == Verdict::Skip && idle.Poll(false, 5) == Verdict::Skip && idle.Poll(true, 0) == Verdict::Skip);
        CHECK(idle.Poll(false, 1) == Verdict::Skip && idle.Poll(true, 0) == Verdict::Skip && idle.Poll(true, 0) == Verdict::Skip && idle.Poll(true, 0) == Verdict::Pass);
    }
    {
        BattleIdle idle;  // bs_none 不是 0（或者偏移错了）：没有怪物的轮询攒够了，一次 0 都没有
        for (int i = 1; i < BattleIdle::kPatience; ++i) {
            CHECK(idle.Poll(true, 13) == Verdict::Skip);
        }
        CHECK(idle.Poll(true, 13) == Verdict::Fail);
        idle.Reset();
        CHECK(idle.Poll(true, 13) == Verdict::Skip);
    }
}

std::wstring TempDir(const wchar_t* tag)
{
    wchar_t temp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, temp);
    const std::wstring dir = std::wstring(temp) + L"dd_guard_" + tag + L"_" + std::to_wstring(GetCurrentProcessId());
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    return dir;
}

std::string Narrow(const std::wstring& text, UINT codePage = CP_UTF8)
{
    const int n = WideCharToMultiByte(codePage, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(codePage, 0, text.c_str(), static_cast<int>(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}

// 已安装 UGC 的一项
std::vector<std::uint8_t> MakeUgc(const std::string& path, const std::string& name, const std::string& source)
{
    std::vector<std::uint8_t> ugc(0x800);
    PutString(ugc.data(), kUgcPath, kUgcPathCap, path);
    PutString(ugc.data(), kUgcObjectId, kUgcIdNameCap, name);
    PutString(ugc.data(), kUgcObjectId + kUgcIdSource, kUgcIdSourceCap, source);
    return ugc;
}

// ================================================================ 启用列表：对上的已安装 Mod 不唯一时不加载

void TestUgc()
{
    const std::wstring root = TempDir(L"ugc");
    std::filesystem::create_directories(root + L"\\mods\\甲");
    std::filesystem::create_directories(root + L"\\mods\\乙");
    std::filesystem::create_directories(root + L"\\workshop\\123");
    const std::string rootUtf8 = Narrow(root);
    std::string forward = rootUtf8;
    std::replace(forward.begin(), forward.end(), '\\', '/');

    std::vector<std::vector<std::uint8_t>> ugcs = {
        MakeUgc("mods/甲/", "Local A", "mod_local_source"),
        MakeUgc("mods/乙/", "Local B", "mod_local_source"),
        MakeUgc(forward + "/workshop/123/", "123", "Steam"),
    };
    std::vector<std::uintptr_t> installed;
    const auto run = [&](const std::vector<std::pair<std::string, std::string>>& enabled) {
        installed.clear();
        for (const auto& u : ugcs) {
            installed.push_back(Addr(u.data()));
        }
        std::vector<std::uint8_t> services(0x100);
        Put(services.data(), kUserServicesInstalled, VecOf(installed.data(), installed.size() * sizeof(void*)));
        std::vector<std::uint8_t> ids((std::max)(enabled.size(), std::size_t{ 1 }) * kUgcIdSize);
        for (std::size_t i = 0; i < enabled.size(); ++i) {
            PutString(ids.data(), i * kUgcIdSize, kUgcIdNameCap, enabled[i].first);
            PutString(ids.data(), i * kUgcIdSize + kUgcIdSource, kUgcIdSourceCap, enabled[i].second);
        }
        std::vector<std::uint8_t> list(kUgcListKeyOffset + 0x40);
        PutString(list.data(), 0, kUgcListKeyCap, "applied_ugcs_1_0");
        Put(list.data(), kUgcListKeyOffset, VecOf(ids.data(), enabled.size() * kUgcIdSize));
        void* const servicesGlobal = services.data();
        return ddc::game::ReadEnabledMods(&servicesGlobal, list.data() + kUgcListKeyOffset, rootUtf8);
    };
    auto r = run({ { "Local A", "mod_local_source" }, { "123", "Steam" }, { "Gone", "Steam" } });
    CHECK(r.ok && r.installedCount == 3 && r.mods.size() == 3);
    if (r.mods.size() == 3) {
        CHECK(r.mods[0].found && r.mods[0].dir == rootUtf8 + "\\mods\\甲");
        CHECK(r.mods[1].found && r.mods[1].dir == rootUtf8 + "\\workshop\\123");
        CHECK(!r.mods[2].found && r.mods[2].dir.empty());
    }
    // 名字、来源都相同的装了两份：哪一份都不加载
    ugcs.push_back(MakeUgc("mods/乙/", "Local A", "mod_local_source"));
    r = run({ { "Local A", "mod_local_source" }, { "Local B", "mod_local_source" } });
    CHECK(r.ok && r.mods.size() == 2);
    if (r.mods.size() == 2) {
        CHECK(!r.mods[0].found && r.mods[0].dir.empty() && r.mods[0].rawPath.find("不唯一") != std::string::npos);
        CHECK(r.mods[1].found);
    }
    // 名字相同、来源不同的不算同一个
    ugcs.back() = MakeUgc("mods/乙/", "Local A", "Steam");
    r = run({ { "Local A", "Steam" } });
    CHECK(r.ok && r.mods.size() == 1 && r.mods[0].found && r.mods[0].dir == rootUtf8 + "\\mods\\乙");

    // 候选检查：已安装列表的目录，有的已经不在了（过半在就行），路径是 UTF-8 或系统代码页都认
    const auto abs = MakeUgc(forward + "/mods/甲/", "Local A", "mod_local_source");
    const auto acp = MakeUgc(Narrow(root + L"\\mods\\乙", CP_ACP), "Local B", "mod_local_source");
    const auto gone = MakeUgc(forward + "/workshop/999/", "999", "Steam");
    const std::vector<std::uint8_t>* const entries[] = { &abs, &acp, &ugcs[2], &gone };
    judge::InstalledUgc ok;
    for (const auto* u : entries) {
        ok.Add(Addr(u->data()));
    }
    CHECK(ok.exists == 3 && Failures(ok.Finish(), true) == 0);
    judge::InstalledUgc wrong;  // 偏移错了：读到的不是目录
    for (const auto* u : entries) {
        wrong.Add(Addr(u->data()) + 8);
    }
    CHECK(Find(wrong.Finish(), "UgcPath", "installed_ugc_paths") == 0);
    std::filesystem::remove_all(root);
}

// ================================================================ RTTI 检查：真实 exe 的全部事件和 Query 类型

// 类名表由游戏启动时填写，映像里是空的：这里照运行时的内容给一份（sdk/lua/topics.json 的 native.*、query.*）
const char* const kEventTypes[] = {
    "EvaluateAchievementsEvent", "InitedAchievementsEvent", "SaveAchievementStateEvent", "AwardAchievementEvent",
    "MailingListSignUpEvent", "MailingListReminderEvent", "MailingListReminderSeenEvent", "LocalizationAvailableEvent",
    "AreaTileContentsChangedEvent", "AreaTileKnowledgeEvent", "AreaKnowledgeEvent", "ScoutingEvent", "ScoutingCurioEvent",
    "BattleAttackEvent", "TrinketTriggeredEvent", "CaptorBurnRedirectEvent", "BattleCreatedEvent", "BattleDestroyedEvent",
    "MonsterDeathEvent", "CaptureEvent", "ReleaseStartEvent", "ReleaseFinishEvent", "TeleportEvent", "MonsterBattleStageEvent",
    "DeathDamageEvent", "HeartAttackEvent", "ActorDazedEvent", "HeroDeathEvent", "HeroSurvivedDeathsDoorAttackEvent",
    "HeroSkillUpgradedEvent", "HeroWeaponAndArmourUpgradedEvent", "QuirkAppliedEvent", "HeroActOutStartEvent", "HeroActOutFinishEvent",
    "HeroAfflictionVirtueEvent", "HeroUsedItemEvent", "HeroReachedDeathsDoorEvent", "InventoryAddItemEvent", "InventoryPreMergeEvent",
    "InventoryPostMergeEvent", "InventoryModifiedEvent", "LaunchCreditsEvent", "OptionsSavedEvent", "PlayFabConnectionInitializedEvent",
    "PlayFabReconnectedEvent", "PlayFabConnectionLostEvent", "PlayFabLocalizedDataAvailableEvent",
    "PlayFabFinishPostMatchDataUpdatesEvent", "ReceivedExternalTurnMetaDataInSimpleMPEvent",
    "ExternalSubsystemMultiplayerMessageReceivedEvent", "RaidStartEvent", "PartyStepEvent", "RaidFinishResultsEvent",
    "RaidGoalsCompleteEvent", "RaidMapGenerated", "PreRaidFinishResultsEvent", "TorchModifiedEvent", "PrisonerRescuedEvent",
    "QueueWaveLogicBarkEvent", "MaxPrestigeEvent", "RosterListHeroDDEffectEvent", "RosterListHeroDDEffectClearedEvent",
    "JournalPopupStartEvent", "HeroStartBarkEvent", "ActivityOpenedEvent", "ActivityFinishedEvent", "QuirkLockedEvent",
    "PositiveQuirkTreatedEvent", "NegativeQuirkTreatedEvent", "BuildingStateChangedEvent", "EstateCurrencyChangeEvent",
    "HeroDismissedEvent", "BuildingUpgradedEvent", "RealmInventoryChangedEvent", "HeroRecruitedEvent", "TownEventOnStartTownVisitEvent",
    "PreOnStartTownVisitEvent", "PostOnStartTownVisitEvent", "DistrictBuildingBuiltEvent", "PrestigeUpdatedEvent",
    "PlayFabAchievementsUpdatedEvent", "PrestigeAndPlayFabAchievementsUpdatedEvent", "ArenaUnlocksUpdatedEvent",
    "TutorialPopupStartEvent", "TutorialPopupFinishEvent", "ResidentOccupiesActivityEvent", "ActivitySlotTakenEvent",
    "ActivityUnconfirmedSlotCountEvent", "UpdateHeroStressEvent", "RosterListRandomBarkEvent", "StageCoachBarkEvent"
};
const char* const kQueryTypes[] = {
    "CampingPointBuffQuery", "CurioInteractionBuffQuery", "IsDisabledQuery", "InventoryExtraStackingLimitQuery",
    "InventoryReplacementEffectIdQuery", "LootDarknessBuffQuery", "TownGoldInterestBuffQuery", "TownVisitIdleStressBuffQuery",
    "ProvisionSupplyBuffQuery", "ProvisionIsItemTooltipsEnabledQuery", "FindNonRosterHeroesQuery"
};
const int kEventTypeCount = static_cast<int>(std::size(kEventTypes));
char g_eventNames[std::size(kEventTypes)][kClassNameStride];
char g_queryNames[std::size(kQueryTypes)][kQueryClassNameStride];

struct MappedExe {
    HMODULE module = nullptr;
    ddc::game::Addresses addr;
    const std::uint8_t* image = nullptr;
    std::size_t size = 0;
    std::map<std::string, std::vector<const void*>> vtables;  // 修饰名 -> 虚表（-1 处的 COL 指向它，偏移 0 的主虚表）

    explicit MappedExe(const std::wstring& path)
    {
        module = LoadLibraryExW(path.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
        if (!module) {
            return;
        }
        ddc::game::ResolveReport report;
        ddc::game::Resolve(module, addr, report);
        for (std::size_t i = 0; i < std::size(kEventTypes); ++i) {
            strcpy_s(g_eventNames[i], kEventTypes[i]);
        }
        for (std::size_t i = 0; i < std::size(kQueryTypes); ++i) {
            strcpy_s(g_queryNames[i], kQueryTypes[i]);
        }
        addr.eventTypeCount = &kEventTypeCount;
        addr.eventClassNames = g_eventNames[0];
        addr.queryClassNames = g_queryNames[0];
        addr.queryTypeCount = static_cast<int>(std::size(kQueryTypes));
        image = reinterpret_cast<const std::uint8_t*>(module);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(image + reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew);
        size = nt->OptionalHeader.SizeOfImage;
        const auto* section = IMAGE_FIRST_SECTION(nt);
        for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
            if (std::memcmp(section->Name, ".rdata", 7) != 0) {
                continue;
            }
            const std::uintptr_t begin = Addr(image) + section->VirtualAddress;
            const std::uintptr_t end = begin + section->Misc.VirtualSize;
            for (std::uintptr_t p = begin; p + 8 <= end; p += 8) {
                const std::uintptr_t col = *reinterpret_cast<const std::uintptr_t*>(p);
                if (col < begin || col >= end || end - col < kRttiObjectLocatorSize) {
                    continue;
                }
                const auto* c = reinterpret_cast<const std::uint32_t*>(col);
                if (c[0] == 1 && c[1] == 0 && c[5] == col - Addr(image)) {
                    vtables[reinterpret_cast<const char*>(image + c[3] + kRttiTypeDescriptorName)].push_back(reinterpret_cast<const void*>(p + 8));
                }
            }
        }
    }
    ~MappedExe()
    {
        if (module) {
            FreeLibrary(module);
        }
    }
    MappedExe(const MappedExe&) = delete;
    MappedExe& operator=(const MappedExe&) = delete;

    // 类型 name（带不带命名空间都行）的对象的虚表，没有时 nullptr
    const void* VtableOf(const std::string& name) const
    {
        const auto it = vtables.lower_bound(".?AV" + name + "@");
        return it != vtables.end() && it->first.compare(0, 5 + name.size(), ".?AV" + name + "@") == 0 ? it->second.front() : nullptr;
    }
};

void TestRtti(const MappedExe& exe)
{
    using ddc::game::check::RttiIsA;
    std::vector<std::string> types(std::begin(kEventTypes), std::end(kEventTypes));
    types.insert(types.end(), std::begin(kQueryTypes), std::end(kQueryTypes));
    CHECK(types.size() == 102);
    std::vector<std::pair<std::string, const void*>> objects;
    for (const auto& name : types) {
        if (const void* vt = exe.VtableOf(name)) {
            objects.push_back({ name, vt });
        }
    }
    int own = 0, others = 0;
    for (const auto& [name, vt] : objects) {
        own += RttiIsA(exe.image, exe.size, vt, ".?AV" + name + "@") ? 1 : 0;
        for (const auto& type : types) {  // 事件类型之间没有继承：别的类型都不认
            others += type != name && RttiIsA(exe.image, exe.size, vt, ".?AV" + type + "@") ? 1 : 0;
        }
    }
    std::printf("  %zu 个类型，有虚表的 %zu 个，认得自己的 %d 个，认成别的 %d 次\n", types.size(), objects.size(), own, others);
    CHECK(objects.size() == 102 && own == static_cast<int>(objects.size()) && others == 0);

    const void* hero = exe.addr.heroVtable;
    CHECK(RttiIsA(exe.image, exe.size, hero, ".?AVHero@") && !RttiIsA(exe.image, exe.size, hero, ".?AVMonster@"));
    CHECK(RttiIsA(exe.image, exe.size, hero, ".?AVActor@"));  // 基类也算
    const std::string hero1 = ".?AVHero@";
    CHECK(!RttiIsA(exe.image, exe.size, nullptr, hero1) && !RttiIsA(exe.image, exe.size, reinterpret_cast<const void*>(5), hero1));
    CHECK(!RttiIsA(exe.image, exe.size, &hero, hero1));                                              // 映像外的地址
    CHECK(!RttiIsA(exe.image, exe.size, static_cast<const std::uint8_t*>(hero) + 8, hero1));         // 虚表的槽 1：-1 处是函数，不是 COL
    CHECK(!RttiIsA(exe.image, exe.size, exe.image + exe.size, hero1) && !RttiIsA(exe.image, exe.size, exe.image, hero1));
    CHECK(!RttiIsA(nullptr, exe.size, hero, hero1));

    const void* vtable = nullptr;
    const void* const object[2] = { hero, nullptr };
    CHECK(ddc::game::check::ReadVtable(object, &vtable) && vtable == hero);
    CHECK(!ddc::game::check::ReadVtable(nullptr, &vtable) && !ddc::game::check::ReadVtable(reinterpret_cast<const void*>(5), &vtable));
}

// ================================================================ 事件桥的护栏：假的 listener 列表，真的 events::System

namespace access = ddc::events::access;

// 游戏的 listener 列表（按类型序号一项），Add 追加一个表项
struct FakeList {
    std::uint8_t* first;
    std::uint8_t* last;
    std::uint8_t* end;
    std::uint64_t dirty;
};
static_assert(sizeof(FakeList) == kListDataSize);

constexpr int kFakeTypes = 128;
constexpr std::size_t kFakeEntries = 8;
std::uint8_t g_eventEntries[kFakeTypes][kFakeEntries * kListenerEntrySize];
std::uint8_t g_queryEntries[kFakeTypes][kFakeEntries * kQueryListenerEntrySize];
FakeList g_eventLists[kFakeTypes];
FakeList g_queryLists[kFakeTypes];

void ResetLists()
{
    std::memset(g_eventEntries, 0, sizeof(g_eventEntries));
    std::memset(g_queryEntries, 0, sizeof(g_queryEntries));
    for (int i = 0; i < kFakeTypes; ++i) {
        g_eventLists[i] = { g_eventEntries[i], g_eventEntries[i], g_eventEntries[i] + sizeof(g_eventEntries[i]), 0 };
        g_queryLists[i] = { g_queryEntries[i], g_queryEntries[i], g_queryEntries[i] + sizeof(g_queryEntries[i]), 0 };
    }
}

void FakeEventAdd(FakeList* list, void* listener)
{
    Put(list->last, kListenerEntryListener, listener);
    list->last[kListenerEntryActive] = 1;
    list->last += kListenerEntrySize;
}

void FakeQueryAdd(FakeList* list, void* listener)
{
    Put(list->last, kQueryListenerEntryListener, listener);
    list->last[kQueryListenerEntryActive] = 1;
    list->last += kQueryListenerEntrySize;
}

// 列表里活跃的 listener，按排序键从小到大（游戏派发前这样排）
std::vector<std::uint8_t*> Listeners(const FakeList& list, std::size_t stride, std::size_t listenerAt, std::size_t activeAt)
{
    std::vector<std::uint8_t*> out;
    for (std::uint8_t* e = list.first; e != list.last; e += stride) {
        if (e[activeAt]) {
            std::uint8_t* listener = nullptr;
            std::memcpy(&listener, e + listenerAt, sizeof(listener));
            out.push_back(listener);
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const std::uint8_t* a, const std::uint8_t* b) {
        std::int32_t x = 0, y = 0;
        std::memcpy(&x, a + kListenerPriority, 4);
        std::memcpy(&y, b + kListenerPriority, 4);
        return x < y;
    });
    return out;
}

using DoCallFn = int (*)(void* impl, const void* const* ppEvent);

void* ImplOf(std::uint8_t* listener)
{
    void* impl = nullptr;
    std::memcpy(&impl, listener + kListenerFunction + kStdFunctionImpl, sizeof(impl));
    return impl;
}

// 游戏派发一次：经 std::function 的实现虚表调用 _Do_call（槽 2），参数是指向「指向对象的指针」的指针
int CallListener(std::uint8_t* listener, const void* const* ppObject)
{
    void* impl = ImplOf(listener);
    return (*reinterpret_cast<DoCallFn* const*>(impl))[2](impl, ppObject);
}

int CallListener(std::uint8_t* listener, const void* object)
{
    return CallListener(listener, &object);
}

int g_received = 0;
std::int64_t g_lastInt = 0;

void DD_CALL CountEvent(DDEvent* ev, void*)
{
    ++g_received;
    (void)ev;
}

void DD_CALL SetPoints(DDEvent* ev, void*)
{
    ++g_received;
    access::GetInt(ev, "points", &g_lastInt);
    CHECK(access::SetInt(ev, "points", 42) == DD_EV_OK);
}

void DD_CALL SetFlag(DDEvent* ev, void*)
{
    ++g_received;
    CHECK(access::SetBool(ev, "flag", true) != DD_EV_OK);  // 只读
    CHECK(access::SetFloat(ev, "stress_relief", 8.0) == DD_EV_OK);
}

struct Bus {
    ddc::game::Addresses addr;
    ddc::hook::Engine hooks;
    void* eventRoot = nullptr;
    void* queryRoot = nullptr;
    FakeList* eventFirst = g_eventLists;
    FakeList* queryFirst = g_queryLists;
    std::vector<std::string> log;
    std::unique_ptr<ddc::events::System> system;
    const MappedExe& exe;
    std::uint64_t frame = 0;

    explicit Bus(const MappedExe& mapped) : exe(mapped)
    {
        ResetLists();
        addr = mapped.addr;
        eventRoot = &eventFirst;
        queryRoot = &queryFirst;
        addr.eventManager = &eventRoot;
        addr.queryDispatcher = &queryRoot;
        addr.listenerAdd = reinterpret_cast<void*>(&FakeEventAdd);
        addr.queryListenerAdd = reinterpret_cast<void*>(&FakeQueryAdd);
        ddc::events::SystemDeps deps;
        deps.addr = &addr;
        deps.hooks = &hooks;
        deps.mainThread = GetCurrentThreadId();
        deps.exe = mapped.module;
        deps.invoke = [](DDEventFn fn, DDEvent* ev, void* user, std::uint32_t) {
            fn(ev, user);
            return true;
        };
        deps.log = [this](int, const std::string& text) { log.push_back(text); };
        system = std::make_unique<ddc::events::System>(std::move(deps));
        system->OnAppReady();
    }

    void Frame() { system->FrameBoundary({}, ++frame, 0, false); }

    std::uint64_t On(const std::string& topic, DDEventFn fn, std::string* reason = nullptr)
    {
        return system->hub().Subscribe(1, topic, fn, nullptr, 0, DD_EVENT_SCOPE_PLUGIN, reason);
    }
    bool Available(const char* topic)
    {
        const auto* t = system->hub().Find(topic);
        return t && t->available;
    }
    int TypeId(const std::string& name, bool query) const
    {
        const int count = query ? addr.queryTypeCount : *addr.eventTypeCount;
        const char* names = query ? addr.queryClassNames : addr.eventClassNames;
        for (int i = 0; i < count; ++i) {
            if (name == names + static_cast<std::size_t>(i) * (query ? kQueryClassNameStride : kClassNameStride)) {
                return i;
            }
        }
        return -1;
    }
    std::vector<std::uint8_t*> EventListeners(const char* name) const
    {
        return Listeners(g_eventLists[TypeId(name, false)], kListenerEntrySize, kListenerEntryListener, kListenerEntryActive);
    }
    std::vector<std::uint8_t*> QueryListeners(const char* name) const
    {
        return Listeners(g_queryLists[TypeId(name, true)], kQueryListenerEntrySize, kQueryListenerEntryListener, kQueryListenerEntryActive);
    }
    bool Logged(const char* needle) const
    {
        return std::any_of(log.begin(), log.end(), [&](const std::string& l) { return l.find(needle) != std::string::npos; });
    }
};

struct alignas(8) Object {
    std::uint8_t b[0x180] = {};
    explicit Object(const void* vtable) { Put(b, 0, vtable); }
};

void TestDoCallGuard(const MappedExe& exe)
{
    const char* const kType = "BattleCreatedEvent";
    const Object good(exe.VtableOf(kType));
    const Object other(exe.VtableOf("BattleDestroyedEvent"));
    CHECK(exe.VtableOf(kType) && exe.VtableOf("BattleDestroyedEvent"));

    // 参数对：订阅者收到，映射来的语义主题也收到
    {
        CandidateMode cand;
        Bus bus(exe);
        CHECK(bus.On("native.BattleCreatedEvent", &CountEvent) && bus.On("battle.start", &CountEvent));
        bus.Frame();
        auto listeners = bus.EventListeners(kType);
        CHECK(listeners.size() == 1 && Records("ProtoListenerAdd", "listener_add_appends", true) == 1);
        if (listeners.empty()) {
            return;
        }
        g_received = 0;
        CHECK(CallListener(listeners[0], good.b) == 0 && g_received == 2);
        CHECK(Records("ProtoStdFuncDoCall", "do_call_payload_class", true) == 1 && Records("ProtoStdFuncDoCall", "do_call_payload_class", false) == 0);

        // this 不是我们的实现对象（复制了一份、空）：不处理，这个类型照常
        std::uint8_t copy[64];
        std::memcpy(copy, ImplOf(listeners[0]), sizeof(copy));
        const void* object = good.b;
        const DoCallFn doCall = (*reinterpret_cast<DoCallFn* const*>(ImplOf(listeners[0])))[2];
        CHECK(doCall(copy, &object) == 0 && doCall(nullptr, &object) == 0 && doCall(reinterpret_cast<void*>(5), &object) == 0 && g_received == 2);
        static bool first = true;  // 认不出类型时整个进程只写一次日志和记录
        CHECK(Records("ProtoStdFuncDoCall", "do_call_payload_class", false) == (first ? 1 : 0) && bus.Logged("this 不是 DDCore 的实现对象") == first);
        first = false;
        CHECK(CallListener(listeners[0], good.b) == 0 && g_received == 4 && bus.Available("native.BattleCreatedEvent"));
    }
    // 参数不对的几种：别的类型的对象、空、小整数、虚表是垃圾、参数本身不可读。都停用这个类型，主题不可用，别的类型不受影响
    const void* const garbage[2] = { reinterpret_cast<const void*>(0x1234567890ull), nullptr };
    struct Bad {
        const char* what;
        const void* object;
        const void* const* pp;  // 非空时直接作参数
    };
    for (const Bad& bad : { Bad{ "别的类型", other.b, nullptr }, Bad{ "空对象", nullptr, nullptr }, Bad{ "小整数", reinterpret_cast<const void*>(5), nullptr },
             Bad{ "虚表是垃圾", garbage, nullptr }, Bad{ "参数不可读", nullptr, reinterpret_cast<const void* const*>(0x10) },
             Bad{ "不可读的地址", reinterpret_cast<const void*>(0x1234567890ull), nullptr } }) {
        CandidateMode cand;
        Bus bus(exe);
        CHECK(bus.On("native.BattleCreatedEvent", &CountEvent) && bus.On("battle.start", &CountEvent) && bus.On("battle.end", &CountEvent));
        bus.Frame();
        auto listeners = bus.EventListeners(kType);
        auto ending = bus.EventListeners("BattleDestroyedEvent");
        CHECK(listeners.size() == 1 && ending.size() == 1);
        if (listeners.empty() || ending.empty()) {
            return;
        }
        g_received = 0;
        const int result = bad.pp ? CallListener(listeners[0], bad.pp) : CallListener(listeners[0], bad.object);
        const bool ok = result == 0 && g_received == 0 && !bus.Available("native.BattleCreatedEvent") && !bus.Available("battle.start") &&
            Records("ProtoStdFuncDoCall", "do_call_payload_class", false) == 1 && Records("ProtoStdFuncDoCall", "do_call_payload_class", true) == 0;
        CHECK(ok);
        if (!ok) {
            std::printf("  护栏没有按预期触发：%s（返回 %d，收到 %d 次）\n", bad.what, result, g_received);
        }
        std::string reason;
        CHECK(!bus.On("native.BattleCreatedEvent", &CountEvent, &reason) && reason.find("ProtoStdFuncDoCall") != std::string::npos);
        CHECK(!bus.On("battle.start", &CountEvent));
        CHECK(CallListener(listeners[0], good.b) == 0 && g_received == 0);  // 停用之后参数对了也不再处理
        bus.Frame();
        CHECK(bus.EventListeners(kType).empty());  // 帧边界注销
        CHECK(CallListener(ending[0], other.b) == 0 && g_received == 1 && bus.Available("battle.end"));
    }
    // 加载线程上触发：主题留到下一个帧边界才标成不可用
    {
        Bus bus(exe);
        CHECK(bus.On("native.BattleCreatedEvent", &CountEvent) != 0);
        bus.Frame();
        auto listeners = bus.EventListeners(kType);
        CHECK(listeners.size() == 1);
        if (listeners.empty()) {
            return;
        }
        struct Args {
            std::uint8_t* listener;
            const void* object;
        } args{ listeners[0], other.b };
        const HANDLE thread = CreateThread(nullptr, 0, [](void* p) -> DWORD {
            const auto* a = static_cast<Args*>(p);
            return static_cast<DWORD>(CallListener(a->listener, a->object));
        }, &args, 0, nullptr);
        CHECK(thread && WaitForSingleObject(thread, 10000) == WAIT_OBJECT_0);
        if (thread) {
            CloseHandle(thread);
        }
        CHECK(bus.Available("native.BattleCreatedEvent"));
        bus.Frame();
        CHECK(!bus.Available("native.BattleCreatedEvent") && bus.EventListeners(kType).empty());
    }
}

void TestQueryWrites(const MappedExe& exe)
{
    const char* const kType = "CampingPointBuffQuery";
    // 候选模式：前置探测、游戏自己的回调、DDCore 的 listener 依次跑
    const auto dispatch = [&](Bus& bus, Object& query, const std::vector<std::pair<std::size_t, std::uint32_t>>& gameWrites) {
        const auto listeners = bus.QueryListeners(kType);
        CHECK(listeners.size() == 2);
        if (listeners.size() != 2) {
            return;
        }
        CHECK(CallListener(listeners[0], query.b) == 0);
        for (const auto& [at, value] : gameWrites) {
            Put(query.b, at, value);
        }
        CHECK(CallListener(listeners[1], query.b) == 0);
    };
    CHECK(exe.VtableOf(kType) != nullptr);
    {
        CandidateMode cand;
        Bus bus(exe);
        CHECK(bus.On("query.CampingPointBuffQuery", &SetPoints) != 0);
        bus.Frame();
        g_received = 0;
        Object query(exe.VtableOf(kType));
        dispatch(bus, query, {});  // 没有对应的街区：游戏没有写，不记
        CHECK(Records("QyCampingPointBuff_points", "game_listener_writes", true) == 0 && Records("QyCampingPointBuff_points", "game_listener_writes", false) == 0);
        Object second(exe.VtableOf(kType));
        dispatch(bus, second, { { kQyCampingPointBuff_points, 4u } });
        CHECK(g_received == 2 && g_lastInt == 4);  // 排在游戏之后，看得到游戏写的值
        std::int32_t points = 0;
        std::memcpy(&points, second.b + kQyCampingPointBuff_points, 4);
        CHECK(points == 42);  // 写回
        CHECK(Records("QyCampingPointBuff_points", "game_listener_writes", true) == 1 && Records("QyCampingPointBuff_points", "game_listener_writes", false) == 0);
    }
    // 游戏写了可写字段以外的字节：不通过。压力缓解这个 Query 的 flag 是输入，游戏不写；写到它的位置就是偏移错了
    {
        CandidateMode cand;
        Bus bus(exe);
        CHECK(bus.On("query.TownVisitIdleStressBuffQuery", &SetFlag) != 0);
        bus.Frame();
        const auto listeners = bus.QueryListeners("TownVisitIdleStressBuffQuery");
        CHECK(listeners.size() == 2);
        if (listeners.size() == 2) {
            Object query(exe.VtableOf("TownVisitIdleStressBuffQuery"));
            CHECK(CallListener(listeners[0], query.b) == 0);
            Put(query.b, kQyTownVisitIdleStressBuff_flag, std::uint32_t{ 0x41210101 });
            CHECK(CallListener(listeners[1], query.b) == 0);
            CHECK(Records("QyTownVisitIdleStressBuff_stress_relief", "game_listener_writes", false) == 1 &&
                Records("QyTownVisitIdleStressBuff_stress_relief", "game_listener_writes", true) == 0);
            float relief = 0;
            std::memcpy(&relief, query.b + kQyTownVisitIdleStressBuff_stress_relief, 4);
            CHECK(relief == 8.0f);
            CHECK(CallListener(listeners[1], Object(exe.VtableOf(kType)).b) == 0);  // 别的 Query 的对象：停用，不写回
            CHECK(!bus.Available("query.TownVisitIdleStressBuffQuery"));
        }
    }
    // 比较规则本身
    using access::ComparePayload;
    using access::RawField;
    const std::vector<RawField> fields = { { 8, 4, true }, { 12, 1, false }, { 16, 8, true } };
    std::uint8_t before[24] = {}, after[24] = {};
    CHECK(!ComparePayload(before, after, sizeof(before), fields).any);
    after[0] = 1;  // +0 是虚表，不看
    CHECK(!ComparePayload(before, after, sizeof(before), fields).any);
    after[0] = 0;
    after[9] = 1;
    auto diff = ComparePayload(before, after, sizeof(before), fields);
    CHECK(diff.any && diff.verdicts.size() == 1 && diff.verdicts[0].field == 0 && diff.verdicts[0].pass && diff.outside.empty());
    after[12] = 1;  // 只读字段被写了
    diff = ComparePayload(before, after, sizeof(before), fields);
    CHECK(diff.verdicts.size() == 2 && !diff.verdicts[0].pass && !diff.verdicts[1].pass && !diff.outside.empty());
    after[12] = 0;
    after[13] = 1;  // 字段之间的空隙
    CHECK(!ComparePayload(before, after, sizeof(before), fields).verdicts[0].pass);
}

// ================================================================ 命中伤害的核对

void TestHitDamageProbe()
{
    int target = 0, other = 0;
    {
        CandidateMode cand;
        ddc::events::ArmHitDamageProbe(&target, 7.25f);
        ddc::events::CheckHitDamageProbe(&other, 7.25f);  // 别的 actor（护体等）：不是这一次
        CHECK(g_lines.empty());
        ddc::events::CheckHitDamageProbe(&target, 7.25f);
        CHECK(Records("HitDataScalarSize", "apply_hit_damage_arg", true) == 1 && Records("HitDataScalarSize", "apply_hit_damage_arg", false) == 0);
        ddc::events::CheckHitDamageProbe(&target, 3.0f);  // 只看第一次
        CHECK(g_lines.size() == 1);
    }
    {
        CandidateMode cand;
        ddc::events::ArmHitDamageProbe(&target, 7.25f);  // 字段是 double 时按 float 读到的位模式和参数不同
        ddc::events::CheckHitDamageProbe(&target, 9.0f);
        CHECK(Records("HitDataScalarSize", "apply_hit_damage_arg", false) == 1 && Records("HitDataScalarSize", "apply_hit_damage_arg", true) == 0);
        ddc::events::ArmHitDamageProbe(&target, 7.25f);
        ddc::events::CheckHitDamageProbe(&target, std::nextafter(7.25f, 8.0f));  // 差一个位模式也算不同
        CHECK(Records("HitDataScalarSize", "apply_hit_damage_arg", false) == 2);
    }
    {
        CandidateMode cand;
        ddc::events::ArmHitDamageProbe(&target, 0.0f);  // 0 和 NaN 看不出
        ddc::events::CheckHitDamageProbe(&target, 0.0f);
        ddc::events::ArmHitDamageProbe(&target, std::numeric_limits<float>::quiet_NaN());
        ddc::events::CheckHitDamageProbe(&target, 0.0f);
        ddc::events::ArmHitDamageProbe(&target, 5.0f);
        ddc::events::ClearHitDamageProbe();  // 没进槽位 50
        ddc::events::CheckHitDamageProbe(&target, 5.0f);
        CHECK(g_lines.empty());
    }
}

// ================================================================ 删除谓词的护栏：假的 actor，真的 Combat::BuffRemove

enum class Remove {
    Normal,      // 对每个元素调用谓词，匹配的删掉
    NeverCall,   // 实现指针或槽不对：一次都没调用
    WrongThis,   // this 不是我们的谓词
    Unaligned,   // 参数是元素中间的地址（值按寄存器传进来时的样子）
    Outside,     // 参数不在表里
    Unreadable,  // 小整数
    HalfWay,     // 只有第三个的参数不对
    Skip,        // 少调用一个
    Slack,       // 写到 std::function 之外
};
Remove g_removeMode = Remove::Normal;

using PredCall = bool (*)(void* impl, const std::uint8_t* entry);

// Actor 虚表槽 14 的样子（5CE600 → 5C46D0）：对 +ActorBuffGroup 的 vector 里每个元素调用谓词
bool FakeRemoveBuffs(std::uint8_t* actor, std::uint8_t* function)
{
    void* impl = nullptr;
    std::memcpy(&impl, function + kStdFunctionImpl, sizeof(impl));
    const PredCall pred = (*reinterpret_cast<PredCall* const*>(impl))[2];
    Vec3 table;
    std::memcpy(&table, actor + kActorBuffGroup, sizeof(table));
    auto* first = reinterpret_cast<std::uint8_t*>(table.first);
    auto* last = reinterpret_cast<std::uint8_t*>(table.last);
    auto* out = first;
    std::uint8_t other[64] = {};
    std::memcpy(other, impl, sizeof(void*));
    int index = 0;
    for (auto* e = first; e != last; e += kBuffEntrySize, ++index) {
        bool match = false;
        switch (g_removeMode) {
        case Remove::Normal:
        case Remove::Slack: match = pred(impl, e); break;
        case Remove::NeverCall: break;
        case Remove::WrongThis: match = pred(other, e); break;
        case Remove::Unaligned: match = pred(impl, e + 8); break;
        case Remove::Outside: match = pred(impl, last); break;
        case Remove::Unreadable: match = pred(impl, reinterpret_cast<const std::uint8_t*>(static_cast<std::uintptr_t>(index + 1))); break;
        case Remove::HalfWay: match = pred(impl, index == 2 ? e + 8 : e); break;
        case Remove::Skip: match = index > 0 && pred(impl, e); break;
        }
        if (!match) {
            if (out != e) {
                std::memmove(out, e, kBuffEntrySize);
            }
            out += kBuffEntrySize;
        }
    }
    const bool removed = out != last;
    table.last = Addr(out);
    std::memcpy(actor + kActorBuffGroup, &table, sizeof(table));
    if (g_removeMode == Remove::Slack) {
        function[kStdFunctionSize] = 1;
    }
    return removed;
}

void* g_heroVtable[64];
void* g_monsterVtable[64];

struct Arena {
    std::vector<std::uint8_t> entry = std::vector<std::uint8_t>(kEntryHero + 0x1400);
    std::vector<std::uint8_t> buffs;
    std::vector<std::uintptr_t> roster;
    std::vector<std::uint8_t> campaign = std::vector<std::uint8_t>(0x800);
    void* campaignGlobal = nullptr;
    ddc::game::Addresses addr;
    std::vector<std::string> log;
    std::unique_ptr<ddc::combat::Combat> combat;
    DDActorRef hero{};

    explicit Arena(int entries)
    {
        g_heroVtable[kSlotRemoveBuffs] = reinterpret_cast<void*>(&FakeRemoveBuffs);
        std::uint8_t* actor = entry.data() + kEntryHero;
        Put(actor, 0, static_cast<void*>(g_heroVtable));
        Put(actor, kHeroId, std::uint32_t{ 12 });
        buffs.resize(static_cast<std::size_t>(entries) * kBuffEntrySize);
        for (int i = 0; i < entries; ++i) {
            std::uint8_t* e = buffs.data() + static_cast<std::size_t>(i) * kBuffEntrySize;
            Put(e, kBuffEntryGuid, static_cast<std::uint32_t>(100 + i));
            PutString(e, kBuffEntryInstance + kInstId, kGameTextCap, i % 2 ? "odd" : "even");
            Put(e, kBuffEntryInstance + kInstIdHash, judge::GameHash(i % 2 ? "odd" : "even"));
        }
        Put(actor, kActorBuffGroup, VecOf(buffs.data(), buffs.size()));
        roster = { Addr(entry.data()) };
        Put(campaign.data(), kRosterHeroes, VecOf(roster.data(), roster.size() * sizeof(void*)));
        campaignGlobal = campaign.data();
        addr.heroVtable = g_heroVtable;
        addr.monsterVtable = g_monsterVtable;
        addr.campaignCurrent = reinterpret_cast<void* volatile*>(&campaignGlobal);
        ddc::combat::CombatDeps deps;
        deps.addr = &addr;
        deps.mainThread = GetCurrentThreadId();
        deps.log = [this](int, const std::string& text) { log.push_back(text); };
        deps.actorEnv = [this] {
            ddc::game::ActorEnv env;
            env.heroVtable = g_heroVtable;
            env.monsterVtable = g_monsterVtable;
            env.campaignCurrent = &campaignGlobal;
            env.campaignActive = true;
            env.campaignSerial = 1;
            return env;
        };
        deps.inFrameBody = [] { return true; };
        deps.campaignActive = [] { return true; };
        deps.loadingNow = [] { return false; };
        combat = std::make_unique<ddc::combat::Combat>(std::move(deps));
        hero.size = sizeof(hero);
        hero.kind = DD_ACTOR_HERO;
        hero.id = 12;
        hero.campaign_serial = 1;
    }
    std::uint32_t RemoveOdd(DDCombatOpResult* out)
    {
        ddc::combat::RemoveRequest r;
        r.actor = hero;
        r.spec.match = DD_BUFF_BY_ID;
        r.text = "odd";
        *out = {};
        out->size = sizeof(*out);
        return combat->BuffRemove(1, std::move(r), out);
    }
    std::size_t Count() const
    {
        Vec3 v;
        std::memcpy(&v, entry.data() + kEntryHero + kActorBuffGroup, sizeof(v));
        return (v.last - v.first) / kBuffEntrySize;
    }
    bool Logged(const char* needle) const
    {
        return std::any_of(log.begin(), log.end(), [&](const std::string& l) { return l.find(needle) != std::string::npos; });
    }
};

void TestRemovePredicate()
{
    const char* const kArg = "predicate_arg_in_table";
    DDCombatOpResult result{};
    {
        CandidateMode cand;
        Arena a(5);
        g_removeMode = Remove::Normal;
        CHECK(a.RemoveOdd(&result) == DD_COMBAT_OK && result.count == 2 && a.Count() == 3);
        CHECK(Records("ProtoStdFuncDoCall", kArg, true) == 1 && Records("ProtoStdFuncDoCall", kArg, false) == 0);
        CHECK(Records("ProtoRemoveBuffs", "remove_matches_predicate", true) == 1 && Records("StdFunctionSize", "function_slack_untouched", true) == 1);
    }
    {
        CandidateMode cand;  // 表是空的：谓词本来就不会被调用，看不出，不记
        Arena a(0);
        CHECK(a.RemoveOdd(&result) == DD_COMBAT_OK && result.count == 0);
        CHECK(Records("ProtoStdFuncDoCall", kArg, true) == 0 && Records("ProtoStdFuncDoCall", kArg, false) == 0);
    }
    {
        CandidateMode cand;  // 一次都没被调用：不通过，不能当成「匹配 0 条」
        Arena a(5);
        g_removeMode = Remove::NeverCall;
        a.RemoveOdd(&result);
        CHECK(a.Count() == 5 && Records("ProtoStdFuncDoCall", kArg, false) == 1 && Records("ProtoStdFuncDoCall", kArg, true) == 0);
        CHECK(Records("ProtoRemoveBuffs", "remove_matches_predicate", true) == 0 && a.Logged("没有调用删除谓词"));
    }
    {
        CandidateMode cand;  // 少调用一个：没有错得能下结论，也不算通过
        Arena a(5);
        g_removeMode = Remove::Skip;
        CHECK(a.RemoveOdd(&result) == DD_COMBAT_OK);
        CHECK(Records("ProtoStdFuncDoCall", kArg, false) == 0 && Records("ProtoStdFuncDoCall", kArg, true) == 0);
    }
    for (const Remove mode : { Remove::WrongThis, Remove::Unaligned, Remove::Outside, Remove::Unreadable }) {
        CandidateMode cand;
        Arena a(5);
        g_removeMode = mode;
        CHECK(a.RemoveOdd(&result) == DD_COMBAT_E_UNAVAILABLE && a.Count() == 5);  // 一条都没删
        CHECK(Records("ProtoStdFuncDoCall", kArg, false) == 1 && Records("ProtoStdFuncDoCall", kArg, true) == 0);
        g_removeMode = Remove::Normal;
        CHECK(a.RemoveOdd(&result) == DD_COMBAT_E_UNAVAILABLE && a.Count() == 5);  // 之后一直停用，说的是真正的原因
        CHECK(result.message && std::strstr(result.message, "ProtoStdFuncDoCall") && !std::strstr(result.message, "StdFunctionSize"));
    }
    {
        Arena a(5);  // 中途才不对：触发之前匹配的 1 条已经交给游戏删除，日志写明条数；之后的参数即使对也不再匹配
        g_removeMode = Remove::HalfWay;
        CHECK(a.RemoveOdd(&result) == DD_COMBAT_E_UNAVAILABLE && a.Count() == 4 && a.Logged("已经匹配、交给游戏删除的有 1 条"));
    }
    {
        Arena a(5);  // 写到了 std::function 之外：这一次照常，之后停用
        g_removeMode = Remove::Slack;
        CHECK(a.RemoveOdd(&result) == DD_COMBAT_OK && a.Count() == 3);
        g_removeMode = Remove::Normal;
        CHECK(a.RemoveOdd(&result) == DD_COMBAT_E_UNAVAILABLE && result.message && std::strstr(result.message, "StdFunctionSize"));
    }
    using ddc::combat::JudgePredicateCalls;
    using ddc::combat::PredicateVerdict;
    CHECK(JudgePredicateCalls(false, 5, 5) == PredicateVerdict::Pass && JudgePredicateCalls(false, 5, 0) == PredicateVerdict::Fail);
    CHECK(JudgePredicateCalls(false, 5, 4) == PredicateVerdict::Unknown && JudgePredicateCalls(false, 0, 0) == PredicateVerdict::Unknown);
    CHECK(JudgePredicateCalls(true, 5, 5) == PredicateVerdict::Fail);
    using ddc::combat::IsTableEntry;
    CHECK(IsTableEntry(0x1000, 0x1000, 0x1830, 0x418) && IsTableEntry(0x1418, 0x1000, 0x1830, 0x418));
    CHECK(!IsTableEntry(0x1830, 0x1000, 0x1830, 0x418) && !IsTableEntry(0x1008, 0x1000, 0x1830, 0x418) && !IsTableEntry(0xBE8, 0x1000, 0x1830, 0x418));
    CHECK(!IsTableEntry(0, 0, 0, 0x418) && !IsTableEntry(0x1000, 0x1000, 0x1830, 0));
}

// ================================================================ 写字符串的余量、设备名截断

void TestTextAndDevice()
{
    using ddc::combat::PutText;
    using ddc::combat::TextRoom;
    static_assert(TextRoom(0x04, 0x44) == 0x40 && TextRoom(0x04, 0x24) == 0x20 && TextRoom(0x44, 0x04) == 0 && TextRoom(0x44, 0x44) == 0);
    static_assert(TextRoom(0x04, 0x104) == kGameTextCap);  // 哈希离得远：最多写 GameTextCap
    char text[DD_COMBAT_TEXT] = {};
    std::memset(text, 'a', DD_COMBAT_TEXT - 1);
    const auto run = [&](std::size_t room, std::size_t hashAt) {
        std::vector<std::uint8_t> p(0x100, 0xEE);
        PutText(p.data(), 0x10, hashAt, room, text);
        return p;
    };
    // 字符串到哈希只有 0x20 字节：只写这么多，结尾是 0，哈希按写进去的算，后面的字节不动
    auto p = run(0x20, 0x30);
    CHECK(p[0x0F] == 0xEE && p[0x10] == 'a' && p[0x2E] == 'a' && p[0x2F] == 0 && p[0x34] == 0xEE);
    std::uint32_t hash = 0;
    std::memcpy(&hash, p.data() + 0x30, 4);
    CHECK(hash == judge::GameHash(std::string(0x1F, 'a')));
    p = run(0x40, 0x50);
    CHECK(p[0x4E] == 'a' && p[0x4F] == 0 && p[0x54] == 0xEE);
    p = run(0, 0x50);  // 没有余量：什么都不写
    CHECK(std::all_of(p.begin(), p.end(), [](std::uint8_t b) { return b == 0xEE; }));
    std::memcpy(text, "stun", 5);
    p = run(0x40, 0x50);
    std::memcpy(&hash, p.data() + 0x50, 4);
    CHECK(std::strcmp(reinterpret_cast<const char*>(p.data() + 0x10), "stun") == 0 && hash == judge::GameHash("stun") && p[0x4F] == 0);

    // 设备名填满了容量：按读不出处理
    using ddc::persist::DeviceNameTruncated;
    CHECK(!DeviceNameTruncated("", 8) && !DeviceNameTruncated("profile", 9) && DeviceNameTruncated("profile", 8) && DeviceNameTruncated("profile", 4));
    CHECK(DeviceNameTruncated("profile", 0));
    std::vector<std::uint8_t> device(0x400), manager(0x100);
    void* deviceAt = device.data();
    Put(manager.data(), kStorageProfileSlot, deviceAt);
    void* sm = manager.data();
    char name[kStorageDeviceNameCap * 2];
    const auto read = [&](const std::string& deviceName, std::size_t cap) {
        std::memset(device.data(), 0, device.size());
        std::memcpy(device.data() + kStorageDeviceName, deviceName.data(), deviceName.size());
        std::memset(name, 'z', sizeof(name));
        ddc::persist::ReadProfileDevice(&sm, name, cap);
        return std::string(name);
    };
    CHECK(read("profile_3", sizeof(name)) == "profile_3" && read("profile_3", kStorageDeviceNameCap) == "profile_3");
    CHECK(read(std::string(kStorageDeviceNameCap - 2, 'p'), sizeof(name)) == std::string(kStorageDeviceNameCap - 2, 'p'));
    CHECK(read(std::string(kStorageDeviceNameCap - 1, 'p'), sizeof(name)).empty());  // 恰好填满：分不出有没有被截断
    CHECK(read(std::string(kStorageDeviceNameCap + 9, 'p'), sizeof(name)).empty());
    CHECK(read("profile_3", 9).empty() && read("profile_3", 11) == "profile_3");
    sm = nullptr;
    CHECK(read("profile_3", sizeof(name)).empty());
}

// ================================================================ 插件发现：和逐级枚举目录的做法对照

// 逐级枚举 mods、创意工坊、extra_mods.cfg 的全部目录，每个 DLL 查 cfg（加载器的做法）。结果要和 DiscoverPlugins 相同
struct Walker {
    dd::common::DllConfig config;
    dd::common::DllConfigOrder order;
    std::vector<ddc::PluginCandidate> found;
    std::unordered_set<std::wstring> forcedNames;

    static std::wstring Lower(std::wstring text)
    {
        std::transform(text.begin(), text.end(), text.begin(), ::towlower);
        return text;
    }
    void Scan(const std::wstring& directory, bool force, const wchar_t* skip)
    {
        WIN32_FIND_DATAW fd;
        const HANDLE find = FindFirstFileW((directory + L"\\*").c_str(), &fd);
        if (find == INVALID_HANDLE_VALUE) {
            return;
        }
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
                continue;
            }
            const std::wstring full = directory + L"\\" + fd.cFileName;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (!skip || _wcsicmp(fd.cFileName, skip) != 0) {
                    Scan(full, force, nullptr);
                }
                continue;
            }
            const std::wstring name = Lower(fd.cFileName);
            if (!PathMatchSpecW(fd.cFileName, L"*.dll") || ddc::IsExcludedDllName(name)) {
                continue;
            }
            bool listed = false;
            if (!force && (forcedNames.count(name) || !dd::common::DllConfigEnabled(config, full, listed))) {
                continue;
            }
            if (name != L"ddcore.dll" && dd::common::DllIsNewProtocol(full.c_str())) {
                found.push_back({ full, fd.cFileName, force });
            }
            if (force) {
                forcedNames.insert(name);
            }
        } while (FindNextFileW(find, &fd));
        FindClose(find);
    }
    static std::vector<ddc::PluginCandidate> Run(const std::wstring& root)
    {
        Walker w;
        const std::wstring cfgPath = root + L"\\DDModLoader\\cfg\\DDModLoader.cfg";
        dd::common::LoadDllConfig(cfgPath, w.config);
        dd::common::LoadDllConfigOrder(cfgPath, w.order);
        w.Scan(root + L"\\mods\\DD Mod Lib", true, nullptr);
        w.Scan(root + L"\\mods", false, L"DD Mod Lib");
        const auto apps = std::filesystem::path(root).parent_path().parent_path();
        w.Scan((apps / L"workshop\\content\\262060").wstring(), false, nullptr);
        FILE* file = nullptr;
        _wfopen_s(&file, (root + L"\\DDModLoader\\cfg\\extra_mods.cfg").c_str(), L"r, ccs=UTF-8");
        if (file) {
            wchar_t line[4096];
            while (fgetws(line, 4096, file)) {
                std::wstring s = line;
                s.erase(0, s.find_first_not_of(L" \t"));
                while (!s.empty() && wcschr(L"\r\n", s.back())) {
                    s.pop_back();
                }
                while (!s.empty() && wcschr(L"\\/", s.back())) {
                    s.pop_back();
                }
                if (!s.empty()) {
                    w.Scan(s, false, nullptr);
                }
            }
            fclose(file);
        }
        // 加载器和 DDCore 都改成按 cfg 行序加载；这里模拟同样的排序
        std::stable_sort(w.found.begin(), w.found.end(),
            [&w](const ddc::PluginCandidate& a, const ddc::PluginCandidate& b) {
                if (a.forced != b.forced) return a.forced;
                if (a.forced) return false;
                return w.order.Find(a.path) < w.order.Find(b.path);
            });
        return std::move(w.found);
    }
};

// 顺序、路径（含大小写）、名字、是不是强制的都相同
bool SameCandidates(const std::vector<ddc::PluginCandidate>& a, const std::vector<ddc::PluginCandidate>& b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
        [](const ddc::PluginCandidate& x, const ddc::PluginCandidate& y) { return x.path == y.path && x.name == y.name && x.forced == y.forced; });
}

double Millis(const std::chrono::steady_clock::time_point& since)
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since).count();
}

void TestDiscovery()
{
    wchar_t self[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    const std::filesystem::path plugin = std::filesystem::path(self).parent_path() / L"test_events.dll";  // 新协议插件（构建目录里的真文件）
    if (!FileExists(plugin.wstring())) {
        ++g_skipped;
        std::printf("  （跳过：构建目录里没有 test_events.dll，先 xmake build test_events）\n");
    } else {
        const std::filesystem::path top = TempDir(L"discovery");
        const std::filesystem::path root = top / L"steamapps\\common\\DarkestDungeon_Test";
        const std::filesystem::path workshop = top / L"steamapps\\workshop\\content\\262060";
        const std::filesystem::path extra = top / L"Extra Mods";
        std::filesystem::create_directories(root / L"DDModLoader\\cfg");
        const auto put = [&](const std::filesystem::path& at, bool isPlugin) {
            std::filesystem::create_directories(at.parent_path());
            if (isPlugin) {
                std::filesystem::copy_file(plugin, at, std::filesystem::copy_options::overwrite_existing);
            } else {
                FILE* f = nullptr;
                if (_wfopen_s(&f, at.c_str(), L"wb") == 0 && f) {
                    std::fputs("not a dll", f);
                    std::fclose(f);
                }
            }
        };
        std::string cfg = "\xEF\xBB\xBF";
        const auto list = [&](bool on, const std::wstring& path) { cfg += (on ? "1|" : "0|") + Narrow(path) + "\r\n"; };
        const auto enable = [&](const std::filesystem::path& at, bool isPlugin = true) {
            put(at, isPlugin);
            list(true, at.wstring());
        };
        // 强制目录：不看 cfg，子目录也算，排除名单照样
        put(root / L"mods\\DD Mod Lib\\Lib_Plugin.dll", true);
        put(root / L"mods\\DD Mod Lib\\sub\\Nested.dll", true);
        put(root / L"mods\\DD Mod Lib\\DDCore.dll", true);
        put(root / L"mods\\DD Mod Lib\\old.dll", false);
        put(root / L"mods\\DD Mod Lib\\fmod64.dll", true);
        list(true, (root / L"mods\\DD Mod Lib\\Lib_Plugin.dll").wstring());  // 写了也不算第二次
        // mods：大小写、斜杠、次序、子目录、同名、排除名单、禁用、没列出、旧协议、不存在、目录名字像 DLL
        enable(root / L"mods\\Zeta\\zeta.dll");
        enable(root / L"mods\\alpha\\Alpha.DLL");
        enable(root / L"mods\\Beta\\deep\\er\\beta.dll");
        enable(root / L"mods\\Beta\\_underscore.dll");
        enable(root / L"mods\\Beta\\a.dll");
        enable(root / L"mods\\top level.dll");
        enable(root / L"mods\\中文 Mod\\插件.dll");
        enable(root / L"mods\\Same\\LIB_PLUGIN.dll");
        enable(root / L"mods\\Same\\OLD.dll");
        enable(root / L"mods\\Same\\SDL2.dll");
        enable(root / L"mods\\Same\\legacy.dll", false);
        enable(root / L"mods\\Same\\notadll.txt");
        enable(root / L"mods\\Folder.dll\\inner.dll");
        list(true, (root / L"mods\\Folder.dll").wstring());
        put(root / L"mods\\Off\\disabled.dll", true);
        list(false, (root / L"mods\\Off\\disabled.dll").wstring());
        put(root / L"mods\\Off\\unlisted.dll", true);
        put(root / L"mods\\Slash\\slash.dll", true);
        std::wstring slash = (root / L"mods\\Slash\\slash.dll").wstring();
        std::replace(slash.begin(), slash.end(), L'\\', L'/');
        std::transform(slash.begin(), slash.end(), slash.begin(), ::towupper);
        list(true, slash);
        // 磁盘上枚举不出这样的路径：通配符、..、短文件名的样子、结尾的点和空格、文件不存在
        list(true, (root / L"mods\\Off\\unliste?.dll").wstring());
        list(true, (root / L"mods\\Zeta").wstring() + L"\\..\\Off\\unlisted.dll");
        list(true, (root / L"mods\\Off\\unlisted.dll").wstring() + L".");
        list(true, (root / L"mods\\Off\\UNLIST~1.DLL").wstring());
        list(true, (root / L"mods\\Gone\\gone.dll").wstring());
        // 创意工坊、extra_mods.cfg 的目录（前面有空格、结尾有斜杠、正斜杠、不存在的、和 mods 重叠的）
        enable(workshop / L"123456\\Workshop.dll");
        put(workshop / L"99\\unlisted.dll", true);
        enable(extra / L"Pack\\extra.dll");
        enable(extra / L"DD Mod Lib\\not_forced.dll");  // 只有 mods 下的才是强制目录
        // 不在扫描的目录里：启用了也不算
        enable(root / L"elsewhere\\outside.dll");
        enable(top / L"steamapps\\common\\DarkestDungeon_Test2\\mods\\other.dll");
        const std::wstring cfgDir = (root / L"DDModLoader\\cfg").wstring();
        const auto write = [](const std::wstring& path, const std::string& text) {
            FILE* f = nullptr;
            CHECK(_wfopen_s(&f, path.c_str(), L"wb") == 0);
            if (f) {
                std::fwrite(text.data(), 1, text.size(), f);
                std::fclose(f);
            }
        };
        write(cfgDir + L"\\DDModLoader.cfg", cfg);
        std::wstring extraSlash = extra.wstring() + L"/";
        std::replace(extraSlash.begin(), extraSlash.end(), L'\\', L'/');

        const auto compare = [&](const char* what, std::size_t expected) {
            const auto old = Walker::Run(root.wstring());
            const auto now = ddc::DiscoverPlugins(root.wstring());
            const bool same = SameCandidates(old, now.candidates) && old.size() == expected;
            CHECK(same);
            if (!same) {
                std::printf("  %s：逐级枚举 %zu 个，DiscoverPlugins %zu 个，应当 %zu 个\n", what, old.size(), now.candidates.size(), expected);
                for (const auto& c : old) {
                    std::printf("    枚举 %s\n", Narrow(c.path).c_str());
                }
                for (const auto& c : now.candidates) {
                    std::printf("    发现 %s\n", Narrow(c.path).c_str());
                }
            }
            return now;
        };
        const auto has = [](const ddc::DiscoveryResult& r, const std::filesystem::path& at) {
            return std::any_of(r.candidates.begin(), r.candidates.end(), [&](const ddc::PluginCandidate& c) { return c.path == at.wstring(); });
        };
        auto r = compare("没有 extra_mods.cfg", 2 + 9 + 1);
        CHECK(has(r, root / L"mods\\alpha\\Alpha.DLL") && has(r, root / L"mods\\Slash\\slash.dll"));  // 路径是磁盘上的写法
        CHECK(has(r, workshop / L"123456\\Workshop.dll") && !has(r, extra / L"Pack\\extra.dll"));
        CHECK(!has(r, root / L"mods\\Off\\unlisted.dll") && !has(r, root / L"mods\\Off\\disabled.dll") && !has(r, root / L"elsewhere\\outside.dll"));
        const auto noted = [&](const wchar_t* why, const std::filesystem::path& at) {
            const std::wstring want = dd::common::NormalizeDllConfigPath(at.wstring());
            return std::any_of(r.notes.begin(), r.notes.end(), [&](const std::wstring& n) {
                return n.find(why) != std::wstring::npos && dd::common::NormalizeDllConfigPath(n).find(want) != std::wstring::npos;
            });
        };
        CHECK(noted(L"前置目录已有同名", root / L"mods\\Same\\LIB_PLUGIN.dll") && noted(L"发现新协议插件", root / L"mods\\Zeta\\zeta.dll"));
        CHECK(noted(L"文件不存在", root / L"mods\\Gone\\gone.dll") && noted(L"文件不存在", root / L"elsewhere\\outside.dll"));
        CHECK(!noted(L"文件不存在", root / L"mods\\Zeta\\zeta.dll") && !noted(L"文件不存在", root / L"mods\\DD Mod Lib\\Lib_Plugin.dll"));
        CHECK(!noted(L"前置目录已有同名", root / L"mods\\DD Mod Lib\\Lib_Plugin.dll"));  // 强制目录里的写进 cfg 也只算一次，不报同名

        write(cfgDir + L"\\extra_mods.cfg", "\xEF\xBB\xBF  " + Narrow(extraSlash) + "\r\n\r\n" + Narrow((top / L"nosuch").wstring()) + "\\\r\n");
        r = compare("有 extra_mods.cfg", 2 + 9 + 1 + 2);
        // 目录重叠时同一个 DLL 出现两次，和逐级枚举一样
        write(cfgDir + L"\\extra_mods.cfg", Narrow((root / L"mods\\Beta").wstring()) + "\r\n");
        compare("和 mods 重叠", 2 + 9 + 1 + 3);
        DeleteFileW((cfgDir + L"\\DDModLoader.cfg").c_str());
        compare("没有 DDModLoader.cfg", 2);
        std::filesystem::remove_all(top);
    }

    // 真实安装（只读）：两种做法找到的插件相同，顺便看耗时
    if (GetFileAttributesW((std::wstring(kGameDir) + L"\\mods").c_str()) == INVALID_FILE_ATTRIBUTES) {
        ++g_skipped;
        std::printf("  （跳过：没有 %ls\\mods）\n", kGameDir);
        return;
    }
    auto at = std::chrono::steady_clock::now();
    const auto now = ddc::DiscoverPlugins(kGameDir);
    const double fast = Millis(at);
    at = std::chrono::steady_clock::now();
    const auto old = Walker::Run(kGameDir);
    const double slow = Millis(at);
    std::printf("  真实安装：插件 %zu 个，DiscoverPlugins %.1f ms，逐级枚举 %.1f ms\n", now.candidates.size(), fast, slow);
    CHECK(SameCandidates(old, now.candidates));
}

// 先把之前的输出写出去：测试崩溃时看得出在哪一节
void Section(const std::string& title)
{
    std::printf("== %s\n", title.c_str());
    std::fflush(stdout);
}

}  // namespace

Totals Run()
{
    Section("候选版本的判断规则（事件负载、Buff 库、effect map、技能表）");
    TestPayloadJudge();
    TestBuffLibrary();
    TestEffectMap();
    TestSkillTablesAndIdle();
    Section("启用列表、设备名、字符串余量");
    TestUgc();
    TestTextAndDevice();
    Section("删除谓词的护栏、命中伤害的核对");
    TestRemovePredicate();
    TestHitDamageProbe();
    for (const wchar_t* relative : kExes) {
        const std::wstring path = std::wstring(kGameDir) + relative;
        Section("RTTI 检查、事件桥的护栏（" + Narrow(relative + 1) + "）");
        if (!FileExists(path)) {
            ++g_skipped;
            std::printf("  （跳过：没有 %ls）\n", path.c_str());
            continue;
        }
        const MappedExe exe(path);
        CHECK(exe.module && exe.addr.eventTypeCount && exe.addr.heroVtable);
        if (exe.module && exe.addr.eventTypeCount && exe.addr.heroVtable) {
            TestRtti(exe);
            TestDoCallGuard(exe);
            TestQueryWrites(exe);
        }
    }
    Section("插件发现（和逐级枚举对照）");
    TestDiscovery();
    return { g_checks, g_failures, g_skipped };
}

}  // namespace guardtest
