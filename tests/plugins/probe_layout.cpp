// probe_layout：候选版本的布局探针（U1 修复 FE，审核 C 的阻断 1；ADR 0036「候选版本」）。
//
// DDCore 按候选版本运行时（repair --apply 之后、accept 之前的新 exe，在测试目录里），遍历游戏自己的数据结构，对 layout.inc 里没有
// 静态依据的项（check=NONE）做合理性检查，每条结论写一行结构化记录（LAYOUT-RECORD，格式见 layout_record.h、core/src/candidate.h），
// 写进 DDModLoader\log\probe_layout.log。不是候选模式时只写一行说明，什么都不做。只读内存（SEH 保护），不装 hook、不调用游戏函数。
//
// 地址：用和 DDCore 同一份的 core/src/game/layout_check.cpp 在运行中的映像上重新解析 signatures.inc（只用数据类的特征码），
// 常量取自 layout.h，所以检查的就是这个构建里的清单。
//
// 什么时候检查什么（项和检查名的完整对照在 tools/ddupdate/records.py 的 COVERAGE）：
//   主菜单（AssetsReady 之后 5 秒）：
//     Hero/Monster 虚表 -1 处的 RTTI（COL、TypeDescriptor、CHD、BCD 的字段按 Rtti*Size 的位置都指向合法的结构）
//     已安装的 UGC 列表（UserServices +UserServicesInstalled 的 vector<UGC*>，每个 UGC 的目录、名字、来源在容量里以 0 结尾）
//   进存档之后（CampaignLoad 之后 3 秒，加载线程跑完再读）：
//     启用列表（键名 applied_ugcs_1_0、UGCId 的步长和字段）
//     名册（Roster::Entry 里内嵌的 Hero、hero id、生命和压力、职业 id、英雄职业的技能表）
//     Buff 库（键等于 id 的游戏哈希、stat 和 sub_type、标量和 bool 字段、联机 map 的头节点）
//     Buff 库里位置型字段的区分检查（U1 第四轮修复续 FI）：id 的哈希等于键、id 的哈希字段等于键、sub_type 的哈希等于它的哈希字段，
//       和游戏本体的 shared/buffs/*.buffs.json 逐项对照 amount、两个 remove_* 标志、sub_type
//     effect map（键等于名字的游戏哈希、target、几个 bool 字段）
//     英雄身上的 buff 表（组 guid 小于下一个 guid、互不相同）
//   地牢里不在战斗中：Battle 的状态是 bs_none（0）
//   战斗中：怪物职业的技能表
// 用法见 docs/11-candidate-scenario.md（rig.py deploy candidate，rig.py run --candidate）。

#include "layout_record.h"

#include "../../core/src/game/layout.h"

#include <dd/dd.hpp>

#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <cstdlib>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

namespace check = ddc::game::check;
using namespace ddc::game::layout;

dd::Runtime g_dd;
layoutrec::Recorder g_records;
std::uintptr_t g_base = 0;
std::vector<check::SigResult> g_sigs;
bool g_campaignDone = false;
bool g_battleDone = false;
bool g_dungeonDone = false;

// ---- 安全读取 ----

