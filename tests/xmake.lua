-- 不依赖游戏的单元测试，核心逻辑和 DDCore 同一份源码
target("dd_core_tests")
    set_kind("binary")
    set_default(false)
    set_group("tests")
    set_languages("c++23")
    set_runtimes(is_mode("debug") and "MTd" or "MT")
    set_exceptions("cxx")
    set_warnings("all")
    add_cxflags("/utf-8", "/permissive-", "/Zc:__cplusplus", "/Zc:preprocessor", { tools = "cl" })
    add_defines("UNICODE", "_UNICODE")
    add_includedirs("../sdk/include")
    add_files("unit/test_main.cpp", "unit/c_compat.c", "unit/layout_golden.cpp")
    add_files("../core/src/logic/*.cpp", "../core/src/hook/*.cpp", "../core/src/runtime/*.cpp", "../core/src/events/hub.cpp",
        "../core/src/game/phase_tracker.cpp", "../core/src/game/actors.cpp", "../core/src/guard.cpp",
        "../core/src/combat/logic.cpp", "../core/src/persist/store.cpp", "../core/src/game/layout_check.cpp",
        "../core/src/candidate.cpp")
    -- U1 第四轮修复 FG（审核 D 的 D3-N5）：插件发现按 DDModLoader.cfg 的判定用真实的 discovery.cpp 测；加载器的版本号核对
    -- （loader/version_check.h）按名字包含 layout_check.h、layout.h
    add_files("../core/src/plugin/discovery.cpp")
    add_includedirs("../core/src/game")
    -- 审核 B 备注 1（U1 修复 FD）：内置主题的「写」归类（Topic::hooked）要用真实的主题注册代码测，事件系统、combat、persist
    -- 的游戏侧实现也编进来（地址全空时只注册主题，不装 hook、不碰游戏）
    add_files("../core/src/game/game.cpp", "../core/src/events/system.cpp", "../core/src/combat/combat.cpp",
        "../core/src/persist/persist.cpp")
    add_syslinks("user32", "shlwapi")
target_end()

-- U1b：布局清单运行时核对的 C++/Python 对照测试。把 exe 按节映射（不执行），跑 DDCore 的特征码解析和依据求值
-- （layout_check.cpp，同一份源码），写 JSON；tools/ddupdate/cpp_compare.py 调用它并和 dd_update.py verify --json 逐项比较
target("dd_layout_compare")
    set_kind("binary")
    set_default(false)
    set_group("tests")
    set_languages("c++23")
    set_runtimes(is_mode("debug") and "MTd" or "MT")
    set_exceptions("cxx")
    set_warnings("all")
    add_cxflags("/utf-8", "/permissive-", "/Zc:__cplusplus", "/Zc:preprocessor", { tools = "cl" })
    add_defines("UNICODE", "_UNICODE")
    add_files("layout_compare/main.cpp", "../core/src/game/layout_check.cpp")
target_end()

-- Lua 本地包和 sol2 的冒烟测试，编译选项和 DDLua 相同（dd.native）
target("lua_smoke")
    add_rules("dd.native")
    set_values("dd.kind", "binary")
    set_values("dd.dkutil", "off")
    set_values("dd.rc", "off")
    set_default(false)
    set_group("tests")
    add_files("unit/lua_smoke.cpp")
    add_packages("lua", "sol2")
target_end()

-- DDLua 运行时的离线测试（P3a 起）：编译 lua/src 下的源码（P3d 起含 plugin.cpp，场景预演经过它），选项同 DDLua（dd.native），
-- Mod 夹具在 tests/lua/mods。假的 events 服务直接包装 DDCore 的事件中枢（hub.cpp、access.h），语义和真实服务一致；
-- P3d 的测试还读 sdk/lua（主题表、LuaLS 声明）、templates/lua、examples/lua，场景预演的日志写到 build/p3d_rehearsal
target("dd_lua_tests")
    add_rules("dd.native")
    set_values("dd.kind", "binary")
    set_values("dd.dkutil", "off")
    set_values("dd.rc", "off")
    set_default(false)
    set_group("tests")
    -- P4b：假的 combat 服务用 DDCore 的 combat/logic.cpp（枚举表、校验、时机判断），语义和真实服务一致
    add_files("unit/lua_tests.cpp", "../lua/src/*.cpp", "../core/src/events/hub.cpp", "../core/src/combat/logic.cpp")
    add_includedirs("../lua/src", "../core/src")
    add_packages("lua", "nlohmann_json")
    local fixtures = (path.join(os.scriptdir(), "lua"):gsub("\\", "/"))
    add_defines('DD_LUA_FIXTURES="' .. fixtures .. '"')
    local project_root = (path.directory(os.scriptdir()):gsub("\\", "/"))
    add_defines('DD_PROJECT_ROOT="' .. project_root .. '"')
target_end()

