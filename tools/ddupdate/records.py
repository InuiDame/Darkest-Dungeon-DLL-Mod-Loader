"""候选版本的结构化核对记录（LAYOUT-RECORD）：解析、校验、覆盖表（U1 修复 FE，审核 C 的阻断 1；ADR 0036「候选版本」）。

repair --apply、重新构建之后、accept 之前，新 exe 是「候选版本」。DDCore 在测试目录里按候选版本运行时（环境变量 DD_LAYOUT_CANDIDATE、
测试目录、构建里的 DD_CANDIDATE_BUILD 三个条件，见 core/src/game/game.h 的 DecideCandidate），DDCore、test_events、probe_layout
对 layout.inc 里没有静态依据的项（check=NONE）做合理性检查，每条结论写一行：

  [时:分:秒.毫秒] [INFO] LAYOUT-RECORD {"v":1,"run":…,"exe_sha1":…,"manifest_sha256":…,"mode":"candidate","label":…,"source":…,
      "scene":…,"item":…,"value":…,"check":…,"observed":…,"verdict":"pass"|"fail"}

DDCore 写进 DDCore.log，test_events 写进 test_events.log，probe_layout 写进 probe_layout.log（字段的含义见 core/src/candidate.h）。

这里给 tools/candidate_check.py 和 accept 的确认机制（FF 的 confirm.py）共用：
  parse_dir(目录)        读三份日志，返回 RunLog（DDCore.log 的运行标识、exe SHA1、是不是候选运行、全部记录和格式问题）
  validate(run, ...)     逐条核对：v、mode、运行标识、exe SHA1、清单哈希、项名、值、来源和文件、检查名在覆盖表里
  verdicts(records)      按项汇总：有 pass、没有 fail 才算这一项在这次运行里通过
  COVERAGE               覆盖表：每个 NONE 项能用哪些检查确认（来源、检查名、在哪里触发、强弱），以及不能这样确认的项和原因
  manifest_sha256(...)   清单的内容哈希（和 confirm.py、core/xmake.lua 同一个算法）

一项算「这次候选运行确认了」：至少一条通过的记录（强度不是 weak，或者调用方接受 weak），这一项在这次运行里没有任何不通过的记录，
每条记录的运行标识、exe SHA1、清单哈希都和这次运行、当前清单一致，值等于当前清单里的值。
"""
import hashlib
import json
import re
from dataclasses import dataclass, field
from pathlib import Path

TAG = "LAYOUT-RECORD"
FORMAT = 1
LOG_LINE = re.compile(r"^\[(\d\d:\d\d:\d\d\.\d{3})\] \[([A-Z]+)\] (.*)$")
FIELDS = ("v", "run", "exe_sha1", "manifest_sha256", "mode", "label", "source", "scene", "item", "value", "check", "observed", "verdict")
# 来源 -> 日志文件名
SOURCES = {"DDCore": "DDCore.log", "test_events": "test_events.log", "probe_layout": "probe_layout.log"}
SCENES = ("menu", "town", "dungeon", "battle", "any")
RUN_ID = re.compile(r"运行标识 (\d{8}-\d{6}-\d+)")
EXE_SHA1 = re.compile(r"SHA1 ([0-9a-f]{40})")
CANDIDATE_BANNER = re.compile(r"=+ 候选版本 (\S+)，仅限测试目录 =+")


def manifest_sha256(sig_file, layout_file):
    """清单的内容哈希：依次是 "signatures.inc\\0" + 内容 + "\\0"、"layout.inc\\0" + 内容 + "\\0"，内容的换行统一成 LF。
    和 tools/ddupdate/confirm.py 的 manifest_sha256、core/xmake.lua 编进 DDCore 的 DD_MANIFEST_SHA256 同一个算法。"""
    h = hashlib.sha256()
    for name, path in (("signatures.inc", sig_file), ("layout.inc", layout_file)):
        h.update(name.encode() + b"\0")
        if path and Path(path).is_file():
            h.update(Path(path).read_bytes().replace(b"\r\n", b"\n"))
        h.update(b"\0")
    return h.hexdigest()


# ---------------------------------------------------------------- 覆盖表

@dataclass(frozen=True)
class Check:
    item: str
    source: str     # DDCore、test_events、probe_layout
    check: str      # 记录里的 check
    scene: str      # 在哪里能触发：menu、town、dungeon、battle（「最早」能触发的场合）
    strength: str   # strong：能分出错值；medium：错值多半会被发现；weak：只看得到调用返回或内存可读，分不出错值
    how: str        # 检查的内容