bool ReadBytes(std::uintptr_t address, void* out, std::size_t size)
{
    if (address < 0x10000) {
        return false;
    }
    __try {
        std::memcpy(out, reinterpret_cast<const void*>(address), size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

template <class T>
bool Rd(std::uintptr_t address, T* out)
{
    return ReadBytes(address, out, sizeof(T));
}

template <class T>
T RdOr(std::uintptr_t address, T fallback = T{})
{
    T value{};
    return Rd(address, &value) ? value : fallback;
}

// 定长字符串字段：在 cap 字节里以 0 结尾、非空、可打印（ASCII 可见字符或 UTF-8 的高位字节）。返回是否合格，text 是内容
bool FixedString(std::uintptr_t address, std::size_t cap, std::string* text, bool allowEmpty = false)
{
    text->clear();
    std::vector<char> buffer(cap);
    if (!ReadBytes(address, buffer.data(), cap)) {
        return false;
    }
    const std::size_t length = strnlen(buffer.data(), cap);
    if (length >= cap || (length == 0 && !allowEmpty)) {
        return false;
    }
    for (std::size_t i = 0; i < length; ++i) {
        const auto c = static_cast<unsigned char>(buffer[i]);
        if (c < 0x20 || c == 0x7F) {
            return false;
        }
    }
    text->assign(buffer.data(), length);
    return true;
}

// vector 的 first/last（StdVectorFirst、StdVectorLast）：first <= last，长度是 stride 的整数倍、不超过 limit 个
bool Vector(std::uintptr_t vec, std::size_t stride, std::size_t limit, std::uintptr_t* first, std::size_t* count)
{
    std::uintptr_t a = 0, b = 0;
    if (!Rd(vec + kStdVectorFirst, &a) || !Rd(vec + kStdVectorLast, &b) || b < a || (a == 0 && b != 0) || (b - a) % stride != 0 ||
        (b - a) / stride > limit) {
        return false;
    }
    *first = a;
    *count = (b - a) / stride;
    return true;
}

std::uint32_t GameHash(const std::string& text)
{
    std::uint32_t h = 0;
    for (const char c : text) {
        h = h * kGameHashMul + static_cast<unsigned char>(c);
    }
    return h;
}

// 解析出的地址（运行中的映像），特征码失效时 0
std::uintptr_t Address(const char* id)
{
    const int index = check::FindSig(id);
    if (index < 0 || static_cast<std::size_t>(index) >= g_sigs.size() || !g_sigs[static_cast<std::size_t>(index)].ok ||
        !g_sigs[static_cast<std::size_t>(index)].hasResolved) {
        return 0;
    }
    return g_base + g_sigs[static_cast<std::size_t>(index)].resolved;
}

std::string Hex(std::uintptr_t value)
{
    char text[32];
    std::snprintf(text, sizeof(text), "0x%llX", static_cast<unsigned long long>(value));
    return text;
}

void Rec(const char* item, const char* check, const std::string& observed, bool pass)
{
    g_records.Record(item, check, observed, pass);
}

// ---- 主菜单 ----

// 虚表 -1 处的 COL：signature 1、pSelf（+0x14，COL 有 RttiObjectLocatorSize 字节）等于自己的 RVA；TypeDescriptor 的名字在
// +RttiTypeDescriptorName；CHD（RttiClassHierarchySize 字节，最后一个字段 pBaseClassArray 在 +0xC）的基类个数合理；每个 BCD
// （RttiBaseClassDescriptorSize 字节，最后一个字段 pClassDescriptor 在 +0x18）的 TypeDescriptor 名字以 .?AV 开头、
// pClassDescriptor 指回一个 CHD
void CheckRtti(const char* vtableSig, const char* expectName)
{
    const std::uintptr_t vtable = Address(vtableSig);
    std::uintptr_t col = 0;
    if (!vtable || !Rd(vtable - 8, &col)) {
        return;
    }
    const auto u32 = [](std::uintptr_t a) { return RdOr<std::uint32_t>(a, 0xFFFFFFFF); };
    const std::uint32_t colRva = static_cast<std::uint32_t>(col - g_base);
    const bool colOk = u32(col) == 1 && u32(col + kRttiObjectLocatorSize - 4) == colRva;
    std::string name;
    const std::uintptr_t td = g_base + u32(col + 12);
    const bool tdOk = FixedString(td + kRttiTypeDescriptorName, 0x100, &name) && name == expectName;
    const std::uintptr_t chd = g_base + u32(col + 16);
    const std::uint32_t bases = u32(chd + 8);
    const std::uintptr_t array = g_base + u32(chd + kRttiClassHierarchySize - 4);
    bool bcdOk = bases >= 1 && bases < 64;
    std::string bcdNames;
    for (std::uint32_t i = 0; bcdOk && i < bases; ++i) {
        const std::uintptr_t bcd = g_base + u32(array + 4 * i);
        std::string base;
        const std::uintptr_t bcdChd = g_base + u32(bcd + kRttiBaseClassDescriptorSize - 4);
        bcdOk = FixedString(g_base + u32(bcd) + kRttiTypeDescriptorName, 0x100, &base) && base.rfind(".?AV", 0) == 0 &&
            u32(bcd + 4) < 64 && u32(bcdChd + 8) >= 1 && u32(bcdChd + 8) < 64;
        if (i < 3) {
            bcdNames += (i ? "、" : "") + base;
        }
    }
    const std::string text = std::string(vtableSig) + " 的 COL " + Hex(colRva) + "：signature/pSelf " + (colOk ? "对" : "不对") + "，类型名 '" + name +
        "'，基类 " + std::to_string(bases) + " 个（" + bcdNames + "）";
    Rec("RttiObjectLocatorSize", "vtable_col_walk", text, colOk);
    Rec("RttiTypeDescriptorName", "vtable_col_walk", text, colOk && tdOk);
    Rec("RttiClassHierarchySize", "vtable_col_walk", text, colOk && bcdOk);
    Rec("RttiBaseClassDescriptorSize", "vtable_col_walk", text, colOk && bcdOk);
}

void CheckInstalledUgc()
{
    const std::uintptr_t servicesGlobal = Address("UserServices");
    std::uintptr_t services = 0;
    if (!servicesGlobal || !Rd(servicesGlobal, &services) || !services) {
        return;
    }
    std::uintptr_t first = 0;
    std::size_t count = 0;
    const bool vecOk = Vector(services + kUserServicesInstalled, sizeof(void*), 4096, &first, &count);
    Rec("StdVectorFirst", "vector_first_last", "已安装 UGC 的 vector：" + std::string(vecOk ? "first <= last，" + std::to_string(count) + " 项" : "不合法"),
        vecOk);
    Rec("StdVectorLast", "vector_first_last", "已安装 UGC 的 vector：" + std::string(vecOk ? std::to_string(count) + " 项" : "不合法"), vecOk);
    if (!vecOk || count == 0) {
        Rec("UserServicesInstalled", "installed_ugc_paths", vecOk ? "已安装的 UGC 是 0 个，看不出来" : "已安装 UGC 的 vector 不合法", false);
        return;
    }
    std::size_t pathsOk = 0, idsOk = 0;
    std::string sample;
    for (std::size_t i = 0; i < count; ++i) {
        const std::uintptr_t ugc = RdOr<std::uintptr_t>(first + i * sizeof(void*));
        std::string path, name, source;
        const bool p = FixedString(ugc + kUgcPath, kUgcPathCap, &path);
        const bool exists = p && GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES;
        const bool id = FixedString(ugc + kUgcObjectId, kUgcIdNameCap, &name) &&
            FixedString(ugc + kUgcObjectId + kUgcIdSource, kUgcIdSourceCap, &source);
        pathsOk += exists ? 1 : 0;
        idsOk += id ? 1 : 0;
        if (sample.empty() && exists && id) {
            sample = "'" + name + "'（" + source + "）在 " + path;
        }
    }
    const std::string text = std::to_string(count) + " 个 UGC：目录存在 " + std::to_string(pathsOk) + " 个，名字和来源合格 " + std::to_string(idsOk) +
        " 个；例：" + sample;
    Rec("UserServicesInstalled", "installed_ugc_paths", text, pathsOk == count && idsOk == count);
    Rec("UgcPath", "installed_ugc_paths", text, pathsOk == count);
    Rec("UgcPathCap", "installed_ugc_paths", text, pathsOk == count);
    Rec("UgcObjectId", "installed_ugc_ids", text, idsOk == count);
    Rec("UgcIdNameCap", "installed_ugc_ids", text, idsOk == count);
    Rec("UgcIdSource", "installed_ugc_ids", text, idsOk == count);
    Rec("UgcIdSourceCap", "installed_ugc_ids", text, idsOk == count);
}

void MenuChecks()
{
    CheckRtti("HeroVtable", ".?AVHero@@");
    CheckRtti("MonsterVtable", ".?AVMonster@@");
    CheckInstalledUgc();
    g_dd.log().info("主菜单的检查做完了");
}

// ---- 存档里 ----

void CheckAppliedUgc()
{
    const std::uintptr_t applied = Address("AppliedUgcVector");
    if (!applied) {
        return;
    }
    std::string key;
    const bool keyOk = FixedString(applied - kUgcListKeyOffset, kUgcListKeyCap, &key) && key == "applied_ugcs_1_0";
    Rec("UgcListKeyOffset", "applied_list_key", "vector 之前 " + Hex(kUgcListKeyOffset) + " 字节的键名 '" + key + "'", keyOk);
    Rec("UgcListKeyCap", "applied_list_key", "键名 '" + key + "' 在容量里以 0 结尾", keyOk);
    std::uintptr_t first = 0;
    std::size_t count = 0;
    if (!Vector(applied, kUgcIdSize, 1024, &first, &count)) {
        Rec("UgcIdSize", "applied_list_entries", "启用列表的长度不是 UgcIdSize 的整数倍", false);
        return;
    }
    std::size_t ok = 0;
    for (std::size_t i = 0; i < count; ++i) {
        std::string name, source;
        ok += FixedString(first + i * kUgcIdSize, kUgcIdNameCap, &name) && FixedString(first + i * kUgcIdSize + kUgcIdSource, kUgcIdSourceCap, &source)
            ? 1 : 0;
    }
    if (count > 0) {
        Rec("UgcIdSize", "applied_list_entries", "启用列表 " + std::to_string(count) + " 项，名字和来源合格 " + std::to_string(ok) + " 项", ok == count);
    }
}

void CheckHeroClass(std::uintptr_t cls, std::size_t* skills, std::size_t* bad, std::string* sample)
{
    const auto checkSkill = [&](std::uintptr_t skill) {
        std::string id, type;
        const std::int32_t level = RdOr<std::int32_t>(skill + kSkillLevel, -100);
        const std::uint8_t friendly = RdOr<std::uint8_t>(skill + kSkillFriendly, 0xFF);
        const bool ok = FixedString(skill + kSkillId, kGameTextCap, &id) && FixedString(skill + kSkillType, kGameTextCap, &type, true) &&
            level >= 0 && level <= 10 && friendly <= 1;
        ++*skills;
        *bad += ok ? 0 : 1;
        if (sample->empty() && ok) {
            *sample = "'" + id + "' 等级 " + std::to_string(level) + " 类型 '" + type + "' friendly " + std::to_string(friendly);
        }
    };
    std::uintptr_t first = 0;
    std::size_t count = 0;
    if (!Vector(cls + kHeroClassSkills, kStdVectorSize, 256, &first, &count)) {
        ++*bad;
        return;
    }
    for (std::size_t i = 0; i < count; ++i) {
        std::uintptr_t a = 0;
        std::size_t n = 0;
        if (!Vector(first + i * kStdVectorSize, kHeroSkillSize, 64, &a, &n)) {
            ++*bad;
            continue;
        }
        for (std::size_t k = 0; k < n; ++k) {
            checkSkill(a + k * kHeroSkillSize);
        }
    }
    if (Vector(cls + kHeroClassMoveSkills, kHeroSkillSize, 64, &first, &count)) {
        for (std::size_t k = 0; k < count; ++k) {
            checkSkill(first + k * kHeroSkillSize);
        }
    } else {
        ++*bad;
    }
}

void CheckRoster()
{
    const std::uintptr_t campaignGlobal = Address("CampaignCurrent");
    const std::uintptr_t heroVtable = Address("HeroVtable");
    std::uintptr_t campaign = 0;
    if (!campaignGlobal || !heroVtable || !Rd(campaignGlobal, &campaign) || !campaign) {
        return;
    }
    std::uintptr_t first = 0;
    std::size_t count = 0;
    if (!Vector(campaign + kRosterHeroes, sizeof(void*), 1024, &first, &count) || count == 0) {
        Rec("EntryHero", "roster_entry_hero", "名册的 vector 不合法或是空的", false);
        return;
    }
    std::size_t heroes = 0, valuesOk = 0, classesOk = 0, skills = 0, badSkills = 0;
    std::set<std::uint32_t> ids;
    std::string sample, skillSample;
    for (std::size_t i = 0; i < count; ++i) {
        const std::uintptr_t entry = RdOr<std::uintptr_t>(first + i * sizeof(void*));
        const std::uintptr_t hero = entry + kEntryHero;
        if (!entry || RdOr<std::uintptr_t>(hero) != heroVtable) {
            continue;
        }
        ++heroes;
        const std::uint32_t id = RdOr<std::uint32_t>(hero + kHeroId, 0xFFFFFFFF);
        const float hp = RdOr<float>(hero + kActorHp, NAN);
        const float stress = RdOr<float>(hero + kActorStress, NAN);
        const bool values = id < 1000000 && ids.insert(id).second && std::isfinite(hp) && hp >= 0.0f && hp < 10000.0f && std::isfinite(stress) &&
            stress >= 0.0f && stress <= 200.0f;
        valuesOk += values ? 1 : 0;
        const std::uintptr_t cls = RdOr<std::uintptr_t>(hero + kHeroClass);
        std::string classId;
        const bool clsOk = cls && FixedString(cls + kClassId, kClassIdCap, &classId);
        classesOk += clsOk ? 1 : 0;
        if (clsOk) {
            CheckHeroClass(cls, &skills, &badSkills, &skillSample);
        }
        if (sample.empty() && values && clsOk) {
            char text[160];
            std::snprintf(text, sizeof(text), "hero id %u，%s，HP %g，压力 %g", id, classId.c_str(), static_cast<double>(hp), static_cast<double>(stress));
            sample = text;
        }
    }
    const std::string text = "名册 " + std::to_string(count) + " 项，Entry+" + Hex(kEntryHero) + " 的虚表是 HeroVtable 的 " + std::to_string(heroes) + " 项；例：" +
        sample;
    Rec("EntryHero", "roster_entry_hero", text, heroes == count);
    Rec("ActorIdSize", "roster_hero_values", text + "；hero id 互不相同、小于 1000000", heroes > 0 && valuesOk == heroes);
    Rec("ActorFloatSize", "roster_hero_values", text + "；生命、压力是有限的非负数", heroes > 0 && valuesOk == heroes);
    Rec("ClassIdCap", "class_id_terminated", text + "；职业 id 合格 " + std::to_string(classesOk) + " 项", heroes > 0 && classesOk == heroes);
    const std::string skillText = "英雄职业的技能 " + std::to_string(skills) + " 个，不合格 " + std::to_string(badSkills) + "；例：" + skillSample;
    const bool skillOk = skills > 0 && badSkills == 0;
    for (const char* item : { "HeroClassSkills", "HeroClassMoveSkills", "HeroSkillSize", "SkillId", "SkillLevel", "SkillType", "SkillFriendly",
             "SkillScalarSize" }) {
        Rec(item, "hero_class_skills", skillText, skillOk);
    }
}

// std::map 的中序遍历（MapNodeLeft/Parent/Right/IsNil/Key/Value 是 RUNTIME 项），最多 limit 个节点
template <class F>
bool WalkMap(std::uintptr_t map, std::size_t limit, F&& visit)
{
    std::uintptr_t head = 0;
    if (!Rd(map, &head) || !head) {
        return false;
    }
    std::vector<std::uintptr_t> stack;
    std::uintptr_t node = RdOr<std::uintptr_t>(head + kMapNodeParent);
    std::size_t seen = 0;
    while ((node && node != head && RdOr<std::uint8_t>(node + kMapNodeIsNil, 1) == 0) || !stack.empty()) {
        while (node && node != head && RdOr<std::uint8_t>(node + kMapNodeIsNil, 1) == 0) {
            if (stack.size() > 64) {
                return false;
            }
            stack.push_back(node);
            node = RdOr<std::uintptr_t>(node + kMapNodeLeft);
        }
        if (stack.empty()) {
            break;
        }
        node = stack.back();
        stack.pop_back();
        if (++seen > limit) {
            return false;
        }
        visit(RdOr<std::uint32_t>(node + kMapNodeKey), node + kMapNodeValue);
        node = RdOr<std::uintptr_t>(node + kMapNodeRight);
    }
    return true;
}

// sub_type 按 stat 查哪张表（和 combat/logic.cpp 的 ValidateSubStat 同一组 stat）
constexpr std::int32_t kStatCombatAdd = IndexOf(kEnumStatNames, "combat_stat_add");
constexpr std::int32_t kStatCombatMultiply = IndexOf(kEnumStatNames, "combat_stat_multiply");
constexpr std::int32_t kStatResistance = IndexOf(kEnumStatNames, "resistance");
constexpr std::int32_t kStatSideEffect = IndexOf(kEnumStatNames, "activity_side_effect_chance");
constexpr std::int32_t kStatDisableAttribute = IndexOf(kEnumStatNames, "disable_combat_skill_attribute");
constexpr std::int32_t kStatStress[] = { IndexOf(kEnumStatNames, "stress_dmg_percent"), IndexOf(kEnumStatNames, "stress_heal_percent"),
    IndexOf(kEnumStatNames, "stress_heal_received_percent"), IndexOf(kEnumStatNames, "stress_dmg_received_percent") };
constexpr std::int32_t kStatHeal[] = { IndexOf(kEnumStatNames, "hp_heal_amount"), IndexOf(kEnumStatNames, "hp_heal_percent"),
    IndexOf(kEnumStatNames, "hp_heal_received_percent"), IndexOf(kEnumStatNames, "hp_heal_amount_received") };

// ---- 游戏数据文件（U1 第四轮修复续 FI）：shared/buffs/*.buffs.json，和内存里的 Buff 库逐项对照 ----
// 只认 Buff 定义用到的 JSON 子集：对象、数组、字符串（转义按 JSON）、数、true/false/null。解析失败时整份文件不用
struct JValue {
    enum Kind { Null, Bool, Num, Str, Arr, Obj } kind = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<JValue> a;
    std::vector<std::pair<std::string, JValue>> o;
    const JValue* Get(const char* key) const
    {
        for (const auto& [k, v] : o) {
            if (k == key) {
                return &v;
            }
        }
        return nullptr;
    }
};

class JParser {
public:
    explicit JParser(const std::string& text) : t_(text) {}
    bool Parse(JValue* out)
    {
        return Value(out, 0) && (Ws(), p_ == t_.size());
    }

private:
    const std::string& t_;
    std::size_t p_ = 0;
    void Ws()
    {
        while (p_ < t_.size() && (t_[p_] == ' ' || t_[p_] == '\t' || t_[p_] == '\r' || t_[p_] == '\n')) {
            ++p_;
        }
    }
    bool Lit(const char* word)
    {
        const std::size_t n = std::strlen(word);
        if (t_.compare(p_, n, word) != 0) {
            return false;
        }
        p_ += n;
        return true;
    }
    bool Str(std::string* out)
    {
        if (p_ >= t_.size() || t_[p_] != '"') {
            return false;
        }
        ++p_;
        while (p_ < t_.size() && t_[p_] != '"') {
            char c = t_[p_++];
            if (c == '\\') {
                if (p_ >= t_.size()) {
                    return false;
                }
                const char e = t_[p_++];
                if (e == 'u') {
                    if (p_ + 4 > t_.size()) {
                        return false;
                    }
                    p_ += 4;  // 键名、id 里没有 \u，这里只跳过
                    c = '?';
                } else {
                    c = e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e == 'b' ? '\b' : e == 'f' ? '\f' : e;
                }
            }
            out->push_back(c);
        }
        if (p_ >= t_.size()) {
            return false;
        }
        ++p_;
        return true;
    }
    bool Value(JValue* v, int depth)
    {
        Ws();
        if (p_ >= t_.size() || depth > 32) {
            return false;
        }
        const char c = t_[p_];
        if (c == '{') {
            v->kind = JValue::Obj;
            ++p_;
            Ws();
            if (p_ < t_.size() && t_[p_] == '}') {
                ++p_;
                return true;
            }
            for (;;) {
                Ws();
                std::string key;
                if (!Str(&key)) {
                    return false;
                }
                Ws();
                if (p_ >= t_.size() || t_[p_++] != ':') {
                    return false;
                }
                v->o.emplace_back(std::move(key), JValue{});
                if (!Value(&v->o.back().second, depth + 1)) {
                    return false;
                }
                Ws();
                if (p_ < t_.size() && t_[p_] == ',') {
                    ++p_;
                    continue;
                }
                return p_ < t_.size() && t_[p_++] == '}';
            }
        }
        if (c == '[') {
            v->kind = JValue::Arr;
            ++p_;
            Ws();
            if (p_ < t_.size() && t_[p_] == ']') {
                ++p_;
                return true;
            }
            for (;;) {
                v->a.emplace_back();
                if (!Value(&v->a.back(), depth + 1)) {
                    return false;
                }
                Ws();
                if (p_ < t_.size() && t_[p_] == ',') {
                    ++p_;
                    continue;
                }
                return p_ < t_.size() && t_[p_++] == ']';
            }
        }
        if (c == '"') {
            v->kind = JValue::Str;
            return Str(&v->s);
        }
        if (Lit("true") || Lit("false")) {
            v->kind = JValue::Bool;
            v->b = t_[p_ - 1] == 'e' && t_[p_ - 2] == 'u';
            return true;
        }
        if (Lit("null")) {
            return true;
        }
        char* end = nullptr;
        v->n = std::strtod(t_.c_str() + p_, &end);
        if (end == t_.c_str() + p_) {
            return false;
        }
        v->kind = JValue::Num;
        p_ = static_cast<std::size_t>(end - t_.c_str());
        return true;
    }
};

// 读一个 *.buffs.json，返回 buffs 数组里的对象；读不了、解析不了时 false
bool LoadBuffFile(const std::wstring& path, std::vector<JValue>* out)
{
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) {
        return false;
    }
    std::string text;
    char chunk[65536];
    std::size_t n = 0;
    while ((n = std::fread(chunk, 1, sizeof(chunk), f)) > 0) {
        text.append(chunk, n);
    }
    std::fclose(f);
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        text.erase(0, 3);
    }
    JValue root;
    if (!JParser(text).Parse(&root) || root.kind != JValue::Obj) {
        return false;
    }
    const JValue* buffs = root.Get("buffs");
    if (!buffs || buffs->kind != JValue::Arr) {
        return false;
    }
    *out = buffs->a;
    return true;
}

std::wstring Widen(const std::string& utf8)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0) {
        MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), w.data(), n);
    }
    return w;
}

