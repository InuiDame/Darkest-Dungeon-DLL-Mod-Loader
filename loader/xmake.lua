-- DDModLoader：dbghelp 代理，导出只有 MiniDumpWriteDump（proxy.def，LIBRARY dbghelp）
-- 输出 DDModLoader.dll，不自动部署；发布时由安装包改名为 dbghelp.dll
target("DDModLoader")
    add_rules("dd.native")
    set_values("dd.dkutil", "off")
    set_values("dd.rc", "off")
    set_version("1.0.0")

    set_pcxxheader("pch.h")
    add_files("dllmain.cpp", "DDModLoader.rc", "proxy.def")
    -- U1 第四轮修复 FG（审核 D 的 D3-S1）：主菜单版本号按清单核对（特征码解析、依据求值），和 DDCore 同一份 layout_check.cpp
    add_files("../core/src/game/layout_check.cpp")
    add_headerfiles("*.h")
    add_includedirs(".", "../common", "../core/src/game")
    add_defines("DDMODLOADER_EXPORTS", "_WINDOWS", "_USRDLL")

    -- 加载器版本 = 构建日期.当日构建次数（2026.12.5.1 = 今天第一次构建）。
    -- 计数器放 build/（gitignore），不脏工作区。on_load 写下一个版本，构建成功后 after_build 提交计数。
    -- 注意：xmake 钩子的沙箱只把 io/os 注入钩子函数体，文件操作不能挪到文件作用域的辅助函数里。
    on_load(function (target)
        local configdir = path.join(target:autogendir(), "loader_version")
        target:add("includedirs", configdir)
        local date = os.date("%Y") .. "." .. tostring(tonumber(os.date("%m"))) .. "." .. tostring(tonumber(os.date("%d")))
        local counter = path.join(path.directory(os.scriptdir()), "build", "loader_build_counter.txt")
        local n = 1
        if os.isfile(counter) then
            local savedDate, savedN = (io.readfile(counter) or ""):match("([0-9%.]+)%s+(%d+)")
            if savedDate == date then n = tonumber(savedN) + 1 end
        end
        io.writefile(path.join(configdir, "loader_version.h"),
            "#pragma once\n// 由 loader/xmake.lua 生成，不手改。\n#define DD_LOADER_VERSION \"" ..
            date .. "." .. tostring(n) .. "\"\n")
    end)

    after_build(function (target)
        local date = os.date("%Y") .. "." .. tostring(tonumber(os.date("%m"))) .. "." .. tostring(tonumber(os.date("%d")))
        local counter = path.join(path.directory(os.scriptdir()), "build", "loader_build_counter.txt")
        local n = 1
        if os.isfile(counter) then
            local savedDate, savedN = (io.readfile(counter) or ""):match("([0-9%.]+)%s+(%d+)")
            if savedDate == date then n = tonumber(savedN) + 1 end
        end
        io.writefile(counter, date .. " " .. tostring(n) .. "\n")
    end)
target_end()
