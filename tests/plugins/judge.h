#pragma once
// 候选版本核对记录的判断规则：测试插件 test_events（事件负载）、probe_layout（游戏的数据结构）和单元测试（tests/unit/guard_tests.cpp）
// 用同一份。这里不调用 DDCore 的服务，也不写日志：给一段内存或一个值，返回结论；记录由插件写（layout_record.h）。
//
// 原则：只有能归因于布局的现象才判 Fail。真实数据里正常会出现的样子不算不符：
//   - 名字的哈希是任意 32 位数，不能按小整数判；已知全部名字的（货币、活动）和名字的哈希对，既不误报又能分出错位；
//   - 延迟派发的事件，指针字段由 DDCore 清空；有的指针没有对应的内容时本来就是空的；
//   - Mod 的数据不规范（空 id、超长的 id、认不出的 stat_type、表外的 sub_type、.chance 10000%），游戏照单全收，留在库里：
//     能归因于布局的只有本体数据里的条目，其余按比例判（不符不超过 2%）。
// 判不出来时返回 Skip，不写记录（少一条记录会在检查工具里列成 MISS，不会被当成通过）

#include "../../core/src/game/layout.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace judge {

namespace lay = ddc::game::layout;

enum class Verdict { Pass, Fail, Skip };

// 一条结论。下面各个 Finish 里用名字叫 Rec 的函数写，项名（能写死的）、检查名是字面量：tools/candidate_check.py 按这个样子在源码里找
// 写记录的地方，和覆盖表（tools/ddupdate/records.py）双向核对
struct Finding {
    std::string item;
    std::string check;
    std::string observed;
    bool pass = false;
};
using Findings = std::vector<Finding>;

// 不符不超过 2% 算通过；一条都没有时不算（调用方另外处理）
constexpr bool WithinRatio(std::size_t total, std::size_t bad)
{
    return total > 0 && bad * 50 <= total;
}

// 游戏的字符串哈希：h = h * GameHashMul + c（无符号字节）
constexpr std::uint32_t GameHash(std::string_view text)
{
    std::uint32_t h = 0;
    for (const char c : text) {
        h = h * static_cast<std::uint32_t>(lay::kGameHashMul) + static_cast<unsigned char>(c);
    }
    return h;
}

// ---- 安全读取 ----

inline bool ReadBytes(std::uintptr_t address, void* out, std::size_t size)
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

// 定长字符串字段：在 cap 字节里以 0 结尾、可打印（ASCII 可见字符或 UTF-8 的高位字节），allowEmpty 为假时还要非空。text 是内容
inline bool FixedString(std::uintptr_t address, std::size_t cap, std::string* text, bool allowEmpty = false)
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
inline bool Vector(std::uintptr_t vec, std::size_t stride, std::size_t limit, std::uintptr_t* first, std::size_t* count)
{
    std::uintptr_t a = 0, b = 0;
    if (!Rd(vec + lay::kStdVectorFirst, &a) || !Rd(vec + lay::kStdVectorLast, &b) || b < a || (a == 0 && b != 0) || (b - a) % stride != 0 ||
        (b - a) / stride > limit) {
        return false;
    }
    *first = a;
    *count = (b - a) / stride;
    return true;
}

inline std::string Hex(std::uintptr_t value)
{
    char text[32];
    std::snprintf(text, sizeof(text), "0x%llX", static_cast<unsigned long long>(value));
    return text;
}

// 路径存在（游戏的窄字符路径是 UTF-8，也可能是系统代码页，两种都试）
inline bool PathExists(const std::string& path)
{
    for (const UINT codePage : { static_cast<UINT>(CP_UTF8), static_cast<UINT>(CP_ACP) }) {
        const int n = MultiByteToWideChar(codePage, 0, path.c_str(), static_cast<int>(path.size()), nullptr, 0);
        if (n <= 0) {
            continue;
        }
        std::wstring wide(static_cast<std::size_t>(n), L'\0');
        MultiByteToWideChar(codePage, 0, path.c_str(), static_cast<int>(path.size()), wide.data(), n);
        if (GetFileAttributesW(wide.c_str()) != INVALID_FILE_ATTRIBUTES) {
            return true;
        }
    }
    return false;
}

// ---- 事件和 Query 的负载字段（test_events）----

// 货币的全部名字（EstateCurrencyChangeEvent.currency 是名字的哈希）
inline constexpr const char* kCurrencyNames[] = { "gold", "bust", "portrait", "deed", "crest", "shard", "memory", "blueprint", "urn" };
// 城镇活动的全部名字（ActivityFinishedEvent.activity_id 是名字的哈希）
inline constexpr const char* kActivityNames[] = { "bar", "gambling", "brothel", "meditation", "prayer", "flagellation", "treatment",
    "disease_treatment" };