// 按 id 对照游戏数据和内存里的 Buff 库（U1 第四轮修复续 FI，fh-report 第 3.3 节的位置型项）。数据只取游戏本体的 shared/buffs 下的两份
// 文件（DLC、Mod 的不读），两份里都有的 id 不比（不知道谁覆盖谁）。Mod 可能覆盖本体的 buff，所以容许少量不符：不符的不超过比较数的 2%。
// 区分得出的错值：
//   amount（InstAmount）：偏移换到邻近的 int、哈希、字符串上时读到的 float 和数据几乎都不相等；
//   remove_if_not_active、remove_on_battle_complete（InstRemoveInactive、InstRemoveBattle）：数据里为 true 的项（本体分别是 1 项、12 项）
//   全部要读到 1，偏移落在填充（总是 0）上、两个互换时这些项读到 0；为 false 的项按 2% 容许不符；
//   stat_sub_type（InstSubType）：字符串整段相等。
// 数据里没有这个键的项不比（游戏取默认值）
struct DataCompare {
    std::size_t compared = 0, mismatched = 0;
    std::size_t trueCompared = 0, trueMismatched = 0;
    std::string sample;
    void Add(bool same, bool dataTrue, const std::string& what)
    {
        ++compared;
        trueCompared += dataTrue ? 1 : 0;
        if (!same) {
            ++mismatched;
            trueMismatched += dataTrue ? 1 : 0;
            if (sample.empty()) {
                sample = what;
            }
        }
    }
    bool Pass(bool needTrue) const
    {
        return compared >= (needTrue ? 1 : 100) && mismatched * 50 <= compared && (!needTrue || (trueCompared > 0 && trueMismatched == 0));
    }
    std::string Text() const
    {
        return "比较 " + std::to_string(compared) + " 项、不符 " + std::to_string(mismatched) + " 项" +
            (trueCompared ? "（数据为 true 的 " + std::to_string(trueCompared) + " 项里不符 " + std::to_string(trueMismatched) + " 项）" : "") +
            (sample.empty() ? "" : "，例：" + sample);
    }
};