def _c(items, source, check, scene, strength, how):
    return [Check(i, source, check, scene, strength, how) for i in items.split()]


COVERAGE = (
    # ---- 主菜单 ----
    _c("ProtoUpdateStateInternal", "DDCore", "frame_hook_forwards", "menu", "medium",
       "每帧 hook 按 1 个参数转发 600 次后，rcx 一直是同一个 App，状态机的 last/next 在状态名表范围内")
    + _c("ProtoCreateAppSystems", "DDCore", "early_hook_returns", "menu", "weak", "加载器的 detour 转发后 CreateAppSystems 返回、AppReady 在主线程")
    + _c("ProtoListenerAdd ProtoQueryListenerAdd", "DDCore", "listener_add_appends", "menu", "strong",
         "按 2 个参数调用 Add 之后列表正好多一个表项，它指向我们的 listener、active=1")
    + _c("ProtoStdFuncDoCall", "DDCore", "do_call_event_args", "menu", "strong",
         "游戏经我们的实现调用 _Do_call：this 是我们的实现，*参数 是可读对象、虚表在 exe 映像里（native.LocalizationAvailableEvent 在主菜单就派发）")
    + _c("ProtoStdFuncDoCall", "DDCore", "do_call_query_args", "town", "strong", "同上，Query 的派发")
    + _c("RttiTypeDescriptorName", "DDCore", "listener_td_names_found", "menu", "strong",
         "按 TypeDescriptor +0x10 的修饰名找到游戏自己的 Event/Query Listener 虚表")
    + _c("RttiObjectLocatorSize RttiClassHierarchySize RttiBaseClassDescriptorSize ForgedListenerVtableSlots", "DDCore",
         "forged_listener_dispatched", "town", "strong",
         "伪造虚表的 listener 收到 _Do_call（游戏经虚表 -1 处我们写的 COL/CHD/BCD 做 __RTDynamicCast 成功）")
    + _c("RttiObjectLocatorSize RttiTypeDescriptorName RttiClassHierarchySize RttiBaseClassDescriptorSize", "probe_layout", "vtable_col_walk",
         "menu", "medium", "Hero/Monster 虚表 -1 处的 COL：pSelf 在 +0x14、类型名在 TD+0x10，CHD 的基类数组在 +0xC、BCD 的 pClassDescriptor 在 +0x18 都指向合法结构")
    + _c("StdVectorFirst StdVectorLast", "probe_layout", "vector_first_last", "menu", "medium",
         "已安装 UGC 的 vector：first <= last，长度是 8 的整数倍，元素都是合法的 UGC 对象")
    + _c("UserServicesInstalled UgcPath UgcPathCap", "probe_layout", "installed_ugc_paths", "menu", "strong",
         "UserServices +0x20 的 vector<UGC*>：每个 UGC +0x20 的目录在 0x200 字节里以 0 结尾、磁盘上存在")
    + _c("UgcObjectId UgcIdNameCap UgcIdSource UgcIdSourceCap", "probe_layout", "installed_ugc_ids", "menu", "strong",
         "每个 UGC +0x620 的 UGCId：名字在 0x80、来源在 +0x80 的 0x40 字节里以 0 结尾、可打印")
    + _c("ProtoStorageReadFile", "DDCore", "read_returns_within_capacity", "menu", "strong",
         "读文件的 detour：设备名、路径是字符串，返回的字节数不超过容量（主菜单读字体、global.json）")
    # ---- 读档、城镇 ----
    + _c("ProtoSaveSlotBackup", "DDCore", "returned_on_main_thread", "town", "weak", "选存档槽复制 backup 的函数经 detour 返回（看不出参数）")
    + _c("ProtoStorageQueueWrite", "DDCore", "write_args_plausible", "town", "strong", "排队写文件的 detour：设备名、文件名是字符串，缓冲非空、大小合理")
    + _c("StorageDeviceNameCap", "DDCore", "device_name_terminated", "town", "strong", "当前 profile 的设备名在 0x80 字节里以 0 结尾、可打印")
    + _c("UgcListKeyOffset UgcListKeyCap", "probe_layout", "applied_list_key", "town", "strong", "启用列表 vector 之前 0x200 字节的键名是 applied_ugcs_1_0")
    + _c("UgcIdSize", "probe_layout", "applied_list_entries", "town", "strong",
         "启用列表的长度是 0xC0 的整数倍，每项的名字、来源合格（存档要勾选至少一个 Mod）")
    + _c("EntryHero", "probe_layout", "roster_entry_hero", "town", "strong", "名册每个 Roster::Entry +8 的对象虚表是 HeroVtable")
    + _c("ActorIdSize ActorFloatSize", "probe_layout", "roster_hero_values", "town", "medium", "名册英雄的 hero id 互不相同、生命和压力是合理的 float")
    + _c("ClassIdCap", "probe_layout", "class_id_terminated", "town", "strong", "英雄职业 +8 的职业 id 在 0x40 字节里以 0 结尾")
    + _c("HeroClassSkills HeroClassMoveSkills HeroSkillSize SkillId SkillLevel SkillType SkillFriendly SkillScalarSize", "probe_layout",
         "hero_class_skills", "town", "strong", "英雄职业的技能表按 0x510 的步长走，每个技能的 id、类型是字符串、等级 0..10、friendly 是 0/1")
    + _c("GameHashMul GameTextCap", "probe_layout", "buff_library_keys", "town", "strong", "Buff 库每个节点的键等于 Instance+0x61 的 id 按 h*53+c 算的哈希")
    + _c("GameHashMul", "probe_layout", "effect_map_keys", "town", "strong", "effect map 每个节点的键等于 Effect+0 的名字的哈希")
    + _c("InstStat", "probe_layout", "buff_library_stat", "town", "medium", "Buff 库每条的 stat_type 在 EnumStat 的范围里")
    + _c("InstScalarSize", "probe_layout", "buff_library_scalars", "town", "medium", "amount 是有限的 float、duration 是合理的 int32")
    + _c("InstFlagSize", "probe_layout", "buff_library_flags", "town", "medium", "false_rule、remove_if_not_active、remove_on_battle_complete 都是 0/1")
    + _c("SubStatCombat SubStatResistance SubStatSideEffect SubStatSkillAttribute SubStatStressSource SubStatHealSource", "probe_layout",
         "buff_library_sub_types", "town", "strong", "按 stat 取 sub_type，游戏数据里出现的都在对应的名字表里")
    + _c("LibraryAltMap", "probe_layout", "alt_map_header", "town", "medium", "Library+0x10 的 map 走得通、节点数等于 size 字段")
    + _c("EffectName EffectNameCap", "probe_layout", "effect_map_keys", "town", "strong", "effect 名字在 0x40 字节里以 0 结尾，哈希等于键")
    + _c("EffectTargets", "probe_layout", "effect_target_range", "town", "weak", "全部 effect 的 .target 小于名字表的项数（只核对项数，不核对名字）")
    + _c("EffectFlagSize", "probe_layout", "effect_flags", "town", "medium", "on_hit、on_miss、apply_once、queue、swap 都是 0/1")
    + _c("EffectScalarSize", "probe_layout", "effect_scalars", "town", "medium", ".chance 是 -10..10 的有限 float")
    + _c("EffectListBuffIds", "probe_layout", "effect_buff_ids_count", "town", "medium", "全部 effect 的 .buff_ids 不超过 8 个")
    + _c("EffectReadSize", "probe_layout", "effect_prefix_readable", "town", "weak", "每个 Effect 的前 0x438 字节可读（看不出对象实际多大）")
    + _c("BuffEntryGuid BuffGuidSize", "probe_layout", "hero_buff_guids", "town", "medium", "英雄 buff 表里的组 guid 都小于下一个 guid、互不相同")
    + _c("BuffEntryGuid", "DDCore", "entry_guid_matches", "town", "strong", "buff.add 的 hook：push_back 之后最后一个元素的组 guid 等于第 2 个参数")
    + _c("ProtoBuffGroupAdd", "DDCore", "group_add_returns_entry", "town", "strong", "Group::Add 按 3 个参数转发后最后一个元素的组 guid 等于传入的 guid")
    + _c("ProtoBuffGroupErase", "DDCore", "erase_entry_in_group", "town", "strong", "Group::erase 的第 3 个参数是 group 的 vector 里的元素")
    + _c("ProtoBuffInstanceCopy", "DDCore", "copy_returns_this", "town", "medium", "buff_add 时复制构造返回 this")
    + _c("ProtoAddBuff BuffGuidSize", "DDCore", "add_returns_next_guid", "town", "strong", "槽位 13 返回的组 guid 等于调用前 Actor+0x478，调用后它加一")
    + _c("ProtoVectorDtor64", "DDCore", "dtor_clears_vector", "town", "medium", "+0x3B0 的 vector 释放后 first 为空")
    + _c("ProtoEhVectorDtor", "DDCore", "dtor_clears_vectors", "town", "medium", "25 个附加效果 vector 释放后 first 都为空")
    + _c("ProtoRemoveBuffs", "DDCore", "remove_matches_predicate", "town", "strong", "槽位 14 删掉的条数等于谓词匹配的条数，返回值一致")
    + _c("ProtoBuffLibraryIndex", "DDCore", "index_returns_inserted_value", "town", "strong", "map operator[] 的返回值等于插入后按键找到的节点的值")
    + _c("ProtoParseEffectFile", "DDCore", "parse_defines_names", "town", "strong", "解析临时 effect 文件后每个名字都在 effect map 里")
    + _c("ProtoActorMaxStat", "DDCore", "max_hp_plausible", "town", "medium", "actor_info 调 ActorMaxStat：最大生命是正的有限值、不小于当前生命")
    + _c("ProtoBuffDurationUpkeep", "DDCore", "detour_args_plausible", "town", "medium", "第 1 个参数是 actor，第 3 个是持续时间类型")
    # ---- 地牢 ----
    + _c("EffectApplyResultSize", "DDCore", "apply_result_extent", "dungeon", "strong",
         "ApplyEffect 的结果缓冲填 0xA5、末尾放哨兵：游戏写到的最高字节正好是清单的大小，哨兵完好")
    + _c("ProtoApplyEffect", "DDCore", "apply_returns_out", "dungeon", "medium", "按 12 个参数调用，返回值就是传入的结果缓冲")
    + _c("ProtoPrngFloat", "DDCore", "prng_in_unit_interval", "dungeon", "medium", "PrngFloat 返回 [0, 1) 里的 float")
    + _c("ProtoFreeU32Vector", "DDCore", "free_clears_vector", "dungeon", "medium", "结果里的 vector 有元素时，释放后 first/last/end 都为空")
    + _c("BattleStateNone", "probe_layout", "no_battle_state_zero", "dungeon", "strong", "地牢里没有怪物时 Battle+0x288 是 0")
    + _c("ProtoActorStress", "DDCore", "detour_args_plausible", "dungeon", "medium", "槽位 36：第 1 个参数是 actor，压力是有限值")
    # ---- 战斗 ----
    + _c("ProtoActorDamage", "DDCore", "detour_args_plausible", "battle", "strong", "槽位 50：actor、有限的伤害、伤害类型指针可读且在 0..63")
    + _c("ProtoActorHeal", "DDCore", "detour_args_plausible", "battle", "medium", "槽位 51：actor、有限的治疗量")
    + _c("ProtoConsumeHealthDamageBlock", "DDCore", "detour_args_plausible", "battle", "medium", "actor、伤害类型 0..63、有限的最终伤害")
    + _c("ProtoActorPredicate", "DDCore", "predicate_matches_hp", "battle", "medium", "槽位 40/43 按 bool(Actor*) 调用后返回，英雄在死门上时 HP == 0")
    + _c("ProtoEffectApplyInternal", "DDCore", "detour_args_plausible", "battle", "strong", "13 个参数：目标是 actor、effect 可读、两个 float 有限、来源在枚举范围")
    + _c("ProtoApplyHit ProtoApplyMiss", "DDCore", "detour_args_plausible", "battle", "medium", "攻击数据、目标数据可读，目标是 actor")
    + _c("TargetHit", "DDCore", "hit_flag_on_apply_hit", "battle", "strong", "ApplyHit 时目标数据 +0x10 是 1")
    + _c("TargetHit", "DDCore", "hit_flag_on_apply_miss", "battle", "strong", "ApplyMiss 时目标数据 +0x10 是 0")
    + _c("HitDataScalarSize", "DDCore", "target_damage_finite", "battle", "medium", "目标数据的伤害是有限 float、暴击是 0/1")
    + _c("ProtoActorDoAttackSkill ProtoActorDoSkillFriendly", "DDCore", "detour_args_plausible", "battle", "strong",
         "执行者是 actor、技能可读、目标 vector 合法且元素都是 actor")
    + _c("ProtoBattleAdvanceRound", "DDCore", "round_increments", "battle", "strong", "rcx 是 Raid 内嵌的 Battle，原函数把回合数加一")
    + _c("BattleIntSize", "DDCore", "round_small_int", "battle", "medium", "回合数按 int 读是 1..999")
    + _c("ProtoCombatStartTurn", "DDCore", "detour_args_plausible", "battle", "medium", "第 3 个参数是 actor")
    + _c("ProtoBuffRuleActive", "DDCore", "detour_args_plausible", "battle", "medium", "self 是 actor、Instance 可读、规则类型在 EnumRule 的范围、目标为空或 actor")
    + _c("MonsterClassSkills MonsterSkillSize", "probe_layout", "monster_class_skills", "battle", "strong", "战斗中怪物职业的技能表按 0x500 的步长走，id 是字符串")
    # ---- 退出 ----
    + _c("ProtoAppShutdown", "DDCore", "entered_on_exit", "menu", "weak", "从菜单退出时经过 detour（之后进程退出）")
)

