set_xmakever("2.8.5")
set_allowedplats("windows")
set_allowedarchs("x64")
set_defaultarchs("windows|x64")
set_defaultmode("releasedbg")

add_requires("nlohmann_json", "spdlog", "xbyak", "simpleini")

-- native 目标的公共规则，以 DD.Plugins/xmake/plugin.lua 为蓝本
-- set_values("dd.dkutil", "off")：不使用 DKUtil 及其依赖（加载器和 DDCore 用）
-- set_values("dd.rc", "off")：不生成通用的 Plugin.h 和版本资源（目标自带 .rc 时用）
-- set_values("dd.mod", "<Mod 文件夹>")：构建后部署到 $DDPath\mods\<Mod 文件夹>；不设则不部署
-- set_values("dd.kind", "binary")：可执行文件，默认动态库
-- 所有目标自动获得 SDK 头文件目录（sdk/include，通过 <dd/dd_api.h> 包含）
rule("dd.native")
    add_deps("mode.debug", "mode.releasedbg", "mode.release")

    on_load(function (target)
        local root = path.directory(os.scriptdir())
        local use_dkutil = target:values("dd.dkutil") ~= "off"

        target:set("kind", target:values("dd.kind") or "shared")
        target:set("languages", "c++23")
        target:set("runtimes", is_mode("debug") and "MTd" or "MT")
        target:set("exceptions", "cxx")
        target:set("warnings", "all")

        target:add("includedirs", path.join(root, "sdk", "include"))

        if use_dkutil then
            local dkutil
            for _, dir in ipairs({
                path.join(target:scriptdir(), "extern", "DKUtil"),
                path.join(root, "extern", "DKUtil"),
                os.getenv("DKUtilPath") or "",
            }) do
                if dir ~= "" and os.isfile(path.join(dir, "include", "DKUtil", "Hook.hpp")) then
                    dkutil = path.absolute(dir)
                    break
                end
            end
            if not dkutil then
                raise("%s: DKUtil not found, set DKUtilPath", target:name())
            end
            target:data_set("dd.dkutil", dkutil)
            target:add("includedirs", path.join(dkutil, "include"))
            target:add("packages", "nlohmann_json", "spdlog", "xbyak", "simpleini")
        end

        target:add("syslinks", "ole32", "shell32", "user32", "version")
        target:add("defines", "UNICODE", "_UNICODE")
        target:add("cxflags",
            "/utf-8",
            "/permissive-",
            "/Zc:__cplusplus",
            "/Zc:preprocessor",
            "/Zc:alignedNew",
            "/Zc:auto",
            "/Zc:externConstexpr",
            "/Zc:forScope",
            "/Zc:hiddenFriend",
            "/Zc:implicitNoexcept",
            "/Zc:lambda",
            "/Zc:noexceptTypes",
            "/Zc:referenceBinding",
            "/Zc:rvalueCast",
            "/Zc:sizedDealloc",
            "/Zc:strictStrings",
            "/Zc:ternary",
            "/Zc:threadSafeInit",
            "/Zc:wchar_t",
            "/wd4200",
            { tools = "cl" })

        if target:values("dd.rc") ~= "off" then
            local configdir = path.join(target:autogendir(), "config")
            target:set("configdir", configdir)
            target:add("configfiles", path.join(root, "xmake", "Plugin.h.in"), { filename = "Plugin.h" })
            target:set("configvar", "PLUGIN_NAME", target:name())
            target:set("configvar", "PLUGIN_AUTHOR", os.getenv("DDPluginAuthor") or "InuiDame")
            target:set("configvar", "PLUGIN_LICENSE", target:values("dd.license") or "Copyright (C) 2026 InuiDame. GNU GPL v3")
            target:add("includedirs", configdir)
            target:add("files", path.join(root, "xmake", "version.rc"))
        end
    end)

    after_build(function (target)
        local game = os.getenv("DDPath")
        local mod = target:values("dd.mod")
        if not game or game == "" or not mod then
            return
        end

        local dir = path.join(game, "mods", mod)
        os.mkdir(dir)
        os.cp(target:targetfile(), dir)
        cprint("${bright green}deployed${clear} %s -> %s", path.filename(target:targetfile()), dir)
    end)
rule_end()

-- 布局清单的内容哈希编进目标（U1 修复 FE 起 DDCore 用；U1 第四轮修复 FG 起 test_events、probe_layout 也用，审核 D 的 D2-N2：插件写的
-- 核对记录带上自己编进去的清单哈希，和 DDCore 的不同时不写记录）。算法和 tools/ddupdate/records.py 的 manifest_sha256 相同：依次是
-- "signatures.inc\0" + 内容 + "\0"、"layout.inc\0" + 内容 + "\0"，内容的换行统一成 LF。每次 xmake 加载工程时重算，清单变了宏跟着变、
-- 目标重新编译
rule("dd.manifest_hash")
    on_load(function (target)
        local game = path.join(os.projectdir(), "core", "src", "game")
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
rule_end()