void CompareBuffData(const std::unordered_map<std::uint32_t, std::uintptr_t>& library)
{
    const std::string root = g_dd.game()->game_root();
    std::unordered_map<std::uint32_t, JValue> byKey;
    std::set<std::uint32_t> twice;
    std::size_t files = 0;
    for (const char* name : { "base.buffs.json", "non_exported.buffs.json" }) {
        std::vector<JValue> buffs;
        if (!LoadBuffFile(Widen(root) + L"\\shared\\buffs\\" + Widen(name), &buffs)) {
            continue;
        }
        ++files;
        for (auto& buff : buffs) {
            const JValue* id = buff.Get("id");
            if (buff.kind != JValue::Obj || !id || id->kind != JValue::Str || id->s.empty()) {
                continue;
            }
            const std::uint32_t key = GameHash(id->s);
            if (!byKey.emplace(key, std::move(buff)).second) {
                twice.insert(key);
            }
        }
    }
    if (files == 0) {
        g_dd.log().warn("读不了 shared/buffs 下的数据文件，不和数据对照");
        return;
    }
    DataCompare amount, inactive, battle, sub;
    std::size_t missing = 0;
    for (const auto& [key, buff] : byKey) {
        if (twice.count(key)) {
            continue;
        }
        const auto it = library.find(key);
        if (it == library.end()) {
            ++missing;
            continue;
        }
        const std::uintptr_t inst = it->second;
        const std::string id = buff.Get("id")->s;
        if (const JValue* v = buff.Get("amount"); v && v->kind == JValue::Num) {
            const float want = static_cast<float>(v->n);
            const float got = RdOr<float>(inst + kInstAmount, NAN);
            const bool same = got == want || (std::isfinite(got) && std::fabs(got - want) <= 1e-6f * (std::max)(1.0f, std::fabs(want)));
            char text[160];
            std::snprintf(text, sizeof(text), "%s 的 amount 数据 %g、内存 %g", id.c_str(), static_cast<double>(want), static_cast<double>(got));
            amount.Add(same, false, text);
        }
        const auto flag = [&](DataCompare& c, const char* jsonKey, std::size_t offset) {
            const JValue* v = buff.Get(jsonKey);
            if (!v || v->kind != JValue::Bool) {
                return;
            }
            const std::uint8_t got = RdOr<std::uint8_t>(inst + offset, 9);
            c.Add(got == (v->b ? 1 : 0), v->b, id + " 的 " + jsonKey + " 数据 " + (v->b ? "true" : "false") + "、内存 " + std::to_string(got));
        };
        flag(inactive, "remove_if_not_active", kInstRemoveInactive);
        flag(battle, "remove_on_battle_complete", kInstRemoveBattle);
        if (const JValue* v = buff.Get("stat_sub_type"); v && v->kind == JValue::Str && v->s.size() < kGameTextCap) {
            std::string got;
            const bool read = FixedString(inst + kInstSubType, kGameTextCap, &got, true);
            sub.Add(read && got == v->s, false, id + " 的 stat_sub_type 数据 '" + v->s + "'、内存 '" + got + "'");
        }
    }
    const std::string head = "shared/buffs 的数据 " + std::to_string(byKey.size()) + " 个 id（两份文件都有的 " + std::to_string(twice.size()) +
        " 个不比，Buff 库里没有的 " + std::to_string(missing) + " 个）；";
    if (amount.compared) {
        Rec("InstAmount", "buff_library_matches_data", head + "amount（+" + Hex(kInstAmount) + "）" + amount.Text(), amount.Pass(false));
    }
    if (inactive.trueCompared) {
        Rec("InstRemoveInactive", "buff_library_matches_data", head + "remove_if_not_active（+" + Hex(kInstRemoveInactive) + "）" + inactive.Text(),
            inactive.Pass(true));
    }
    if (battle.trueCompared) {
        Rec("InstRemoveBattle", "buff_library_matches_data", head + "remove_on_battle_complete（+" + Hex(kInstRemoveBattle) + "）" + battle.Text(),
            battle.Pass(true));
    }
    if (sub.compared) {
        Rec("InstSubType", "buff_library_matches_data", head + "stat_sub_type（+" + Hex(kInstSubType) + "）" + sub.Text(), sub.Pass(false));
    }
}