# 事件和 Query 的负载：test_events 按字段类型、DDCore 按 bool 的原始字节。场合按事件在哪里派发（docs/07-event-coverage.md、knowledge/dd1/events.md）
EVENT_SCENES = {
    "HeroReachedDeathsDoor": "battle", "HeartAttack": "battle", "HeroDeath": "battle", "MonsterDeath": "battle",
    "HeroAfflictionVirtue": "dungeon", "RaidStart": "dungeon", "RaidFinishResults": "town", "TorchModified": "dungeon",
    "PreOnStartTownVisit": "town", "TownEventOnStartTownVisit": "town", "BuildingStateChanged": "town", "ActivityOpened": "town",
    "ActivityFinished": "town", "HeroRecruited": "town", "HeroDismissed": "town", "QuirkApplied": "town", "HeroSkillUpgraded": "town",
    "InventoryAddItem": "dungeon", "InventoryPreMerge": "dungeon", "InventoryPostMerge": "dungeon", "EstateCurrencyChange": "town",
    "CampingPointBuff": "dungeon", "CurioInteractionBuff": "dungeon", "FindNonRosterHeroes": "town", "InventoryExtraStackingLimit": "town",
    "InventoryReplacementEffectId": "dungeon", "IsDisabled": "town", "LootDarknessBuff": "dungeon", "ProvisionIsItemTooltipsEnabled": "town",
    "ProvisionSupplyBuff": "town", "TownGoldInterestBuff": "town", "TownVisitIdleStressBuff": "town",
}
# 原始类型（core/src/events/system.cpp 的 NativeSources、QueryDefs）
PAYLOAD_TYPES = {
    "EvHeroReachedDeathsDoor_hero": "Ptr", "EvHeroReachedDeathsDoor_damage_type": "I32", "EvHeroReachedDeathsDoor_source_id": "U32",
    "EvHeroReachedDeathsDoor_source_type": "I32", "EvHeartAttack_heart_attacks": "I32", "EvHeartAttack_flag0": "B8",
    "EvHeartAttack_flag1": "B8", "EvHeartAttack_flag2": "B8", "EvHeroDeath_hero_id": "I32", "EvMonsterDeath_monster_guid": "I32",
    "EvMonsterDeath_attacker_id": "I32", "EvMonsterDeath_damage_type": "I32", "EvMonsterDeath_class_field_d0": "I32",
    "EvMonsterDeath_class_field_cc": "I32", "EvMonsterDeath_flag": "B8", "EvHeroAfflictionVirtue_hero": "Ptr", "EvRaidStart_raid": "Ptr",
    "EvRaidFinishResults_results": "Ptr", "EvTorchModified_torch_before": "F32", "EvTorchModified_torch_after": "F32",
    "EvTorchModified_delta": "F32", "EvTorchModified_flag": "B8", "EvPreOnStartTownVisit_flag": "B8", "EvTownEventOnStartTownVisit_event": "Ptr",
    "EvBuildingStateChanged_name": "Str", "EvBuildingStateChanged_name_cap": "Cap", "EvBuildingStateChanged_value": "I32",
    "EvBuildingStateChanged_flag": "B8", "EvActivityOpened_activity": "Ptr", "EvActivityOpened_flag": "B8", "EvActivityFinished_activity_id": "I32",
    "EvHeroRecruited_hero_id": "I32", "EvHeroDismissed_hero_id": "I32", "EvQuirkApplied_hero_id": "I32", "EvQuirkApplied_kind": "I32",
    "EvQuirkApplied_quirk": "Str", "EvQuirkApplied_quirk_cap": "Cap", "EvHeroSkillUpgraded_hero_id": "I32",
    "EvHeroSkillUpgraded_skill_index": "I32", "EvInventoryAddItem_inventory": "Ptr", "EvInventoryAddItem_item": "Ptr",
    "EvInventoryAddItem_value": "I32", "EvInventoryPreMerge_inventory": "Ptr", "EvInventoryPreMerge_other": "Ptr",
    "EvInventoryPostMerge_inventory": "Ptr", "EvInventoryPostMerge_other": "Ptr", "EvEstateCurrencyChange_currency": "U32",
    "EvEstateCurrencyChange_delta": "I32",
    "QyCampingPointBuff_points": "I32", "QyCurioInteractionBuff_hero": "Ptr", "QyCurioInteractionBuff_curio": "Ptr",
    "QyCurioInteractionBuff_stress": "F32", "QyCurioInteractionBuff_heal": "F32", "QyFindNonRosterHeroes_container": "Ptr",
    "QyInventoryExtraStackingLimit_item_id": "U32", "QyInventoryExtraStackingLimit_arg": "U32", "QyInventoryExtraStackingLimit_limit": "I32",
    "QyInventoryReplacementEffectId_item_id": "U32", "QyInventoryReplacementEffectId_arg": "U32",
    "QyInventoryReplacementEffectId_effect_id": "I32", "QyIsDisabled_hero_id": "U32", "QyIsDisabled_disabled": "B8",
    "QyLootDarknessBuff_light": "F32", "QyLootDarknessBuff_result": "Ptr", "QyLootDarknessBuff_arg": "I32",
    "QyProvisionIsItemTooltipsEnabled_enabled": "B8", "QyProvisionSupplyBuff_items_first": "Ptr", "QyTownGoldInterestBuff_interest": "I32",
    "QyTownVisitIdleStressBuff_stress_relief": "F32", "QyTownVisitIdleStressBuff_flag": "B8",
}