-- 负面测试插件：一个源文件，按 NEG_KIND 编译成不同行为的 DLL
local negatives = {
    "neg_abi_mismatch",
    "neg_missing_dep",
    "neg_load_false",
    "neg_load_crash",
    "neg_query_crash",
    "neg_dep_on_failed",
    "neg_cycle_a",
    "neg_cycle_b",
    "neg_hook_conflict",
    "neg_abi_unset",
    "neg_hook_bad_args",
}
for _, name in ipairs(negatives) do
    target(name)
        add_rules("dd.native")
        set_values("dd.dkutil", "off")
        set_values("dd.rc", "off")
        set_default(false)
        set_group("tests")
        add_files("plugins/negative.cpp")
        add_defines("NEG_KIND_" .. name:upper())
    target_end()
end

-- 事件系统验证插件：订阅全部主题，战斗中验证修改和取消
target("test_events")
    add_rules("dd.native")
    set_values("dd.dkutil", "off")
    set_values("dd.rc", "off")
    set_default(false)
    set_group("tests")
    -- U1 修复 FE：候选版本的核对记录要查清单项的值（layout_record.h），和 DDCore 同一份清单表
    add_files("plugins/test_events.cpp", "../core/src/game/layout_check.cpp")
    -- U1 第四轮修复 FG（审核 D 的 D2-N2）：自己编进去的清单哈希写进记录，和 DDCore 的不同时不写记录（layout_record.h）
    add_rules("dd.manifest_hash")
    add_cxflags("/Zc:preprocessor", { tools = "cl" })
target_end()

-- P3 开工前逆向结论的运行探针：只读，核对启用 Mod 列表、名册、Actor 反查和修正后的字段
target("probe_p3")
    add_rules("dd.native")
    set_values("dd.dkutil", "off")
    set_values("dd.rc", "off")
    set_default(false)
    set_group("tests")
    add_files("plugins/probe_p3.cpp")
target_end()

-- P3c 的运行探针：只读，核对 actor 句柄（game 服务）的转换、解析、字段读取和失效
target("probe_p3c")
    add_rules("dd.native")
    set_values("dd.dkutil", "off")
    set_values("dd.rc", "off")
    set_default(false)
    set_group("tests")
    add_files("plugins/probe_p3c.cpp")
target_end()

-- P4-0C 的运行探针：hook buff、effect、规则、tray、存档读写和技能执行，在主线程帧边界做少量主动测试
-- （加、删测试 buff，施加 effect，运行时解析 effect/buff 文件），用法见 plugins/probe_p4.cpp 开头的注释
-- U1 修复 FE：候选版本的布局探针。主菜单和进存档后遍历游戏的数据结构（UGC 列表、RTTI、名册、职业的技能表、Buff 库、effect map），
-- 对没有静态依据的布局项做合理性检查，写结构化的核对记录（LAYOUT-RECORD）。地址用和 DDCore 同一份的 layout_check.cpp 在
-- 运行中的映像上重新解析，常量取自 layout.h，只在候选模式下工作。用法见 docs/11-candidate-scenario.md
target("probe_layout")
    add_rules("dd.native")
    set_values("dd.dkutil", "off")
    set_values("dd.rc", "off")
    set_default(false)
    set_group("tests")
    add_files("plugins/probe_layout.cpp", "../core/src/game/layout_check.cpp")
    -- U1 第四轮修复 FG（审核 D 的 D2-N2）：自己编进去的清单哈希写进记录，和 DDCore 的不同时不写记录（layout_record.h）
    add_rules("dd.manifest_hash")
    add_cxflags("/Zc:preprocessor", { tools = "cl" })
target_end()

target("probe_p4")
    add_rules("dd.native")
    set_values("dd.dkutil", "off")
    set_values("dd.rc", "off")
    set_default(false)
    set_group("tests")
    add_files("plugins/probe_p4.cpp")
target_end()

-- P4a：combat 服务的验证插件。主菜单自检（hook 按需装卸、存档外拒绝写操作），进存档后在城镇、走廊、战斗中
-- 各做一轮 buff 增删、effect、定义、规则、排队的验证，用法见 docs/10-p4-scenario.md 的「第二段」
target("test_combat")
    add_rules("dd.native")
    set_values("dd.dkutil", "off")
    set_values("dd.rc", "off")
    set_default(false)
    set_group("tests")
    add_files("plugins/test_combat.cpp")
target_end()

-- P3d：把 DDCore 的主题表写成 JSON（只查询，不订阅事件），tools/gen_lua_types.py 据此生成 LuaLS 的主题注解
target("topic_dump")
    add_rules("dd.native")
    set_values("dd.dkutil", "off")
    set_values("dd.rc", "off")
    set_default(false)
    set_group("tests")
    add_files("plugins/topic_dump.cpp")
target_end()

-- 串链验证插件：和 hello_native hook 同一目标
target("hello_chain")
    add_rules("dd.native")
    set_values("dd.dkutil", "off")
    set_values("dd.rc", "off")
    set_default(false)
    set_group("tests")
    add_files("plugins/hello_chain.cpp")
target_end()