bool InTable(const char* const* names, std::size_t count, const std::string& text)
{
    for (std::size_t i = 0; i < count; ++i) {
        if (text == names[i]) {
            return true;
        }
    }
    return false;
}

void CheckBuffLibrary()
{
    const std::uintptr_t global = Address("BuffLibrary");
    std::uintptr_t library = 0;
    if (!global || !Rd(global, &library) || !library) {
        return;
    }
    std::size_t total = 0, hashOk = 0, statOk = 0, scalarOk = 0, flagOk = 0;
    // U1 第四轮修复续 FI：位置型项（InstId、InstIdHash、InstSubType、InstSubHash、InstTarget）的区分检查，和数据对照用的 键 → Instance
    std::size_t idHashFieldOk = 0, subRead = 0, subNonEmpty = 0, subHashOk = 0, targetOk = 0;
    std::string idHashSample, subHashSample, targetSample;
    std::unordered_map<std::uint32_t, std::uintptr_t> byKey;
    struct Sub {
        const char* item;
        std::size_t ok = 0, bad = 0;
        std::string badSample;
    };
    Sub subs[] = { { "SubStatCombat" }, { "SubStatResistance" }, { "SubStatSideEffect" }, { "SubStatSkillAttribute" }, { "SubStatStressSource" },
        { "SubStatHealSource" } };
    const bool walked = WalkMap(library, 20000, [&](std::uint32_t key, std::uintptr_t inst) {
        ++total;
        byKey.emplace(key, inst);
        std::string id, sub;
        hashOk += FixedString(inst + kInstId, kGameTextCap, &id) && GameHash(id) == key ? 1 : 0;
        // id 的哈希字段（InstIdHash）等于 map 的键：邻近的 target、标志、id 的末尾读到的不会恰好是键
        const std::uint32_t idHash = RdOr<std::uint32_t>(inst + kInstIdHash, ~key);
        idHashFieldOk += idHash == key ? 1 : 0;
        if (idHash != key && idHashSample.empty()) {
            char text[120];
            std::snprintf(text, sizeof(text), "键 %08X 的 +%zX 是 %08X", key, kInstIdHash, idHash);
            idHashSample = text;
        }
        // target（InstTarget）是 0 或 1（弱：邻近的 id 末尾也常是 0）
        const std::uint32_t target = RdOr<std::uint32_t>(inst + kInstTarget, 9);
        targetOk += target <= 1 ? 1 : 0;
        if (target > 1 && targetSample.empty()) {
            targetSample = id + " 的 target 是 " + std::to_string(target);
        }
        // sub_type 字符串的游戏哈希等于它的哈希字段（InstSubType、InstSubHash 一起）：两个偏移任何一个错了都对不上（空串的哈希是 0，
        // 不能单独说明什么，至少要有非空的）
        {
            std::string text;
            if (FixedString(inst + kInstSubType, kGameTextCap, &text, true)) {
                ++subRead;
                subNonEmpty += text.empty() ? 0 : 1;
                const std::uint32_t subHash = RdOr<std::uint32_t>(inst + kInstSubHash, ~GameHash(text));
                subHashOk += subHash == GameHash(text) ? 1 : 0;
                if (subHash != GameHash(text) && subHashSample.empty()) {
                    subHashSample = id + " 的 sub_type '" + text + "'";
                }
            }
        }
        const std::int32_t st = RdOr<std::int32_t>(inst + kInstStat, -1);
        statOk += st >= 0 && st < static_cast<std::int32_t>(kEnumStat) ? 1 : 0;
        const float amount = RdOr<float>(inst + kInstAmount, NAN);
        const std::int32_t duration = RdOr<std::int32_t>(inst + kInstDuration, -100);
        scalarOk += std::isfinite(amount) && duration >= -1 && duration < 1000000 ? 1 : 0;
        flagOk += RdOr<std::uint8_t>(inst + kInstFalseRule, 9) <= 1 && RdOr<std::uint8_t>(inst + kInstRemoveInactive, 9) <= 1 &&
                RdOr<std::uint8_t>(inst + kInstRemoveBattle, 9) <= 1 ? 1 : 0;
        if (!FixedString(inst + kInstSubType, kGameTextCap, &sub, true)) {
            return;
        }
        const auto judge = [&](Sub& s, const char* const* names, std::size_t n, bool allowEmpty) {
            if ((allowEmpty && sub.empty()) || InTable(names, n, sub)) {
                ++s.ok;
            } else {
                ++s.bad;
                if (s.badSample.empty()) {
                    s.badSample = id + " 的 sub_type '" + sub + "'";
                }
            }
        };
        if (st == kStatCombatAdd || st == kStatCombatMultiply) {
            judge(subs[0], kSubStatCombatNames, std::size(kSubStatCombatNames), false);
        } else if (st == kStatResistance) {
            judge(subs[1], kSubStatResistanceNames, std::size(kSubStatResistanceNames), false);
        } else if (st == kStatSideEffect) {
            judge(subs[2], kSubStatSideEffectNames, std::size(kSubStatSideEffectNames), false);
        } else if (st == kStatDisableAttribute) {
            judge(subs[3], kSubStatSkillAttributeNames, std::size(kSubStatSkillAttributeNames), false);
        } else if (st == kStatStress[0] || st == kStatStress[1] || st == kStatStress[2] || st == kStatStress[3]) {
            judge(subs[4], kSubStatStressSourceNames, std::size(kSubStatStressSourceNames), true);
        } else if (st == kStatHeal[0] || st == kStatHeal[1] || st == kStatHeal[2] || st == kStatHeal[3]) {
            judge(subs[5], kSubStatHealSourceNames, std::size(kSubStatHealSourceNames), true);
        }
    });
    if (!walked || total == 0) {
        Rec("GameHashMul", "buff_library_keys", walked ? "Buff 库是空的" : "Buff 库的 map 走不通", false);
        return;
    }
    const std::string text = "Buff 库 " + std::to_string(total) + " 条";
    Rec("GameHashMul", "buff_library_keys", text + "，键等于 id 的游戏哈希的 " + std::to_string(hashOk) + " 条", hashOk == total);
    Rec("GameTextCap", "buff_library_keys", text + "，id 在 " + Hex(kGameTextCap) + " 字节里以 0 结尾且哈希对得上的 " + std::to_string(hashOk) + " 条",
        hashOk == total);
    Rec("InstStat", "buff_library_stat", text + "，stat_type 在枚举表范围里的 " + std::to_string(statOk) + " 条", statOk == total);
    // U1 第四轮修复续 FI：位置型项的区分检查（records.py 的覆盖表）
    Rec("InstId", "buff_library_id_hash", text + "，+" + Hex(kInstId) + " 的 id 在 " + Hex(kGameTextCap) + " 字节里以 0 结尾、游戏哈希等于键的 " +
        std::to_string(hashOk) + " 条", hashOk == total);
    Rec("InstIdHash", "buff_library_id_hash_field", text + "，+" + Hex(kInstIdHash) + " 的 uint32 等于键的 " + std::to_string(idHashFieldOk) + " 条" +
        (idHashSample.empty() ? "" : "（例：" + idHashSample + "）"), idHashFieldOk == total);
    const std::string subText = text + "，+" + Hex(kInstSubType) + " 的 sub_type 读得出 " + std::to_string(subRead) + " 条（非空 " +
        std::to_string(subNonEmpty) + "），游戏哈希等于 +" + Hex(kInstSubHash) + " 的 " + std::to_string(subHashOk) + " 条" +
        (subHashSample.empty() ? "" : "（例：" + subHashSample + " 对不上）");
    Rec("InstSubType", "buff_library_sub_hash", subText, subRead == total && subNonEmpty > 0 && subHashOk == total);
    Rec("InstSubHash", "buff_library_sub_hash", subText, subRead == total && subNonEmpty > 0 && subHashOk == total);
    Rec("InstTarget", "buff_library_target_range", text + "，+" + Hex(kInstTarget) + " 的 target 是 0 或 1 的 " + std::to_string(targetOk) + " 条（弱）" +
        (targetSample.empty() ? "" : "（例：" + targetSample + "）"), targetOk == total);
    CompareBuffData(byKey);
    Rec("InstScalarSize", "buff_library_scalars", text + "，amount 有限、duration 合理的 " + std::to_string(scalarOk) + " 条", scalarOk == total);
    Rec("InstFlagSize", "buff_library_flags", text + "，三个 bool 字段都是 0/1 的 " + std::to_string(flagOk) + " 条", flagOk == total);
    for (const auto& s : subs) {
        if (s.ok + s.bad > 0) {
            Rec(s.item, "buff_library_sub_types", text + "，sub_type 在表里 " + std::to_string(s.ok) + " 条、不在 " + std::to_string(s.bad) + " 条" +
                (s.badSample.empty() ? "" : "（" + s.badSample + "）"), s.bad == 0);
        }
    }
    // 联机 map（Library+LibraryAltMap）：头节点可读、size 合理、走得通
    std::size_t altCount = 0;
    const bool altOk = WalkMap(library + kLibraryAltMap, 20000, [&](std::uint32_t, std::uintptr_t) { ++altCount; }) &&
        RdOr<std::uint64_t>(library + kLibraryAltMap + 8, ~0ULL) == altCount;
    Rec("LibraryAltMap", "alt_map_header", "Library+" + Hex(kLibraryAltMap) + " 的 map：走通 " + std::to_string(altCount) + " 个节点，和 size 字段" +
        (altOk ? "一致" : "不一致"), altOk);
}