# 不能用运行记录确认的 NONE 项和原因（确认时只能用反汇编复核或人工声明，FF 的确认机制定）
NOT_CHECKABLE = {
    "BuiltinStatus": "479CD0 里按名字的哈希比较的立即数，运行中看不到；反汇编复核",
    "EffectListKillEnemyTypes": "4F02D0 读列表字段的项数，effect 对象里这几个列表的偏移没有登记；反汇编复核",
    "EffectListSummonMonsters": "同上",
    "EffectListSummonRanks": "同上",
    "EffectListSetMonsterClassIds": "同上",
    "EffectBlockMax": "2904D0 的 strncpy_s 缓冲大小，运行中看不到；反汇编复核",
    "QyTownGoldInterestBuff_interest": "游戏没有这个 Query 的派发点（docs/07-event-coverage.md），test_events 收不到",
}


def _payload_checks():
    out = []
    for item, raw in PAYLOAD_TYPES.items():
        if item in NOT_CHECKABLE:
            continue
        name = item[2:].split("_", 1)[0]
        scene = EVENT_SCENES.get(name, "town")
        if raw == "B8":
            out.append(Check(item, "DDCore", "bool_byte_0_or_1", scene, "medium", "负载里 bool 字段的原始字节是 0 或 1"))
        elif raw in ("I32", "U32"):
            out.append(Check(item, "test_events", "int_range", scene, "medium", "整数在按字段含义定的范围里（id 非负、类型是小的枚举值）"))
        elif raw == "F32":
            out.append(Check(item, "test_events", "float_range", scene, "medium", "有限的 float（火把亮度在 0..200）"))
        elif raw in ("Str", "Cap"):
            out.append(Check(item, "test_events", "string_terminated", scene, "strong", "字符串在容量（*_cap）里以 0 结尾、可打印、非空"))
        elif item.endswith("_hero"):
            out.append(Check(item, "test_events", "ptr_is_roster_hero", scene, "strong", "英雄指针能转成名册里的英雄句柄（虚表是 HeroVtable）"))
        else:
            out.append(Check(item, "test_events", "ptr_readable", scene, "weak", "指针可读、按 8 字节对齐（看不出对象类型）"))
    return out


