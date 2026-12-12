#pragma once
// DD1：每次用句柄都重新核对成员关系、虚表和身份；怪物还要核对战斗序号。
// 只在主线程读取，偏移取自目标 profile/layout.inc。BR 观察版不开放角色读取。

#include "layout.h"
#include "phase_tracker.h"

#include <dd/dd_api.h>

#include <cstddef>
#include <cstdint>

namespace ddc::game {

struct ActorEnv {
    const void* heroVtable = nullptr;
    const void* monsterVtable = nullptr;
    void* const volatile* campaignCurrent = nullptr;  // Campaign::Current 的全局指针
    void* const volatile* raidCurrent = nullptr;      // Raid::Current 的全局指针
    const void* maxStat = nullptr;                     // float (const void* stat, uint32_t mask, bool clamp)，可为空
    bool campaignActive = false;
    std::uint32_t campaignSerial = 0;
    std::uint32_t raidSerial = 0;
    std::uint32_t battleSerial = 0;
};

// 结构偏移的唯一来源是 layout.inc，这里是 actors.cpp 和单元测试用的名字，
// 另外是读表时的合理性上限（不是游戏布局）
namespace actor_layout {
using layout::kActorHp;
using layout::kActorMaxHpMask;
using layout::kActorMaxHpStat;
using layout::kActorStress;
using layout::kBattleGuidCounter;
using layout::kBattleMonsters;
using layout::kBattleState;
using layout::kClassId;
using layout::kEntryHero;
using layout::kHeroClass;
using layout::kHeroId;
using layout::kMonsterClass;
using layout::kMonsterGuid;
using layout::kRaidBattle;
using layout::kRaidHeroes;
using layout::kRosterAlt;
using layout::kRosterHeroes;
constexpr std::size_t kClassIdCapacity = layout::kClassIdCap;
constexpr std::size_t kMaxRosterEntries = 4096;
constexpr std::size_t kMaxBattleActors = 64;
constexpr std::size_t kMaxPartyHeroes = 16;        // 游戏的队伍最多 4 人，超过 16 当作结构读错
}  // namespace actor_layout

// 可用的种类位（1u << DD_ACTOR_HERO 等）
std::uint32_t ActorKinds(const ActorEnv& env);
bool ActorFromPointer(const ActorEnv& env, const void* actor, DDActorRef* out);
bool ActorFind(const ActorEnv& env, std::uint32_t kind, std::uint32_t id, DDActorRef* out);
void* ActorResolve(const ActorEnv& env, const DDActorRef& ref);
bool ActorReadInfo(const ActorEnv& env, const DDActorRef& ref, DDActorInfo* out);
// 当前战斗的取样（SEH 保护），给 PhaseTracker::ObserveBattle
BattleSample ReadBattleSample(void* const volatile* raidCurrent);
// 枚举：写入至多 capacity 个句柄（out 可为空），返回能给出句柄的总个数。没有 Raid、结构读不出来时是 0。
// 队伍按 Raid+8 的顺序，怪物按 Battle+0x38 的顺序（站位）
std::uint32_t ActorListParty(const ActorEnv& env, DDActorRef* out, std::uint32_t capacity);
std::uint32_t ActorListMonsters(const ActorEnv& env, DDActorRef* out, std::uint32_t capacity);

}  // namespace ddc::game
