#pragma once
// Black Reliquary Steam Win32 observer: fixed-build bindings and read-only catalog.
namespace dd_port {
inline constexpr wchar_t br_bin_leaf[] = L"\\_windows";
inline constexpr std::uintptr_t br_create_app_rva = 0x1202800;
inline constexpr std::uintptr_t br_create_arg_rva = 0x19ea57c;
inline constexpr struct BrBinding { const char* name; std::uint32_t rva; } br_required_bindings[] = {
    { "UpdateStateInternal", 0x11f96e0 },
    { "StateLast", 0x30fc628 },
    { "StateNext", 0x30fc624 },
    { "StateNames", 0x1968340 },
    { "CampaignCurrent", 0x1c4c4a0 },
    { "EventManager", 0x1c4c168 },
    { "EventTypeCount", 0x1c4c164 },
    { "EventClassNames", 0x338b378 },
    { "ListenerAdd", 0x11859d0 },
};
inline constexpr struct BrNativeEventPin {
    const char* name; std::uintptr_t vtableRva; std::uintptr_t locatorRva;
} br_native_events[] = {
    { "LocalizationAvailableEvent", 0x19e601c, 0x1a713bc },
    { "BattleCreatedEvent", 0x1a06868, 0x1a83a64 },
};

inline constexpr BrNativeEventPin br_optional_events[] = {
    { "BattleAttackEvent", 0x1a05b88, 0x1a81fbc },
    { "BattleDestroyedEvent", 0x1a06890, 0x1a83c8c },
    { "DeathDamageEvent", 0x1a12b28, 0x1a8e630 },
    { "ActorDazedEvent", 0x1a063b8, 0x1a82dbc },
    { "RaidStartEvent", 0x1a06b10, 0x1a8431c },
};

inline constexpr struct BrCallPin {
    unsigned slot, body, exit, words; unsigned char prefix[5];
} br_calls[] = {
    { 0x19fad68, 0x12b6140, 0x12b663d, 7, { 0x55, 0x8b, 0xec, 0x6a, 0xff } },
    { 0x1a12c94, 0x1452130, 0x1452737, 7, { 0x55, 0x8b, 0xec, 0x83, 0xe4 } },
    { 0x19fad6c, 0x12b6640, 0x12b693e, 6, { 0x55, 0x8b, 0xec, 0x83, 0xe4 } },
    { 0x1a12c98, 0x1451e90, 0x1452128, 6, { 0x55, 0x8b, 0xec, 0x83, 0xe4 } },
    { 0x19fad30, 0x12b3b10, 0x12b3c9a, 4, { 0x55, 0x8b, 0xec, 0x83, 0xec } },
    { 0x1a12c5c, 0x1451090, 0x14510ca, 4, { 0x55, 0x8b, 0xec, 0x80, 0xb9 } },
    { 0x19fad34, 0x12b3ca0, 0x12b3e53, 4, { 0x55, 0x8b, 0xec, 0x83, 0xec } },
    { 0x1a12c60, 0x1451050, 0x145108a, 4, { 0x55, 0x8b, 0xec, 0x80, 0xb9 } },
    { 0x19facd4, 0x14212f0, 0x142144b, 3, { 0x55, 0x8b, 0xec, 0x83, 0xe4 } },
    { 0x1a12c00, 0x1452890, 0x1452a69, 3, { 0x55, 0x8b, 0xec, 0x83, 0xe4 } },
};

inline constexpr const char* br_Stat[] = {"status","tag","combat_stat_add","combat_stat_multiply","hp_dot_poison","hp_dot_bleed","hp_heal_amount","hp_heal_percent","hp_heal_received_percent","stress_dmg_percent","stress_heal_percent","resistance","poison_chance","bleed_chance","stun_chance","move_chance","debuff_chance","resolve_check_percent","resolve_xp_bonus_percent","scouting_chance","remove_negative_quirk_chance","food_consumption_percent","starving_damage_percent","upgrade_discount","party_surprise_chance","monsters_surprise_chance","riposte","guarded","damage_received_percent","stress_heal_received_percent","stress_dmg_received_percent","vampire","activity_side_effect_chance","disable_combat_skill_attribute","stress_dot","shuffle_dot","hp_dot_heal","torchlight_burn_percent","quirk_evolution_death_immune","vampire_evolution_duration","ambush_chance","tag_blocked","ignore_protection","stealth","guard_blocked","crit_received_chance","damage_reflect_percent","shard_reward_percent","shard_consume_percent","cure_poison_chance","cure_bleed_chance","cure_poison_received_chance","cure_bleed_received_chance","hp_dot_poison_amount_percent","hp_dot_poison_amount_received_percent","hp_dot_poison_duration_percent","hp_dot_poison_duration_received_percent","hp_dot_bleed_amount_percent","hp_dot_bleed_amount_received_percent","hp_dot_bleed_duration_percent","hp_dot_bleed_duration_received_percent","stress_dot_amount_percent","stress_dot_amount_received_percent","stress_dot_duration_percent","stress_dot_duration_received_percent","shuffle_dot_duration_percent","shuffle_dot_duration_received_percent","hp_heal_dot_amount_percent","hp_heal_dot_amount_received_percent","hp_heal_dot_duration_percent","hp_heal_dot_duration_received_percent","torch_decrease_percent","torch_increase_percent","ignore_stealth","transfer_buff_from_attacker_chance","transfer_debuff_from_attacker_chance","random_target_friendly_chance","random_target_attack_chance","guard_duration_percent","guard_duration_received_percent","stress_on_miss","stress_from_idle_in_town","quirk_tag_evolution_duration","deathblow_chance","heartattack_stress_heal_percent","riposte_duration_percent","buff_duration_percent","ignore_guard"};
inline constexpr const char* br_Source[] = {"bsrc_notspecified","bsrc_skill","bsrc_instantSkill","bsrc_affliction","bsrc_virtue","bsrc_quirk","bsrc_trinket","bsrc_trinket_set","bsrc_campingskill","bsrc_deathsdoor","bsrc_town","bsrc_curio","bsrc_stun","bsrc_guard","bsrc_riposte","bsrc_item","bsrc_disease","bsrc_companion","bsrc_deathsdoor_recovery","bsrc_deathsdoor_recovery_heart_attack","bsrc_quest_failure","bsrc_completed_darkest_dungeon_quest_party_hero","bsrc_town_event","bsrc_vampire","bsrc_never_again","bsrc_battle_modifier","bsrc_district","bsrc_torchsettings","bsrc_flashback_start","bsrc_flashback_result","bsrc_crit","bsrc_trinket_additional_effect","bsrc_quest_modifier","bsrc_last_hero"};
inline constexpr const char* br_Duration[] = {"combat_end","quest_complete","quest_not_complete","quest_end","activity_end","idle_start_town_visit","till_removed","none","before_turn","after_turn","after_round"};
inline constexpr const char* br_Rule[] = {"always","monsterSize","lightbelow","lightabove","hpbelow","hpabove","stress_below","stress_above","afflicted","virtued","meleeonly","rangedonly","firstroundonly","actorStatus","monsterType","at_deaths_door","in_rank","in_camp","in_dungeon","in_room","in_corridor","walking_backwards","in_activity","riposte","skill","in_mode","actor_base_class","is_vampire","target_is_vampire","has_quirk","monster_type_count_min","is_guarded","target_is_guarded","is_stealthed","target_is_stealthed","has_item_id","has_item_type","is_guarding","target_is_guarding","torch_setting","is_actor_status","target_hpbelow","target_hpabove","attacking_monster_type","no_trinkets","activated_first","activated_last","ondeathsdoorenter"};
inline constexpr struct { const char* const* items; unsigned count; } br_catalog[] = {
    {br_Stat, 88},
    {br_Source, 34},
    {br_Duration, 11},
    {br_Rule, 48},
};

inline constexpr struct BrFlowPin {
    unsigned body, end, size, cleanup; unsigned char entry[6];
} br_flow[] = {
    { 0x1406830, 0x1406fce, 5, 16, { 0x55,0x8b,0xec,0x6a,0xff } },
    { 0x1407300, 0x1407c5c, 5, 8, { 0x55,0x8b,0xec,0x6a,0xff } },
    { 0x1407c60, 0x1407da4, 6, 8, { 0x55,0x8b,0xec,0x83,0xec,0x54 } },
    { 0x13ee0f0, 0x13ee1cb, 6, 0, { 0x55,0x8b,0xec,0x83,0xec,0xc } },
    { 0x13f9ad0, 0x13f9b3d, 6, 0, { 0x56,0x8b,0xf1,0xff,0x46,0x44 } },
    { 0x13f4760, 0x13f56e4, 5, 4, { 0x55,0x8b,0xec,0x6a,0xff } },
    { 0x13f06a0, 0x13f0771, 6, 0, { 0x55,0x8b,0xec,0x83,0xec,0x8 } },
    { 0x1613b60, 0x1613dd2, 5, 4, { 0x55,0x8b,0xec,0x6a,0xff } },
    { 0x12fea80, 0x1301cb2, 6, 0, { 0x55,0x8b,0xec,0x83,0xe4,0xf0 } },
};
inline constexpr unsigned br_miss_return = 0x1408ca5;
}