# RUNTIME 项的附加检查（不是确认用的：这些项有运行时依据，记录只说明 DDCore 留的余量没被游戏碰到）
RUNTIME_EXTRA = (
    _c("BuffInstanceSize", "DDCore", "copy_within_size", "town", "strong", "buff_add 时复制构造、析构都没有写到 Instance 之后的余量里")
    + _c("StdFunctionSize", "DDCore", "function_slack_untouched", "town", "strong", "buff_remove 按值传的 std::function 之后的余量没有被写")
    + _c("StdFuncImplVtableSlots", "DDCore", "impl_vtable_trap_not_called", "any", "strong", "游戏调用了实现虚表之外的陷阱槽（只会有 fail）")
)

COVERAGE = tuple(COVERAGE) + tuple(_payload_checks()) + tuple(RUNTIME_EXTRA)

# 由别的项推出：这些项全部确认了，它才算确认（检查工具算，不写记录）
DERIVED = {
    "NativePayloadFields": "EvHeroReachedDeathsDoor_ EvHeartAttack_ EvHeroDeath_ EvMonsterDeath_ EvHeroAfflictionVirtue_ EvRaidStart_ "
                           "EvRaidFinishResults_ EvTorchModified_ EvPreOnStartTownVisit_ EvTownEventOnStartTownVisit_ EvBuildingStateChanged_ "
                           "EvActivityOpened_ EvActivityFinished_ EvHeroRecruited_ EvHeroDismissed_ EvQuirkApplied_ EvHeroSkillUpgraded_ "
                           "EvInventoryAddItem_ EvInventoryPreMerge_ EvInventoryPostMerge_ EvEstateCurrencyChange_",
    "QueryPayloadFields": "Qy",
}

