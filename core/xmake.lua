-- DDCore.dll：native 插件运行时，部署到 mods\DD Mod Lib（玩家不可关闭，没有新协议插件时休眠）
target("DDCore")
    add_rules("dd.native")
    set_values("dd.dkutil", "off")
    set_values("dd.mod", "DD Mod Lib")
    set_version("1.0.0")

    add_files("src/main.cpp", "src/core.cpp", "src/guard.cpp", "src/log.cpp", "src/candidate.cpp")
    add_files("src/hook/*.cpp", "src/logic/*.cpp", "src/runtime/*.cpp", "src/game/*.cpp", "src/plugin/*.cpp", "src/events/*.cpp",
        "src/combat/*.cpp", "src/persist/*.cpp")
    add_headerfiles("src/**.h", "src/game/signatures.inc", "src/game/layout.inc")
    add_syslinks("shlwapi")

    -- U1 修复 FE：清单的内容哈希编进 DDCore（候选版本的核对记录带上它，accept 时和当时的清单比对）。算法见 xmake/native.lua 的
    -- dd.manifest_hash（U1 第四轮修复 FG 把原来写在这里的 on_load 挪成规则，test_events、probe_layout 共用）
    add_rules("dd.manifest_hash")
target_end()
