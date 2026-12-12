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
  manifest_sha256(...)   清单的内容哈希（和 confirm.py、xmake/native.lua 的 dd.manifest_hash 规则同一个算法）
  WRITABLE               DDCore 按它写游戏内存（或决定怎样调用游戏函数）的 NONE 项，不能只靠弱检查确认，也不进人工声明
  RUNTIME_EXTRA          RUNTIME 项的附加检查（余量、合理性），不算确认；不通过时整个版本不接受

U1 第四轮修复续 FJ：覆盖表接上 FI 的新检查（docs/u1/fi-report.md 第 4 节）：HitDataScalarSize/apply_hit_damage_arg、
ProtoStdFuncDoCall 的 do_call_payload_class、predicate_arg_in_table，Buff::Instance 位置型 RUNTIME 项的 buff_library_id_hash、
_id_hash_field、_sub_hash、_matches_data（同组有变化时确认它们用）和弱的 _target_range；去掉 EffectList*（FI 从清单删了）。

一项算「这次候选运行确认了」：至少一条通过的记录（强度不是 weak，或者调用方接受 weak；检查带 also 时同一次运行里那些项也通过），
这一项在这次运行里没有任何不通过的记录，每条记录的运行标识、exe SHA1、清单哈希都和这次运行、当前清单一致，值等于当前清单里的值；
插件写的记录另带插件自己编进去的清单哈希（plugin_manifest_sha256），要等于记录的清单哈希（U1 第四轮修复 FH，审核 D 的 D2-N2）。
强度的规则（U1 第四轮修复 FH，审核 D）：一种检查只有在「把值换成邻近的错值时它会不通过」时才是 strong / medium，区分不出时是 weak，
只说明读得到（ADR 0035「证据的强度」）。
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
    和 tools/ddupdate/confirm.py 的 manifest_sha256、xmake/native.lua 的 dd.manifest_hash 规则编进 DDCore 和测试插件的
    DD_MANIFEST_SHA256 同一个算法（U1 第四轮修复 FG 把规则从 core/xmake.lua 的 on_load 挪了过去）。"""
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
    strength: str   # 强度（U1 第四轮修复 FH，审核 D 的 D1-S5、D2-B2、D2-N1，规则见 ADR 0035「证据的强度」）：
                    #   strong：把值换成邻近的错值时这条检查会不通过（区分得出），单独算确认；
                    #   medium：多数邻近的错值会不通过，how 里写明区分不出的那种情形和兜住它的东西，单独算确认；
                    #   weak：区分不出错值（范围检查、看得到调用返回、内存可读、字符串以 0 结尾），只说明读得到，不算确认
    how: str        # 检查的内容
    also: tuple = ()  # 同一次运行里这些项也要通过，这条检查的通过才算（和已确认字段的关系，例如 InstStat 要 sub_type 表对得上）


def _c(items, source, check, scene, strength, how, also=()):
    return [Check(i, source, check, scene, strength, how, tuple(also)) for i in items.split()]


PROTO_WEAK = "；原型项的运行检查看不出末尾新增的参数（审核 D 的 D2-B2），弱；原型用 proto 检查确认（confirm.py）"
CAP_WEAK = "；容量项：字符串在容量里以 0 结尾只说明容量不比字符串小，容量变了看不出（审核 D 的 D2-N1），弱"
SUB_STATS = ("SubStatCombat", "SubStatResistance", "SubStatSideEffect", "SubStatSkillAttribute", "SubStatStressSource", "SubStatHealSource")

COVERAGE = (
    # ---- 主菜单 ----
    _c("ProtoUpdateStateInternal", "DDCore", "frame_hook_forwards", "menu", "weak",
       "每帧 hook 按 1 个参数转发 600 次后，rcx 一直是同一个 App，状态机的 last/next 在状态名表范围内" + PROTO_WEAK)
    + _c("ProtoCreateAppSystems", "DDCore", "early_hook_returns", "menu", "weak", "加载器的 detour 转发后 CreateAppSystems 返回、AppReady 在主线程")
    + _c("ProtoListenerAdd ProtoQueryListenerAdd", "DDCore", "listener_add_appends", "menu", "weak",
         "按 2 个参数调用 Add 之后列表正好多一个表项，它指向我们的 listener、active=1" + PROTO_WEAK)
    + _c("ProtoStdFuncDoCall", "DDCore", "do_call_event_args", "menu", "weak",
         "游戏经我们的实现调用 _Do_call：this 是我们的实现，*参数 是可读对象、虚表在 exe 映像里（native.LocalizationAvailableEvent 在主菜单就派发）"
         "；看不出游戏多传的参数，弱")
    + _c("ProtoStdFuncDoCall", "DDCore", "do_call_query_args", "town", "weak", "同上，Query 的派发；看不出游戏多传的参数，弱")
    + _c("ProtoStdFuncDoCall", "DDCore", "do_call_payload_class", "menu", "strong",
         "_Do_call 的护栏（U1 第四轮修复续 FI）：this 是我们的实现对象，参数指向的对象的 RTTI 类型（或基类）是这个事件、Query 的类型"
         "（每个类型第一次通过时记一条；native.LocalizationAvailableEvent 在主菜单就派发，Query 在城镇）。少传参数、参数换位置、"
         "按隐藏指针返回时参数不会恰好指向这个类型的对象，记不通过（护栏同时停用这个类型）；看不出的只有末尾多传、我们不用的参数，"
         "它没有后果")
    + _c("RttiTypeDescriptorName", "DDCore", "listener_td_names_found", "menu", "strong",
         "按 TypeDescriptor +0x10 的修饰名找到游戏自己的 Event/Query Listener 虚表")
    + _c("RttiObjectLocatorSize RttiClassHierarchySize RttiBaseClassDescriptorSize ForgedListenerVtableSlots", "DDCore",
         "forged_listener_dispatched", "town", "strong",
         "伪造虚表的 listener 收到 _Do_call（游戏经虚表 -1 处我们写的 COL/CHD/BCD 做 __RTDynamicCast 成功）")
    + _c("RttiObjectLocatorSize RttiTypeDescriptorName RttiClassHierarchySize RttiBaseClassDescriptorSize", "probe_layout", "vtable_col_walk",
         "menu", "medium", "Hero/Monster 虚表 -1 处的 COL：pSelf 在 大小-4、类型名在 TD+0x10，CHD 的基类数组在 大小-4、BCD 的 pClassDescriptor 在 "
         "大小-4 都指向合法结构（大小错了读到别的字段；区分不出的是 BCD 的 pClassDescriptor 碰巧指向另一个合法 CHD）")
    + _c("StdVectorFirst StdVectorLast", "probe_layout", "vector_first_last", "menu", "medium",
         "已安装 UGC 的 vector：first <= last，长度是 8 的整数倍，元素都是合法的 UGC 对象。first/last 读错时这条本身可能照样通过"
         "（last 读成 end、容量正好等于长度），所以同一次运行里 UserServicesInstalled（按这两个偏移走 UGC 表）和 EntryHero（名册的 vector，"
         "有空余容量时读出垃圾）也要通过才算", also=("UserServicesInstalled", "EntryHero"))
    + _c("UserServicesInstalled UgcPath", "probe_layout", "installed_ugc_paths", "menu", "strong",
         "UserServices +0x20 的 vector<UGC*>：每个 UGC +0x20 的目录在 0x200 字节里以 0 结尾、磁盘上存在（偏移落在路径中间时目录不存在）")
    + _c("UgcPathCap", "probe_layout", "installed_ugc_paths", "menu", "weak", "UGC 的目录在 0x200 字节里以 0 结尾" + CAP_WEAK)
    + _c("UgcObjectId", "probe_layout", "installed_ugc_ids", "menu", "strong",
         "每个 UGC +0x620 的 UGCId：名字在 0x80、来源在 +0x80 的 0x40 字节里以 0 结尾、可打印")
    + _c("UgcIdNameCap UgcIdSourceCap", "probe_layout", "installed_ugc_ids", "menu", "weak", "UGCId 的名字、来源以 0 结尾" + CAP_WEAK)
    + _c("UgcIdSource", "probe_layout", "installed_ugc_ids", "menu", "weak",
         "UGCId 的来源在 +0x80 以 0 结尾、可打印；偏移挪几个字节时读到同一个字符串的后半段照样通过，弱")
    + _c("ProtoStorageReadFile", "DDCore", "read_returns_within_capacity", "menu", "weak",
         "读文件的 detour：设备名、路径是字符串，返回的字节数不超过容量（主菜单读字体、global.json）" + PROTO_WEAK)
    # ---- 读档、城镇 ----
    + _c("ProtoSaveSlotBackup", "DDCore", "returned_on_main_thread", "town", "weak", "选存档槽复制 backup 的函数经 detour 返回（看不出参数）")
    + _c("ProtoStorageQueueWrite", "DDCore", "write_args_plausible", "town", "weak",
         "排队写文件的 detour：设备名、文件名是字符串，缓冲非空、大小合理" + PROTO_WEAK)
    + _c("StorageDeviceNameCap", "DDCore", "device_name_terminated", "town", "weak", "当前 profile 的设备名在 0x80 字节里以 0 结尾、可打印" + CAP_WEAK)
    + _c("UgcListKeyOffset", "probe_layout", "applied_list_key", "town", "strong", "启用列表 vector 之前 0x200 字节的键名是 applied_ugcs_1_0")
    + _c("UgcListKeyCap", "probe_layout", "applied_list_key", "town", "weak", "键名在 0x200 字节里以 0 结尾" + CAP_WEAK)
    + _c("UgcIdSize", "probe_layout", "applied_list_entries", "town", "strong",
         "启用列表的长度是 0xC0 的整数倍，每项的名字、来源合格（存档要勾选至少一个 Mod；步长错了后面的项错位）")
    + _c("EntryHero", "probe_layout", "roster_entry_hero", "town", "strong", "名册每个 Roster::Entry +8 的对象虚表是 HeroVtable")
    + _c("ActorIdSize ActorFloatSize", "probe_layout", "roster_hero_values", "town", "weak",
         "名册英雄的 hero id 互不相同、生命和压力是合理的 float；宽度变成 8 时读低 4 字节照样合理（审核 D 的 D2-N1），弱")
    + _c("ClassIdCap", "probe_layout", "class_id_terminated", "town", "weak", "英雄职业 +8 的职业 id 在 0x40 字节里以 0 结尾" + CAP_WEAK)
    + _c("ProtoStdFuncDoCall", "DDCore", "predicate_arg_in_table", "town", "strong",
         "buff_remove 的删除谓词（U1 第四轮修复续 FI 的护栏）：游戏传给 _Do_call 的参数在这个 actor 的 buff 表 [first, last) 里、和 first "
         "差 BuffEntrySize 的整数倍（原型变了时参数不会恰好是表里的元素，记不通过，buff_remove 停用）；只覆盖删除谓词这一条路，表是空的时不记")
    + _c("HeroClassSkills HeroClassMoveSkills HeroSkillSize SkillId", "probe_layout",
         "hero_class_skills", "town", "strong", "英雄职业的技能表按 0x510 的步长走，每个技能的 id 是非空字符串（表的偏移、步长、id 的偏移错了读到垃圾或空串）")
    + _c("SkillLevel SkillType SkillFriendly SkillScalarSize", "probe_layout", "hero_class_skills", "town", "weak",
         "同上一条记录：等级 0..10、类型是字符串（可以是空串）、friendly 是 0/1；范围检查和可以为空的字符串区分不出邻近的字段，弱")
    + _c("GameHashMul", "probe_layout", "buff_library_keys", "town", "strong", "Buff 库每个节点的键等于 Instance+0x61 的 id 按 h*53+c 算的哈希")
    # Buff::Instance 的位置型 RUNTIME 项（DD_POSITIONAL，同组有变化时要确认）的区分检查（U1 第四轮修复续 FI，probe_layout 进存档之后）
    + _c("InstId", "probe_layout", "buff_library_id_hash", "town", "strong",
         "Buff 库每一条：+InstId 的字符串在 GameTextCap 里以 0 结尾、按游戏的哈希算出来等于 map 的键（偏移错一个字节字符串就变，哈希对不上）")
    + _c("InstIdHash", "probe_layout", "buff_library_id_hash_field", "town", "strong",
         "Buff 库每一条：+InstIdHash 的 uint32 等于 map 的键（邻近的 target、标志、id 的末尾不会恰好等于键）")
    + _c("InstSubType InstSubHash", "probe_layout", "buff_library_sub_hash", "town", "strong",
         "Buff 库每一条：+InstSubType 的字符串的游戏哈希等于 +InstSubHash（两个偏移任何一个错了都对不上；要有非空的 sub_type，全空时不通过）")
    + _c("InstAmount InstRemoveInactive InstRemoveBattle InstSubType", "probe_layout", "buff_library_matches_data", "town", "strong",
         "按 id 和游戏本体的 shared/buffs/*.buffs.json 对照：amount、两个 remove_* 标志（数据为 true 的项必须全读到 1）、stat_sub_type。"
         "偏移换到邻近的 int、哈希、字符串上时读到的值和数据几乎全不相等，两个标志落在填充上、互换时那些项读到 0；Mod 覆盖本体 buff 的"
         "不符容许 2%，读不了 shared/buffs 时不记")
    + _c("InstTarget", "probe_layout", "buff_library_target_range", "town", "weak",
         "Buff 库每一条的 +InstTarget 是 0 或 1（id 末尾的 0 也满足，弱）；InstTarget 用反汇编复核（DD_FUNC 关联的 BuffInstanceSave 里按键名读 target）")
    + _c("GameHashMul", "probe_layout", "effect_map_keys", "town", "strong", "effect map 每个节点的键等于 Effect+0 的名字的哈希")
    + _c("InstStat", "probe_layout", "buff_library_stat", "town", "medium",
         "Buff 库每条的 stat_type 在 EnumStat 的范围里。范围本身区分不出邻近的 int，所以同一次运行里按 stat 取 sub_type 的 6 张表"
         "（SubStat*）都要通过才算：stat 读错时按错的表核对 sub_type，对不上", also=SUB_STATS)
    + _c(" ".join(SUB_STATS), "probe_layout",
         "buff_library_sub_types", "town", "strong", "按 stat 取 sub_type，游戏数据里出现的都在对应的名字表里")
    + _c("LibraryAltMap", "probe_layout", "alt_map_header", "town", "medium",
         "Library+0x10 的 map 走得通、节点数等于 size 字段（偏移错了走不通；区分不出的是邻近位置碰巧是另一个 map）")
    + _c("EffectName", "probe_layout", "effect_map_keys", "town", "strong", "effect 的名字的哈希等于 map 的键")
    + _c("EffectNameCap", "probe_layout", "effect_map_keys", "town", "weak", "effect 名字在 0x40 字节里以 0 结尾" + CAP_WEAK)
    + _c("EffectTargets", "probe_layout", "effect_target_range", "town", "weak", "全部 effect 的 .target 小于名字表的项数（只核对项数，不核对名字）")
    + _c("EffectFlagSize", "probe_layout", "effect_flags", "town", "weak", "on_hit、on_miss、apply_once、queue、swap 都是 0/1（范围检查），弱")
    + _c("EffectScalarSize", "probe_layout", "effect_scalars", "town", "weak", ".chance 是 -10..10 的有限 float（范围检查），弱")
    + _c("EffectReadSize", "probe_layout", "effect_prefix_readable", "town", "weak", "每个 Effect 的前 0x438 字节可读（看不出对象实际多大）")
    + _c("BuffEntryGuid", "probe_layout", "hero_buff_guids", "town", "medium",
         "英雄 buff 表里的组 guid 都小于下一个 guid、互不相同（偏移错了读到 Instance 的字段，多半重复或超出）")
    + _c("BuffGuidSize", "probe_layout", "hero_buff_guids", "town", "weak", "同上；宽度变成 8 时读低 4 字节照样合理，弱")
    + _c("BuffEntryGuid", "DDCore", "entry_guid_matches", "town", "strong", "buff.add 的 hook：push_back 之后最后一个元素的组 guid 等于第 2 个参数")
    + _c("ProtoBuffGroupAdd", "DDCore", "group_add_returns_entry", "town", "weak",
         "Group::Add 按 3 个参数转发后最后一个元素的组 guid 等于传入的 guid" + PROTO_WEAK)
    + _c("ProtoBuffGroupErase", "DDCore", "erase_entry_in_group", "town", "weak", "Group::erase 的第 3 个参数是 group 的 vector 里的元素" + PROTO_WEAK)
    + _c("ProtoBuffInstanceCopy", "DDCore", "copy_returns_this", "town", "weak", "buff_add 时复制构造返回 this" + PROTO_WEAK)
    + _c("ProtoAddBuff", "DDCore", "add_returns_next_guid", "town", "weak", "槽位 13 返回的组 guid 等于调用前 Actor+0x478，调用后它加一" + PROTO_WEAK)
    + _c("BuffGuidSize", "DDCore", "guid_counter_u32", "town", "weak",
         "buff_add 时按 uint32 读 Actor+0x478 的下一个组 guid：槽位 13 返回它、之后它加一；宽度变成 8 时低 32 位照样对得上，弱（审核 D 的 D2-B1："
         "combat.cpp 写这个检查名，原来覆盖表里没有）")
    + _c("ProtoVectorDtor64", "DDCore", "dtor_clears_vector", "town", "weak", "+0x3B0 的 vector 释放后 first 为空" + PROTO_WEAK)
    + _c("ProtoEhVectorDtor", "DDCore", "dtor_clears_vectors", "town", "weak", "25 个附加效果 vector 释放后 first 都为空" + PROTO_WEAK)
    + _c("ProtoRemoveBuffs", "DDCore", "remove_matches_predicate", "town", "weak", "槽位 14 删掉的条数等于谓词匹配的条数，返回值一致" + PROTO_WEAK)
    + _c("ProtoBuffLibraryIndex", "DDCore", "index_returns_inserted_value", "town", "weak", "map operator[] 的返回值等于插入后按键找到的节点的值" + PROTO_WEAK)
    + _c("ProtoParseEffectFile", "DDCore", "parse_defines_names", "town", "weak", "解析临时 effect 文件后每个名字都在 effect map 里" + PROTO_WEAK)
    + _c("ProtoActorMaxStat", "DDCore", "max_hp_plausible", "town", "weak", "actor_info 调 ActorMaxStat：最大生命是正的有限值、不小于当前生命" + PROTO_WEAK)
    + _c("ProtoBuffDurationUpkeep", "DDCore", "detour_args_plausible", "town", "weak", "第 1 个参数是 actor，第 3 个是持续时间类型" + PROTO_WEAK)
    # ---- 地牢 ----
    + _c("EffectApplyResultSize", "DDCore", "apply_result_extent", "dungeon", "medium",
         "ApplyEffect 的结果缓冲填 0xA5、末尾放哨兵：游戏写到的最高字节正好是清单的大小，哨兵完好。只覆盖这次调用走到的分支（新成员只在"
         "别的分支里写时看不出，审核 D 的 D2-S1）；这个盲区由运行时兜住：DDCore 每次调用都查填充和哨兵，超出就停用 effect_apply，所以单独算确认")
    + _c("ProtoApplyEffect", "DDCore", "apply_returns_out", "dungeon", "weak", "按 12 个参数调用，返回值就是传入的结果缓冲" + PROTO_WEAK)
    + _c("ProtoPrngFloat", "DDCore", "prng_in_unit_interval", "dungeon", "weak", "PrngFloat 返回 [0, 1) 里的 float" + PROTO_WEAK)
    + _c("ProtoFreeU32Vector", "DDCore", "free_clears_vector", "dungeon", "weak", "结果里的 vector 有元素时，释放后 first/last/end 都为空" + PROTO_WEAK)
    + _c("BattleStateNone", "probe_layout", "no_battle_state_zero", "dungeon", "strong", "地牢里没有怪物时 Battle+0x288 是 0")
    + _c("ProtoActorStress", "DDCore", "detour_args_plausible", "dungeon", "weak", "槽位 36：第 1 个参数是 actor，压力是有限值" + PROTO_WEAK)
    # ---- 战斗 ----
    + _c("ProtoActorDamage", "DDCore", "detour_args_plausible", "battle", "weak", "槽位 50：actor、有限的伤害、伤害类型指针可读且在 0..63" + PROTO_WEAK)
    + _c("ProtoActorHeal", "DDCore", "detour_args_plausible", "battle", "weak", "槽位 51：actor、有限的治疗量" + PROTO_WEAK)
    + _c("ProtoConsumeHealthDamageBlock", "DDCore", "detour_args_plausible", "battle", "weak", "actor、伤害类型 0..63、有限的最终伤害" + PROTO_WEAK)
    + _c("ProtoActorPredicate", "DDCore", "predicate_matches_hp", "battle", "weak", "槽位 40/43 按 bool(Actor*) 调用后返回，英雄在死门上时 HP == 0" + PROTO_WEAK)
    + _c("ProtoEffectApplyInternal", "DDCore", "detour_args_plausible", "battle", "weak",
         "13 个参数：目标是 actor、effect 可读、两个 float 有限、来源在枚举范围" + PROTO_WEAK)
    + _c("ProtoApplyHit ProtoApplyMiss", "DDCore", "detour_args_plausible", "battle", "weak", "攻击数据、目标数据可读，目标是 actor" + PROTO_WEAK)
    + _c("TargetHit", "DDCore", "hit_flag_on_apply_hit", "battle", "strong", "ApplyHit 时目标数据 +0x10 是 1")
    + _c("TargetHit", "DDCore", "hit_flag_on_apply_miss", "battle", "strong", "ApplyMiss 时目标数据 +0x10 是 0")
    + _c("HitDataScalarSize", "DDCore", "target_damage_finite", "battle", "weak", "目标数据的伤害是有限 float、暴击是 0/1（范围检查），弱")
    + _c("HitDataScalarSize", "DDCore", "apply_hit_damage_arg", "battle", "strong",
         "U1 第四轮修复续 FI：ApplyHit 前按 float 读目标数据 +TargetDamage 的位模式，同一次调用里目标第一次进槽位 50 时和伤害参数比"
         "（ApplyHit 把它原样 movss 进 xmm2）。字段换成 double、int 或偏移不对时位模式不同，记不通过；伤害是 0、技能不造成伤害时不记")
    + _c("ProtoActorDoAttackSkill ProtoActorDoSkillFriendly", "DDCore", "detour_args_plausible", "battle", "weak",
         "执行者是 actor、技能可读、目标 vector 合法且元素都是 actor" + PROTO_WEAK)
    + _c("ProtoBattleAdvanceRound", "DDCore", "round_increments", "battle", "weak", "rcx 是 Raid 内嵌的 Battle，原函数把回合数加一" + PROTO_WEAK)
    + _c("BattleIntSize", "DDCore", "round_small_int", "battle", "weak", "回合数按 int 读是 1..999（范围检查），弱")
    + _c("ProtoCombatStartTurn", "DDCore", "detour_args_plausible", "battle", "weak", "第 3 个参数是 actor" + PROTO_WEAK)
    + _c("ProtoBuffRuleActive", "DDCore", "detour_args_plausible", "battle", "weak",
         "self 是 actor、Instance 可读、规则类型在 EnumRule 的范围、目标为空或 actor" + PROTO_WEAK)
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


# 不能用运行记录确认的 NONE 项和原因（确认时只能用反汇编复核、原型检查或人工声明，FF 的确认机制定）
NOT_CHECKABLE = {
    "ProtoBuildNumberFormat": "加载器主菜单版本号的 detour（U1 第四轮修复 FG），DDCore 不写记录；原型用 proto 检查，调用点由 BuildNumberCall 的特征码固定",
    "BuiltinStatus": "479CD0 里按名字的哈希比较的立即数，运行中看不到；反汇编复核",
    "EffectBlockMax": "2904D0 的 strncpy_s 缓冲大小，运行中看不到；反汇编复核",
    "QyTownGoldInterestBuff_interest": "游戏没有这个 Query 的派发点（docs/07-event-coverage.md），test_events 收不到；U1 第四轮修复续 FI 起只读、"
                                       "清单允许人工声明",
}

# DDCore 按这一项写游戏内存、或者它决定 DDCore 怎样调用游戏函数的 NONE 项（U1 第四轮修复 FH，审核 D 的 D1-S5、D2-B2）。这些项不能
# 只靠范围检查确认（范围检查一律是 weak），要有区分得出的检查（strong、medium）或者反汇编复核；原型项另有 proto 检查。确认不了的
# 交主线（docs/u1/fh-report.md），不交给人工声明。表里的说明写 DDCore 在哪里写、写什么
WRITABLE = {
    "QyCampingPointBuff_points": "Query 回调的写回（events/system.cpp 的 QueryDefs，可写）",
    "QyCurioInteractionBuff_stress": "Query 回调的写回",
    "QyCurioInteractionBuff_heal": "Query 回调的写回",
    "QyInventoryExtraStackingLimit_limit": "Query 回调的写回",
    "QyInventoryReplacementEffectId_effect_id": "Query 回调的写回",
    "QyIsDisabled_disabled": "Query 回调的写回",
    "QyLootDarknessBuff_result": "Query 回调的写回（8 字节指针）",
    "QyProvisionIsItemTooltipsEnabled_enabled": "Query 回调的写回",
    "QyTownVisitIdleStressBuff_stress_relief": "Query 回调的写回",
    "QyTownVisitIdleStressBuff_flag": "Query 回调的写回",
    "TargetHit": "hit.pre 之后 td[kTargetHit] = hit（events/system.cpp）",
    "HitDataScalarSize": "hit.pre 写回伤害（float，events/system.cpp）",
    "InstStat": "combat.buff_define 往 Buff::Instance 写 stat_type（combat/combat.cpp）",
    # U1 第四轮修复续 FI 复核出会影响写的宽度项（docs/u1/fi-report.md 第 3 节）：确认用反汇编复核的宽度核对（confirm.py，按字段自己的
    # 运行时依据那条指令的访问宽度），不进人工声明。InstScalarSize、InstFlagSize、GameTextCap 改成了 RUNTIME，EffectList* 从清单删了
    "ActorFloatSize": "damage.final 部分吸收时按 float 把生命写回 Actor+ActorHp（events/system.cpp 的 SetActorHp）",
    "ActorIdSize": "hero id、怪物 guid 解析 actor 句柄，解析出的指针交给 buff_add、effect_apply 等写操作",
    "BattleIntSize": "战斗状态、怪物 guid 计数算战斗序号（PhaseTracker），决定怪物句柄还有没有效",
    "BuffGuidSize": "buff_remove 按 guid 删除时谓词按 uint32 读组 guid，返回值决定游戏删哪条",
}


def _payload_checks():
    """事件和 Query 负载字段的检查。U1 第四轮修复 FH（审核 D 的 D1-S5、D2-B2）：int、float、bool 的范围检查和字符串以 0 结尾一律 weak
    （旧偏移读到邻居字段、填充、同一个字符串的后半段照样通过）；Query 可写字段另有 DDCore 的 game_listener_writes（U1 第四轮修复 FG：
    游戏自己的回调写在哪里，负载插了字段、清单还是旧偏移时改动的字节不在登记的可写字段上，记不通过）。"""
    out = []
    for item, raw in PAYLOAD_TYPES.items():
        if item in NOT_CHECKABLE:
            continue
        name = item[2:].split("_", 1)[0]
        scene = EVENT_SCENES.get(name, "town")
        if raw == "B8":
            out.append(Check(item, "DDCore", "bool_byte_0_or_1", scene, "weak", "负载里 bool 字段的原始字节是 0 或 1（范围检查，区分不出邻近的字段），弱"))
        elif raw in ("I32", "U32"):
            out.append(Check(item, "test_events", "int_range", scene, "weak", "整数在按字段含义定的范围里（id 非负、类型是小的枚举值；范围检查），弱"))
        elif raw == "F32":
            out.append(Check(item, "test_events", "float_range", scene, "weak", "有限的 float（火把亮度在 0..200；范围检查），弱"))
        elif raw in ("Str", "Cap"):
            out.append(Check(item, "test_events", "string_terminated", scene, "weak",
                             "字符串在容量（*_cap）里以 0 结尾、可打印、非空；偏移挪进同一个字符串中间、容量变了都照样通过，弱"))
        elif item.endswith("_hero"):
            out.append(Check(item, "test_events", "ptr_is_roster_hero", scene, "strong", "英雄指针能转成名册里的英雄句柄（虚表是 HeroVtable）"))
        else:
            out.append(Check(item, "test_events", "ptr_readable", scene, "weak", "指针可读、按 8 字节对齐（看不出对象类型）"))
        if item.startswith("Qy") and item in WRITABLE:
            twin = [o for o in PAYLOAD_TYPES if o != item and o.startswith(f"Qy{name}_") and o in WRITABLE and _RAW_WIDTH[PAYLOAD_TYPES[o]] == _RAW_WIDTH[raw]]
            how = ("DDCore 在游戏自己的回调前后比负载的原始字节：改动全落在登记的可写字段上、这个字段自己被改了才通过；负载插了字段、清单还是"
                   "旧偏移时改动落在别处，记不通过。游戏回调没写这个字段时没有记录")
            if twin:
                out.append(Check(item, "DDCore", "game_listener_writes", scene, "medium",
                                 how + f"；同一负载里有同宽度的可写字段 {', '.join(twin)}，两者换序时区分不出"))
            else:
                out.append(Check(item, "DDCore", "game_listener_writes", scene, "strong", how))
    return out


_RAW_WIDTH = {"B8": 1, "I32": 4, "U32": 4, "F32": 4, "Ptr": 8, "Str": 0, "Cap": 0}


# RUNTIME 项的附加检查（不是确认用的：这些项有运行时依据，记录只说明 DDCore 留的余量没被游戏碰到，或者是 RUNTIME 依据之外的合理性
# 检查）。不算确认，但候选运行里有不通过的记录时整个版本不接受（confirm.py 的规则 4）
RUNTIME_EXTRA = (
    _c("BuffInstanceSize", "DDCore", "copy_within_size", "town", "strong", "buff_add 时复制构造、析构都没有写到 Instance 之后的余量里")
    + _c("StdFunctionSize", "DDCore", "function_slack_untouched", "town", "strong", "buff_remove 按值传的 std::function 之后的余量没有被写")
    + _c("StdFuncImplVtableSlots", "DDCore", "impl_vtable_trap_not_called", "any", "strong", "游戏调用了实现虚表之外的陷阱槽（只会有 fail）")
    # U1 第四轮修复续 FI 把这三项改成了 RUNTIME（相邻两个有语义依据的字段的距离、复制构造里 movups 串的长度），原来确认它们的弱检查
    # 留作附加检查
    + _c("InstScalarSize", "probe_layout", "buff_library_scalars", "town", "weak", "amount 是有限的 float、duration 是合理的 int32（宽度的范围检查），弱")
    + _c("InstFlagSize", "probe_layout", "buff_library_flags", "town", "weak", "false_rule、remove_if_not_active、remove_on_battle_complete 都是 0/1（范围检查），弱")
    + _c("GameTextCap", "probe_layout", "buff_library_keys", "town", "weak", "Buff 的 id 在 0x40 字节里以 0 结尾" + CAP_WEAK)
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
        if r.source != "DDCore" and r.data.get("plugin_manifest_sha256") != r.manifest_sha256:
            # U1 第四轮修复 FH（审核 D 的 D2-N2）：插件的值和常量来自插件自己编进去的清单，身份字段的哈希取自 DDCore；两者不同（插件和
            # DDCore 不是同一份清单构建的）或者没有（FG 之前的插件）时整条记录不算
            why.append(f"插件编进去的清单哈希 {str(r.data.get('plugin_manifest_sha256'))[:12]}… 和记录的 {str(r.manifest_sha256)[:12]}… 不同"
                       "（插件和 DDCore 不是同一份清单构建的，或者是 FG 之前的插件）")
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
    """按项汇总合格的记录：{项: {"status": "pass"/"fail"/"weak_only"/"needs_also", "pass": [...], "fail": [...], "counted": [...]}}。
    有 fail 就是 fail；只有 weak 检查的 pass、allow_weak 为假时是 weak_only（不算确认）；非 weak 的通过只来自带 also 的检查、而 also
    里的项在这些记录里没有通过时是 needs_also（不算确认，"also" 写明还差哪些项）。counted 是算数的通过记录。"""
    by_key = {(c.item, c.source, c.check): c for c in COVERAGE}
    out = {}
    for r in records:
        e = out.setdefault(r.item, {"pass": [], "fail": []})
        e["pass" if r.verdict == "pass" else "fail"].append(r)
    raw = {}
    for item, e in out.items():
        if e["fail"]:
            raw[item] = "fail"
        elif any(allow_weak or getattr(by_key.get((item, r.source, r.check)), "strength", None) != "weak" for r in e["pass"]):
            raw[item] = "pass"
        else:
            raw[item] = "weak_only"
    for item, e in out.items():
        e["status"] = raw[item]
        e["counted"] = []
        if e["status"] != "pass":
            continue
        lacking = set()
        for r in e["pass"]:
            c = by_key.get((item, r.source, r.check))
            if not allow_weak and getattr(c, "strength", None) == "weak":
                continue
            need = [a for a in (c.also if c else ()) if raw.get(a) != "pass"]
            if need:
                lacking.update(need)
            else:
                e["counted"].append(r)
        if not e["counted"]:
            e["status"] = "needs_also"
            e["also"] = sorted(lacking)
    return out


def derived_status(item, per_item):
    """推出的项（DERIVED）：前缀匹配到的 Ev*/Qy* 项全部有通过的记录时（指针字段只有弱检查，弱的通过也算）才是 pass，任何一项
    fail 时 fail，其余 missing。"""
    prefixes = DERIVED[item].split()
    members = [c.item for c in COVERAGE if any(c.item.startswith(p) for p in prefixes) and c.item not in NOT_CHECKABLE]
    statuses = {m: per_item.get(m, {}).get("status", "missing") for m in set(members)}
    if any(s == "fail" for s in statuses.values()):
        return "fail", statuses
    return ("pass" if all(s in ("pass", "weak_only", "needs_also") for s in statuses.values()) else "missing"), statuses