def coverage_by_item():
    out = {}
    for c in COVERAGE:
        out.setdefault(c.item, []).append(c)
    return out


# ---------------------------------------------------------------- 解析

@dataclass
class Record:
    file: str
    line: int
    time: str
    data: dict

    def __getattr__(self, name):
        if name in FIELDS:
            return self.data.get(name)
        raise AttributeError(name)


@dataclass
class RunLog:
    folder: str
    run_id: str = None
    exe_sha1: str = None
    candidate_label: str = None   # DDCore.log 开头的候选横幅里的版本名，不是候选运行时为空
    records: list = field(default_factory=list)
    problems: list = field(default_factory=list)   # 日志层面的问题（缺文件、行格式不对、JSON 坏了）
    files: dict = field(default_factory=dict)      # 来源 -> 文件路径（存在的）


def read_lines(path):
    return Path(path).read_text(encoding="utf-8-sig", errors="replace").splitlines()


def parse_dir(folder):
    """读一次运行的日志目录（rig.py save-log 的副本，或者测试目录的 DDModLoader\\log）。"""
    run = RunLog(str(folder))
    core = Path(folder) / SOURCES["DDCore"]
    if not core.is_file():
        run.problems.append(f"没有 {core}")
        return run
    for line in read_lines(core)[:400]:
        if run.run_id is None and (m := RUN_ID.search(line)):
            run.run_id = m.group(1).rstrip("，,")
        if run.exe_sha1 is None and "Darkest.exe" in line and (m := EXE_SHA1.search(line)):
            run.exe_sha1 = m.group(1)
        if run.candidate_label is None and (m := CANDIDATE_BANNER.search(line)):
            run.candidate_label = m.group(1)
    for source, name in SOURCES.items():
        path = Path(folder) / name
        if not path.is_file():
            continue
        run.files[source] = str(path)
        for number, line in enumerate(read_lines(path), 1):
            if TAG + " {" not in line:
                continue  # 说明文字里提到标签的行不是记录
            m = LOG_LINE.match(line)
            body = m.group(3) if m else None
            if not m or not body.startswith(TAG + " {"):
                run.problems.append(f"{name}:{number} 有 {TAG} {{ 但不在一行日志的开头（不是 DDCore、插件按格式写的记录）")
                continue
            try:
                data = json.loads(body[len(TAG) + 1:])
            except ValueError as e:
                run.problems.append(f"{name}:{number} 的 JSON 解析不了：{e}")
                continue
            if not isinstance(data, dict):
                run.problems.append(f"{name}:{number} 的记录不是 JSON 对象")
                continue
            run.records.append(Record(name, number, m.group(1), data))
    return run