void CheckEffectMap()
{
    const std::uintptr_t map = Address("EffectMap");
    if (!map) {
        return;
    }
    std::size_t total = 0, nameOk = 0, targetOk = 0, flagOk = 0, scalarOk = 0, readable = 0;
    const bool walked = WalkMap(map, 50000, [&](std::uint32_t key, std::uintptr_t valueAt) {
        ++total;
        const std::uintptr_t effect = RdOr<std::uintptr_t>(valueAt);
        std::string name;
        nameOk += effect && FixedString(effect + kEffectName, kEffectNameCap, &name) && GameHash(name) == key ? 1 : 0;
        targetOk += RdOr<std::uint32_t>(effect + kEffectTarget, 999) < kEffectTargets ? 1 : 0;
        bool flags = true;
        for (const std::size_t at : { kEffectOnHit, kEffectOnMiss, kEffectApplyOnce, kEffectQueue, kEffectSwap }) {
            flags = flags && RdOr<std::uint8_t>(effect + at, 9) <= 1;
        }
        flagOk += flags ? 1 : 0;
        const float chance = RdOr<float>(effect + kEffectChance, NAN);
        scalarOk += std::isfinite(chance) && chance >= -10.0f && chance <= 10.0f ? 1 : 0;
        std::uint8_t probe[8];
        readable += ReadBytes(effect + kEffectReadSize - sizeof(probe), probe, sizeof(probe)) ? 1 : 0;
    });
    if (!walked || total == 0) {
        Rec("EffectName", "effect_map_keys", walked ? "effect map 是空的" : "effect map 走不通", false);
        return;
    }
    const std::string text = "effect map " + std::to_string(total) + " 条";
    Rec("EffectName", "effect_map_keys", text + "，键等于名字的游戏哈希的 " + std::to_string(nameOk) + " 条", nameOk == total);
    Rec("EffectNameCap", "effect_map_keys", text + "，名字在 " + Hex(kEffectNameCap) + " 字节里以 0 结尾且哈希对得上的 " + std::to_string(nameOk) + " 条",
        nameOk == total);
    Rec("GameHashMul", "effect_map_keys", text + "，键等于名字的游戏哈希的 " + std::to_string(nameOk) + " 条", nameOk == total);
    Rec("EffectTargets", "effect_target_range", text + "，.target 小于 " + std::to_string(kEffectTargets) + " 的 " + std::to_string(targetOk) + " 条",
        targetOk == total);
    Rec("EffectFlagSize", "effect_flags", text + "，5 个 bool 字段都是 0/1 的 " + std::to_string(flagOk) + " 条", flagOk == total);
    Rec("EffectScalarSize", "effect_scalars", text + "，.chance 是 -10..10 的有限值的 " + std::to_string(scalarOk) + " 条", scalarOk == total);
    Rec("EffectReadSize", "effect_prefix_readable", text + "，前 " + Hex(kEffectReadSize) + " 字节可读的 " + std::to_string(readable) + " 条（弱：只看可读）",
        readable == total);
}