// 值是名字的哈希、名字没有一张完整的表（怪物职业、物品、effect、战利品场合，Mod 可以加）：任何值都合理
inline constexpr const char* kHashItems[] = { "EvMonsterDeath_class_field_cc", "EvMonsterDeath_class_field_d0", "EvMonsterDeath_attacker_id",
    "EvHeroReachedDeathsDoor_source_id", "QyInventoryReplacementEffectId_item_id", "QyInventoryReplacementEffectId_arg",
    "QyInventoryReplacementEffectId_effect_id", "QyInventoryExtraStackingLimit_item_id", "QyInventoryExtraStackingLimit_arg",
    "QyLootDarknessBuff_arg" };
// 没有对应的地区建筑时本来就是空的指针
inline constexpr const char* kMayBeNullItems[] = { "QyProvisionSupplyBuff_items_first", "QyLootDarknessBuff_result" };

template <std::size_t N>
constexpr bool OneOf(std::string_view text, const char* const (&names)[N])
{
    for (const char* name : names) {
        if (text == name) {
            return true;
        }
    }
    return false;
}

template <std::size_t N>
constexpr const char* NameOfHash(std::uint32_t hash, const char* const (&names)[N])
{
    for (const char* name : names) {
        if (GameHash(name) == hash) {
            return name;
        }
    }
    return nullptr;
}

