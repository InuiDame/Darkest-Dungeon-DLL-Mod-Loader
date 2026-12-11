# 暗黑地牢 MOD 加载器 预制功能说明（面向 MOD 制作者）

> Darkest Dungeon Mod Loader Built-in Features (for Mod Authors)

最后更新 / Last updated: 2026-12-12

本文介绍随加载器预装、可以直接在 MOD 中使用的功能。这些功能位于 mods\DD Mod Lib，最先加载且始终启用，你的 MOD 不需要携带对应的 DLL。
This document covers the features that come with the loader and can be used directly in your mod. They live in mods\DD Mod Lib, load first and are always enabled, so your mod does not need to ship their DLLs.

如果 MOD 里带了同名 DLL，加载器只使用这里的版本，MOD 目录里的副本和它旁边的配置文件都不会生效。
If your mod ships a DLL with the same name, the loader only uses the copy here. The copy in your mod and any config next to it have no effect.

<!-- TOC -->
## 目录 / Contents

0. [新协议插件接口（DDCore）/ Native Plugin API](#native-plugin-api)
1. [buff_icon：自定义 Buff 图标 / Custom Buff Icons](#custom-buff-icons)
2. [DeathBlowCapMod：死门抗性上限 / Death Blow Resist Cap / ProtectionCapMod：保护上限 / Protection Cap](#protection-cap)
3. [custom_type_effects：自定义技能类型触发器 / Custom Skill Type Triggers](#custom-skill-type-triggers)
4. [dd_immune：kill / control / capture 免疫 / Kill, Control and Capture Immunity](#kill-control-and-capture-immunity)
5. [SpineFix：spine 2.1 切片时间线与混合模式 / Spine 2.1 Timeline and Blend Mode Fixes](#spine-2-1-timeline-and-blend-mode-fixes)
6. [hero_level_cap：英雄等级上限 / Per-class Hero Level Cap](#per-class-hero-level-cap)
7. [level_up_buff：升级时附加自定义 Buff / Custom Buffs on Level Up](#custom-buffs-on-level-up)
8. [hero_aura：英雄职业光环 Buff / Hero Class Aura Buffs](#hero-class-aura-buffs)

<!-- /TOC -->

<a id="native-plugin-api"></a>
## 新协议插件接口（DDCore）/ Native Plugin API (DDCore)

> **未完成声明 / Work in progress**：DDCore 及其提供的新协议插件接口仍在开发中，尚未完成。当前随安装包提供的版本用于测试和早期适配，接口、结构、版本规则都可能变更，部分功能可能不可用或在不同游戏版本上失效。插件必须与 DDCore 一起重新构建；不要依赖这些接口发布正式 MOD。Old-style DLL（上面各节的功能）不受影响。
> DDCore and its native plugin API are still under development and not complete. The version shipped in the installer is for testing and early adoption; interfaces, structures and version rules may change, and some features may be unavailable or fail on different game versions. Plugins must be rebuilt together with DDCore. Do not rely on these interfaces for released mods. Old-style DLLs (the features in the sections below) are unaffected.

新协议插件是导出 `DDPlugin_Query` / `DDPlugin_Load` 的 DLL，由 DDCore 在 `CreateAppSystems` 之前加载，通过纯 C 服务表调用加载器能力。头文件是 `sdk/include/dd/dd_api.h`（C）与 `sdk/include/dd/dd.hpp`（C++ 封装）。旧式 DLL 走原来的 `LoadLibrary` + `DllMain` 路径，不需要这些导出。
A native plugin is a DLL exporting `DDPlugin_Query` / `DDPlugin_Load`. DDCore loads it before `CreateAppSystems`, and the plugin calls loader capabilities through pure-C service tables. Headers: `sdk/include/dd/dd_api.h` (C) and `sdk/include/dd/dd.hpp` (C++ wrapper). Old-style DLLs keep the original `LoadLibrary` + `DllMain` path and need none of these exports.

插件在 `DDPlugin_Query` 里填写 `DDPluginInfo`（名字、版本 `DD_VERSION_MAKE`、依赖），在 `DDPlugin_Load` 里拿到 `DDApi`，用 `api->query("服务名", 最低版本)` 取服务表；返回的表在进程生命周期内有效，可以缓存。缺少任一必须导出时按旧式 DLL 处理。结构都以 `size` 开头，跨边界字符串是 UTF-8，STL 对象不跨边界。ABI 版本 major 不同直接拒绝，插件 minor 高于 DDCore 时拒绝。
A plugin fills `DDPluginInfo` (name, version via `DD_VERSION_MAKE`, deps) in `DDPlugin_Query`, receives `DDApi` in `DDPlugin_Load`, and obtains services with `api->query(name, min_version)`. Returned tables live for the process lifetime and may be cached. Missing either required export falls back to old-style DLL handling. Every struct starts with `size`, strings across the boundary are UTF-8, and STL objects never cross it. A different ABI major is rejected, as is a plugin minor higher than DDCore's.

### 一、log：日志服务 / Log Service

`DD_SERVICE_LOG`，版本 1。`write(plugin, level, message)` 写入 `<游戏根目录>\DDModLoader\log\<插件名>.log`（每次启动覆盖），线程安全。级别：`DD_LOG_TRACE/DEBUG/INFO/WARN/ERROR`。
`DD_SERVICE_LOG`, version 1. `write(plugin, level, message)` writes to `<game root>\DDModLoader\log\<plugin name>.log` (overwritten each start), thread-safe. Levels: `DD_LOG_TRACE/DEBUG/INFO/WARN/ERROR`.

### 二、task：主线程任务 / Main-thread Tasks

`DD_SERVICE_TASK`，版本 1。`post(plugin, fn, user)` 排到主线程，`post_delayed(..., delay_ms)` 延时执行，`cancel(plugin, id)` 取消未开始的任务，`is_main_thread()` 判断当前线程。任务从第一帧开始执行，可能早于 `ASSETS_READY`；同帧按提交顺序，任务里再提交的任务下一帧执行。回调崩溃会被捕获并写日志。
`DD_SERVICE_TASK`, version 1. `post(plugin, fn, user)` queues work on the main thread, `post_delayed(..., delay_ms)` delays it, `cancel(plugin, id)` cancels a not-yet-started task, `is_main_thread()` checks the current thread. Tasks run from the first frame, possibly before `ASSETS_READY`; same-frame order is submission order, tasks posted from a task run the next frame. Callback crashes are caught and logged.

### 三、lifecycle：生命周期阶段 / Lifecycle Phases

`DD_SERVICE_LIFECYCLE`，版本 1。`subscribe(plugin, phase, fn, user)` / `unsubscribe(plugin, id)`，另提供 `current_phase()` 与 `campaign_active()`。阶段全部在主线程、同阶段按注册顺序：`EARLY`（所有插件 Load 之后、CreateAppSystems 之前）、`APP_READY`、`ASSETS_READY`、`CAMPAIGN_LOAD`、`TICK`（每帧）、`CAMPAIGN_UNLOAD`。已过的一次性阶段注册后会补调一次，`event->late` 为 1；`CAMPAIGN_UNLOAD` 不补调。回调里可以订阅/取消，对正在派发的本阶段生效。
`DD_SERVICE_LIFECYCLE`, version 1. `subscribe(plugin, phase, fn, user)` / `unsubscribe(plugin, id)`, plus `current_phase()` and `campaign_active()`. All phases run on the main thread in registration order: `EARLY` (after every plugin's Load, before CreateAppSystems), `APP_READY`, `ASSETS_READY`, `CAMPAIGN_LOAD`, `TICK` (each frame), `CAMPAIGN_UNLOAD`. Registering after a one-shot phase has passed still calls back once with `event->late = 1`; `CAMPAIGN_UNLOAD` is not replayed. Callbacks may subscribe/unsubscribe, affecting the phase currently being dispatched.

### 四、hook：函数与虚表 hook / Function and Vtable Hooks

`DD_SERVICE_HOOK`，版本 1。`install(plugin, spec, &handle)` / `remove(plugin, handle)`，`result_text(result)` 取错误文字，`scan(pattern, &address)` 在 Darkest.exe 的 .text 里查特征码（要求唯一命中）。优先虚表 hook（`DD_HOOK_VTABLE`，不碰函数体）；内联 hook 要求入口期望字节匹配，已是跳转时返回 `DD_HOOK_E_ALREADY_HOOKED`，不破坏别人的补丁。同一目标按 `priority` 升序串链，detour 通过 `*original` 调用下一环。安装/移除内联 hook 只能在主线程的安全时机；加载线程运行期间会返回 `DD_HOOK_E_BAD_TIMING`。DDCore 与旧式 DLL 的加载先后不固定，抢先内联 hook 会让它们之后的特征码匹配失败。
`DD_SERVICE_HOOK`, version 1. `install(plugin, spec, &handle)` / `remove(plugin, handle)`, `result_text(result)` for error strings, and `scan(pattern, &address)` for unique pattern hits in Darkest.exe .text. Prefer vtable hooks (`DD_HOOK_VTABLE`, no function-body patching). Inline hooks require matching entry bytes; an existing jump returns `DD_HOOK_E_ALREADY_HOOKED` without touching the other patch. One target chains hooks by ascending `priority`, each detour calling the next via `*original`. Inline install/remove must run on the main thread at a safe time; during loader threads it returns `DD_HOOK_E_BAD_TIMING`. DDCore and old-style DLL load order is not fixed; hooking a target first can break their later pattern matches.

### 五、game_info：游戏与环境信息 / Game and Environment Info

`DD_SERVICE_GAME_INFO`，版本 1。只读字符串：`core_version()`、`exe_sha1()`、`build_label()`（`steam` / `nosteam` / `unknown`）、`svn_revision()`、`game_root()`、`exe_dir()`、`mods_dir()`、`log_dir()`、`plugin_path(plugin)`、`image_base()`、`image_size()`，以及 U1 新增的 `run_id()`、`manifest_sha256()`、`layout_mode()`（布局核对用）。字符串在进程生命周期内有效。
`DD_SERVICE_GAME_INFO`, version 1. Read-only strings: `core_version()`, `exe_sha1()`, `build_label()` (`steam` / `nosteam` / `unknown`), `svn_revision()`, `game_root()`, `exe_dir()`, `mods_dir()`, `log_dir()`, `plugin_path(plugin)`, `image_base()`, `image_size()`, plus U1 additions `run_id()`, `manifest_sha256()`, `layout_mode()` for layout checks. Strings remain valid for the process lifetime.

### 六、events：事件系统 / Event System

`DD_SERVICE_EVENTS`，版本 1。主题分三类：`native.<类名>`（只读）、`query.<类名>`（可写结果）、语义主题（`damage.pre/post/final`、`effect.*`、`skill.*`、`hit.*`、`battle.*`、`buff.*`、`actor.*`、`raid.*`、`campaign.*` 等）和插件自定义主题。用 `subscribe(plugin, topic, fn, user, options)` 订阅，`options` 可指定优先级、作用域（`PLUGIN/CAMPAIGN/RAID/BATTLE`）和撤销通知；`unsubscribe`、`topic_count/topic_at/topic_info/topic_available/topic_field_at` 用于枚举与诊断。回调里用 `get_int/float/bool/string/pointer` 读字段，`.pre` 与 `query.*` 可写字段用 `set_*`，`cancel()` 取消 `.pre` 事件。只有 `native.*` 之外的 `.pre`、`query.*` 和 `damage.final` 可写。派发按优先级升序、同优先级按注册先后；回调在 SEH 隔离下运行，崩溃后取消该订阅。非主线程派发的原生事件复制后排队到主线程，只读且不可取消。
`DD_SERVICE_EVENTS`, version 1. Topics come in three kinds: `native.<Class>` (read-only), `query.<Class>` (writable result), semantic topics (`damage.pre/post/final`, `effect.*`, `skill.*`, `hit.*`, `battle.*`, `buff.*`, `actor.*`, `raid.*`, `campaign.*`, etc.) and plugin-defined topics. Subscribe with `subscribe(plugin, topic, fn, user, options)`, where options set priority, scope (`PLUGIN/CAMPAIGN/RAID/BATTLE`) and an end callback; `unsubscribe`, `topic_count/topic_at/topic_info/topic_available/topic_field_at` serve enumeration and diagnostics. In callbacks use `get_int/float/bool/string/pointer` to read fields, `set_*` on writable fields in `.pre` and `query.*`, and `cancel()` on `.pre` events. Only `.pre`, `query.*` and `damage.final` are writable. Dispatch is by ascending priority then registration order; callbacks run under SEH isolation and a crashing callback is unsubscribed. Native events dispatched off-thread are copied and queued to the main thread as read-only, non-cancellable events.

### 七、game：游戏状态查询 / Game State Queries

`DD_SERVICE_GAME`，版本 2，全部只在主线程调用。启用 Mod 列表：`mods_available()`、`mod_count()`、`mod_at(index, out)`。Actor 句柄 `DDActorRef` 是值不是指针，可复制保存，每次使用由 DDCore 重新解析：`actor_kinds()`、`raid_serial()`、`battle_serial()`、`actor_from_pointer(ptr, &ref)`、`actor_find(kind, id, &ref)`、`actor_resolve(&ref)`、`actor_info(&ref, &out)`，以及只读枚举 `party_heroes(out, capacity, &count)`、`battle_monsters(out, capacity, &count)`、`battle_state()`。句柄带存档/探索/战斗序号，跨战斗、跨存档失效，不会指到别的对象。
`DD_SERVICE_GAME`, version 2, all main-thread only. Enabled mods: `mods_available()`, `mod_count()`, `mod_at(index, out)`. Actor handles (`DDActorRef`) are values, not pointers: copy and store them; DDCore re-resolves on each use. `actor_kinds()`, `raid_serial()`, `battle_serial()`, `actor_from_pointer(ptr, &ref)`, `actor_find(kind, id, &ref)`, `actor_resolve(&ref)`, `actor_info(&ref, &out)`, plus read-only enumerations `party_heroes(out, capacity, &count)`, `battle_monsters(out, capacity, &count)`, `battle_state()`. Handles carry campaign/raid/battle serials and stop resolving across battles or saves, so they never point at the wrong object.

### 八、combat：战斗数据读写与定义 / Combat Data and Definitions

`DD_SERVICE_COMBAT`，版本 1。读写 buff、effect、技能并注册自定义规则。读：`buff_list/buff_get/buff_def_get/effect_get/skill_info`，用 `read_ready()` 判断加载中（加载线程会增删表，此时读不可信）。写：`buff_add/buff_remove/buff_define`、`effect_apply/effect_define`、`rule_register/rule_unregister/rule_stats`、`set_op_handler`、`skill_from_pointer`，用 `safe_point()` 判断是否立即执行。安全点立即执行并返回 `DD_COMBAT_OK`；事件回调里排队到下一帧并返回 `DD_COMBAT_QUEUED`，结果经操作回调通知；规则回调里一律返回 `DD_COMBAT_E_IN_RULE`。运行时定义每次进存档都要重新注册/定义。自定义规则写 `rule_type "is_actor_status"` 或 `"actorStatus"`，`rule_data.string` 填注册名，回调返回 `DD_RULE_TRUE/FALSE/ORIGINAL`。
`DD_SERVICE_COMBAT`, version 1. Read and write buffs, effects and skills, and register custom rules. Reads: `buff_list/buff_get/buff_def_get/effect_get/skill_info`, with `read_ready()` to detect loading (loader threads mutate the tables). Writes: `buff_add/buff_remove/buff_define`, `effect_apply/effect_define`, `rule_register/rule_unregister/rule_stats`, `set_op_handler`, `skill_from_pointer`, with `safe_point()` for immediate execution. At a safe point a write runs immediately and returns `DD_COMBAT_OK`; inside an event callback it is queued for the next frame with `DD_COMBAT_QUEUED` and reported through the op handler; inside a rule callback it always returns `DD_COMBAT_E_IN_RULE`. Runtime definitions must be re-registered on every campaign load. Custom rules use `rule_type "is_actor_status"` or `"actorStatus"` with the registered name in `rule_data.string`; the callback returns `DD_RULE_TRUE/FALSE/ORIGINAL`.

### 九、persist：存档旁路 / Save Sidecar

`DD_SERVICE_PERSIST`，版本 1。把插件数据按存档保存在游戏存档旁边：`<游戏根目录>\DDModLoader\save\<账号>\<设备名>\<插件名>\<key>.ddsave`，每次写保留上一代 `.ddsave.prev`。在 `DDPlugin_Load` / `EARLY` 里 `declare(plugin, on_save, on_verify, user)`；存档写入后在 `on_save` 或 `campaign.save` 回调里 `save(plugin, key, data, size, version)`；进存档后 `load(plugin, key, &out)` 读出，状态为 `LOADED/PREV/EMPTY/MISMATCH/UNAVAILABLE`。数据按名册内容哈希核对，一致才交回，不一致时不给数据；`info()` 给出诊断信息。只在主线程调用。
`DD_SERVICE_PERSIST`, version 1. Stores plugin data alongside game saves at `<game root>\DDModLoader\save\<account>\<device>\<plugin>\<key>.ddsave`, keeping one `.ddsave.prev` generation. Call `declare(plugin, on_save, on_verify, user)` in `DDPlugin_Load` / `EARLY`; call `save(plugin, key, data, size, version)` from `on_save` or a `campaign.save` callback after a save; call `load(plugin, key, &out)` after campaign load, with status `LOADED/PREV/EMPTY/MISMATCH/UNAVAILABLE`. Data is checked against the roster content hash and only returned when it matches; `info()` provides diagnostics. Main-thread only.

<a id="custom-buff-icons"></a>
## buff_icon：自定义 Buff 图标 / Custom Buff Icons


在 buff 的 JSON 里加一个字段，就能让它在角色状态栏显示你自己的图标。
Add one field to a buff's JSON to give it your own icon on the character status tray.


### 一、快速开始 / Quick Start

1. 准备一张 PNG 图标，放到 <你的 MOD>/overlays/tray_my_icon.png。原版状态栏图标的尺寸是 24×24。
   Put a PNG icon at <your mod>/overlays/tray_my_icon.png. The original tray icons are 24x24.

2. 在 <你的 MOD>/shared/buffs/*.buffs.json 的 buff 上加入 buff_icon。其余字段按原版写法，下面省略了一部分。
   Add buff_icon to a buff in <your mod>/shared/buffs/*.buffs.json. Other fields follow the original format, and some are omitted below.

   {
       "buffs": [
           {
               "id": "my_buff",
               "stat_type": "hp_dot_heal",
               "amount": 13,
               "buff_icon": "my_icon"
           }
       ]
   }

3. 重启游戏，进入地牢，让角色获得这个 buff。
   Restart the game, enter a dungeon and apply the buff to a character.

4. 如果图标没有出现，请看第六节的日志说明。
   If the icon does not appear, see the log guide in section 6.


### 二、字段规则 / Field Rules

* buff_icon 写在 "buffs" 数组里的 buff 对象上。该 buff 必须有字符串类型的 id，buff_icon 也必须是字符串，空字符串视为未配置。
  buff_icon goes on a buff object in the "buffs" array. The buff needs a string id, buff_icon must also be a string, and an empty string counts as not set.

* 会读取 shared/buffs 及其子目录中所有以 .buffs.json 结尾的文件。
  Every file ending in .buffs.json under shared/buffs, including subfolders, is read.

* 只读取 mods 文件夹中的 MOD、创意工坊 MOD 和游戏本体。在配置工具里添加的额外 MOD 目录不会被读取。
  Only mods in the mods folder, Workshop mods and the base game are read. Extra mod folders added in the configuration tool are not.

* 这些文件只在游戏启动时读取一次，修改 JSON 或图标后需要重启游戏。
  These files are read once when the game starts, so restart the game after changing JSON or icons.

* 同一个 buff id 在多处配置 buff_icon 时，优先级为本地 MOD、创意工坊 MOD、游戏本体。
  When the same buff id has buff_icon in several places, the priority is local mods, then Workshop mods, then the base game.

* JSON 可以有注释，但不能有尾随逗号，否则这个文件里的 buff_icon 会全部跳过。
  JSON may contain comments but no trailing commas. Otherwise every buff_icon in that file is skipped.


### 三、图标文件 / Icon Files

* "buff_icon": "my_icon" 会依次查找 overlays/tray_my_icon.png 和 overlays/my_icon.png。名称不区分大小写，末尾的 .png 可写可不写。
  "buff_icon": "my_icon" looks for overlays/tray_my_icon.png, then overlays/my_icon.png. Names are case-insensitive and the trailing .png is optional.

* 可以使用 overlays 下的子目录，"buff_icon": "sub/my_icon" 对应 overlays/sub/my_icon.png。tray_ 前缀不会加到子目录里的文件名上，请写完整文件名。
  Subfolders of overlays work: "buff_icon": "sub/my_icon" maps to overlays/sub/my_icon.png. The tray_ prefix is not added to file names inside subfolders, so write the full name.

* 查找顺序：定义该 buff 的 MOD、其他本地 MOD、创意工坊 MOD、游戏本体。
  Search order: the mod that defines the buff, other local mods, Workshop mods, the base game.

* 多个 buff 指向同一个文件时，合并成一个图标。
  Buffs that point to the same file share one icon.


### 四、显示规则 / Display Rules

* 配置了 buff_icon 的 buff 从原来的分组中拆出，单独显示一个图标。同一单位上没有配置的同类 buff 仍显示原版图标。
  A buff with buff_icon is taken out of its original group and shown with its own icon. Similar buffs on the same unit without the field keep the original icon.

* 这个功能只替换图标。悬停时使用该 buff 所属分组的原版提示框，内容只统计使用这个图标的 buff，不能自定义提示文字。
  Only the icon changes. The tooltip is the original one for the buff's group and counts only buffs that use this icon. Custom tooltip text is not supported.

* buff 本身要能显示在状态栏，图标才会出现。DOT 类 buff 的 amount 大于 0 时才归入 DOT 分组。
  The buff must be one that would normally appear on the status tray. A DOT buff only counts as a DOT when its amount is above 0.

* 同一个图标同时用于增益和减益时，悬停只显示其中一种。
  If one icon is used for both buffs and debuffs, the tooltip shows only one of them.

支持的 buff 类别 / Supported buff categories:

* 普通增益、减益
  Regular buffs and debuffs

* 毒、流血、灼烧、压力、位移、愈合 DOT
  Poison, bleed, burn, stress, shift and heal DOTs

* 永不再犯、决心经验加成、城镇事件
  Never-again, resolve XP bonus and town events

* 死门效果、反击、战斗修正
  Death's door effects, riposte and combat modifiers


### 五、不支持的情况 / Not Supported

* 痴狂、美德、标记、死门、守护、潜行等图标不由 buff 列表决定，不受 buff_icon 影响。
  Affliction, virtue, mark, death's door, guard, stealth and similar icons do not come from the buff list, so buff_icon does not affect them.

* 技能效果临时生成、没有 JSON id 的 buff 无法配置图标。
  Buffs generated by skill effects without a JSON id cannot be given an icon.


### 六、排查问题 / Troubleshooting

日志位置 / Log file: <游戏根目录 / game root>\DDModLoader\log\buff_icon.log

[MAP] <id> -> <path>
  buff 已映射到图标文件。
  The buff is mapped to an icon file.

Custom icon '...' of buff '...' not found
  所有位置都找不到图标文件，请检查文件名和 overlays 路径。
  No icon file was found. Check the file name and the overlays path.

JSON parse failed in ...
  该文件不是合法 JSON，常见原因是尾随逗号。
  The file is not valid JSON. A trailing comma is a common cause.

All hooks installed and enabled successfully.
  功能已生效。
  The feature is active.

Incompatible game version, hooks are not installed
  当前游戏版本尚未适配，功能不生效，游戏照常运行并显示原版图标。
  This game version is not supported yet. The feature is off, and the game runs normally with the original icons.

Added N custom tray icon(s) to overlay
  进入地牢时已注册 N 个自定义图标。
  N custom icons were registered when entering a dungeon.


### 七、发布 MOD / Publishing Your Mod

* 不需要在 MOD 里携带 buff_icon.dll。玩家安装加载器时已经有了，MOD 里的同名副本不会被加载。
  Your mod does not need to ship buff_icon.dll. Players already get it with the loader, and a same-named copy in your mod is not loaded.

* 请在 MOD 说明里告知玩家需要安装 DDModLoader。未安装时游戏会忽略 buff_icon 字段，buff 显示原版图标。
  Tell players in your mod description that DDModLoader is required. Without it the game ignores the buff_icon field and shows the original icon.

* 当前支持 Steam 版和离线版的 64 位程序。
  The current 64-bit Steam and offline builds are supported.


<a id="protection-cap"></a>
## DeathBlowCapMod：死门抗性上限 / Death Blow Resist Cap<br>ProtectionCapMod：保护上限 / Protection Cap


这两个功能用来修改游戏写死的属性上限，用法相同，这里一起说明。
These two features change attribute caps that are hard-coded in the game. They work the same way and are described together.


### 一、配置方法 / Configuration

配置文件位于 <游戏根目录>\DDModLoader\cfg，修改后需要重启游戏。
The config files are in <game root>\DDModLoader\cfg. Restart the game after changing them.

DeathBlowCap.cfg
  死门抗性（death_blow），原版上限 87%，安装后默认 cap = 0.87。
  Death blow resistance (death_blow). The original cap is 87% and the installed default is cap = 0.87.

ProtectionCap.cfg
  保护（protection_rating），原版上限 80%，安装后默认 cap = 0.80。
  Protection (protection_rating). The original cap is 80% and the installed default is cap = 0.80.

示例 / Example:
   cap = 0.95

* cap 可以写小数或百分比，0.95 和 95% 等价。取值范围 0.0 ~ 10.0，超出时按边界取值。
  cap accepts a decimal or a percentage, so 0.95 and 95% are the same. The range is 0.0 to 10.0, and values outside it are clamped.

* # 和 // 之后的内容是注释。
  Text after # or // is a comment.

* cap 等于原版数值时，这个功能完全不修改游戏。
  While cap equals the original value, the feature does not change the game at all.

* 保护的 cap = 1.00 表示承受 0 伤害。超过 1.0 可能导致负概率或负伤害，请谨慎使用。
  A protection cap of 1.00 means no damage taken. Values above 1.0 may produce negative chances or negative damage.

* 重新安装加载器时保留已修改的配置，卸载加载器时配置文件会一起删除。
  Changed values are kept when the loader is reinstalled. The config files are removed when the loader is uninstalled.

* 删除 ProtectionCap.cfg 后，下次启动会重新生成并使用 cap = 0.95，不是原版的 0.80。
  If ProtectionCap.cfg is deleted, the next start creates a new one and uses cap = 0.95, not the original 0.80.


### 二、注意事项 / Notes

* 上限对整个游戏生效，同一份游戏只有一个数值，不能按 MOD 单独设置。
  The cap applies to the whole game. There is one value per game install, and it cannot be set per mod.

* 修改的是主程序中所有等于原版上限的常量（0.87/87.0 或 0.8/80.0），同值的其他常量也会一起改变。
  Every constant in the game executable equal to the original cap (0.87/87.0 or 0.8/80.0) is replaced, so other constants with the same value change too.

* 两个 cap 不要设成对方的原版数值，即 ProtectionCap 不要设为 0.87，DeathBlowCap 不要设为 0.80，否则可能被另一个插件再次改写。
  Do not set either cap to the other one's original value (ProtectionCap to 0.87 or DeathBlowCap to 0.80), or the other plugin may overwrite it.

* 这两个功能不校验游戏版本，游戏更新后需要重新确认是否仍然有效。
  These two features do not check the game version, so recheck them after a game patch.

* 没有日志文件，运行信息输出到 Windows 调试通道，可以用 DebugView 查看，前缀是 [DeathBlowCap] 和 [ProtCap]。
  There is no log file. Messages go to the Windows debug output and can be read with DebugView, under the prefixes [DeathBlowCap] and [ProtCap].


### 三、发布 MOD / Publishing Your Mod

* 不需要在 MOD 里携带这两个 DLL 和配置文件。MOD 里的同名 DLL 不会被加载，旁边的配置文件也不会被读取。
  Your mod does not need to ship these DLLs or config files. A same-named DLL in your mod is not loaded, and the config next to it is not read.

* MOD 文件不会改动 DDModLoader\cfg 下的配置。如果你的 MOD 需要特定的上限，请在 MOD 说明里告诉玩家要把 cap 改成多少。
  Your mod files do not change the config in DDModLoader\cfg. If your mod needs a specific cap, tell players in your mod description what to set cap to.


<a id="custom-skill-type-triggers"></a>
## custom_type_effects：自定义技能类型触发器 / Custom Skill Type Triggers


原版的攻击附加效果只在技能 .type 为 "melee" 或 "ranged" 时生效。把 .type 改成特殊类型或自定义类型后，buff 和 trinket 上的这些触发器就不再触发。这个功能让它们可以按任意自定义 .type 追加效果。
Vanilla attack additional effects only fire when a skill's .type is "melee" or "ranged". Setting .type to a special or custom type disables those buff and trinket triggers. This feature lets them attach effects to any custom .type.


### 一、快速开始 / Quick Start

1. 按原版写法在 <你的 MOD>/effects/*.effects.darkest 里定义效果，例如 "My Shadow Step Heal"。
   Define your effects in <your mod>/effects/*.effects.darkest as usual, for example "My Shadow Step Heal".

2. 给 buff 或 trinket 加上以目标 .type 开头的字段，这里用 shadow_step 举例。其余字段按原版写法，下面省略了一部分。
   Add a field named after the target .type to a buff or a trinket. This example uses shadow_step. Other fields follow the original format, and some are omitted below.

   {
       "buffs": [
           {
               "id": "my_buff",
               "stat_type": "combat_stat_add",
               "stat_sub_type": "speed",
               "amount": 1,
               "shadow_step_type_additional_effect_ids": [ "My Shadow Step Heal" ]
           }
       ]
   }

   {
       "entries": [
           {
               "id": "my_trinket",
               "buffs": [ "my_buff" ],
               "rarity": "very_rare",
               "shadow_step_type_additional_effects": [ "My Shadow Step Stress Heal" ]
           }
       ]
   }

3. 在 <你的 MOD>/heroes/<英雄>/*.info.darkest 里把对应技能的 .type 改成同一个值，其余字段保持原样。
   Set .type on the matching skill in <your mod>/heroes/<hero>/*.info.darkest to the same value and leave the other fields as they were.

   combat_skill: .id "smite" .level 0 .type "shadow_step" .atk 85% .dmg 0% .crit 0% .launch 21 .target 12 .is_crit_valid True .effect "My Skill Effect"

4. 重启游戏，进入战斗使用该技能。
   Restart the game, enter combat and use that skill.

5. 如果效果没有出现，请看第五节的日志说明。
   If the effect does not appear, see the log guide in section 5.


### 二、字段规则 / Field Rules

* 两种后缀都可用：<type>_type_additional_effect_ids 和 <type>_type_additional_effects。在 *.buffs.json 和 *.entries.trinkets.json 里都认，不限于某一种文件。
  Both suffixes work: <type>_type_additional_effect_ids and <type>_type_additional_effects. Either can be used in *.buffs.json and *.entries.trinkets.json.

* <type> 就是技能 .type 的字符串。匹配时不区分大小写、忽略首尾空白，所以 shadow_step_type_... 对应 .type "shadow_step" 或 .type "Shadow_Step"。
  <type> is the skill's .type string. Matching is case-insensitive and ignores surrounding whitespace, so shadow_step_type_... matches .type "shadow_step" or .type "Shadow_Step".

* 值可以是字符串数组或单个字符串。同一个字段里重复的效果名只触发一次。
  The value can be an array of strings or a single string. Duplicate effect names in one field fire only once.

* 效果名必须能在某个 *.effects.darkest 里查到，且区分大小写。查不到时只会写日志，不会让游戏报错。
  Effect names must exist in some *.effects.darkest and are case-sensitive. A missing name only produces a log entry and does not break the game.

* buff 字段写在 "buffs" 数组的对象上，trinket 字段写在 "entries" 数组的对象上；两者都必须有字符串类型的 id。
  Buff fields go on objects in the "buffs" array, trinket fields on objects in the "entries" array. Both need a string id.

* 字段必须带 _type_ 标记，因此不会和 attack_additional_effect_ids、melee_attack_additional_effect_ids 等原版字段冲突。
  Fields must contain the _type_ marker, so they cannot clash with vanilla fields such as attack_additional_effect_ids or melee_attack_additional_effect_ids.

* 会读取游戏本体、dlc、本地 MOD 和创意工坊 MOD 下的 *.buffs.json 与 *.entries.trinkets.json。在配置工具里添加的额外 MOD 目录不会被读取。
  The base game, dlc, local mods and Workshop mods are scanned for *.buffs.json and *.entries.trinkets.json. Extra mod folders added in the configuration tool are not.

* 这些文件只在游戏启动时读取一次，修改 JSON 后需要重启游戏。JSON 可以有注释，但不能有尾随逗号，否则该文件会被跳过。
  These files are read once when the game starts, so restart after changing JSON. Comments are allowed but trailing commas are not, otherwise that file is skipped.

* 同一个 id 的同一个 type 在多处定义时，优先级为本地 MOD、创意工坊 MOD、游戏本体；不同 type 的规则会累加。
  When the same id and type are defined in several places, the priority is local mods, then Workshop mods, then the base game. Rules for different types accumulate.


### 三、屏蔽的 type 与配置 / Blocked Types and Configuration

* 默认屏蔽 teleport、melee、ranged、move。teleport 技能使用后会传送出战斗；另外三种已有原版触发器或属于位移技能。
  teleport, melee, ranged and move are blocked by default. A teleport skill moves the hero out of combat, while the other three are covered by vanilla triggers or are movement skills.

* 为屏蔽的 type 写的字段会被跳过并在日志里给出警告。.type 为 melee / ranged 时只有原版触发器生效，自定义触发器不会重复触发。
  Fields written for a blocked type are skipped with a log warning. When .type is melee or ranged, only vanilla triggers fire and custom triggers do not double up.

配置文件位于 <游戏根目录>\DDModLoader\cfg\CustomTypeEffects.cfg，和 DeathBlowCap.cfg 等放在同一个目录，修改后需要重启游戏。
The config file is <game root>\DDModLoader\cfg\CustomTypeEffects.cfg, alongside DeathBlowCap.cfg and the others. Restart the game after changing it.

示例 / Example:
   blocked_types = teleport, melee, ranged, move

* # 和 // 之后的内容是注释，配置按 key = value 逐行读取。
  Text after # or // is a comment; the config is read line by line as key = value.

* 多个 type 用逗号或空白分隔；重复写 blocked_types 行会合并。出现这个键即覆盖内置默认值，写成空值表示不屏蔽任何 type。
  Separate types with commas or whitespace, and repeated blocked_types lines are merged. The key overrides the built-in defaults; an empty value means nothing is blocked.

* 第一次启动时若文件不存在会自动生成一份带注释的默认配置。删掉这个键或删掉整个文件，下次启动会重新生成并使用内置默认值。MOD 目录里的同名 cfg 不会被读取。
  A commented default config is generated on first start if the file is missing. Remove the key or delete the whole file and the next start regenerates it with built-in defaults. A same-named cfg inside a mod folder is not read.

* 重新安装加载器时保留已修改的配置，卸载加载器时配置文件会一起删除。
  Changed values are kept when the loader is reinstalled. The config file is removed when the loader is uninstalled.

* 配置对整个游戏生效，同一份游戏只有一份，不能按 MOD 单独设置。
  The config applies to the whole game. There is one per game install, and it cannot be set per mod.


### 四、生效规则 / How It Triggers

* 技能使用时，若当前 .type 命中某条规则，就把对应的效果追加到游戏原本收集的效果列表里，之后走和原版完全相同的流程，包括命中/未命中、暴击和队列判定。
  When a skill is used and its .type matches a rule, the effects are appended to the list the game already collects. They then go through the exact same vanilla pipeline, including hit/miss, crit and queue handling.

* 攻击技能、友方技能以及其它调用该收集函数的路径都会生效。
  Attack skills, friendly skills and every other path through that collection function are covered.

* buff 侧沿用游戏自己的 buff 生效判定，只有当前确实生效的 buff 才会追加效果。trinket 侧按角色背包装备的 trinket id 匹配，两个饰品分别计算。
  Buffs use the game's own active-buff check, so only buffs that are currently active add effects. Trinkets are matched by the ids equipped in the character's inventory, and both slots are counted.

* 只要 .type 匹配就触发，不区分原版内部对攻击技能与友方技能的分类标记。如果只想在攻击技能上触发，请只给攻击技能使用这个自定义 .type。
  Any matching .type triggers, regardless of the game's internal attack/friendly skill flags. If you only want it on attacks, use that custom .type only on attack skills.

* 功能不改动原版 melee / ranged / attack 触发器的行为，也不会修改任何游戏文件。
  Vanilla melee / ranged / attack triggers are unchanged, and no game files are modified.


### 五、排查问题 / Troubleshooting

日志位置 / Log file: <游戏根目录 / game root>\DDModLoader\log\custom_type_effects.log

[RULE] ... .type "..." -> N effect(s)
  启动扫描到的规则，可用来确认你的 MOD 有没有被读到。
  A rule found during startup; use it to check whether your mod was read.

Loaded custom type triggers: ...
  扫描结束后的规则总数。
  Total number of rules after the scan.

No custom type triggers found.
  DLL 正常，但没有任何 MOD 定义 *_type_additional_effect* 字段。
  The DLL works, but no mod defines a *_type_additional_effect* field.

Ignoring '...' on '...': .type "..." is blocked
  该 type 在屏蔽列表里，字段被跳过。
  The type is blocked, so the field was skipped.

Undefined additional effect "..." referenced by ...
  *.effects.darkest 里没有这个名字，或大小写不一致。
  The name is missing from *.effects.darkest or the case does not match.

cfg loaded: ... / Default cfg generated: ...
  屏蔽列表的来源，日志里还会逐条列出实际生效的 type。
  Where the blocked-type list came from; the log also lists every active blocked type.

CollectEffects detour installed at +479470
  功能已生效。
  The feature is active.

Incompatible game version, hook NOT installed
  当前游戏版本尚未适配，功能不生效，游戏照常运行。
  This game version is not supported yet. The feature is off, and the game runs normally.


### 六、发布 MOD / Publishing Your Mod

* 不需要在 MOD 里携带 custom_type_effects.dll。玩家安装加载器时已经有了，MOD 里的同名 DLL 不会被加载。
  Your mod does not need to ship custom_type_effects.dll. Players already get it with the loader, and a same-named copy in your mod is not loaded.

* 请在 MOD 说明里告知玩家需要安装 DDModLoader。未安装时游戏会忽略这些字段，技能不会附带这些额外效果。
  Tell players in your mod description that DDModLoader is required. Without it the game ignores these fields and the skill gets no extra effects.

* 不要在 MOD 里改动 DDModLoader\cfg\CustomTypeEffects.cfg。如果你的 MOD 需要特定的屏蔽列表，请在 MOD 说明里告诉玩家怎么改。
  Do not change DDModLoader\cfg\CustomTypeEffects.cfg from your mod. If your mod needs a specific blocked list, tell players what to set in your mod description.

* 当前支持 Steam 版和离线版的 64 位程序。游戏更新后如果日志出现 Incompatible game version，说明需要重新适配。
  The current 64-bit Steam and offline builds are supported. After a game patch, an Incompatible game version log entry means the feature needs to be updated.


<a id="kill-control-and-capture-immunity"></a>
## dd_immune：kill / control / capture 免疫 / Kill, Control and Capture Immunity


提供三个互相独立的免疫模块，可单独或组合使用。目标只对指定的效果字段失效，同一个效果里的其它字段（如 stun、伤害 buff）照常执行。已在实机验收通过。
Three independent immunity modules; use any combination. Only the specified effect fields are suppressed, while other fields in the same effect (such as stun or damage buffs) still apply. Verified in game.

* 免疫.kill：目标不会被效果的 .kill（含 .kill_enemy_types）当场击杀。
  Kill immunity: the target is not killed on the spot by an effect's .kill (including .kill_enemy_types).
* 免疫.control：目标不会被效果的 .control 施加"控制"。事前阻断，不等同于事后解控。
  Control immunity: the target is not put under "control" by an effect's .control. It blocks before the fact and is not the same as removing control afterwards.
* 免疫.capture：目标不会被效果的 .capture（CaptureBosun / CaptureHag）捕获，同时屏蔽 .capture_remove_from_party。
  Capture immunity: the target is not captured by an effect's .capture (CaptureBosun / CaptureHag); .capture_remove_from_party is suppressed as well.

最终免疫 = class 级（info 文件）与 buff 级（buff 字段）按位 OR。三个位：kill=1、control=2、capture=4。
Final immunity is the bitwise OR of the class level (info file) and the buff level (buff fields). Bits: kill=1, control=2, capture=4.


### 一、快速开始 / Quick Start

1. 职业固有免疫：在职业文件顶层直接新增真实块 immune:，与 DDShield 的 shield: 同款，不需要 // 注释。
   For a class-wide immunity, add a real immune: block at the top level of the class file, like DDShield's shield:. No // comment needed.

   immune: .kill true .control true .capture true
   resistances: ...
   combat_skill: ...

   文件写在 <你的 MOD>/heroes/<英雄>/<英雄>.info.darkest 或 <你的 MOD>/monsters/<怪物>/<怪物>.info.darkest。
   Put the file in <your mod>/heroes/<hero>/<hero>.info.darkest or <your mod>/monsters/<monster>/<monster>.info.darkest.

2. buff 免疫：在自己的 buff JSON 里加布尔字段，值 true / false，缺省 false。
   For a buff-based immunity, add boolean fields to your buff JSON. Values are true / false and default to false.

   {
       "buffs": [
           {
               "id": "my_immune_buff",
               "stat_type": "status",
               "immune_kill": true,
               "immune_control": true,
               "immune_capture": true
           }
       ]
   }

3. 重启游戏，让角色带上该 buff 或使用对应职业。修改 info / JSON 后必须重启。
   Restart the game and give the character that buff or use that class. Restart after changing info or JSON files.


### 二、字段规则 / Field Rules

* info 形式：行首跳过空白后首个 token 为大小写不敏感的 immune: 即识别。冒号后按逗号或空白切 token，支持 .kill true / .control false / .capture 1 / .capture 0（. 前缀加布尔值），以及裸 token kill / control / capture（等价 true）。其它 token 写 WARN 忽略。
  Info form: after leading whitespace, a case-insensitive immune: token is recognized. Tokens after the colon are split by commas or whitespace. .kill true / .control false / .capture 1 / .capture 0 (dot prefix plus a boolean) and bare kill / control / capture (equivalent to true) are accepted. Other tokens are ignored with a warning.

* 同一个 info 文件里多行按顺序处理，显式 false / 0 清除之前置位，之后的 true 可再置回。为兼容旧写法，仍识别 // DD_IMMUNE: 注释，但不再要求 //。
  Multiple lines in one info file are processed in order. An explicit false / 0 clears an earlier set bit, and a later true sets it again. The old // DD_IMMUNE: comment form is still recognized for compatibility, but // is no longer required.

* 职业名取最深层目录名（与文件名相同），登记裸名、hero_class_name_ 前缀、str_monstername_ 前缀三种哈希。HeroClass+8 与部分 MonsterClass+0x48 的内嵌职业 id 都会参与查询，命中任一即生效。
  The class name is the deepest directory name (same as the file name). Three hashes are registered: the bare name, the hero_class_name_ prefix and the str_monstername_ prefix. The embedded class id at HeroClass+8 and, for some monsters, +0x48 are both queried; any match applies.

* buff 形式扫描 shared/buffs、trinkets、dlc、本地 MOD、创意工坊 MOD 下的 *.buffs.json。同 id 多处配置时按本地 MOD、创意工坊 MOD、游戏本体的优先级覆盖，显式 false 可覆盖低优先级的 true。
  Buff form scans *.buffs.json under shared/buffs, trinkets, dlc, local mods and Workshop mods. For the same id, priority is local mods, then Workshop mods, then the base game; an explicit false can override a lower-priority true.

* 这些文件只在游戏启动时读取一次，修改后需要重启游戏。info 块是格式合法的未知块，游戏会忽略但不会截断后续块。
  These files are read once at game start, so restart after changing them. The immune: block is a well-formed unknown block that the game ignores without truncating the rest of the file.

* 运行时按 buff 条目是否存在判断 active（默认不调用游戏的规则判定函数 479CD0）。同一个效果里只有对应字段被清零，其它字段照常执行。
  At runtime a buff counts as active as long as its entry exists (the game's rule check 479CD0 is not called by default). Only the matching fields of an effect are cleared; all other fields still apply.


### 三、三个模块的注意事项 / Notes on Each Module

免疫.kill / Kill immunity

* 只保证目标不被当场击杀，不改变敌人的选目标、伤害或复读逻辑。同一个效果的 stun、伤害等其它字段照常执行。
  It only prevents the instant kill. It does not change enemy targeting, damage or repeat logic. Other fields of the same effect, such as stun and damage, still apply.

* 最终 BOSS 会检测队伍人数，对秒杀招数进行复读：被点名目标没有按预期死亡时，它会再次施放该秒杀招，形成连续点名。
  The final boss checks the party size and repeats its instant-kill move: if the targeted character does not die as expected, it casts the move again, resulting in repeated targeting.

* 因此使用免疫.kill 时，应同时给该角色配备反伤或反击（riposte / 反伤类 buff、饰品或技能）。否则角色虽然不死，仍会被反复点名，压力和回合消耗很大，甚至陷入僵持；配上反伤或反击后，每次复读秒杀都会反过来造成伤害，把点名变成输出窗口。
  For this reason, pair kill immunity with damage reflection or riposte (a riposte / reflect buff, trinket or skill). Without it the character survives but is targeted again and again, costing stress and turns and possibly stalling the fight. With reflection or riposte, every repeated instant-kill deals damage back and turns the targeting into a damage window.

免疫.control / Control immunity

* .control(+0x70) 是施加控制，命中后调用 Battle::UpdateControl(...,1,0)，把目标置为被控制。本功能是事前阻断：在效果生效前把 .control 清零，让施加分支不执行。
  .control (+0x70) applies control by calling Battle::UpdateControl(...,1,0) to put the target under control. This feature blocks before the fact: it clears .control before the effect applies so the branch never runs.

* 与 .uncontrol(+0x74) 事后解控不同：本功能绝不写 .uncontrol。即使同一效果同时带 .control 和 .uncontrol，解除逻辑仍按原样执行。
  Unlike .uncontrol (+0x74), which removes control after the fact, this feature never writes .uncontrol. Even if one effect carries both .control and .uncontrol, the removal logic still runs as normal.

* stun/unstun、daze/undaze、immobilize/unimmobilize 是独立字段，不走 Battle::UpdateControl，不受本功能影响，也不会绕过本免疫。
  stun/unstun, daze/undaze and immobilize/unimmobilize are separate fields that do not go through Battle::UpdateControl. They are unaffected by this feature and cannot bypass it.

免疫.capture / Capture immunity

* 同时清零 .capture(+0x320) 与 .capture_remove_from_party(+0x324)，避免只挡住捕获却把角色移出队伍的半捕获状态。
  Both .capture (+0x320) and .capture_remove_from_party (+0x324) are cleared, avoiding a half-captured state where capture is blocked but the character is still removed from the party.


### 四、排查问题 / Troubleshooting

日志位置 / Log file: <游戏根目录 / game root>\DDModLoader\log\dd_immune.log

[INFO-RULE] class 'crusader' -> mask 0x7
  启动扫描读到某职业的 info 规则，可确认你的职业文件被扫到。
  An info rule found at startup; use it to confirm your class file was read.
[BUFF-RULE] ... -> mask 0x...
  启动扫描读到的 buff 规则。
  A buff rule found at startup.
[DIAG] class id ok: +8='crusader' +0x48='...' -> mask=0x7
  运行时成功认出职业并命中规则（前 8 次）。看到 mask 非 0 表示 class 级免疫生效。
  The class was recognized at runtime and matched a rule (first 8 times). A non-zero mask means class-level immunity is active.
[DIAG] class id read failed
  没能把 actor 解析成职业。若持续出现，说明目标不是标准 Actor 或版本不匹配。
  The actor could not be resolved to a class. If it persists, the target is not a standard actor or the game version does not match.
[DIAG] immune detour hit: mask=0x... swap=...
  免疫已作用于某个目标的 effect（前 16 次）。
  Immunity was applied to an effect on a target (first 16 times).
[FAIL] V1 ... / [FAIL] V2 ... / [FAIL] V6 ... / [FAIL] V8 ...
  游戏版本或布局与基准不符，本功能已安全禁用，游戏照常运行。请确认使用支持的游戏版本。
  The game version or layout does not match the baseline and the feature is safely disabled. The game still runs. Check that you are using a supported version.
no rules found, hook NOT installed
  DLL 正常，但没有扫到任何免疫规则。检查字段拼写和文件位置。
  The DLL is fine but no immunity rule was found. Check field names and file locations.


### 五、发布 MOD / Publishing Your Mod

* 不需要在 MOD 里携带 dd_immune.dll。玩家安装加载器时已经有了，MOD 里的同名 DLL 不会被加载。
  Your mod does not need to ship dd_immune.dll. Players already get it with the loader, and a same-named copy in your mod is not loaded.

* 请在 MOD 说明里告知玩家需要安装 DDModLoader。未安装时游戏会忽略 immune 字段和 immune: 块，不产生任何免疫效果。
  Tell players in your mod description that DDModLoader is required. Without it the game ignores the immune fields and the immune: block, and no immunity applies.

* 使用免疫.kill 时，请在 MOD 说明里提醒玩家给该角色配备反伤或反击，理由见第三节。
  If you use kill immunity, tell players in your mod description to pair the character with damage reflection or riposte; see section 3 for the reason.

* 当前支持 Steam 版和离线版的 64 位程序，且只适配内置基准版本。游戏更新后若日志出现 [FAIL] 校验信息，说明需要重新适配。
  The current 64-bit Steam and offline builds are supported, and only the built-in baseline version is covered. After a game patch, a [FAIL] entry in the log means the feature needs to be updated.


<a id="spine-2-1-timeline-and-blend-mode-fixes"></a>
## SpineFix：spine 2.1 切片时间线与混合模式 / Spine 2.1 Timeline and Blend Mode Fixes


SpineFix 补上游戏自带 spine 2.1 运行时里几项「数据在 .skel 里，但游戏不画或画错」的功能。它随加载器预装，位于 mods\DD Mod Lib，不需要在 MOD 里携带。
SpineFix restores several features that exist in a .skel but are not rendered, or are rendered incorrectly, by the game's bundled spine 2.1 runtime. It ships with the loader in mods\DD Mod Lib and does not need to be included in your mod.

支持的功能 / Supported Features

* 切片显示/隐藏关键帧（slot attachment timeline）：动画里的 attachment 关键帧现在会真正切换切片。
  Slot attachment timelines: attachment keyframes in an animation now actually show or hide the slot.

* 层级调整关键帧（drawOrder timeline）：动画里的 drawOrder 关键帧现在会影响绘制顺序。
  DrawOrder timelines: drawOrder keyframes in an animation now affect render order.

* 切片混合模式：读取 .skel 里每个 slot 的 additive 字节，支持加法、正片叠底和滤色。
  Slot blend modes: reads the additive byte of each slot in the .skel and supports additive, multiply and screen.

* 帧动画循环：用大量 attachment 关键帧逐帧切换切片的角色，循环播放现在会正常回到第一帧，不会播一遍就停在末帧。
  Frame-animation looping: characters that switch attachments frame by frame now loop back to the first frame instead of stopping on the last frame after one pass.


### 一、快速开始 / Quick Start

1. 安装 DDModLoader。SpineFix 已经在 mods\DD Mod Lib 里，MOD 不需要再带一份 DLL。
   Install DDModLoader. SpineFix is already in mods\DD Mod Lib, so your mod does not need to ship another copy.

2. 切片显示/隐藏和层级调整不需要额外配置：在 Spine 2.1 工程里正常做 attachment / drawOrder 关键帧，导出 .skel 即可。
   Attachment visibility and drawOrder need no extra configuration: author attachment / drawOrder keyframes in Spine 2.1 and export the .skel as usual.

3. 混合模式需要给对应 slot 写入 additive 字节，取值见第二节。原版只认 0 和 1，2/3 是本插件扩展的约定。
   Blend modes require the additive byte on the slot; see section 2. The original runtime only understands 0 and 1, while 2 and 3 are conventions added by this plugin.

4. 改完 .skel 或配置后重启游戏。
   Restart the game after changing a .skel or the configuration.


### 二、混合模式约定 / Blend Mode Convention

混合模式就是 .skel 里 slot 记录最后那个 additive 字节：
The blend mode is the final additive byte of a slot record in the .skel:

    0 = 正常 / Normal
    1 = 加法 / Additive
    2 = 正片叠底 / Multiply
    3 = 滤色 / Screen

原版 2.1 只把 0 当正常、1 当加法，并且渲染时一个 sprite 只用一个混合状态；SpineFix 会按这些值把绘制顺序切成连续段，每段切换一次混合状态。
The original 2.1 runtime only treats 0 as normal and 1 as additive, and renders a whole sprite with a single blend state. SpineFix splits the draw order into consecutive runs by these values and changes the blend state once per run.

* 0 正常：沿用调用方的混合状态（通常是 ONE / ONE_MINUS_SRC_ALPHA）。
  Normal: keeps the caller's blend state (usually ONE / ONE_MINUS_SRC_ALPHA).
* 1 加法：ONE / ONE。
  Additive: ONE / ONE.
* 2 正片叠底：DST_COLOR / ONE_MINUS_SRC_ALPHA。
  Multiply: DST_COLOR / ONE_MINUS_SRC_ALPHA.
* 3 滤色：ONE / ONE_MINUS_SRC_COLOR。
  Screen: ONE / ONE_MINUS_SRC_COLOR.

这些公式假设贴图是预乘 alpha 的，和游戏原版的假设一致。非预乘贴图的半透明边缘可能偏色，见第五节的限制。
These formulas assume premultiplied-alpha textures, matching the game's own assumption. Non-premultiplied textures may show color fringing on semi-transparent edges; see the limitations in section 5.

修改 additive 字节 / Changing the additive byte

如果你有插件源码，可以用 tools/set_blend.py 只改这一个字节，文件长度不变，并在同目录留一份 .blendbak：
If you have the plugin source, tools/set_blend.py changes only this byte without changing the file length and leaves a .blendbak next to the file:

    python tools/set_blend.py --list hero.sprite.combat.skel
    python tools/set_blend.py --set Body_Skirt1_Shadow=2 hero.sprite.combat.skel --write
    python tools/set_blend.py --all 2 hero.sprite.combat.skel --write

脚本会先解析 slots 段并核对名字和骨骼下标，解析对不上就跳过，不会写坏文件。
The script parses the slots section and validates names and bone indices first; if parsing does not line up it skips the file instead of corrupting it.


### 三、配置 / Configuration

配置文件在 <游戏根目录>\DDModLoader\cfg\SpineFix.cfg，第一次运行自动生成。改完需要重启游戏。
The configuration file is <game root>\DDModLoader\cfg\SpineFix.cfg and is generated on first run. Restart the game after changing it.

* repair_timelines：0 = 不动，1 = 修补（默认），2 = 只记录差异不修改。设为 2 可以观察原版到底有没有应用时间线。
  repair_timelines: 0 = off, 1 = repair (default), 2 = log differences without changing anything. Use 2 to see whether the original runtime applied the timeline.

* blend_modes：是否启用混合模式，默认 1。
  blend_modes: enables blend modes, default 1.

* additive：additive 字节为 1 时是否按加法画，默认 1。原版有些特效切片带 1，觉得画面过亮可以设为 0，只保留 2/3。
  additive: whether byte 1 is rendered as additive, default 1. Some original effect slots use 1; set it to 0 if they look too bright and keep only 2/3.

* max_passes：一个 sprite 最多拆成几段绘制，默认 8，范围 1-32。超出的段会并进最后一段。
  max_passes: maximum draw runs per sprite, default 8, range 1-32. Extra runs are merged into the last one.

* verbose：每次修补都写日志；默认只在预算内记每个动画的第一次。
  verbose: log every repair; by default only the first repair of each animation is logged within a budget.

* probe：每种骨骼资源第一次绘制时打一份自检，包含槽位数、混合字节分布、当前动画和整份骨骼所有动画的时间线统计。
  probe: prints a self-check for the first draw of each skeleton, including slot count, blend byte distribution, the current animation and timeline counts across all animations in the skeleton.

* debug_split_passes：自检用，把每个 sprite 强行拆成两段正常混合来画；平时保持 0。
  debug_split_passes: diagnostic only; forces every sprite into two normal-blend runs. Keep it at 0 normally.


### 四、排查问题 / Troubleshooting

日志位置 / Log file: <游戏根目录 / game root>\DDModLoader\log\SpineFix.log

Located Render +2585E0, GetAttachment +853330, SetAttachment +8559A0
SpineSprite::Render hook installed
  版本校验通过，hook 已安装。若出现 Incompatible game version，说明当前程序不在支持范围内，插件不会安装。
  Version checks passed and the hook is installed. If Incompatible game version appears, the current executable is not supported and the hook was not installed.

probe: slots=... animation="..." ... | all: anims=N attachment=A drawOrder=D names=...
  自检行。竖线前是当前动画，竖线后是整份骨骼所有动画的汇总；有 drawOrder 时间线的动画会列出名字和条数，不需要正好播到那一段。
  Self-check line. Before the bar is the current animation; after it is a summary of every animation in the skeleton. Animations with drawOrder timelines are listed by name and count, even if they are not currently playing.

repaired "walk": 1 attachment, 0 drawOrder (total ...)
  绘制前补了一次时间线。数字是本次改动的时间线条数，括号里是累计值。
  A timeline was repaired before drawing. The numbers are timelines changed this time and the running total in parentheses.

drawOrder timeline active: "..." (N)
  当前正在渲染的动画里确实有 drawOrder 时间线，每个动画最多一行。它和 repaired 行配合，可以区分「资源里有但没播到」和「播到了但修补没有差异」。
  The animation currently being rendered does contain drawOrder timelines, at most one line per animation. Together with repaired lines it distinguishes "the timeline exists but never played" from "it played and the repair found no difference".

multi-pass draw: N pass(es)
  这个 sprite 因为混合模式被拆成了 N 段绘制。段数越多 draw call 越多。
  The sprite was split into N draw runs because of blend modes. More runs mean more draw calls.

cfg: repaired-timelines=... blend-modes=... additive=... max-passes=... verbose=...
  启动时读到的配置。确认自己的修改确实生效。
  Configuration read at startup. Use it to confirm your changes took effect.


### 五、限制 / Limitations

* 只处理当前条目，也就是 Sprite 当前指向的那份 .skel，和原版 Update / Render 的行为一致。
  Only the current entry is handled, i.e. the .skel the Sprite currently points to, matching the original Update / Render behavior.

* 只修时间线和混合模式，不补原版其它绘制限制：多页图集只用第一页、非预乘贴图的边缘、附件自身颜色不参与。
  Only timelines and blend modes are fixed. Other original rendering limits remain: multi-page atlases use only the first page, non-premultiplied texture edges are not corrected, and per-attachment colors are not applied.

* 和 SpineCompat 抢同一个 hook 目标（SpineSprite::Render，2585E0），两者不要同时安装。
  SpineFix and SpineCompat hook the same target (SpineSprite::Render, 2585E0); do not install both.

* 只适配安装器内置的基准版本。游戏更新后若日志出现版本不匹配，需要重新适配。
  Only the baseline version bundled with the installer is supported. If the log reports a version mismatch after a game update, the plugin needs to be updated.

* 层级顺序关键帧（drawOrder）已经能进入绘制，但在部分资源上画面仍未完全达到 Spine 编辑器的效果；如果遇到，请带上 probe=1、verbose=1 的日志反馈。
  DrawOrder keyframes now reach rendering, but on some assets the result still does not fully match the Spine editor. If you hit this, report it with probe=1 and verbose=1 logs.


### 六、发布 MOD / Publishing Your Mod

* 不需要在 MOD 里携带 SpineFix.dll。玩家安装加载器时已经有了，MOD 里的同名 DLL 不会被加载。
  Your mod does not need to ship SpineFix.dll. Players already get it with the loader, and a same-named copy in your mod is not loaded.

* 请在 MOD 说明里告知玩家需要安装 DDModLoader。未安装时游戏会忽略 attachment / drawOrder 时间线的修补和 2/3 混合约定，画面按原版显示。
  Tell players in your mod description that DDModLoader is required. Without it the game ignores the attachment / drawOrder repairs and the 2/3 blend convention, and renders as the original game does.

* 如果 MOD 依赖帧动画循环或特殊混合，请在说明里写清楚需要加载器；只靠 .skel 文件本身，原版不会呈现这些效果。
  If your mod relies on frame-animation looping or special blend modes, state that the loader is required; the .skel file alone will not produce these effects in the original game.


<a id="per-class-hero-level-cap"></a>
## hero_level_cap：英雄等级上限 / Per-class Hero Level Cap


在原版 6 级上限之外，允许按职业把最高等级提到更高（1~20）。等级、经验、技能解锁和 UI 都按新上限走。
Raises the per-class resolve level cap above the vanilla 6 (1~20). Level, XP, skill unlocks and the UI all follow the new cap.


### 一、用法 / Usage

1. 在英雄 info 文件顶层加一行 level_cap:，与 DDShield 的 shield:、dd_immune 的 immune: 同款真实块，不需要 // 注释。
   Add one level_cap: line at the top level of a hero's info file, like DDShield's shield: and dd_immune's immune:. No // comment needed.

   level_cap: .max 7
   resistances: ...
   combat_skill: ...

   文件写在 <你的 MOD>/heroes/<英雄>/<英雄>.info.darkest。
   Put the file at <your mod>/heroes/<hero>/<hero>.info.darkest.

   也接受 level_cap: 7 和 level_cap: .cap 7 两种写法。
   level_cap: 7 and level_cap: .cap 7 are also accepted.

2. 不写这一行就是原版 6 级上限。取值 1~20，超出会被夹到边界。同一职业多处配置时按本地 MOD、创意工坊 MOD、游戏本体的优先级覆盖。
   Without the line the cap stays at the vanilla 6. Values are clamped to 1~20. For the same class, local mods override Workshop mods, which override the base game.

3. 改完 info 必须重启游戏。这个块只在启动时读取一次。
   Restart the game after editing the info file; the block is read once at startup.


### 二、经验上限与梯度 / XP Cap and Gradient

* 阈值表来自 campaign/roster/roster.variables.json 的 resolve_level_thresholds。原版是 7 项 [0,2,8,14,24,36,48]，最后一项 48 就对应 6 级。
  The threshold table comes from resolve_level_thresholds in campaign/roster/roster.variables.json. Vanilla has 7 entries [0,2,8,14,24,36,48], and the last entry 48 corresponds to level 6.

* 安装器把这张表补成 8 项（末尾加 60），所以 7 级需要 60 XP；插件按最后一段步长（12）继续外推，8 级起每级再加 12。
  The installer extends the table to 8 entries (appending 60), so level 7 needs 60 XP. The plugin extrapolates with the last step (12), so every level past 7 costs another 12.

* 满级后经验不再增长，与原版满级行为一致：插件把超额 XP 收回该职业上限对应的阈值（6 级职业仍是 48，7 级职业是 60）。
  At max level XP stops growing, the same as vanilla: excess XP is pulled back to the threshold of that class's cap (48 for a level-6 class, 60 for level 7).

* 想支持更高的全局上限（例如 10 级），需要把 roster.variables.json 继续补项（每级 +12）后重新安装或手工修改。表长决定 UI 能算到的最大等级。
  For a higher global ceiling (for example level 10), extend roster.variables.json by another entry per level (+12), then reinstall or edit it by hand. The table length decides the highest level the UI can compute.


### 三、等级图标（已带 7~10 级）/ Level Icons (7~10 bundled)

* 徽章底色：shared/resolve_level_bar/resolve_level_bar_number_background_lvl<N>.png 与同目录的 _glow_lvl<N>.png，原版 64×64，只有 lvl0~lvl6。第 N 级要这两张 lvl<N>。
  Badge background: shared/resolve_level_bar/resolve_level_bar_number_background_lvl<N>.png and _glow_lvl<N>.png in the same folder. The originals are 64x64 and only cover lvl0~lvl6. Level N needs both lvl<N> files.

* 安装器已预装 7~10 级徽章，沿原版顺序继续换色（7 紫、8 青、9 品红、10 冷白），金色外框沿用原版 6 级样式。11 级起需要自备，或改 tools/gen_level_icons.py 里的 RAMP 重新生成。
  The installer ships badges for levels 7~10, continuing the original color order (7 purple, 8 cyan, 9 magenta, 10 cold white) on the vanilla level-6 gold frame. Levels 11 and up need your own art, or extend RAMP in tools/gen_level_icons.py and regenerate.

* 名册卡片底图：campaign/town/roster/rosterelement_res<N>.png，原版只有 res1~res6。安装器会用 res6 复制生成 res7~res20 避免缺图，玩家可以自行替换成更好看的版本。
  Roster card frame: campaign/town/roster/rosterelement_res<N>.png. The originals only cover res1~res6. The installer copies res6 to res7~res20 so nothing is missing, and players may replace them with their own art.

* 缺图不会导致崩溃，但会显示占位图或沿用上一级外观。等级本身仍然生效。
  Missing art does not crash the game; it shows a placeholder or the previous tier's look. The level itself still works.


### 四、称号本地化 / Level Titles

* 英雄详情页的称号来自 str_resolve_<等级>，原版只有 str_resolve_0~6。没补本地化时，7 级会显示 [<str_resolve_7>] 这样的未解析占位符，这是正常的，不影响等级、经验和技能。
  The hero panel title comes from str_resolve_<level>, and the originals only cover str_resolve_0~6. Without localization, level 7 shows an unresolved placeholder such as [<str_resolve_7>]. This is expected and does not affect level, XP or skills.

* 安装器会把 localization\hero_level_cap.string_table.xml 放进游戏 localization 目录，里面是 7~10 级的中英称号（神话/不朽/超凡/圣临）。文件名与本体表格不重名，不会覆盖 miscellaneous / heroes 等原版文件。
  The installer puts localization\hero_level_cap.string_table.xml into the game's localization folder with English and Chinese titles for levels 7~10. The name does not collide with the vanilla tables, so miscellaneous / heroes and the rest stay untouched.

* 部分语言（schinese 等）实际从 .loc2 二进制读取，所以这份 XML 是模板。要显示文字，把它转成同名 .loc2（hero_level_cap.loc2）放进同一目录；转好的文件也可以放回安装器的 hero_level_cap\localization，之后安装会一起带上。
  Some languages (schinese and others) are loaded from .loc2 binaries, so the XML is a template. Compile it into a same-named .loc2 (hero_level_cap.loc2) and drop it in the same folder; you may also put the result back into the installer's hero_level_cap\localization so later installs ship it.

* 要支持更高等级，在同一个 XML 里按格式继续追加 str_resolve_11 及之后的键。
  For higher levels, append str_resolve_11 and later keys to the same XML in the same format.


### 五、排错 / Troubleshooting

日志位置 / Log file: <游戏根目录 / game root>\DDModLoader\log\hero_level_cap.log

* level cap from info: class=xxx cap=7 表示 info 行被读到；没有这行说明路径或职业名不对。
  level cap from info: class=xxx cap=7 means the info line was read; if it is missing, the path or class name is wrong.

* installed: ...（四处补丁都必须 writeback=true）。出现 Incompatible game version 说明游戏更新了，需要重新适配。
  installed: ... (all four patches must report writeback=true). Incompatible game version means the game was updated and the plugin needs to be re-adapted.

* live thresholds loaded: 8 entries, last=60 表示阈值表已是 8 项；如果仍是 7 entries, last=48，说明 roster.variables.json 没被替换。
  live thresholds loaded: 8 entries, last=60 means the table has 8 entries; 7 entries, last=48 means roster.variables.json was not replaced.

* cap hit: class=xxx xp=60 cap=7 level=7.00 表示达到该职业上限，经验由游戏原生 clamp 封在阈值表末项。
  cap hit: class=xxx xp=60 cap=7 level=7.00 means the class cap was reached; XP is held at the last
  threshold by the game's native clamp.

* 7 级英雄进地牢/开门时闪退、Windows 事件日志显示 0xC0000005、错误模块 Darkest.exe、偏移 4D6501：
  这是游戏按等级过滤遭遇/掉落表时的空数组越界 bug（原版 entry 上限是 6 级）。本版本在入口 detour
  临时把查询等级压到 6，并先探测候选数；候选为空时换用有候选的类别/hash，实在没有则返回静态零 entry，
  不让原函数取 `entries[-1]`。日志需出现 `loot level-filter +4D642A (writeback=true)` 和
  `loot select +4D6340 (detour=true)`；`loot select fallback` 表示触发了兜底。
  若仍崩，把事件日志和这些行一起反馈。
  Level-7 heroes crashing on entering a dungeon, with 0xC0000005 in Darkest.exe at 4D6501: a vanilla
  empty-array bug when filtering encounter/loot tables by level (entries cap at level 6). The entry
  detour clamps the query level to 6 and pre-checks candidates; if none match, it swaps in a
  category/hash that has candidates, or returns a static zero entry. The log should show
  `loot level-filter +4D642A (writeback=true)` and `loot select +4D6340 (detour=true)`;
  `loot select fallback` means the fallback was used. Send event details with these log lines if it crashes.

* 面板显示 6 但日志里 level=7：先看阈值表项数（第三条），再确认名册底图 res<N> 是否存在。
  Panel shows 6 while the log says level=7: check the table length first (third item), then whether the roster frame res<N> exists.

* 启动后约 1 秒闪退、app.log 停在 `Post-crash check saved timestamp`：
  `shared\resource_manager.setup` 的 `max_resource_entries`（默认 2097152）为了装更多 MOD 被调大，
  且装了很多 MOD 时曾与本插件在 DllMain 里扫描 MOD 目录的操作冲突。本版本已把扫描与补丁移到工作线程，
  **不再依赖该值的大小**，可按需调大以装更多 MOD。若调大后仍闪退，请查 Windows 事件查看器的异常模块。
  Crash about one second after launch with app.log stopping at `Post-crash check saved timestamp`: raising
  `max_resource_entries` in `shared\resource_manager.setup` (default 2097152) to load more mods used to
  conflict with this plugin's MOD-directory scan inside DllMain. This build moves that work to a worker
  thread and **no longer depends on that value** — raise it as needed. If it still crashes, check the
  faulting module in Windows Event Viewer.


### 六、已知限制 / Known Limits

* 阈值表是全局一张，插件按职业过滤（XP 收回 + GetResolveLevel 截断）。工具提示里的经验上限显示的是表的最后一项，所以 6 级职业满级会显示 48/60 而不是 48/48。
  The threshold table is global and the plugin filters per class (XP pullback plus a GetResolveLevel clamp). The tooltip's XP ceiling shows the table's last entry, so a maxed level-6 class reads 48/60 instead of 48/48.

* 只适配安装器内置的基准版本。游戏更新后若日志出现版本不匹配或补丁未装上，需要重新适配。
  Only the baseline build bundled with the installer is supported. If the log reports a version mismatch or a patch was not applied after a game update, the plugin needs to be re-adapted.

* 满级后经验不再增长的实现依赖对象类型校验，只对真实角色对象生效；非角色对象上不会写入任何字节。
  The XP pullback validates the object type and only writes on real actor objects; nothing is written on any other object.


<a id="custom-buffs-on-level-up"></a>
## level_up_buff：升级时附加自定义 Buff / Custom Buffs on Level Up


原版英雄升级只提高抗性数值。这个功能让你在职业的 info 文件里写一行 level_up_buff:，
按 resolve level 给英雄附加自己定义的 buff。不写这一行时完全保持原版行为。
In the vanilla game a hero level-up only raises resistances. This feature lets you add a
level_up_buff: line to a class's info file to attach your own buffs at chosen resolve levels.
Without such a line the game behaves exactly as before.


### 一、快速开始 / Quick Start

1. 按原版方式在自己的 buff JSON 里定义 buff，位置 <你的 MOD>/shared/buffs/*.buffs.json。
   Define the buff in your own buff JSON at <your mod>/shared/buffs/*.buffs.json as usual.

   {
       "buffs": [
           {
               "id": "my_buff",
               "stat_type": "combat_stat_add",
               "stat_sub_type": "damage_low",
               "amount": 0.1,
               "rule_type": "always"
           }
       ]
   }

   插件调用游戏自己的加 buff 函数时会把 duration 固定为 -1（永久）、把来源写成 info 里 .source
   指定的 Buff::Source，所以 buff 定义里的 duration / source 以 info 为准，其它字段
   （stat_type / amount / rule 等）来自 buff 定义。
   The plugin calls the game's own add-buff function with duration forced to -1 (permanent) and the
   source taken from .source in the info file, so duration / source in the JSON are overridden by the
   info line; all other fields (stat_type / amount / rule, etc.) come from the buff definition.

2. 在职业 info 文件顶层加一行真实块 level_up_buff:，与 shield: / immune: / level_cap:
   同款，不需要 // 注释。文件写在 <你的 MOD>/heroes/<英雄>/<英雄>.info.darkest。
   Add one level_up_buff: line at the top level of the class info file, like shield: / immune: /
   level_cap:. No // comment needed. Put the file at <your mod>/heroes/<hero>/<hero>.info.darkest.

   level_up_buff: .id "my_buff" .level 2 .level 4 .source bsrc_town_event .stack false
   resistances: ...
   combat_skill: ...

3. 重启游戏。职业名取文件所在目录名，大小写不敏感。游戏自身不认识这个块，会忽略它，
   不会截断后面的 resistances: / combat_skill: 等块；DLL 读的是原始文本。
   Restart the game. The class name is the directory name, case-insensitive. The game ignores this
   unknown block without truncating the following resistances: / combat_skill: blocks; the DLL reads
   the raw text.

4. 改完 info、buff JSON 后都要重启游戏。这些文件只在启动时读取一次。
   Restart after editing info or buff JSON; these files are read once at startup.


### 二、字段规则 / Field Rules

* .id <name> [name2 ...]：必须。buff id，指向 *.buffs.json 里的定义。一个 .id 后可跟多个 id，
  它们共用这一行后面的选项；也支持裸写 level_up_buff: my_buff。
  .id <name> [name2 ...]: required. Buff ids pointing at definitions in *.buffs.json. One .id may be
  followed by several ids that share the options on that line; the bare form level_up_buff: my_buff
  also works.

* .level <N>：可选，可重复，范围 1~20。精确匹配到达的 resolve level：.level 6 只在 6 级触发，
  7 级要另写 .level 7；不写则每次刷新都检查。
  .level <N>: optional and repeatable, 1-20. Matches the resolve level exactly: .level 6 fires only
  at level 6, so level 7 needs its own .level 7. Omit it to check on every refresh.

* .source <name>：可选。用效果里 .buff_source_type 同款的实际枚举名，如 bsrc_town_event，
  前缀可省、大小写不敏感；也兼容数字 0~33。默认 bsrc_town_event。见第四节来源说明。
  .source <name>: optional. Uses the same enum names as an effect's .buff_source_type, e.g.
  bsrc_town_event; the prefix may be omitted and matching is case-insensitive. Numbers 0-33 are also
  accepted. Defaults to bsrc_town_event. See section 4 for what to choose.

* .sourcedata <N>：可选整数，默认 0。
  .sourcedata <N>: optional integer, default 0.

* .stack true/false：可选，必须显式写 true 或 false。默认等价 false：按 id 份数补齐，
  英雄身上已有足够份数就跳过；true 只在真正升级时每次叠加一条。
  .stack true/false: optional, but must be written explicitly as true or false. The default is
  false: top up to the target number of copies and skip when enough are present. true stacks one
  more copy on every real level-up.

* 同一文件里 id 每出现一次就追加一条规则；同一职业在多个根出现时，按本地 MOD、创意工坊 MOD、
  游戏本体的优先级覆盖同 id 规则，同一根内部的重复保留。未知 token / 越界数值会写 WARN 并忽略整行。
  Each occurrence of an id in one file appends a rule. When a class appears in several roots, rules
  for the same id are overridden in the order local mod, Workshop mod, base game; duplicates within
  one root are kept. Unknown tokens or out-of-range values log a warning and skip the whole line.


### 三、写法示例 / Syntax Examples

不同等级加不同 buff：每种 buff 单独一行，各写自己的 .level。
Different buffs at different levels: one line per buff, each with its own .level.

   level_up_buff: .id "buff_for_lv2" .level 2
   level_up_buff: .id "buff_for_lv4" .level 4 .source bsrc_town

一个等级加多个 buff：多行都用同一个 .level，各挂各的 buff。
Several buffs at one level: multiple lines with the same .level.

   level_up_buff: .id "lv2_atk" .level 2
   level_up_buff: .id "lv2_hp"  .level 2 .source bsrc_town_event

一行里写多条规则，遇到下一个 .id 就收束上一条；或一个 .id 后直接接多个 buff。
Several rules on one line: the next .id closes the previous rule; one .id may also take several ids.

   level_up_buff: .id "low" .level 2 .id "high" .level 4
   level_up_buff: .id "lv2_a" "lv2_b" "lv2_c" .level 2

同一个 id 写两遍 = 加两份，不用另定义新 id。命中多条同 id 规则时会跳过按 id 去重，
让游戏真的挂上多份（游戏自己的 AddBuff 不按 id 去重）。
Writing the same id twice adds two copies; no new id is needed. When several matching rules share an
id, id-based dedup is skipped so the game really adds multiple copies (the game's own AddBuff does not
dedup by id).

   level_up_buff: .id "my_buff" .level 2
   level_up_buff: .id "my_buff" .level 2
   level_up_buff: .id "my_buff" "my_buff" .level 4


### 四、生效时机与来源 / When It Applies and Source Choice

* 默认按「补加模式」运行：英雄每次刷新技能（进城、读档、任务结束、部分 UI 操作）都会按
  当前等级检查规则并补齐 buff。所以已经满级的角色不必再升一级，下一次刷新就会拿到；
  不是只在升级那一瞬间才加。真正的升级点会额外记一条日志。
  By default it runs in "top-up mode": every skill refresh (entering town, loading, quest end, some
  UI actions) checks the current level and tops up buffs. A hero already at max level therefore gets
  them on the next refresh without leveling again; they are not added only at the instant of level-up.
  Real level-ups are logged separately.

* 份数按 buff id 哈希补齐：目标份数 = 本等级命中该 id 的规则条数，实有份数不足才补，
  重复刷新不会越叠越多。.stack true 只在真正升级时叠加。
  Copies are topped up by buff id hash: the target is the number of matching rules at that level, and
  a copy is added only when the hero has fewer. Repeated refreshes do not stack indefinitely.
  .stack true stacks only on real level-ups.

* 来源决定 buff 是否进存档、回城是否被清。bsrc_town_event（默认）、bsrc_district、
  bsrc_vampire 进存档且回城不清；bsrc_town 进存档但回城会被清掉，不过下一次刷新会补回。
  bsrc_town_event 不会在状态栏显示图标，想让玩家看到图标可用 bsrc_town。
  The source decides whether a buff is saved and whether returning to town clears it.
  bsrc_town_event (default), bsrc_district and bsrc_vampire are saved and survive returning to town;
  bsrc_town is saved but cleared in town, then topped up on the next refresh. bsrc_town_event shows no
  tray icon; use bsrc_town if you want players to see an icon.

* 注意：建议使用 bsrc_district、bsrc_town_event、bsrc_vampire 这三种不会消失的源，
  它们进存档且回城不清，buff 挂上后就一直保留。不要用 bsrc_town 这类回城会清的源，
  否则玩家一回城 buff 就消失，要等下一次技能刷新才会补回。
  Note: use one of the three persistent sources bsrc_district, bsrc_town_event or bsrc_vampire.
  They are saved and survive returning to town, so the buff stays on once applied. Avoid sources
  such as bsrc_town that are cleared in town: the buff then disappears as soon as the player returns
  and only comes back on the next skill refresh.

* 完整 34 个合法名字见 DLL 源码的 Buff::Source 表；写错名字会 WARN 并忽略整行。
  All 34 valid names are in the Buff::Source table in the DLL source; a bad name logs a warning and
  skips the whole line.

* 本功能与 hero_level_cap 共存：等级函数直接从 Hero 虚表槽取当前函数，不依赖入口字节。
  This feature coexists with hero_level_cap: the level function is taken from the Hero vtable slot,
  so it does not depend on the function's entry bytes.


### 五、排错 / Troubleshooting

日志位置 / Log file: <游戏根目录 / game root>\DDModLoader\log\level_up_buff.log

no level_up_buff blocks found
  DLL 正常，但没扫到任何规则；检查文件是否在 heroes/<职业>/<职业>.info.darkest。
  The DLL works but no rule was found. Check that the file is at heroes/<hero>/<hero>.info.darkest.

installed: ... rules=N classes=M
  补丁装上了；N/M 是扫到的规则数 / 职业数。
  The patch is installed; N/M are the number of rules and classes found.

Incompatible game version, NOT patching
  当前游戏版本尚未适配，功能不生效，游戏照常运行。
  This game version is not supported yet. The feature is off and the game runs normally.

buff added: id=... hash=...
  实际补上了 buff。看不到图标时先确认这行存在。
  A buff was actually added. If no icon shows, first check that this line is present.

满级角色没看到 buff / Max-level hero shows no buff
  先确认日志有 buff added；用 bsrc_town 时进城会被清、要到下次刷新才补回，建议改 bsrc_town_event。
  First check for a buff added entry. With bsrc_town the buff is cleared in town and only comes back
  on the next refresh; consider bsrc_town_event.

一键回退：删掉 info 里的 level_up_buff: 行并重启游戏，恢复原版行为，不需要删 DLL。
To roll back, delete the level_up_buff: line from the info file and restart; the vanilla behavior
returns without removing any DLL.


### 六、发布 MOD / Publishing Your Mod

* 不需要在 MOD 里携带 level_up_buff.dll。玩家安装加载器时已经有了，MOD 里的同名 DLL 不会被加载。
  Your mod does not need to ship level_up_buff.dll. Players already get it with the loader, and a
  same-named copy in your mod is not loaded.

* 请在 MOD 说明里告知玩家需要安装 DDModLoader，并写清楚 level_up_buff: 的写法和 .level 精确匹配
  （7 级要写 .level 7），以及 source 的选择。未安装加载器时游戏会忽略这个块。
  Tell players in your mod description that DDModLoader is required; document the level_up_buff:
  syntax, the exact .level matching (level 7 needs .level 7) and the source choice. Without the loader
  the game ignores the block.

* 只适配安装器内置的基准版本。游戏更新后若日志出现 Incompatible game version，需要重新适配。
  Only the baseline build bundled with the installer is supported. After a game patch, an
  Incompatible game version log entry means the feature needs to be updated.

<a id="hero-class-aura-buffs"></a>
## hero_aura：英雄职业光环 Buff / Hero Class Aura Buffs


原版只有怪物职业的 info 支持 battle_modifier: 里的 .living_other_enemy_buffs 和
.living_hero_buff_instance_ids 两个光环参数。本插件让英雄职业的 info 也能用这两个参数，
在战斗里按同样的机制给队伍施加 buff（来源 battle_modifier，与怪物光环相同），并显示对应光环图标。
In the vanilla game only monster-class info files support the two aura parameters .living_other_enemy_buffs
and .living_hero_buff_instance_ids inside battle_modifier:. This feature lets hero-class info files use them
too, applying buffs to the party in combat by the same mechanism (source battle_modifier, same as monster auras)
and showing the matching aura icons.


### 一、快速开始 / Quick Start

1. 按原版方式在自己的 buff JSON 里定义要施加的 buff，位置 <你的 MOD>/shared/buffs/*.buffs.json。
   Define the buffs to apply in your own buff JSON at <your mod>/shared/buffs/*.buffs.json as usual.

2. 在英雄职业 info 文件顶层加一行 battle_modifier:，两个参数写在同一行，也可以各自单独成行。
   文件写在 <你的 MOD>/heroes/<英雄>/<英雄>.info.darkest。
   Add one battle_modifier: line at the top level of the hero class info file, with both parameters on the
   same line (they may also be on separate lines). Put the file at <your mod>/heroes/<hero>/<hero>.info.darkest.

   battle_modifier: .living_other_enemy_buffs "ally_buff_a" "ally_buff_b" .living_hero_buff_instance_ids "foe_debuff"
   resistances: ...
   combat_skill: ...

3. 重启游戏，进入战斗。图标文件见第三节。
   Restart the game and enter combat. Icon files are described in section 3.

4. 游戏自身不认识英雄文件里的这两个键，会忽略它们，不会截断后面的 resistances: / combat_skill: 块；
   DLL 读的是原始文本。改完 info 和图标后都要重启。
   The game ignores these unknown keys in hero files without truncating the following resistances: /
   combat_skill: blocks; the DLL reads the raw text. Restart after editing info or icons.


### 二、字段规则 / Field Rules

* 每个参数最多 8 个 buff id（与游戏一致）。id 支持引号（引号里可以有空格）；遇到下一个 .参数 自动停止。
  Each parameter takes at most 8 buff ids (same as the game). Ids may be quoted (spaces allowed inside);
  parsing stops at the next .parameter.

* 两个参数在英雄身上的目标（默认，见第四节的配置可改）：
  Default targets of the two parameters on heroes (changeable via config, see section 4):

  .living_other_enemy_buffs       → 其他存活英雄（友方光环）
  .living_other_enemy_buffs       → other living heroes (friendly aura)

  .living_hero_buff_instance_ids  → 所有存活英雄，含施加者自己（敌方光环参数按字面作用于英雄）
  .living_hero_buff_instance_ids  → all living heroes including the caster (the hostile-aura parameter
                                    applies to heroes literally)

* 增益类 buff（例如 +生命）要写在 .living_hero_buff_instance_ids 里才会落到英雄身上；按旧版"阵营镜像"
  理解把它打到怪物会看不到效果。cfg 里可以把任一参数改成 monsters 打到怪物。
  Put beneficial buffs (e.g. +HP) in .living_hero_buff_instance_ids so they land on heroes; treating it as a
  mirror of the monster case and aiming it at monsters will show no effect. Config can point either parameter
  at monsters if needed.

* 施加的 buff 用 (buff id 哈希, source=25) 去重，每回合幂等，不会重复叠加。
  Applied buffs are deduplicated by (buff id hash, source=25) and are idempotent per round, no stacking.

* 职业 id 取文件所在目录名（小写比较），与 hero_level_cap 一致。
  The class id is the file's directory name (case-insensitive), same as hero_level_cap.


### 三、光环图标 / Aura Icons

英雄职业按下面的路径读图标，与原版怪物的 monsters\XXX\ui\... 对应，图片放你自己的 MOD 里即可：
Hero classes read icons from the paths below, matching the vanilla monster paths monsters\XXX\ui\...;
put the images in your own mod:

  heroes\<职业>\ui\<职业>.tray_battle_modifier_buff.png       友方光环 / friendly aura
  heroes\<职业>\ui\<职业>.tray_battle_modifier_debuff.png      敌方光环 / hostile aura
  heroes\<职业>\ui\<职业>.skill_overlay_battle_modifier.png    技能覆盖图 / skill overlay

* 尺寸沿用原版 24×24。<职业> 就是 info 文件所在目录名。
  Use the original 24x24 size. <hero> is the info file's directory name.

* 只在对应职业确实配置了光环时才加载这些图；缺文件时该图标不显示，不影响 buff 本身。
  Icons are loaded only for classes that actually have aura parameters; a missing file hides that icon
  without affecting the buff itself.


### 四、配置 / Configuration

配置文件 <游戏根目录>\DDModLoader\cfg\hero_aura.cfg，首次启动自动生成，之后不覆盖。改完重启游戏。
Config file: <game root>\DDModLoader\cfg\hero_aura.cfg, generated on first launch and never overwritten
afterwards. Restart the game after editing.

  enabled=1            0 时完全不装 hook；没有任何英雄光环参数时插件本来就不装 hook
  enabled=1            0 disables all hooks; with no hero aura parameters the plugin installs no hooks anyway

  debug=0              1 打开 DKUtil 调试日志
  debug=0              1 enables DKUtil debug logging

  friendly_target=heroes   .living_other_enemy_buffs 的目标，heroes（其他英雄）或 monsters
  friendly_target=heroes   target of .living_other_enemy_buffs: heroes (other heroes) or monsters

  hostile_target=heroes    .living_hero_buff_instance_ids 的目标，heroes（所有英雄）或 monsters
  hostile_target=heroes    target of .living_hero_buff_instance_ids: heroes (all heroes) or monsters

  include_self=0        友方光环是否也作用于施加者自己（原版怪物光环排除自己）
  include_self=0        whether the friendly aura also affects the caster (vanilla monster auras exclude it)

  tray_icons=1          英雄光环 tray 图标；若进战斗闪退改成 0 可立即关掉图标而保留 buff
  tray_icons=1          hero aura tray icons; if combat crashes, set to 0 to disable icons while keeping buffs


### 五、排错 / Troubleshooting

日志位置 / Log file: <游戏根目录 / game root>\DDModLoader\log\hero_aura.log

* hero aura from info: class=xxx ... 表示 info 行被读到；没有这行说明路径或职业名不对。
  hero aura from info: class=xxx ... means the info line was read; if missing, the path or class name is wrong.

* installed: apply +... 表示校验通过、hook 已装。出现 Incompatible game version 说明游戏更新了，需要重新适配。
  installed: apply +... means validation passed and hooks are installed. Incompatible game version means the
  game was updated and the feature needs re-adaptation.

* hero aura ... applied 表示施加了一次 buff（只记前 16 次）。
  hero aura ... applied means a buff was applied once (only the first 16 are logged).

* hero tray intercepted 表示查表命中被换成英雄假类；tray icon load: ... a=N b=N 里 a/b 非 0 表示图片加载成功。
  hero tray intercepted means a class-table hit was replaced with the hero fake class; in
  tray icon load: ... a=N b=N a nonzero a/b means the image loaded successfully.

* 看不到 buff 效果：先确认增益 buff 写在 .living_hero_buff_instance_ids，且 hostile_target=heroes（默认）。
  No visible buff effect: confirm the beneficial buff is in .living_hero_buff_instance_ids and that
  hostile_target=heroes (the default).

* 不显示图标：确认上面第三节的三张图存在且职业名正确；tray_icons 保持 1。
  No icon shown: confirm the three images in section 3 exist with the correct class name and tray_icons stays 1.


### 六、发布 MOD / Publishing Your Mod

* 不需要在 MOD 里携带 hero_aura.dll。玩家安装加载器时已经有了，MOD 里的同名 DLL 不会被加载。
  Your mod does not need to ship hero_aura.dll. Players already get it with the loader, and a same-named
  copy in your mod is not loaded.

* 请在 MOD 说明里告知玩家需要安装 DDModLoader，并写清两个参数的写法和目标（默认都作用于英雄方）、
  职业名取目录名，以及第三节的图标路径。未安装加载器时游戏会忽略这两个键。
  Tell players in your mod description that DDModLoader is required; document the two parameters' syntax
  and targets (both aim at heroes by default), that the class name is the directory name, and the icon paths
  in section 3. Without the loader the game ignores both keys.

* 只适配安装器内置的基准版本（Steam 64 位，SHA1 9db2d73b…）。游戏更新后若日志出现版本不匹配，
  需要重新适配。
  Only the baseline build bundled with the installer is supported (Steam 64-bit, SHA1 9db2d73b...).
  After a game patch, a version mismatch in the log means the feature needs to be re-adapted.