void CheckHeroBuffGroups()
{
    const std::uintptr_t campaignGlobal = Address("CampaignCurrent");
    const std::uintptr_t heroVtable = Address("HeroVtable");
    std::uintptr_t campaign = 0, first = 0;
    std::size_t count = 0;
    if (!campaignGlobal || !Rd(campaignGlobal, &campaign) || !campaign || !Vector(campaign + kRosterHeroes, sizeof(void*), 1024, &first, &count)) {
        return;
    }
    std::size_t entries = 0, heroesOk = 0, heroes = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const std::uintptr_t hero = RdOr<std::uintptr_t>(first + i * sizeof(void*)) + kEntryHero;
        if (RdOr<std::uintptr_t>(hero) != heroVtable) {
            continue;
        }
        ++heroes;
        std::uintptr_t a = 0;
        std::size_t n = 0;
        if (!Vector(hero + kActorBuffGroup, kBuffEntrySize, 4096, &a, &n)) {
            continue;
        }
        const std::uint32_t next = RdOr<std::uint32_t>(hero + kActorNextGuid);
        std::set<std::uint32_t> guids;
        bool ok = true;
        for (std::size_t k = 0; k < n; ++k) {
            const std::uint32_t guid = RdOr<std::uint32_t>(a + k * kBuffEntrySize + kBuffEntryGuid, 0xFFFFFFFF);
            ok = ok && guid < next && guids.insert(guid).second;
        }
        entries += n;
        heroesOk += ok ? 1 : 0;
    }
    if (heroes > 0 && entries > 0) {
        const std::string text = std::to_string(heroes) + " 个英雄的 buff 表共 " + std::to_string(entries) + " 条，组 guid 都小于下一个 guid、互不相同的英雄 " +
            std::to_string(heroesOk) + " 个";
        Rec("BuffEntryGuid", "hero_buff_guids", text, heroesOk == heroes);
        Rec("BuffGuidSize", "hero_buff_guids", text, heroesOk == heroes);
    }
}