inline bool EndsWith(std::string_view text, std::string_view suffix)
{
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

class PayloadJudge
{
public:
    // 每个字段最多判这么多次；Skip 不算，不然读档时的延迟派发会把名额用完
    static constexpr int kMaxChecks = 16;
    // 名字哈希一直对不上已知的名字，到这么多次才判 Fail（Mod 可能加了我们不认识的名字）
    static constexpr int kMaxUnknownHashes = 32;

    struct Judged {
        Verdict verdict = Verdict::Skip;
        std::string rule;
    };

    bool Wants(const std::string& item) const
    {
        const auto it = fields_.find(item);
        return it == fields_.end() || it->second.checks < kMaxChecks;
    }

    // item 是清单项名，field 是负载里的字段名
    Judged Int(const std::string& item, std::string_view field, long long v)
    {
        if (item == "EvEstateCurrencyChange_currency") {
            return NameHash(item, v, kCurrencyNames, "已知的货币名");
        }
        if (item == "EvActivityFinished_activity_id") {
            return NameHash(item, v, kActivityNames, "已知的城镇活动名");
        }
        if (OneOf(item, kHashItems)) {
            return Count(item, true, "名字的 32 位哈希，任何值都合理");
        }
        if (item == "EvEstateCurrencyChange_delta" || item == "EvInventoryAddItem_value") {
            return Count(item, true, "数量的变化，整个 int32 都合理");
        }
        if (item == "EvBuildingStateChanged_value") {
            return Count(item, v == 0 || v == 1, "0 或 1（BuildingType 的一个 bool）");
        }
        if (field == "damage_type" || field == "source_type" || field == "kind" || field == "skill_index" || field == "disable_type") {
            return Count(item, v >= -1 && v < 256, "-1..255");
        }
        if (EndsWith(field, "_id") || field == "monster_guid") {
            return Count(item, v >= 0 && v < 10000000, "0..0xFFFFFFFF 里的小数（< 10000000）");
        }
        return Count(item, v > -10000000 && v < 10000000, "绝对值 < 10000000");
    }

    Judged Float(const std::string& item, std::string_view field, double v)
    {
        if (!std::isfinite(v)) {
            return Count(item, false, "有限值");
        }
        if (field.substr(0, 5) == "torch" || field == "light") {
            return Count(item, v >= 0.0 && v <= 200.0, "0..200（火把亮度）");
        }
        return Count(item, v > -100000.0 && v < 100000.0, "有限值、绝对值 < 100000");
    }

    // ok：调用方看过这个指针（可读、对齐，或者是名册里的英雄）
    Judged Pointer(const std::string& item, const void* v, bool deferred, bool ok)
    {
        if (deferred) {
            return { Verdict::Skip, "延迟派发的事件，指针由 DDCore 清空" };
        }
        if (!v && OneOf(item, kMayBeNullItems)) {
            return { Verdict::Skip, "空：没有对应的地区建筑" };
        }
        return Count(item, ok, "要可读、按 8 字节对齐（英雄指针还要在名册里）");
    }

    // 以 0 结尾、非空、可打印，长度小于 cap
    Judged Text(const std::string& item, const char* v, std::size_t cap)
    {
        const std::size_t length = v ? strnlen(v, cap) : cap;
        bool ok = length > 0 && length < cap;
        for (std::size_t i = 0; ok && i < length; ++i) {
            ok = static_cast<unsigned char>(v[i]) >= 0x20 && v[i] != 0x7F;
        }
        return Count(item, ok, "容量里以 0 结尾、可打印");
    }

private:
    struct Field {
        int checks = 0;
        int unknown = 0;
        bool known = false;
    };
    std::map<std::string, Field> fields_;

    Judged Count(const std::string& item, bool ok, std::string rule)
    {
        ++fields_[item].checks;
        return { ok ? Verdict::Pass : Verdict::Fail, std::move(rule) };
    }

    template <std::size_t N>
    Judged NameHash(const std::string& item, long long v, const char* const (&names)[N], const char* what)
    {
        Field& state = fields_[item];
        if (const char* name = NameOfHash(static_cast<std::uint32_t>(v), names)) {
            state.known = true;
            return Count(item, true, std::string("等于") + what + "的哈希（" + name + "）");
        }
        if (!state.known && ++state.unknown >= kMaxUnknownHashes) {
            return Count(item, false, "连续 " + std::to_string(state.unknown) + " 次都不是" + what + "的哈希");
        }
        return { Verdict::Skip, std::string("不是") + what + "的哈希（Mod 可能加了新的），先不下结论" };
    }
};

// ---- std::map 的遍历（MapNodeLeft/Parent/Right/IsNil/Key/Value 是 RUNTIME 项）----

enum class Walk {
    Ok,
    Limit,   // 走到了上限：数据太多，说明不了布局对不对，不写记录
    Broken,  // 走不通
};

inline constexpr std::size_t kMaxMapNodes = 200000;

// 中序遍历，visit(键, 值的地址)
template <class F>
Walk WalkMap(std::uintptr_t map, std::size_t limit, F&& visit)
{
    std::uintptr_t head = 0;
    if (!Rd(map, &head) || !head) {
        return Walk::Broken;
    }
    const auto real = [&](std::uintptr_t node) { return node && node != head && RdOr<std::uint8_t>(node + lay::kMapNodeIsNil, 1) == 0; };
    std::vector<std::uintptr_t> stack;
    std::uintptr_t node = RdOr<std::uintptr_t>(head + lay::kMapNodeParent);
    std::size_t seen = 0;
    while (real(node) || !stack.empty()) {
        while (real(node)) {
            if (stack.size() > 64) {
                return Walk::Broken;
            }
            stack.push_back(node);
            node = RdOr<std::uintptr_t>(node + lay::kMapNodeLeft);
        }
        node = stack.back();
        stack.pop_back();
        if (++seen > limit) {
            return Walk::Limit;
        }
        visit(RdOr<std::uint32_t>(node + lay::kMapNodeKey), node + lay::kMapNodeValue);
        node = RdOr<std::uintptr_t>(node + lay::kMapNodeRight);
    }
    return Walk::Ok;
}

// ---- 计数 ----

struct Tally {
    std::size_t total = 0;
    std::size_t bad = 0;
    std::string sample;  // 第一个不符的
    void Add(bool ok, std::string_view what)
    {
        ++total;
        if (!ok) {
            ++bad;
            if (sample.empty()) {
                sample = what;
            }
        }
    }
    bool Ratio() const { return WithinRatio(total, bad); }
    bool Strict() const { return bad == 0; }
    std::string Text() const
    {
        return std::to_string(total) + " 条里不符 " + std::to_string(bad) + " 条" + (sample.empty() ? "" : "（例：" + sample + "）");
    }
};

// ---- Buff 库（probe_layout）----

// 本体数据文件（shared/buffs 下的两份）里的一条，没写的键 has* 为假
struct BaseBuff {
    std::string id;
    std::string sub;
    float amount = 0;
    bool hasSub = false;
    bool hasAmount = false;
    int removeInactive = -1;  // -1 没写，0、1 是数据里的值
    int removeBattle = -1;
};
using BaseBuffs = std::unordered_map<std::uint32_t, BaseBuff>;  // 键是 id 的哈希

// sub_type 按 stat 查哪张表（和 combat/logic.cpp 的 ValidateSubStat 同一组 stat）
struct SubTypeTable {
    const char* item;
    const char* const* names;
    std::size_t count;
    bool allowEmpty;
    std::int32_t stats[4];
};
inline constexpr SubTypeTable kSubTypeTables[] = {
    { "SubStatCombat", lay::kSubStatCombatNames, std::size(lay::kSubStatCombatNames), false,
        { lay::IndexOf(lay::kEnumStatNames, "combat_stat_add"), lay::IndexOf(lay::kEnumStatNames, "combat_stat_multiply"), -1, -1 } },
    { "SubStatResistance", lay::kSubStatResistanceNames, std::size(lay::kSubStatResistanceNames), false,
        { lay::IndexOf(lay::kEnumStatNames, "resistance"), -1, -1, -1 } },
    { "SubStatSideEffect", lay::kSubStatSideEffectNames, std::size(lay::kSubStatSideEffectNames), false,
        { lay::IndexOf(lay::kEnumStatNames, "activity_side_effect_chance"), -1, -1, -1 } },
    { "SubStatSkillAttribute", lay::kSubStatSkillAttributeNames, std::size(lay::kSubStatSkillAttributeNames), false,
        { lay::IndexOf(lay::kEnumStatNames, "disable_combat_skill_attribute"), -1, -1, -1 } },
    { "SubStatStressSource", lay::kSubStatStressSourceNames, std::size(lay::kSubStatStressSourceNames), true,
        { lay::IndexOf(lay::kEnumStatNames, "stress_dmg_percent"), lay::IndexOf(lay::kEnumStatNames, "stress_heal_percent"),
            lay::IndexOf(lay::kEnumStatNames, "stress_heal_received_percent"), lay::IndexOf(lay::kEnumStatNames, "stress_dmg_received_percent") } },
    { "SubStatHealSource", lay::kSubStatHealSourceNames, std::size(lay::kSubStatHealSourceNames), true,
        { lay::IndexOf(lay::kEnumStatNames, "hp_heal_amount"), lay::IndexOf(lay::kEnumStatNames, "hp_heal_percent"),
            lay::IndexOf(lay::kEnumStatNames, "hp_heal_received_percent"), lay::IndexOf(lay::kEnumStatNames, "hp_heal_amount_received") } },
};

// 逐条看 Buff 库的 Instance，最后一起下结论。
//   id 的哈希等于键：本体的条目一条都不许错（键就是按完整 id 算的，本体的 id 都放得下）；其余的按比例（Mod 有空 id、超长的 id）；
//   stat_type：游戏只存 0..EnumStat，EnumStat（102）是它自己的「认不出」，单独数、不算不符；别的值都算；
//   sub_type 在表里：游戏原样存，Mod 会写表外的名字。只看本体的条目，而且内存里的要和数据文件相同（不同就是被 Mod 覆盖了）；
//     这一类 stat 本体没有用到、或者读不了数据文件时，全部条目按比例判；
//   和数据文件对照：amount、sub_type 不符不超过 2%（Mod 会覆盖本体的 buff）。两个 remove_* 标志本体为 true 的很少（1 条、12 条），
//     先去掉看得出被覆盖的（amount 或 sub_type 和数据不同），为 true 的不符不超过四分之一：偏移落在总是 0 的填充上、两个标志互换时，
//     它们几乎全部读到 0；为 false 的按 2%。
class BuffLibraryJudge
{
public:
    explicit BuffLibraryJudge(const BaseBuffs& base) : base_(base) {}

    void Add(std::uint32_t key, std::uintptr_t inst)
    {
        ++total_;
        const auto found = base_.find(key);
        const BaseBuff* base = found == base_.end() ? nullptr : &found->second;
        char text[200];
        std::string id, sub;
        const bool idRead = FixedString(inst + lay::kInstId, lay::kGameTextCap, &id);
        const bool idOk = idRead && GameHash(id) == key;
        std::snprintf(text, sizeof(text), "键 %08X 的 id '%s'", key, id.c_str());
        idHash_.Add(idOk, text);
        if (base) {
            idHashBase_.Add(idOk, text);
        }
        const std::uint32_t hashField = RdOr<std::uint32_t>(inst + lay::kInstIdHash, ~key);
        std::snprintf(text, sizeof(text), "键 %08X 的 +%zX 是 %08X", key, static_cast<std::size_t>(lay::kInstIdHash), hashField);
        idHashField_.Add(hashField == key, text);

        const std::uint32_t target = RdOr<std::uint32_t>(inst + lay::kInstTarget, 9);
        target_.Add(target <= 1, id + " 的 target 是 " + std::to_string(target));

        const bool subRead = FixedString(inst + lay::kInstSubType, lay::kGameTextCap, &sub, true);
        subNonEmpty_ += subRead && !sub.empty() ? 1 : 0;
        subHash_.Add(subRead && RdOr<std::uint32_t>(inst + lay::kInstSubHash, ~GameHash(sub)) == GameHash(sub), id + " 的 sub_type '" + sub + "'");

        const std::int32_t stat = RdOr<std::int32_t>(inst + lay::kInstStat, -1);
        if (stat == static_cast<std::int32_t>(lay::kEnumStat)) {
            ++statUnknown_;
        } else {
            stat_.Add(stat >= 0 && stat < static_cast<std::int32_t>(lay::kEnumStat), id + " 的 stat_type 是 " + std::to_string(stat));
        }
        const float amount = RdOr<float>(inst + lay::kInstAmount, NAN);
        const std::int32_t duration = RdOr<std::int32_t>(inst + lay::kInstDuration, -100);
        scalars_.Add(std::isfinite(amount) && duration >= -1 && duration < 1000000, id + " 的 duration " + std::to_string(duration));
        const std::uint8_t falseRule = RdOr<std::uint8_t>(inst + lay::kInstFalseRule, 9);
        const std::uint8_t removeInactive = RdOr<std::uint8_t>(inst + lay::kInstRemoveInactive, 9);
        const std::uint8_t removeBattle = RdOr<std::uint8_t>(inst + lay::kInstRemoveBattle, 9);
        flags_.Add(falseRule <= 1 && removeInactive <= 1 && removeBattle <= 1, id);

        if (subRead) {
            SubType(stat, id, sub, base && base->hasSub && base->sub == sub);
        }
        if (base) {
            CompareBase(*base, amount, subRead, sub, removeInactive, removeBattle);
        }
    }

    Findings Finish() const
    {
        Findings out;
        const std::string head = "Buff 库 " + std::to_string(total_) + " 条";
        const auto Rec = [&](const char* item, const char* check, const std::string& text, bool pass) {
            out.push_back({ item, check, head + "，" + text, pass });
        };
        if (total_ == 0) {
            Rec("GameHashMul", "buff_library_keys", "是空的", false);
            return out;
        }
        const bool idOk = idHash_.Ratio() && idHashBase_.Strict();
        const std::string idText = "+" + Hex(lay::kInstId) + " 的 id 在 " + Hex(lay::kGameTextCap) + " 字节里以 0 结尾、游戏哈希等于键：" + idHash_.Text() +
            "，其中本体的 " + idHashBase_.Text();
        Rec("GameHashMul", "buff_library_keys", idText, idOk);
        Rec("GameTextCap", "buff_library_keys", idText, idOk);
        Rec("InstId", "buff_library_id_hash", idText, idOk);
        Rec("InstIdHash", "buff_library_id_hash_field", "+" + Hex(lay::kInstIdHash) + " 的 uint32 等于键：" + idHashField_.Text(), idHashField_.Ratio());
        const std::string subText = "+" + Hex(lay::kInstSubType) + " 的 sub_type 的游戏哈希等于 +" + Hex(lay::kInstSubHash) + "：" + subHash_.Text() +
            "，非空 " + std::to_string(subNonEmpty_) + " 条";
        Rec("InstSubType", "buff_library_sub_hash", subText, subNonEmpty_ > 0 && subHash_.Ratio());
        Rec("InstSubHash", "buff_library_sub_hash", subText, subNonEmpty_ > 0 && subHash_.Ratio());
        Rec("InstTarget", "buff_library_target_range", "+" + Hex(lay::kInstTarget) + " 的 target 是 0 或 1（弱）：" + target_.Text(), target_.Ratio());
        if (stat_.total > 0) {
            Rec("InstStat", "buff_library_stat", "stat_type 在枚举表范围里：" + stat_.Text() + "，另有 " + std::to_string(statUnknown_) +
                " 条是游戏自己的「认不出」（" + std::to_string(lay::kEnumStat) + "，不算）", stat_.Strict());
        }
        Rec("InstScalarSize", "buff_library_scalars", "amount 有限、duration 合理：" + scalars_.Text(), scalars_.Ratio());
        Rec("InstFlagSize", "buff_library_flags", "三个 bool 字段都是 0/1：" + flags_.Text(), flags_.Ratio());
        for (std::size_t i = 0; i < std::size(kSubTypeTables); ++i) {
            const std::string all = "全部的 " + subAll_[i].Text() + "，对上表里名字的 " + std::to_string(subNamed_[i]) + " 条（其余是空串）";
            if (subBase_[i].total > 0) {
                Rec(kSubTypeTables[i].item, "buff_library_sub_types", "sub_type 在表里：本体的 " + subBase_[i].Text() + "，" + all, subBase_[i].Strict());
            } else if (subAll_[i].total > 0) {
                Rec(kSubTypeTables[i].item, "buff_library_sub_types", "sub_type 在表里（没有能和本体数据对上的，按比例）：" + all, subAll_[i].Ratio());
            }
        }
        // 和本体数据逐项对照。比较的条数太少（数据文件读不全、库里找不到）时不下结论
        if (dataAmount_.total >= 100) {
            Rec("InstAmount", "buff_library_matches_data", "amount（+" + Hex(lay::kInstAmount) + "）和本体数据对照：" + dataAmount_.Text(), dataAmount_.Ratio());
        }
        if (dataSub_.total >= 100) {
            Rec("InstSubType", "buff_library_matches_data", "stat_sub_type（+" + Hex(lay::kInstSubType) + "）和本体数据对照：" + dataSub_.Text(),
                dataSub_.Ratio());
        }
        if (inactiveTrue_.total > 0) {  // 没有为 true 的就区分不出填充
            Rec("InstRemoveInactive", "buff_library_matches_data", FlagText("remove_if_not_active", lay::kInstRemoveInactive, inactiveTrue_, inactiveFalse_),
                FlagOk(inactiveTrue_, inactiveFalse_));
        }
        if (battleTrue_.total > 0) {
            Rec("InstRemoveBattle", "buff_library_matches_data", FlagText("remove_on_battle_complete", lay::kInstRemoveBattle, battleTrue_, battleFalse_),
                FlagOk(battleTrue_, battleFalse_));
        }
        return out;
    }

private:
    const BaseBuffs& base_;
    std::size_t total_ = 0, subNonEmpty_ = 0, statUnknown_ = 0;
    Tally idHash_, idHashBase_, idHashField_, target_, subHash_, stat_, scalars_, flags_;
    Tally subBase_[std::size(kSubTypeTables)], subAll_[std::size(kSubTypeTables)];
    std::size_t subNamed_[std::size(kSubTypeTables)] = {};
    Tally dataAmount_, dataSub_, inactiveTrue_, inactiveFalse_, battleTrue_, battleFalse_;

    void SubType(std::int32_t stat, const std::string& id, const std::string& sub, bool fromBase)
    {
        for (std::size_t i = 0; i < std::size(kSubTypeTables); ++i) {
            const SubTypeTable& t = kSubTypeTables[i];
            if (stat < 0 || std::find(std::begin(t.stats), std::end(t.stats), stat) == std::end(t.stats)) {
                continue;
            }
            bool known = t.allowEmpty && sub.empty();
            for (std::size_t n = 0; !known && n < t.count; ++n) {
                known = sub == t.names[n];
            }
            const std::string what = id + " 的 sub_type '" + sub + "'";
            subAll_[i].Add(known, what);
            subNamed_[i] += known && !sub.empty() ? 1 : 0;
            if (fromBase) {
                subBase_[i].Add(known, what);
            }
        }
    }

    void CompareBase(const BaseBuff& base, float amount, bool subRead, const std::string& sub, std::uint8_t removeInactive, std::uint8_t removeBattle)
    {
        bool same = true;
        char text[200];
        if (base.hasAmount) {
            const bool ok = amount == base.amount ||
                (std::isfinite(amount) && std::fabs(amount - base.amount) <= 1e-6f * (std::max)(1.0f, std::fabs(base.amount)));
            std::snprintf(text, sizeof(text), "%s 的 amount 数据 %g、内存 %g", base.id.c_str(), static_cast<double>(base.amount), static_cast<double>(amount));
            dataAmount_.Add(ok, text);
            same = same && ok;
        }
        if (base.hasSub && base.sub.size() < lay::kGameTextCap) {
            const bool ok = subRead && sub == base.sub;
            dataSub_.Add(ok, base.id + " 的 stat_sub_type 数据 '" + base.sub + "'、内存 '" + sub + "'");
            same = same && ok;
        }
        if (!same) {
            return;  // 被 Mod 覆盖了：标志不能和本体数据比
        }
        const auto flag = [&](int want, std::uint8_t got, Tally& whenTrue, Tally& whenFalse, const char* name) {
            if (want >= 0) {
                (want ? whenTrue : whenFalse).Add(got == want, base.id + " 的 " + name + " 数据 " + (want ? "true" : "false") + "、内存 " + std::to_string(got));
            }
        };
        flag(base.removeInactive, removeInactive, inactiveTrue_, inactiveFalse_, "remove_if_not_active");
        flag(base.removeBattle, removeBattle, battleTrue_, battleFalse_, "remove_on_battle_complete");
    }

    static std::string FlagText(const char* name, std::size_t offset, const Tally& whenTrue, const Tally& whenFalse)
    {
        return std::string(name) + "（+" + Hex(offset) + "）和本体数据对照：为 true 的 " + whenTrue.Text() + "，为 false 的 " + whenFalse.Text();
    }
    static bool FlagOk(const Tally& whenTrue, const Tally& whenFalse)
    {
        return whenTrue.bad * 4 <= whenTrue.total && whenFalse.bad * 50 <= whenFalse.total;
    }
};

// ---- effect map（probe_layout）----

// 名字超过容量的会被截断、哈希按完整的名字算；.target 认不出的、.chance 10000% 的 Mod 都有：按比例判，.chance 只看是不是有限值
class EffectMapJudge
{
public:
    void Add(std::uint32_t key, std::uintptr_t effect)
    {
        std::string name;
        const bool nameOk = effect && FixedString(effect + lay::kEffectName, lay::kEffectNameCap, &name) && GameHash(name) == key;
        name_.Add(nameOk, "键 " + Hex(key) + " 的名字 '" + name + "'");
        const std::uint32_t target = RdOr<std::uint32_t>(effect + lay::kEffectTarget, 999);
        target_.Add(target < lay::kEffectTargets, name + " 的 .target 是 " + std::to_string(target));
        bool flags = true;
        for (const std::size_t at : { static_cast<std::size_t>(lay::kEffectOnHit), static_cast<std::size_t>(lay::kEffectOnMiss),
                 static_cast<std::size_t>(lay::kEffectApplyOnce), static_cast<std::size_t>(lay::kEffectQueue), static_cast<std::size_t>(lay::kEffectSwap) }) {
            flags = flags && RdOr<std::uint8_t>(effect + at, 9) <= 1;
        }
        flags_.Add(flags, name);
        chance_.Add(std::isfinite(RdOr<float>(effect + lay::kEffectChance, NAN)), name);
        std::uint8_t probe[8];
        readable_.Add(ReadBytes(effect + lay::kEffectReadSize - sizeof(probe), probe, sizeof(probe)), name);
    }

    Findings Finish() const
    {
        Findings out;
        const std::string head = "effect map " + std::to_string(name_.total) + " 条";
        const auto Rec = [&](const char* item, const char* check, const std::string& text, bool pass) {
            out.push_back({ item, check, head + "，" + text, pass });
        };
        if (name_.total == 0) {
            Rec("EffectName", "effect_map_keys", "是空的", false);
            return out;
        }
        const std::string nameText = "名字在 " + Hex(lay::kEffectNameCap) + " 字节里以 0 结尾、游戏哈希等于键：" + name_.Text();
        for (const char* item : { "EffectName", "EffectNameCap", "GameHashMul" }) {
            Rec(item, "effect_map_keys", nameText, name_.Ratio());
        }
        Rec("EffectTargets", "effect_target_range", ".target 小于 " + std::to_string(lay::kEffectTargets) + "：" + target_.Text(), target_.Ratio());
        Rec("EffectFlagSize", "effect_flags", "5 个 bool 字段都是 0/1：" + flags_.Text(), flags_.Ratio());
        Rec("EffectScalarSize", "effect_scalars", ".chance 是有限值：" + chance_.Text(), chance_.Ratio());
        Rec("EffectReadSize", "effect_prefix_readable", "前 " + Hex(lay::kEffectReadSize) + " 字节可读（弱：只看可读）：" + readable_.Text(),
            readable_.Strict());
        return out;
    }

private:
    Tally name_, target_, flags_, chance_, readable_;
};

// ---- 已安装的 UGC（probe_layout）----

// 目录可能不在了（退订、没下载完），过半存在就说明偏移对；字符串在容量里以 0 结尾是游戏保证的，按比例判
struct InstalledUgc {
    std::size_t total = 0;
    std::size_t exists = 0;
    Tally path, id;
    std::string sample;

    void Add(std::uintptr_t ugc)
    {
        ++total;
        std::string dir, name, source;
        const bool pathOk = FixedString(ugc + lay::kUgcPath, lay::kUgcPathCap, &dir);
        path.Add(pathOk, "第 " + std::to_string(total) + " 个的目录读不出");
        const bool there = pathOk && PathExists(dir);
        exists += there ? 1 : 0;
        const bool idOk = FixedString(ugc + lay::kUgcObjectId, lay::kUgcIdNameCap, &name) &&
            FixedString(ugc + lay::kUgcObjectId + lay::kUgcIdSource, lay::kUgcIdSourceCap, &source);
        id.Add(idOk, "第 " + std::to_string(total) + " 个的名字、来源读不出");
        if (sample.empty() && there && idOk) {
            sample = "'" + name + "'（" + source + "）在 " + dir;
        }
    }
    bool PathsPass() const { return path.Ratio() && exists * 2 > total; }
    bool IdsPass() const { return id.Ratio(); }
    Findings Finish() const
    {
        const std::string text = std::to_string(total) + " 个 UGC：目录读得出、以 0 结尾 " + path.Text() + "，目录存在 " + std::to_string(exists) +
            " 个，名字和来源 " + id.Text() + "；例：" + sample;
        Findings out;
        const auto Rec = [&](const char* item, const char* check, bool pass) { out.push_back({ item, check, text, pass }); };
        Rec("UserServicesInstalled", "installed_ugc_paths", PathsPass() && IdsPass());
        Rec("UgcPath", "installed_ugc_paths", PathsPass());
        Rec("UgcPathCap", "installed_ugc_paths", PathsPass());
        Rec("UgcObjectId", "installed_ugc_ids", IdsPass());
        Rec("UgcIdNameCap", "installed_ugc_ids", IdsPass());
        Rec("UgcIdSource", "installed_ugc_ids", IdsPass());
        Rec("UgcIdSourceCap", "installed_ugc_ids", IdsPass());
        return out;
    }
};

// ---- 职业的技能表（probe_layout）----

// 一类技能表（战斗技能，或者移动技能）。表本身不合法只能是布局错；技能的字段按比例判；一个技能都没有时不通过：空表什么都说明不了
struct SkillTable {
    std::size_t tables = 0, badTables = 0;
    Tally skills;
    std::string sample;

    void Skill(std::uintptr_t skill)
    {
        std::string id, type;
        const std::int32_t level = RdOr<std::int32_t>(skill + lay::kSkillLevel, -100);
        const std::uint8_t friendly = RdOr<std::uint8_t>(skill + lay::kSkillFriendly, 0xFF);
        const bool ok = FixedString(skill + lay::kSkillId, lay::kGameTextCap, &id) && FixedString(skill + lay::kSkillType, lay::kGameTextCap, &type, true) &&
            level >= 0 && level <= 10 && friendly <= 1;
        const std::string what = "'" + id + "' 等级 " + std::to_string(level) + " 类型 '" + type + "' friendly " + std::to_string(friendly);
        skills.Add(ok, what);
        if (sample.empty() && ok) {
            sample = what;
        }
    }
    void Table(std::uintptr_t vec)
    {
        ++tables;
        std::uintptr_t first = 0;
        std::size_t count = 0;
        if (!Vector(vec, lay::kHeroSkillSize, 64, &first, &count)) {
            ++badTables;
            return;
        }
        for (std::size_t k = 0; k < count; ++k) {
            Skill(first + k * lay::kHeroSkillSize);
        }
    }
    bool Pass() const { return badTables == 0 && skills.Ratio(); }
    std::string Text() const
    {
        return "表 " + std::to_string(tables) + " 张（不合法 " + std::to_string(badTables) + "），技能 " + skills.Text() + "；例：" + sample;
    }
};

// 职业的两张表：+HeroClassSkills 是 vector<vector<技能>>（每个技能按等级一组），+HeroClassMoveSkills 是 vector<技能>
inline void AddHeroClass(std::uintptr_t cls, SkillTable* combat, SkillTable* move)
{
    std::uintptr_t first = 0;
    std::size_t count = 0;
    if (Vector(cls + lay::kHeroClassSkills, lay::kStdVectorSize, 256, &first, &count)) {
        for (std::size_t i = 0; i < count; ++i) {
            combat->Table(first + i * lay::kStdVectorSize);
        }
    } else {
        ++combat->tables;
        ++combat->badTables;
    }
    move->Table(cls + lay::kHeroClassMoveSkills);
}

inline Findings FinishHeroClasses(const SkillTable& combat, const SkillTable& move)
{
    const std::string text = "英雄职业的战斗技能" + combat.Text() + "。移动技能" + move.Text();
    Findings out;
    const auto Rec = [&](const char* item, const char* check, bool pass) { out.push_back({ item, check, text, pass }); };
    Rec("HeroClassSkills", "hero_class_skills", combat.Pass());
    Rec("HeroClassMoveSkills", "hero_class_skills", move.Pass());
    for (const char* item : { "HeroSkillSize", "SkillId", "SkillLevel", "SkillType", "SkillFriendly", "SkillScalarSize" }) {
        Rec(item, "hero_class_skills", combat.Pass() && move.Pass());
    }
    return out;
}

// ---- 地牢里没有战斗时的 Battle 状态（probe_layout，每次轮询给一次）----

// 进战斗、读档直接进战斗、战斗收尾时，会有一小段「怪物表空、状态不是 bs_none」，只看一次会误报。没有怪物、状态是 0 连着 kStable 次才算
// 通过；没有怪物的轮询攒够 kPatience 次、一次 0 都没见过，才算不通过
class BattleIdle
{
public:
    static constexpr int kStable = 3;
    static constexpr int kPatience = 30;

    Verdict Poll(bool noMonsters, std::int32_t state)
    {
        if (!noMonsters || state != 0) {
            zeros_ = 0;
        }
        if (!noMonsters) {
            return Verdict::Skip;
        }
        ++polls_;
        if (state == 0) {
            sawZero_ = true;
            return ++zeros_ >= kStable ? Verdict::Pass : Verdict::Skip;
        }
        return !sawZero_ && polls_ >= kPatience ? Verdict::Fail : Verdict::Skip;
    }
    void Reset() { *this = BattleIdle{}; }

private:
    int polls_ = 0;
    int zeros_ = 0;
    bool sawZero_ = false;
};

}  // namespace judge