def validate(run, values, manifest_hash, expect_sha1=None):
    """逐条核对记录。values：清单项 -> 当前清单里的值（TABLE 是项数）；manifest_hash：当前清单的哈希；expect_sha1：要确认的 exe
    （给了就要求 DDCore.log 和每条记录都是它）。返回 (合格的记录, 不合格的 [(记录, 原因)], 运行层面的问题)。"""
    problems = list(run.problems)
    if not run.run_id:
        problems.append("DDCore.log 里没有运行标识")
    if not run.exe_sha1:
        problems.append("DDCore.log 里没有 exe 的 SHA1")
    if not run.candidate_label:
        problems.append("DDCore.log 开头没有候选版本的横幅（这次不是候选运行）")
    if expect_sha1 and run.exe_sha1 and run.exe_sha1 != expect_sha1:
        problems.append(f"这次运行的 exe 是 {run.exe_sha1}，不是要确认的 {expect_sha1}")
    by_item = coverage_by_item()
    good, bad = [], []
    for r in run.records:
        why = []
        if r.v != FORMAT:
            why.append(f"格式版本 {r.v!r}，应为 {FORMAT}")
        if r.mode != "candidate":
            why.append(f"mode 是 {r.mode!r}")
        if r.run != run.run_id:
            why.append(f"运行标识 {r.run!r} 和 DDCore.log 的 {run.run_id!r} 不同")
        if r.exe_sha1 != run.exe_sha1 or (expect_sha1 and r.exe_sha1 != expect_sha1):
            why.append(f"exe SHA1 {r.exe_sha1!r} 不对")
        if r.manifest_sha256 != manifest_hash:
            why.append(f"清单哈希 {str(r.manifest_sha256)[:12]}… 和当前清单 {manifest_hash[:12]}… 不同")
        if r.source not in SOURCES or SOURCES[r.source] != r.file:
            why.append(f"来源 {r.source!r} 和文件 {r.file} 对不上")
        if r.item not in values:
            why.append(f"清单里没有 {r.item!r}")
        elif r.value != values[r.item]:
            why.append(f"值 {r.value!r} 和当前清单的 {values[r.item]!r} 不同")
        if r.verdict not in ("pass", "fail"):
            why.append(f"结论 {r.verdict!r}")
        known = {(c.source, c.check) for c in by_item.get(r.item, ())}
        if (r.source, r.check) not in known:
            why.append(f"检查 {r.source}/{r.check} 不在覆盖表里")
        (bad.append((r, "；".join(why))) if why else good.append(r))
    return good, bad, problems