void CampaignChecks()
{
    CheckAppliedUgc();
    CheckRoster();
    CheckBuffLibrary();
    CheckEffectMap();
    CheckHeroBuffGroups();
    g_dd.log().info("进存档之后的检查做完了");
}

// 地牢里不在战斗中：Battle 的状态是 bs_none（0），怪物表是空的；战斗中：怪物职业的技能表
void BattleChecks()
{
    const std::uintptr_t raidGlobal = Address("RaidCurrent");
    const std::uintptr_t monsterVtable = Address("MonsterVtable");
    std::uintptr_t raid = 0;
    if (!raidGlobal || !Rd(raidGlobal, &raid) || !raid) {
        return;
    }
    const std::uintptr_t battle = raid + kRaidBattle;
    const std::int32_t state = RdOr<std::int32_t>(battle + kBattleState, -1);
    std::uintptr_t first = 0;
    std::size_t count = 0;
    const bool vec = Vector(battle + kBattleMonsters, sizeof(void*), 64, &first, &count);
    if (!g_dungeonDone && vec && count == 0) {
        g_dungeonDone = true;
        Rec("BattleStateNone", "no_battle_state_zero", "地牢里没有怪物时 Battle+" + Hex(kBattleState) + " 的状态是 " + std::to_string(state), state == 0);
    }
    if (g_battleDone || !vec || count == 0 || state <= 0) {
        return;
    }
    g_battleDone = true;
    std::size_t monsters = 0, skills = 0, bad = 0;
    std::string sample;
    for (std::size_t i = 0; i < count; ++i) {
        const std::uintptr_t monster = RdOr<std::uintptr_t>(first + i * sizeof(void*));
        if (RdOr<std::uintptr_t>(monster) != monsterVtable) {
            continue;
        }
        ++monsters;
        const std::uintptr_t cls = RdOr<std::uintptr_t>(monster + kMonsterClass);
        std::uintptr_t a = 0;
        std::size_t n = 0;
        if (!cls || !Vector(cls + kMonsterClassSkills, kMonsterSkillSize, 256, &a, &n)) {
            ++bad;
            continue;
        }
        for (std::size_t k = 0; k < n; ++k) {
            std::string id;
            const bool ok = FixedString(a + k * kMonsterSkillSize + kSkillId, kGameTextCap, &id) &&
                RdOr<std::uint8_t>(a + k * kMonsterSkillSize + kSkillFriendly, 9) <= 1;
            ++skills;
            bad += ok ? 0 : 1;
            if (sample.empty() && ok) {
                sample = id;
            }
        }
    }
    const std::string text = "战斗中 " + std::to_string(monsters) + " 个怪物的技能 " + std::to_string(skills) + " 个，不合格 " + std::to_string(bad) + "；例：" + sample;
    Rec("MonsterClassSkills", "monster_class_skills", text, monsters > 0 && skills > 0 && bad == 0);
    Rec("MonsterSkillSize", "monster_class_skills", text, monsters > 0 && skills > 0 && bad == 0);
}

void DD_CALL Poll(void*)
{
    const auto* life = g_dd.lifecycle().service();
    if (!life || !life->campaign_active()) {
        g_campaignDone = false;
        return;
    }
    const auto* combat = g_dd.combat().service();
    if (combat && !combat->read_ready()) {
        g_dd.tasks().service()->post_delayed(g_dd.plugin(), &Poll, nullptr, 1000);
        return;  // 加载线程在跑：等它跑完
    }
    if (!g_campaignDone) {
        g_campaignDone = true;
        CampaignChecks();
    }
    BattleChecks();
    g_dd.tasks().service()->post_delayed(g_dd.plugin(), &Poll, nullptr, 2000);
}

void DD_CALL Menu(void*)
{
    MenuChecks();
}

bool ResolveAddresses()
{
    const auto* gi = g_dd.game().operator->();
    g_base = reinterpret_cast<std::uintptr_t>(gi->image_base());
    check::ImageView view;
    std::string error;
    if (!check::DescribeImage(reinterpret_cast<const std::uint8_t*>(g_base), g_base, &view, &error)) {
        g_dd.log().error("解析 Darkest.exe 的 PE 头失败：{}", error);
        return false;
    }
    const check::Scanner scanner(view);
    const check::FunctionTable table(view);
    g_sigs = check::ResolveSignatures(view, scanner, false, &table);
    std::size_t ok = 0;
    for (const auto& r : g_sigs) {
        ok += r.ok ? 1 : 0;
    }
    g_dd.log().info("在运行中的映像上解析特征码：{}/{} 条成立", ok, g_sigs.size());
    return true;
}

}  // namespace

DD_EXPORT bool DD_CALL DDPlugin_Query(DDPluginInfo* out)
{
    out->abi_version = DD_ABI_VERSION;
    out->name = "probe_layout";
    out->version = DD_VERSION_MAKE(1, 0, 0);
    return true;
}

DD_EXPORT bool DD_CALL DDPlugin_Load(const DDApi* api)
{
    if (!g_dd.init(api)) {
        return false;
    }
    std::string why;
    if (!g_records.Init(g_dd, "probe_layout", &why)) {
        if (g_records.ManifestMismatch()) {
            g_dd.log().error("不写候选版本的核对记录：{}", why);
        } else {
            g_dd.log().info("不写候选版本的核对记录：{}", why);
        }
        return true;
    }
    if (!ResolveAddresses()) {
        return true;
    }
    g_dd.lifecycle().subscribe(DD_PHASE_ASSETS_READY, [](const DDPhaseEvent&) {
        g_dd.tasks().service()->post_delayed(g_dd.plugin(), &Menu, nullptr, 5000);
    });
    g_dd.lifecycle().subscribe(DD_PHASE_CAMPAIGN_LOAD, [](const DDPhaseEvent&) {
        g_campaignDone = false;
        g_battleDone = false;
        g_dungeonDone = false;
        g_dd.tasks().service()->post_delayed(g_dd.plugin(), &Poll, nullptr, 3000);
    });
    g_dd.log().info("候选版本：主菜单和进存档之后遍历游戏的数据结构，写结构化核对记录（LAYOUT-RECORD）");
    return true;
}

DD_EXPORT void DD_CALL DDPlugin_Unload(void) {}
