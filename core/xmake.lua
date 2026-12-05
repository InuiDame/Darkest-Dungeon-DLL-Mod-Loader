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

    -- U1 修复 FE：清单的内容哈希编进 DDCore（候选版本的核对记录带上它，accept 时和当时的清单比对）。算法和
    -- tools/ddupdate/confirm.py 的 manifest_sha256 相同：依次是 "signatures.inc\0" + 内容 + "\0"、"layout.inc\0" + 内容 + "\0"，
    -- 内容的换行统一成 LF。每次 xmake 加载工程时重算，清单变了宏跟着变、DDCore 重新编译
    on_load(function (target)
        local game = path.join(target:scriptdir(), "src", "game")
        local data = ""
        for _, name in ipairs({ "signatures.inc", "layout.inc" }) do
            local text = io.readfile(path.join(game, name), { encoding = "binary" }) or ""
            text = text:gsub("\r\n", "\n")
            data = data .. name .. "\0" .. text .. "\0"
        end
        local file = path.join(target:autogendir(), "manifest_hash_input.bin")
        io.writefile(file, data, { encoding = "binary" })
        target:add("defines", "DD_MANIFEST_SHA256=\"" .. hash.sha256(file):lower() .. "\"")
    end)
target_end()