def verdicts(records, allow_weak=False):
    """按项汇总合格的记录：{项: {"status": "pass"/"fail"/"weak_only", "pass": [...], "fail": [...]}}。有 fail 就是 fail；
    只有 weak 检查的 pass、allow_weak 为假时是 weak_only（不算确认）。"""
    strength = {(c.item, c.source, c.check): c.strength for c in COVERAGE}
    out = {}
    for r in records:
        e = out.setdefault(r.item, {"pass": [], "fail": []})
        e["pass" if r.verdict == "pass" else "fail"].append(r)
    for item, e in out.items():
        if e["fail"]:
            e["status"] = "fail"
        elif allow_weak or any(strength.get((item, r.source, r.check)) != "weak" for r in e["pass"]):
            e["status"] = "pass"
        else:
            e["status"] = "weak_only"
    return out


def derived_status(item, per_item):
    """推出的项（DERIVED）：前缀匹配到的 Ev*/Qy* 项全部有通过的记录时（指针字段只有弱检查，弱的通过也算）才是 pass，任何一项
    fail 时 fail，其余 missing。"""
    prefixes = DERIVED[item].split()
    members = [c.item for c in COVERAGE if any(c.item.startswith(p) for p in prefixes) and c.item not in NOT_CHECKABLE]
    statuses = {m: per_item.get(m, {}).get("status", "missing") for m in set(members)}
    if any(s == "fail" for s in statuses.values()):
        return "fail", statuses
    return ("pass" if all(s in ("pass", "weak_only") for s in statuses.values()) else "missing"), statuses
