"""管理并列的测试目录，让测试不碰真实安装。在 guest 上用 python -B 运行。

测试目录复制可执行文件，数据目录用联接指向真实安装，日志和加载器配置都留在测试目录。
放在 steamapps\\common 下，是为了让加载器的 ..\\..\\workshop 相对路径依然成立。

  create              新建测试目录，并记录真实安装的基线
  refresh             补上新增的 Mod 和数据目录，重写 start.bat
  deploy <方案>       部署构建产物，方案见 PROFILES；换方案时先删掉上一个方案部署的文件和 Lua Mod 目录，
                      方案外的 DDModLoader\\cfg\\DDLua.cfg、DDModLoader.cfg 改名备份。
                      另写一份受管的 DDModLoader\\cfg\\DDModLoader.cfg（U1 修复 FG，审核 D3-B1）：加载器和 DDCore 对不在
                      mods\\DD Mod Lib 里的 DLL 默认不加载，只认这份 cfg 里的 1|<完整路径>。方案部署在 DD Mod Lib 之外的插件写 1，
                      测试目录扫描范围里其余的 DLL（mods\\DDShield\\DDShield.dll、hero_level_cap、BeaconDLL 等）写 0，
                      哪些第三方 DLL 在跑由方案决定，不靠缺省。扫描范围和路径写法照加载器：mods 下递归（联接也进入）、
                      创意工坊 ..\\..\\workshop\\content\\262060、extra_mods.cfg 列的目录
  check-cfg [方案...] 离线检查：按测试目录现在的文件模拟部署各方案（不写任何文件），列出生成的 DDModLoader.cfg 让哪些 DLL 加载，
                      方案的插件没加载、方案外的 DLL 没被显式禁用时退出码为 1
  run [--seconds N] [--candidate] [--assume-unknown] [--no-kill]
                      启动游戏，N 秒后强杀；默认带 -skipfeflowintro 跳过开场动画，--intro 不跳过。
                      强杀可能碰上写存档，进存档的长流程用 --no-kill（等游戏自己退出），或者用测试目录的 start.bat。
                      启动前先备份存档（同 backup-saves），备份失败就不启动（审核 D2 应修 2：测试目录和真实安装共用 Steam 存档）。
                      --candidate（U1 修复 FE，ADR 0036「候选版本」）：设环境变量 DD_LAYOUT_CANDIDATE=<测试目录里 Darkest.exe
                      的 SHA1>，DDCore 在构建里有这个 SHA1 的 DD_CANDIDATE_BUILD 时按候选版本运行（布局核对按已知版本处理、写结构化
                      核对记录）。--assume-unknown：设 DD_LAYOUT_ASSUME_UNKNOWN=1（已知版本按未知版本处理；和 --candidate 一起用时
                      在已知版本上模拟候选运行）。不给 --candidate 时从游戏进程的环境里去掉继承来的 DD_LAYOUT_CANDIDATE（审核 D2
                      备注 3），不给 --assume-unknown 时继承来的 DD_LAYOUT_ASSUME_UNKNOWN 照旧传下去，都打印一行说明。
                      启动前在 DDModLoader\\log 写 .rig-run.json（启动时间、exe 的 SHA1、开关、存档备份位置），save-log 按它把旧文件分开
  backup-saves        游戏没运行时备份存档到 build/rig_backup/<时间>/，写 manifest.json（来源→备份、文件数、总字节）：
                      Steam 的 <Steam>\\userdata\\<账号>\\262060（整个目录，含 remote 和 remotecache.vdf，每个有这个目录的账号一份）、
                      文档目录的 Darkest（离线版和 -skipfeflow 的存档位，以及 local_user 设备的 options、analytics）、
                      测试目录的 DDModLoader\\save（DDCore 的存档旁路）。只读来源
  restore-saves <备份目录>
                      列出将覆盖的位置，在终端里输入 yes 后，把现有目录改名为 <目录>.before-restore-<时间> 留底，再从备份复制回去。
                      标准输入不是终端、游戏在运行时拒绝。只接受 manifest 里记的、形状合法的存档位置
                      （测试用：环境变量 DD_RIG_SAVE_TEST_ROOT=<目录> 把三类来源和备份目录都换到这个目录下，见 save_locations）
  save-log <名字>     游戏退出后把测试目录的 DDModLoader\\log 复制到 build/rig_logs/<名字>（保留修改时间，
                      附上当时的方案和部署时间）；目标已存在时拒绝，不覆盖、不套层。有 .rig-run.json 时，修改时间早于那次
                      启动的文件放进副本的 stale_not_this_run/（审核 C 备注 5：日志目录里有别的运行留下的旧文件）
  tamper-persist <key> [--what roster|raid] [--current-only] [--restore]
                      P4 场景构造「旁路和存档不一致」：游戏停在主菜单（或没运行）时，把测试目录里 DDLua/<key>.ddsave
                      和上一代 .prev 头里记的名册（或 raid）哈希各改一位（--current-only 只改当前一代，上一代一致时
                      读档是 prev），原文件另存 .before-tamper，并记一行到 DDModLoader\\log\\rig_tamper.log（检查脚本
                      按它判断哪次不一致是预期的；游戏在运行时记下 DDCore.log 的运行标识 run，没运行时 run 为 null）。
                      --restore 把还没被游戏重写过的文件恢复成 .before-tamper，同样记一行（"restore": true）。
                      游戏把改过的当前一代轮换成 .prev 时，备份跟着换名（.ddsave.prev.before-tamper），照样能恢复；
                      头里已经是 rig_tamper.log 记过的改后哈希的文件不再改（再改一位可能正好改回原值）
  reset-persist       游戏没运行时，把测试目录的 DDModLoader\\save（全部存档位的旁路）改名为 save.old-<时间> 留底，
                      之后第一次读档是 empty。存档在别的方案下进过（旁路落后）、要重跑 P4 场景时用
  status              当前方案、部署时间、DDModLoader\\cfg 里的文件、受管 DDModLoader.cfg 的状态、每个 DLL 实际会不会加载
                      （和加载器、DDCore 同一套判定）、游戏是否在运行、真实安装是否被改动
  verify-real         只检查真实安装（基线文件和 rig.py 会写的全部位置），改动过时退出码为 1
  rebaseline-real     重记真实安装的基线（审核 D3-N4：用户自己往真实安装放了新的 dbghelp.dll 之后，verify-real 一直报同一条）：
                      打印新旧指纹的差异，在终端里输入 yes 后才写 .rig.json；标准输入不是终端时拒绝
  compare-log [左 右] 对比加载器日志（默认真实安装和测试目录的 DDModLoader.log，也可以给两个日志文件）：去掉行首的时间和级别，
                      只比加载器自己的模块（诊断、配置、扫描、加载、加载器、摘要、版本、崩溃），运行标识、版本号、计数归一化；
                      [DDCore] 和插件汇聚进来的行单独列出。新旧两种日志格式都认
  destroy             删除测试目录，只移除联接，不进入真实安装

环境变量 DD_RIG_NAME 换测试目录（默认 DarkestDungeon_Dev），只接受 steamapps\\common 下的一层目录名，
形如 DarkestDungeon_<字母、数字、下划线、减号>。会写、会删或会启动游戏的命令（create、refresh、deploy、run、
save-log、destroy）开头都先检查测试目录本身：不是联接或符号链接，实际位置就是 steamapps\\common\\<名字>，
和真实安装不是同一个目录、互不包含。refresh、deploy、run 还检查要写的子目录不是联接。

文件这一层：deploy 只删 .rig.json 里记录的、某个方案确实会部署的相对路径，记录不对时整个拒绝；覆盖写入的目标是
符号链接、联接或硬链接（链接数大于 1）时先移除测试目录里的这个名字再写新文件，不会写穿到链接的另一端。

检查和写入之间仍有一个很短的窗口：tasklist（几百毫秒）放在检查之前，检查之后紧接着写，但这段时间里如果有并发的
外部进程把测试目录或其中的目录、文件换成联接或链接，rig.py 察觉不到。rig.py 防的是误操作和遗留的状态，不防
并发的恶意进程。
"""
import argparse
import difflib
import hashlib
import io
import json
import os
import re
import shutil
import stat
import subprocess
import sys
import time
from pathlib import Path, PureWindowsPath

COMMON = Path(r"D:\Program Files (x86)\Steam\steamapps\common")
REAL = COMMON / "DarkestDungeon"
RIG_NAME = os.environ.get("DD_RIG_NAME", "DarkestDungeon_Dev")
# 一层目录名：没有分隔符、盘符、..、结尾的点或空格（Windows 会去掉它们，DarkestDungeon. 就是真实安装），也没有 ~（短文件名）
RIG_NAME_PATTERN = re.compile(r"DarkestDungeon_[A-Za-z0-9_-]+")
RIG = COMMON / RIG_NAME
PROJECT = Path(__file__).resolve().parent.parent
BUILD = PROJECT / "build" / "windows" / "x64" / "releasedbg"
STATE = RIG / ".rig.json"

# 根目录下不做联接的目录
OWN_DIRS = {"_windows", "_windowsnosteam", "mods", "DDModLoader"}
ROOT_FILES = ("pin", "steam_appid.txt", "svn_revision.txt")
# 这些目录要实体复制：DD Mod Lib 是 DDCore 的部署位置
COPIED_MODS = {"DD Mod Lib"}
# 和框架冲突的 Mod，只从测试目录卸载（ADR 0017），真实安装保持原样
UNINSTALLED_MODS = {"DDShield"}
BASELINE_FILES = ("_windows/win64/Darkest.exe", "_windows/win64/dbghelp.dll")
# rig.py 会往测试目录里写的目录。它们本身（以及路径上的任何一级）不能是联接或符号链接，
# 否则复制、删除会落到别处，例如真实安装（旧版本的测试目录、手工操作都可能留下这样的联接）
OWN_WRITE_DIRS = ("_windows", "_windows/win64", "mods", "DDModLoader", "DDModLoader/cfg", "DDModLoader/log")
LUA_CFG = "DDModLoader/cfg/DDLua.cfg"
# 受管的加载器配置（审核 D3-B1）：每个方案都写，记进 managed，换方案时重写。真实安装里本来就有这个名字（GUI 写的），
# 所以不进 rig_written_paths
LOADER_CFG = "DDModLoader/cfg/DDModLoader.cfg"
LOADER_CFG_MARK = "# rig.py deploy"  # 受管 cfg 第一行的开头；LoadDllConfig 跳过第二个字符不是 | 的行
FORCE_FOLDER = "DD Mod Lib"  # 加载器和 DDCore 的强制目录（kForceLoadFolderName / kForceFolder），不读 cfg
# 加载器 kExcludedDlls、DDCore IsExcludedDllName：这些名字两边都不扫描
EXCLUDED_DLLS = frozenset({
    "dbghelp.dll", "fmod.dll", "fmod64.dll", "fmodstudio.dll", "fmodstudio64.dll", "sdl2.dll", "glew32.dll", "glew64.dll",
    "steam_api.dll", "steam_api64.dll", "vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll",
})
SAVED_LOGS = PROJECT / "build" / "rig_logs"
LOG_META = ".rig-log.json"  # save-log 写进副本目录的说明：方案、部署时间、保存时间

# loader 改名为 dbghelp.dll 放进 win64，mods 是 {Mod 目录: [目标名]}，
# files 是 {测试目录内的相对路径: 生成内容的函数}，和 DLL 一样记进 managed，换方案时删除。
# lua_mods 是 {mods 下的目录名: 工程内的源目录}，整个目录复制进测试目录的 mods（真实安装里没有），
# 目录里放一个标记文件，记进 managed_dirs，换方案时整个删除
_NEGATIVES = [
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
]
PROFILES = {
    "formal": {"loader": "DDModLoader", "mods": {}},
    "core": {"loader": "DDModLoader", "mods": {"DD Mod Lib": ["DDCore"]}},
    "hello": {"loader": "DDModLoader", "mods": {"DD Mod Lib": ["DDCore"], "DDHello": ["hello_native", "hello_chain"]}},
    "events": {"loader": "DDModLoader", "mods": {"DD Mod Lib": ["DDCore"], "DDEventsTest": ["test_events"]}},
    "probe": {"loader": "DDModLoader", "mods": {"DD Mod Lib": ["DDCore"], "DDProbe": ["probe_p3"]}},
    # P3c：actor 句柄的运行探针（进存档、打一场战斗后看 probe_p3c.log），DDLua 一起部署
    "probe-actor": {"loader": "DDModLoader", "mods": {"DD Mod Lib": ["DDCore", "DDLua"], "DDProbe": ["probe_p3c"]}},
    # P3d：只把主题表写成 JSON（DDModLoader/log/topics.json），给 tools/gen_lua_types.py 生成 LuaLS 注解。
    # P4c1 起带 DDLua：它声明持久化，campaign.save 才可用，主题表和 Lua Mod 看到的一致
    "topics": {"loader": "DDModLoader", "mods": {"DD Mod Lib": ["DDCore", "DDLua"], "DDTopicDump": ["topic_dump"]}},
    # P3d 用户场景：DDCore + DDLua（默认配置）+ 只读探针 probe_p3c + 场景 Lua Mod（只复制进测试目录的 mods，
    # 要在存档的 Mod 列表里勾选）。步骤见 docs/09-lua-scenario.md，跑完用 tools/p3_scenario_check.py 检查日志
    "scenario": {
        "loader": "DDModLoader",
        "mods": {"DD Mod Lib": ["DDCore", "DDLua"], "DDProbe": ["probe_p3c"]},
        "lua_mods": {
            "DDLuaTest_hello_lua": "examples/lua/hello_lua",
            "DDLuaTest_p3c_actor": "tests/lua/scenario/p3c_actor",
            "DDLuaTest_p3d_core": "tests/lua/scenario/p3d_core",
            "DDLuaTest_p3d_faulty": "tests/lua/scenario/p3d_faulty",
            "DDLuaTest_p3d_broken": "tests/lua/scenario/p3d_broken",
        },
    },
    # P3：DDCore + DDLua，默认配置（没有 DDLua.cfg），主菜单上不创建 VM、不订阅事件
    "lua": {"loader": "DDModLoader", "mods": {"DD Mod Lib": ["DDCore", "DDLua"]}},
    # P3 开发自检：另外写一份 DDLua.cfg（dev_mode = 1），在 AssetsReady 全局加载 tests/lua/dev 下的 Mod（不是按存档加载的路径）
    "lua-dev": {
        "loader": "DDModLoader",
        "mods": {"DD Mod Lib": ["DDCore", "DDLua"]},
        "files": {"DDModLoader/cfg/DDLua.cfg": lambda: lua_dev_cfg()},
    },
    "negative": {
        "loader": "DDModLoader",
        "mods": {"DD Mod Lib": ["DDCore"], "DDHello": ["hello_native", "hello_chain"], "DDNegative": _NEGATIVES},
    },
    # P4a：combat 服务的验证插件 test_combat（只带 DDCore，不带 DDLua）。主菜单上自检 hook 的按需装卸；进存档后在城镇、
    # 走廊、战斗中各做一轮主动测试（临时给英雄加、删 buff，90 帧内删干净）。DDModLoader\cfg\test_combat.cfg 的
    # active = 0 只做被动记录。用法见 docs/10-p4-scenario.md 的「第二段」
    "combat": {
        "loader": "DDModLoader",
        "mods": {"DD Mod Lib": ["DDCore"], "DDCombatTest": ["test_combat"]},
        "files": {"DDModLoader/cfg/test_combat.cfg": lambda: test_combat_cfg()},
    },
    # P4b 主菜单自检：DDCore + DDLua，另写一份 DDLua.cfg（dev_mode = 1），在 AssetsReady 全局加载 tests/lua/dev/dev_combat：
    # 调用 Buff 与 Effect 的只读 API，写操作在主菜单被拒绝（不在存档里），数据目录读写一次。不注册规则、不碰 actor
    "lua-p4b": {
        "loader": "DDModLoader",
        "mods": {"DD Mod Lib": ["DDCore", "DDLua"]},
        "files": {"DDModLoader/cfg/DDLua.cfg": lambda: lua_p4b_cfg()},
    },
    # P4b 用户场景：DDCore + DDLua（默认配置）+ 场景 Lua Mod p4b_combat（只复制进测试目录的 mods，要在存档的 Mod 列表里
    # 勾选「DDLua Test P4b Combat」）。城镇、走廊、战斗各一轮，用法见 docs/10-p4-scenario.md 的「单独跑的方案」；
    # scenario4 方案会一起部署它
    "p4b": {
        "loader": "DDModLoader",
        "mods": {"DD Mod Lib": ["DDCore", "DDLua"]},
        "lua_mods": {"DDLuaTest_p4b_combat": "tests/lua/scenario/p4b_combat"},
    },
    # P4c2 用户场景：DDCore + DDLua（默认配置）+ 4 个场景 Lua Mod（只复制进测试目录的 mods，要在存档的 Mod 列表里勾选）。
    # shield_lite 的副本里另生成圣骑士的职业文件（见 crusader_smite_shield），Smite 给自己加护盾。
    # 不带 test_combat：它的 damage.final 订阅也写 absorb，和护盾的吸收冲突。步骤见 docs/10-p4-scenario.md，
    # 跑完用 tools/p4_scenario_check.py 检查日志
    "scenario4": {
        "loader": "DDModLoader",
        "mods": {"DD Mod Lib": ["DDCore", "DDLua"]},
        "lua_mods": {
            "DDLuaTest_p4b_combat": "tests/lua/scenario/p4b_combat",
            "DDLuaTest_shield_lite": "examples/lua/shield_lite",
            "DDLuaTest_p4c_shield": "tests/lua/scenario/p4c_shield",
            "DDLuaTest_p4c_persist": "tests/lua/scenario/p4c_persist",
        },
        # {Lua Mod 目录名: {目录内的相对路径: 生成内容（bytes）的函数}}，复制完 Lua Mod 之后写进去，随目录一起删除
        "lua_mod_files": {
            "DDLuaTest_shield_lite": {"heroes/crusader/crusader.info.darkest": lambda: crusader_smite_shield()},
        },
    },
    # U1 修复 FE：候选版本的运行（ADR 0036「候选版本」，用户场景见 docs/11-candidate-scenario.md）。DDCore + DDLua（默认配置：声明持久化，
    # persist 的 hook 才装）+ test_events（事件和 Query 负载的核对记录）+ test_combat（城镇、走廊、战斗中的写操作，触发 combat 的原型
    # 核对）+ probe_layout（游戏数据结构的核对记录）。不带 Lua Mod。用 rig.py run --candidate 启动，跑完用 tools/candidate_check.py 检查
    "candidate": {
        "loader": "DDModLoader",
        "mods": {"DD Mod Lib": ["DDCore", "DDLua"], "DDEventsTest": ["test_events"], "DDCombatTest": ["test_combat"],
                 "DDProbe": ["probe_layout"]},
        "files": {"DDModLoader/cfg/test_combat.cfg": lambda: test_combat_cfg()},
    },
    # P4-0C：buff、effect、规则、tray、存档读写的运行探针 probe_p4，只带 DDCore，不带 DDLua 和 Lua Mod。
    # 另写一份 DDModLoader\cfg\probe_p4.cfg：active = 1 打开主动测试（加、删测试 buff，施加 effect，运行时解析
    # effect/buff 文件），改成 0 只做被动观察。用户场景见 tests/plugins/probe_p4.cpp 开头的注释，
    # 日志用 tools/p4_probe_report.py 分析
    "probe4": {
        "loader": "DDModLoader",
        "mods": {"DD Mod Lib": ["DDCore"], "DDProbe": ["probe_p4"]},
        "files": {"DDModLoader/cfg/probe_p4.cfg": lambda: probe_p4_cfg()},
    },
}

LUA_MOD_MARKER = ".rig-managed"  # rig 复制的 Lua Mod 目录里的标记文件，没有它的目录不删
# Lua Mod 目录名（PROFILES 的 lua_mods 和 .rig.json 的 managed_dirs）：没有点、空格、分隔符，Windows 不会改写它
LUA_MOD_NAME = re.compile(r"[A-Za-z0-9][A-Za-z0-9_-]*")

DEV_MODS = ("dev_selftest", "dev_dependent", "dev_loop", "dev_pattern", "dev_memory", "dev_events", "dev_watch")


def lua_dev_cfg():
    dirs = ";".join(str(PROJECT / "tests" / "lua" / "dev" / name) for name in DEV_MODS)
    return (
        "# rig.py deploy lua-dev 生成，换方案时删除\n"
        "memory_limit_mb = 32\n"
        "budget_ms = 50\n"
        "load_budget_ms = 500\n"
        "dev_mode = 1\n"
        f"dev_global_dirs = {dirs}\n"
    )


def lua_p4b_cfg():
    return (
        "# rig.py deploy lua-p4b 生成，换方案时删除\n"
        "dev_mode = 1\n"
        f"dev_global_dirs = {PROJECT / 'tests' / 'lua' / 'dev' / 'dev_combat'}\n"
    )


SMITE_SHIELD_EFFECT = "shield_self_gain_5"


def crusader_smite_shield():
    """P4 场景用的圣骑士职业文件：只读真实安装的 heroes/crusader/crusader.info.darkest，给 Smite 每个等级的 .effect
    后面加上 shield_self_gain_5（Smite 是生成英雄时必带的技能）。游戏数据不放进仓库，每次部署时生成。"""
    source = REAL / "heroes" / "crusader" / "crusader.info.darkest"
    if not source.is_file():
        sys.exit(f"真实安装里没有 {source}，生成不了圣骑士的职业文件")
    lines = source.read_bytes().split(b"\n")
    add = b' "' + SMITE_SHIELD_EFFECT.encode() + b'"'
    changed = 0
    for i, line in enumerate(lines):
        if not re.match(rb'\s*combat_skill:.*\.id\s+"smite"(\s|$)', line):
            continue
        effect = re.search(rb'\.effect(\s+"[^"]*")+', line)
        if effect:
            lines[i] = line[:effect.end()] + add + line[effect.end():]
        else:
            body = line.rstrip(b"\r")
            lines[i] = body + b" .effect" + add + line[len(body):]
        changed += 1
    if changed != 5:
        sys.exit(f"{source} 里 Smite 的 combat_skill 行有 {changed} 行（应为 5 个等级），没有生成职业文件")
    return b"\n".join(lines)


def test_combat_cfg():
    return (
        "# rig.py deploy combat 生成，换方案时删除\n"
        "# active = 1：进存档后做主动测试（城镇、走廊、战斗中各一轮，临时加、删 buff，施加 effect）；0：只做被动记录\n"
        "active = 1\n"
    )


def probe_p4_cfg():
    return (
        "# rig.py deploy probe4 生成，换方案时删除\n"
        "# active = 1：主动测试（在主线程帧边界加、删测试 buff，施加 effect，运行时解析 effect/buff 文件）；0：只做被动观察\n"
        "active = 1\n"
        "# load_inject = 1：在 load_campaign 线程上（4AA580 出口）向 Buff 库插入 ddprobe_p4_load 的定义（active = 0 时不生效）\n"
        "load_inject = 1\n"
        "# exit_hook = 1：hook 退到桌面（3D1CC0），记下退出时还没写完的存档\n"
        "exit_hook = 1\n"
    )


START_BAT ='@echo off\r\nrem The game root must be the working directory.\r\ncd /d "%~dp0"\r\nstart "" "%~dp0_windows\\win64\\Darkest.exe" -skipfeflowintro\r\n'


def sha1(path):
    return hashlib.sha1(path.read_bytes()).hexdigest()


def game_running():
    output = subprocess.run(["tasklist", "/FI", "IMAGENAME eq Darkest.exe"], capture_output=True).stdout
    return b"Darkest.exe" in output


def require_stopped():
    if game_running():
        sys.exit("Darkest.exe 正在运行，先关闭游戏")


def is_link(path):
    """联接、符号链接或其他重分析点（不跟随）。不存在时返回 False。"""
    try:
        info = os.lstat(path)
    except FileNotFoundError:
        return False
    return stat.S_ISLNK(info.st_mode) or bool(getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT)


def real_norm(path):
    return os.path.normcase(os.path.normpath(os.path.realpath(path)))


def inside(child, parent):
    """child 和 parent（都已经 real_norm）是同一个目录，或者 child 在 parent 里面。"""
    return child == parent or child.startswith(parent.rstrip("\\/") + os.sep)


def rig_root_problems():
    """测试目录本身的问题（审核 R2B-阻断1）。各级目录的检查（redirected）以「测试目录的实际位置就是它自己」为前提，
    测试目录本身被重定向时那些检查两边一起变，全部失效，所以先查这里。返回说明列表，没有问题时为空。"""
    problems = []
    if not RIG_NAME_PATTERN.fullmatch(RIG_NAME):
        problems.append(f"DD_RIG_NAME 只能是 {COMMON} 下的一层目录名，形如 DarkestDungeon_Dev"
                        f"（DarkestDungeon_ 后面接字母、数字、下划线、减号）：{RIG_NAME!r}")
    if RIG.parent != COMMON or RIG.name != RIG_NAME:  # 不规范化：DarkestDungeon_Dev\..\DarkestDungeon 在这里就对不上
        problems.append(f"测试目录 {RIG} 不是 {COMMON} 下的一层目录")
    if is_link(COMMON) or real_norm(COMMON) != os.path.normcase(os.path.normpath(COMMON)):
        problems.append(f"{COMMON} 本身被联接或符号链接带到了 {os.path.realpath(COMMON)}")
    if is_link(RIG):
        problems.append(f"测试目录本身是联接或符号链接，指向 {os.path.realpath(RIG)}")
    actual, real = real_norm(RIG), real_norm(REAL)
    if actual != os.path.normcase(os.path.normpath(COMMON / RIG.name)):
        problems.append(f"测试目录的实际位置是 {os.path.realpath(RIG)}，不是 {COMMON / RIG.name}")
    if inside(actual, real) or inside(real, actual):
        problems.append(f"测试目录的实际位置 {os.path.realpath(RIG)} 和真实安装 {os.path.realpath(REAL)} 是同一个目录或互相包含")
    return problems


def require_safe_root():
    """会写、会删或会启动游戏的命令开头调用：测试目录本身有问题时拒绝，什么都不动。"""
    problems = rig_root_problems()
    if problems:
        sys.exit("拒绝操作测试目录（测试目录本身有问题，什么都没有改）：\n  " + "\n  ".join(problems))


def require_rig():
    require_safe_root()
    if not RIG.is_dir():
        sys.exit(f"测试目录不存在：{RIG}")


def detach(path):
    """覆盖写入 path 之前调用（审核 R3B-阻断1）：path 是符号链接、联接或别的重分析点，或者是硬链接（链接数大于 1）时，
    先移除测试目录里的这个名字，链接的另一端不动，之后写的是新文件。是实体目录时拒绝。不存在或是普通文件时什么都不做。
    检查和写入之间的窗口见模块说明。"""
    try:
        info = os.lstat(path)
    except FileNotFoundError:
        return
    if is_link(path):
        target = os.path.realpath(path)
        try:
            os.unlink(path)  # Windows 上对目录联接、目录符号链接也只移除链接本身
        except OSError:
            os.rmdir(path)
        print(f"{path} 是联接或符号链接（指向 {target}），已先移除链接本身再写新文件")
    elif stat.S_ISDIR(info.st_mode):
        sys.exit(f"拒绝覆盖：{path} 是目录")
    elif info.st_nlink > 1:
        os.unlink(path)
        print(f"{path} 是硬链接（链接数 {info.st_nlink}），已先移除测试目录里的这个名字再写新文件，其余链接的内容不变")


def write_file(path, data):
    detach(path)
    Path(path).write_bytes(data)


def write_text_file(path, text):
    """和 Path.write_text 写出的字节相同（Windows 上换行是 CRLF），只是先经过 detach。"""
    write_file(path, text.replace("\n", os.linesep).encode("utf-8"))


def copy_file(source, path):
    detach(path)
    shutil.copy2(source, path)


def load_state():
    return json.loads(STATE.read_text(encoding="utf-8")) if STATE.exists() else {}


def save_state(state):
    write_text_file(STATE, json.dumps(state, indent=1, ensure_ascii=False))


def real_fingerprint():
    """记录基线用（create、refresh）。verify-real 不用它，见 baseline_problems。"""
    missing = [name for name in BASELINE_FILES if not (REAL / name).is_file()]
    if missing:
        sys.exit(f"真实安装里没有 {'、'.join(missing)}，不能记录基线")
    return {name: sha1(REAL / name) for name in BASELINE_FILES}


def baseline_problems(baseline):
    """真实安装的基线文件和基线比较（审核 R3B-阻断1、备注1）：文件不存在、读不了时写成一条问题而不是抛异常；
    文件是链接或有多个硬链接时也报出来，测试目录里的同名文件可能就是它的另一个名字。"""
    problems = []
    for name in BASELINE_FILES:
        path = REAL / name
        try:
            info = os.lstat(path)
        except FileNotFoundError:
            problems.append(f"真实安装的 {name} 不存在（基线里有它）")
            continue
        if is_link(path):
            problems.append(f"真实安装的 {name} 是联接或符号链接，指向 {os.path.realpath(path)}")
        elif info.st_nlink > 1:
            problems.append(f"真实安装的 {name} 有 {info.st_nlink} 个硬链接：别处（例如测试目录）写这些链接，真实安装的内容就跟着变")
        try:
            value = sha1(path)
        except OSError as error:
            problems.append(f"读不了真实安装的 {name}：{error}")
            continue
        if baseline.get(name) != value:
            problems.append(f"真实安装的 {name} 和基线不同")
    return problems


def same_path(a, b):
    return os.path.normcase(os.path.normpath(str(a))) == os.path.normcase(os.path.normpath(str(b)))


def redirected(relative):
    """测试目录里的这个位置被联接或符号链接带到了别处时返回说明；正常或不存在时返回 None。"""
    path = RIG / relative
    if not os.path.lexists(path):
        return None
    if path.is_junction() or path.is_symlink():
        return f"{relative} 是联接或符号链接，指向 {os.path.realpath(path)}"
    actual = os.path.realpath(path)  # 路径上任何一级是联接都会解析到别处
    if not same_path(actual, Path(os.path.realpath(RIG)) / relative):
        return f"{relative} 的实际位置是 {actual}，不在测试目录里"
    return None


def own_dir_problems(extra=()):
    return [problem for problem in (redirected(relative) for relative in (*OWN_WRITE_DIRS, *extra)) if problem]


def managed_paths():
    """deploy 记进 .rig.json 的 managed 只可能是这些：各方案的插件 DLL 和 files（相对测试目录，/ 分隔），
    以及每个方案都写的受管 DDModLoader.cfg。"""
    paths = {LOADER_CFG}
    for profile in PROFILES.values():
        for mod, targets in profile["mods"].items():
            paths.update(f"mods/{mod}/{target}.dll" for target in targets)
        paths.update(profile.get("files", {}))
    return paths


def relative_problem(relative):
    """测试目录内相对路径的形状（审核 R3B-阻断1）：不能是绝对路径、带盘符或根，各级不能是 . 或 ..、不能带 :、
    结尾不能是点或空格（Windows 会去掉），规范化之后仍在测试目录下。没有问题时返回 None。"""
    if not isinstance(relative, str) or not relative:
        return f"{relative!r} 不是非空的字符串"
    pure = PureWindowsPath(relative)
    if pure.drive or pure.root:
        return f"{relative!r} 是绝对路径或带盘符、根"
    for part in re.split(r"[\\/]", relative):
        if part in ("", ".", "..") or ":" in part or part != part.rstrip(". ") or any(ord(ch) < 32 for ch in part):
            return f"{relative!r} 里有不允许的一级 {part!r}"
    root = os.path.normcase(os.path.normpath(RIG))
    if not os.path.normcase(os.path.normpath(os.path.join(RIG, relative))).startswith(root + os.sep):
        return f"{relative!r} 规范化之后不在测试目录里"
    return None


def state_problems(state):
    """.rig.json 里 deploy 要删的记录（审核 R3B-阻断1）。managed 只接受某个方案确实会部署的相对路径，
    managed_dirs 只接受 Lua Mod 目录名。返回说明列表，没有问题时为空。"""
    problems = []
    managed = state.get("managed", [])
    if not isinstance(managed, list):
        problems.append(f"managed 不是列表：{managed!r}")
    else:
        allowed = managed_paths()
        for relative in managed:
            problem = relative_problem(relative)
            if problem is None and relative not in allowed:
                problem = f"{relative!r} 不是任何方案会部署的文件"
            if problem:
                problems.append(f"managed：{problem}")
    dirs = state.get("managed_dirs", [])
    if not isinstance(dirs, list):
        problems.append(f"managed_dirs 不是列表：{dirs!r}")
    else:
        problems += [f"managed_dirs：{name!r} 不是 Lua Mod 目录名" for name in dirs
                     if not isinstance(name, str) or not LUA_MOD_NAME.fullmatch(name)]
    return problems


def overwrite_targets():
    """rig.py 会覆盖写入的测试目录文件（相对路径）。"""
    return ["_windows/win64/dbghelp.dll", "_windows/win64/dbghelp.pdb", "start.bat", ".rig.json", *sorted(managed_paths())]


def linked_files():
    """overwrite_targets 里是链接或硬链接的文件（只读检查，status 用）。deploy、refresh 写它们之前会先移除这个名字。"""
    found = []
    for relative in overwrite_targets():
        path = RIG / relative
        try:
            info = os.lstat(path)
        except (FileNotFoundError, NotADirectoryError):
            continue
        if is_link(path):
            found.append(f"{relative} 是联接或符号链接，指向 {os.path.realpath(path)}")
        elif info.st_nlink > 1:
            found.append(f"{relative} 是硬链接（链接数 {info.st_nlink}）")
    return found


def require_own_dirs(extra=()):
    problems = own_dir_problems(extra)
    if problems:
        sys.exit("拒绝写入测试目录，下面的位置不是测试目录里的实体目录：\n  " + "\n  ".join(problems))


def deploy_time(state):
    """最近一次 deploy 的时间（epoch 秒）和来源。旧版本 rig.py 部署的没有记录，用 .rig.json 的修改时间代替（不早于部署）。"""
    if "deployed_at" in state:
        return state["deployed_at"], "deploy 记录"
    if STATE.exists():
        return STATE.stat().st_mtime, ".rig.json 的修改时间，部署时没有记录时间"
    return None, "没有 .rig.json"


def text_time(epoch):
    return time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(epoch)) if epoch else "未知"


def link(target, path):
    import _winapi

    if not path.exists():
        _winapi.CreateJunction(str(target), str(path))
        return True
    return False


def sync_links():
    """补齐联接，已有的不动，返回新增数量。"""
    added = 0
    for entry in os.scandir(REAL):
        if entry.is_dir() and entry.name not in OWN_DIRS:
            added += link(Path(entry.path), RIG / entry.name)
    (RIG / "mods").mkdir(exist_ok=True)
    for entry in os.scandir(REAL / "mods"):
        if not entry.is_dir():
            continue
        path = RIG / "mods" / entry.name
        if entry.name in UNINSTALLED_MODS:
            if path.is_junction():
                os.rmdir(path)
            elif path.exists():
                remove_tree(path)
            continue
        if entry.name in COPIED_MODS:
            if path.is_junction():
                os.rmdir(path)  # 只移除链接本身，之后换成实体复制
            if not path.exists():
                shutil.copytree(entry.path, path)
                added += 1
        else:
            added += link(Path(entry.path), path)
    for entry in os.scandir(REAL / "_windows" / "win64"):
        if entry.is_dir():
            added += link(Path(entry.path), RIG / "_windows" / "win64" / entry.name)
    return added


def write_start():
    write_file(RIG / "start.bat", START_BAT.encode("ascii"))


def cmd_create(_):
    require_safe_root()
    if os.path.lexists(RIG):  # 不跟随：悬空的联接也算已存在
        sys.exit(f"目标已存在：{RIG}")
    win64 = RIG / "_windows" / "win64"
    win64.mkdir(parents=True)
    for entry in os.scandir(REAL / "_windows" / "win64"):
        name = entry.name.lower()
        if entry.is_file() and not name.startswith("dbghelp") and not name.endswith((".backup", ".log", ".bak")):
            shutil.copy2(entry.path, win64 / entry.name)
    for name in ROOT_FILES:
        if (REAL / name).exists():
            shutil.copy2(REAL / name, RIG / name)
    (RIG / "DDModLoader" / "log").mkdir(parents=True)
    cfg = REAL / "DDModLoader" / "cfg"
    if cfg.is_dir():
        # 真实安装的 DDModLoader.cfg 写的是真实安装的路径，在测试目录里一条都对不上；测试目录的由 deploy 按方案生成
        shutil.copytree(cfg, RIG / "DDModLoader" / "cfg", ignore=shutil.ignore_patterns("DDModLoader.cfg", "DDModLoader.cfg.*"))
    print(f"联接 {sync_links()} 项")
    write_start()
    save_state({"baseline": real_fingerprint()})
    print(f"已创建 {RIG}，接下来用 deploy 部署")


def cmd_refresh(_):
    require_rig()  # 测试目录本身（联接、指向或包含真实安装）
    require_own_dirs()  # mods 若是指向真实安装的联接，下面卸载 DDShield 会删到真实安装
    print(f"新增 {sync_links()} 项")
    write_start()
    state = load_state()
    if "baseline" not in state:
        state["baseline"] = real_fingerprint()
        save_state(state)
        print("已记录真实安装的基线")


def lua_mod_dir(name):
    """rig 管理的 Lua Mod 目录：只能是测试目录 mods 下的一层目录，不能和真实安装的 Mod 同名。"""
    if not isinstance(name, str) or not LUA_MOD_NAME.fullmatch(name):
        sys.exit(f"Lua Mod 目录名不合法（只能用字母、数字、下划线、减号）：{name!r}")
    if (REAL / "mods" / name).exists():
        sys.exit(f"真实安装里有同名的 Mod：{name}，拒绝部署")
    require_own_dirs()  # mods 本身是联接时，这个目录实际在别处
    return RIG / "mods" / name


def remove_lua_mod(name):
    path = lua_mod_dir(name)
    if not path.exists():
        return False
    if path.is_junction() or path.is_symlink():
        sys.exit(f"mods/{name} 是联接，拒绝删除")
    if not (path / LUA_MOD_MARKER).is_file():
        sys.exit(f"mods/{name} 没有 {LUA_MOD_MARKER} 标记，不是 rig 复制的，拒绝删除")
    remove_tree(path)
    return True


# ---------------------------------------------------------------- DLL 的加载判定和受管 cfg（审核 D3-B1）
# 照 loader/dllmain.cpp 的 ModLoaderThread、ScanAndLoadDLLs 和 core/src/plugin/discovery.cpp 的 DiscoverPlugins、Scanner：
#   1. <游戏根目录>\mods\DD Mod Lib 递归，强制加载，不读 cfg；
#   2. <游戏根目录>\mods 递归，跳过直接子目录 DD Mod Lib；
#   3. 游戏根目录去掉两级（steamapps）\workshop\content\262060 递归；
#   4. <游戏根目录>\DDModLoader\cfg\extra_mods.cfg 每行一个目录，递归。
# 完整路径是「目录 + \ + 文件名」逐级拼出来的，游戏根目录是 dbghelp.dll 所在目录去掉两级（测试目录里就是 str(RIG)）。
# 2–4 的 DLL：名字在排除名单里的不扫；和 DD Mod Lib 里某个 DLL 同名的跳过；其余按 common/dll_config.h：
# NormalizeDllConfigPath（/ 换成 \、转小写）后在 cfg 里查，1 加载，0 和没列出都不加载。

def normalize_cfg_path(path):
    """NormalizeDllConfigPath：/ 换成 \\、逐字符转小写。cfg 的键和查的路径两边用同一个函数，非 ASCII 字母的大小写规则
    和 towlower 不完全一样也不影响一致性（rig 写的路径和加载器拼的路径逐字符相同）。"""
    return path.replace("/", "\\").lower()


def parse_dll_config(text):
    """LoadDllConfig：每行去掉结尾的 \\r\\n，长度至少 3、第二个字符是 | 的才算一条，第一个字符是 1 为启用；同一路径后写的覆盖先写的。"""
    config = {}
    for raw in text.split("\n"):
        line = raw.rstrip("\r\n")
        if len(line) < 3 or line[1] != "|":
            continue
        config[normalize_cfg_path(line[2:])] = line[0] == "1"
    return config


def read_dll_config(root):
    """<root>\\DDModLoader\\cfg\\DDModLoader.cfg（_wfopen_s 的 r, ccs=UTF-8：有 BOM 时去掉）。没有文件时 None。"""
    path = Path(root) / LOADER_CFG
    try:
        data = path.read_bytes()
    except FileNotFoundError:
        return None
    return parse_dll_config(data.decode("utf-8-sig", errors="replace"))


def walk_dlls(directory, skip_sub=None, depth=0):
    """ScanAndLoadDLLs 的遍历：os.scandir 和 FindFirstFileW 是同一个系统调用，顺序相同；目录（联接、符号链接也算目录）递归，
    只在这一层跳过名字等于 skip_sub 的子目录（_wcsicmp）；文件名以 .dll 结尾（PathMatchSpecW *.dll）的收下。"""
    found = []
    try:
        entries = list(os.scandir(directory))
    except OSError:
        return found  # 目录不存在或枚举不了：加载器写一条日志后跳过
    for entry in entries:
        full = directory + "\\" + entry.name
        try:
            is_dir = entry.is_dir() or entry.is_junction() or entry.is_symlink() and os.path.isdir(full)
        except OSError:
            continue
        if is_dir:
            if skip_sub and entry.name.lower() == skip_sub.lower():
                continue
            if depth < 32:  # 加载器不设上限；这里防联接成环
                found += walk_dlls(full, None, depth + 1)
        elif entry.name.lower().endswith(".dll"):
            found.append(full)
    return found


def extra_mod_dirs(root):
    """LoadExtraDirs / ReadExtraDirs：去掉行首的空格、制表符和结尾的 \\ /，空行跳过，原样当目录用。"""
    path = Path(root) / "DDModLoader" / "cfg" / "extra_mods.cfg"
    try:
        text = path.read_bytes().decode("utf-8-sig", errors="replace")
    except FileNotFoundError:
        return []
    dirs = []
    for raw in text.split("\n"):
        line = raw.rstrip("\r\n").lstrip(" \t").rstrip("\\/")
        if line:
            dirs.append(line)
    return dirs


def workshop_dir(root):
    """游戏根目录去掉两级（PathRemoveFileSpecW 两次 / find_last_of 两次）再接 \\workshop\\content\\262060。"""
    steamapps = root
    for _ in range(2):
        cut = max(steamapps.rfind("\\"), steamapps.rfind("/"))
        if cut < 0:
            break
        steamapps = steamapps[:cut]
    return steamapps + "\\workshop\\content\\262060"


def scan_dlls(root):
    """测试目录（或别的游戏根目录，字符串，不带结尾的 \\）扫描范围里的全部 DLL：[(区域, 完整路径)]，
    区域是 forced（DD Mod Lib）、mods、workshop、extra。"""
    mods = root + "\\mods"
    forced = mods + "\\" + FORCE_FOLDER
    found = []
    if os.path.isdir(forced):
        found += [("forced", path) for path in walk_dlls(forced)]
    found += [("mods", path) for path in walk_dlls(mods, FORCE_FOLDER)]
    workshop = workshop_dir(root)
    if os.path.isdir(workshop):
        found += [("workshop", path) for path in walk_dlls(workshop)]
    for directory in extra_mod_dirs(root):
        found += [("extra", path) for path in walk_dlls(directory)]
    return found


def pe_exports_all(data, names):
    """common/pe_exports.h 的 PeExportsAll：只认 x64 映像，导出名表里 names 全都有才返回 True，结构不对一律 False。"""
    import struct
    try:
        if data[:2] != b"MZ":
            return False
        nt = struct.unpack_from("<i", data, 0x3C)[0]
        if nt < 0 or data[nt:nt + 4] != b"PE\0\0":
            return False
        machine, section_count = struct.unpack_from("<HH", data, nt + 4)
        optional_size = struct.unpack_from("<H", data, nt + 20)[0]
        optional = nt + 24
        if machine != 0x8664 or struct.unpack_from("<H", data, optional)[0] != 0x20B:
            return False
        if struct.unpack_from("<I", data, optional + 108)[0] <= 0:  # NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_EXPORT
            return False
        export_rva, export_size = struct.unpack_from("<II", data, optional + 112)
        if export_rva == 0 or export_size < 40 or section_count == 0:
            return False
        sections = [struct.unpack_from("<8xIIII", data, optional + optional_size + 40 * i) for i in range(section_count)]

        def offset(rva):
            for virtual_size, virtual_address, raw_size, raw_pointer in sections:
                if virtual_address <= rva < virtual_address + max(raw_size, virtual_size):
                    value = rva - virtual_address + raw_pointer
                    return value if value < len(data) else None
            return None

        directory = offset(export_rva)
        if directory is None:
            return False
        name_count, names_rva = struct.unpack_from("<I4xI", data, directory + 24)
        if name_count == 0 or name_count > len(data) // 4:
            return False
        table = offset(names_rva)
        if table is None:
            return False
        exported = set()
        for i in range(name_count):
            at = offset(struct.unpack_from("<I", data, table + 4 * i)[0])
            if at is not None:
                end = data.find(b"\0", at)
                if end >= 0:
                    exported.add(data[at:end])
        return all(name in exported for name in names)
    except struct.error:
        return False


def is_new_protocol(path):
    """DllIsNewProtocol：导出 DDPlugin_Query 和 DDPlugin_Load。读不了时 None。"""
    try:
        return pe_exports_all(Path(path).read_bytes(), (b"DDPlugin_Query", b"DDPlugin_Load"))
    except OSError:
        return None


def dll_decisions(entries, config, pe_files=None):
    """对 scan_dlls 的结果逐个判定，返回 [dict]：area、path、name、state、loads、new_protocol。state 是
    forced（DD Mod Lib，强制）、core（DD Mod Lib 里的 DDCore.dll，早期 hook 加载）、excluded（排除名单，不扫）、
    duplicate（和 DD Mod Lib 里的同名，跳过）、enabled（cfg 写 1）、disabled（cfg 写 0）、unlisted（cfg 里没有）、
    core_outside（DD Mod Lib 之外的 DDCore.dll，启用了也没有人加载）。config 为 None（没有 cfg）时都按没列出处理。
    pe_files：{完整路径: 读导出表用的文件}，check-cfg 模拟还没复制的插件时指向构建产物。"""
    config = config or {}
    pe_files = pe_files or {}
    forced_names = set()
    out = []
    for area, path in entries:
        name = path.rsplit("\\", 1)[-1].lower()
        item = {"area": area, "path": path, "name": name, "new_protocol": None}
        if name in EXCLUDED_DLLS:
            item.update(state="excluded", loads=False)
        elif area == "forced":
            forced_names.add(name)  # DDCore 的 Scanner 收全部强制目录的名字；加载器只收加载成功的，这里按加载成功算
            item.update(state="core" if name == "ddcore.dll" else "forced", loads=True)
        elif name in forced_names:
            item.update(state="duplicate", loads=False)
        else:
            listed = normalize_cfg_path(path) in config
            enabled = listed and config[normalize_cfg_path(path)]
            if enabled and name == "ddcore.dll":
                item.update(state="core_outside", loads=False)
            else:
                item.update(state="enabled" if enabled else ("disabled" if listed else "unlisted"), loads=enabled)
        if item["loads"] and item["state"] != "core":
            item["new_protocol"] = is_new_protocol(pe_files.get(path, path))
        out.append(item)
    return out


DECISION_TEXT = {
    "forced": "强制加载（DD Mod Lib，不读 cfg）",
    "core": "DDCore 本体（DD Mod Lib，早期 hook 加载）",
    "excluded": "不扫描（排除名单）",
    "duplicate": "不加载：DD Mod Lib 里已有同名 DLL",
    "enabled": "加载：cfg 写 1",
    "disabled": "不加载：cfg 写 0",
    "unlisted": "不加载：cfg 里没有（默认不加载）",
    "core_outside": "不加载：DD Mod Lib 之外的 DDCore.dll，加载器和 DDCore 都跳过它",
}


PROTOCOL_TEXT = {True: "新协议，由 DDCore 加载", False: "旧式，由加载器加载", None: "读不了导出表"}


def decision_text(item):
    text = DECISION_TEXT[item["state"]]
    if item["loads"] and item["state"] != "core":
        text += "，" + PROTOCOL_TEXT[item["new_protocol"]]
    return text


def show_path(path, root):
    """测试目录里的路径显示成相对路径，别处（创意工坊、额外目录）原样。"""
    prefix = root + "\\"
    return path[len(prefix):] if path.lower().startswith(prefix.lower()) else path


def profile_dll_paths(profile, root):
    """方案部署的 DLL：{完整路径: 构建产物}，按 deploy 的写法拼（测试目录\\mods\\<目录>\\<名字>.dll）。"""
    return {f"{root}\\mods\\{mod}\\{target}.dll": BUILD / f"{target}.dll"
            for mod, targets in profile["mods"].items() for target in targets}


def loader_cfg_text(profile_name, profile, entries, root):
    """受管 DDModLoader.cfg 的内容：方案部署在 DD Mod Lib 之外的 DLL 写 1，扫描范围里其余的（排除名单和 DD Mod Lib 里的除外）写 0。
    编码照 GUI：UTF-8 带 BOM、CRLF（LoadDllConfig 用 r, ccs=UTF-8 读，BOM 和 \\r 都去掉）。返回 (bytes, 启用, 禁用)。"""
    wanted = {normalize_cfg_path(path) for path in profile_dll_paths(profile, root)
              if not path.lower().startswith(f"{root}\\mods\\{FORCE_FOLDER}\\".lower())}
    lines = [f"{LOADER_CFG_MARK} {profile_name} 生成：方案的插件写 1，测试目录扫描范围里其余不在 {FORCE_FOLDER} 的 DLL 写 0；换方案时重写"]
    enabled, disabled, seen = [], [], set()
    for area, path in entries:
        key = normalize_cfg_path(path)
        if area == "forced" or key in seen or path.rsplit("\\", 1)[-1].lower() in EXCLUDED_DLLS:
            continue
        seen.add(key)
        if key in wanted:
            enabled.append(path)
            lines.append("1|" + path)
        else:
            disabled.append(path)
            lines.append("0|" + path)
    text = "\r\n".join(lines) + "\r\n"
    return b"\xef\xbb\xbf" + text.encode("utf-8"), enabled, disabled


def simulate_profile(profile, state, root):
    """check-cfg：模拟在测试目录现在的文件上 deploy 这个方案之后的扫描结果。上一个方案记在 managed 里的 DLL 会被 deploy 删掉，
    这个方案的 DLL 会被复制进去（还不在测试目录里的按构建产物读导出表）。返回 (entries, pe_files)。"""
    managed = {normalize_cfg_path(f"{root}\\{relative}") for relative in state.get("managed", []) if relative.endswith(".dll")}
    deployed = profile_dll_paths(profile, root)
    entries = [(area, path) for area, path in scan_dlls(root) if normalize_cfg_path(path) not in managed]
    present = {normalize_cfg_path(path) for _, path in entries}
    forced_prefix = f"{root}\\mods\\{FORCE_FOLDER}\\".lower()
    added = [path for path in deployed if normalize_cfg_path(path) not in present]
    forced = [entry for entry in entries if entry[0] == "forced"] + [("forced", p) for p in added if p.lower().startswith(forced_prefix)]
    rest = [entry for entry in entries if entry[0] != "forced"]
    rest = [entry for entry in rest if entry[0] == "mods"] + [("mods", p) for p in added if not p.lower().startswith(forced_prefix)] \
        + [entry for entry in rest if entry[0] != "mods"]
    return forced + rest, {path: source for path, source in deployed.items() if normalize_cfg_path(path) not in present}


def profile_problems(profile, root, decisions):
    """按新规则核对一个方案：方案的插件都加载，方案外不在 DD Mod Lib 的 DLL 都被 cfg 显式禁用（不靠缺省）。"""
    problems = []
    by_path = {normalize_cfg_path(item["path"]): item for item in decisions}
    for path in profile_dll_paths(profile, root):
        item = by_path.get(normalize_cfg_path(path))
        if item is None:
            problems.append(f"{show_path(path, root)} 不在扫描结果里")
        elif not item["loads"]:
            problems.append(f"{show_path(path, root)}：{decision_text(item)}")
    wanted = {normalize_cfg_path(path) for path in profile_dll_paths(profile, root)}
    for item in decisions:
        if item["area"] != "forced" and item["state"] not in ("excluded", "disabled", "duplicate") \
                and normalize_cfg_path(item["path"]) not in wanted:
            problems.append(f"方案外的 {show_path(item['path'], root)}：{decision_text(item)}（应当是 cfg 写 0）")
    return problems


def print_decisions(decisions, root, indent="  "):
    groups = (("DD Mod Lib 强制加载", ("forced", "core")), ("cfg 启用（会加载）", ("enabled",)),
              ("cfg 显式禁用", ("disabled",)), ("没列出（默认不加载）", ("unlisted",)),
              ("和 DD Mod Lib 同名（跳过）", ("duplicate",)), ("DD Mod Lib 之外的 DDCore.dll", ("core_outside",)))
    for title, states in groups:
        items = [item for item in decisions if item["state"] in states]
        if not items:
            continue
        print(f"{indent}{title}：")
        for item in items:
            note = "DDCore 本体，早期 hook 加载" if item["state"] == "core" else PROTOCOL_TEXT[item["new_protocol"]] if item["loads"] else ""
            print(f"{indent}  {show_path(item['path'], root)}" + (f"（{note}）" if note else ""))
    excluded = [item for item in decisions if item["state"] == "excluded"]
    if excluded:
        names = sorted({item["name"] for item in excluded})
        print(f"{indent}另有 {len(excluded)} 个排除名单里的 DLL（{'、'.join(names)}），加载器和 DDCore 都不扫")


def loader_cfg_status(state):
    """测试目录 DDModLoader.cfg 的来历：返回一行说明。"""
    path = RIG / LOADER_CFG
    if not path.exists():
        return "不存在：所有不在 DD Mod Lib 的 DLL 都不加载（旧版本 rig.py 部署的，重新 deploy 一次）"
    if LOADER_CFG not in state.get("managed", []):
        return "不是 rig 生成的（deploy 会改名备份）"
    recorded = state.get("loader_cfg_sha1")
    if recorded and recorded != sha1(path):
        return f"由方案 {state.get('profile')} 生成，部署后被改过（GUI 或手工），按现在的内容判定"
    return f"由方案 {state.get('profile')} 生成，部署后没改过"


def cmd_check_cfg(args):
    """离线检查（不写文件）：每个方案模拟部署后受管 cfg 让哪些 DLL 加载。"""
    if not RIG.is_dir():
        sys.exit(f"测试目录不存在：{RIG}")
    state = load_state()
    root = str(RIG)
    names = args.profiles or list(PROFILES)
    bad = 0
    for name in names:
        if name not in PROFILES:
            sys.exit(f"没有方案 {name}，可选：{'、'.join(PROFILES)}")
        profile = PROFILES[name]
        entries, pe_files = simulate_profile(profile, state, root)
        data, _, _ = loader_cfg_text(name, profile, entries, root)
        # 判定走生成出来的文本（BOM、CRLF 原样解析），不走中间的集合
        decisions = dll_decisions(entries, parse_dll_config(data.decode("utf-8-sig")), pe_files)
        problems = profile_problems(profile, root, decisions)
        missing = [str(source) for source in pe_files.values() if not Path(source).is_file()]
        print(f"[{name}]" + ("" if not problems else f"  有 {len(problems)} 个问题"))
        print_decisions(decisions, root)
        for source in missing:
            print(f"  （构建产物 {source} 不存在，deploy 会失败）")
        for problem in problems:
            print(f"  问题：{problem}")
        bad += bool(problems)
        if name == state.get("profile") and (RIG / LOADER_CFG).is_file():
            current = (RIG / LOADER_CFG).read_bytes()
            print("  测试目录现在的 DDModLoader.cfg " + ("和重新生成的相同" if current == data else
                  "和重新生成的不同（测试目录里的 DLL 变了，或者被改过；重新 deploy 会重写）"))
        print()
    print(f"检查了 {len(names)} 个方案，{bad} 个有问题" if bad else f"检查了 {len(names)} 个方案，都没有问题")
    sys.exit(1 if bad else 0)


def cmd_deploy(args):
    require_stopped()  # tasklist 要几百毫秒，放在检查之前，让检查紧挨着写入（审核 R3B-备注1）
    require_rig()
    profile = PROFILES[args.profile]
    state = load_state()
    # 先确认 .rig.json 的记录、要写和要删的目录都没有问题，再动任何文件
    problems = state_problems(state)
    if problems:
        sys.exit(f"拒绝部署（{STATE} 的记录有问题，什么都没有改；确认之后手工改正或删掉这些记录）：\n  " + "\n  ".join(problems))
    plugin_dirs = {f"mods/{mod}" for mod in profile["mods"]}
    plugin_dirs |= {Path(path).parent.as_posix() for path in state.get("managed", [])}
    require_own_dirs(sorted(plugin_dirs))
    for path in state.get("managed", []):
        (RIG / path).unlink(missing_ok=True)  # 父目录已确认是测试目录里的实体目录，unlink 只去掉这个名字
    removed = [name for name in state.get("managed_dirs", []) if remove_lua_mod(name)]
    state["managed_dirs"] = []
    save_state(state)  # 先记下已删除，后面复制失败也不会留下记录之外的目录

    # 不是 rig 生成的 DDLua.cfg（手写的、别的工具留下的）会让场景和自检不在默认配置下运行；不是 rig 生成的 DDModLoader.cfg
    # （GUI 写的、旧版本 create 从真实安装复制来的）会被下面的受管 cfg 覆盖。上一个方案的已经删掉了，还在的都改名备份
    stray_backups = []
    for relative in (LUA_CFG, LOADER_CFG):
        stray_cfg = RIG / relative
        if os.path.lexists(stray_cfg):  # 是链接时改名的是链接本身
            backup = stray_cfg.with_name(f"{stray_cfg.name}.{time.strftime('%Y%m%d-%H%M%S')}.bak")
            stray_cfg.rename(backup)
            stray_backups.append(backup)

    # 以下覆盖写入都经过 detach：目标是链接或硬链接时先移除这个名字再写（审核 R3B-阻断1）
    managed = []
    win64 = RIG / "_windows" / "win64"
    copy_file(BUILD / f"{profile['loader']}.dll", win64 / "dbghelp.dll")
    pdb = BUILD / f"{profile['loader']}.pdb"
    if pdb.exists():
        copy_file(pdb, win64 / "dbghelp.pdb")
    for mod, targets in profile["mods"].items():
        (RIG / "mods" / mod).mkdir(exist_ok=True)  # 开头已确认不是联接
        for target in targets:
            copy_file(BUILD / f"{target}.dll", RIG / "mods" / mod / f"{target}.dll")
            managed.append(f"mods/{mod}/{target}.dll")
    for relative, content in profile.get("files", {}).items():
        path = RIG / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        write_text_file(path, content())
        managed.append(relative)
    managed_dirs = []
    for name, source in profile.get("lua_mods", {}).items():
        path = lua_mod_dir(name)
        if path.exists():
            remove_lua_mod(name)  # 上次的记录丢了但有标记：照样删掉重来
        src = PROJECT / source
        if not (src / "project.xml").is_file() or not (src / "lua" / "manifest.json").is_file():
            sys.exit(f"{source} 不是 Lua Mod（缺 project.xml 或 lua/manifest.json）")
        shutil.copytree(src, path)
        (path / LUA_MOD_MARKER).write_text(f"rig.py deploy {args.profile} 从 {source} 复制，换方案时整个删除\n", encoding="utf-8")
        for relative, content in profile.get("lua_mod_files", {}).get(name, {}).items():
            target = path / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            write_file(target, content())
            print(f"生成：mods/{name}/{relative}")
        managed_dirs.append(name)
        state["managed_dirs"] = managed_dirs
        save_state(state)

    # 受管的 DDModLoader.cfg（审核 D3-B1）：插件都复制好以后按测试目录现在的文件扫描，方案的写 1、其余写 0
    root = str(RIG)
    entries = scan_dlls(root)
    cfg_data, enabled, disabled = loader_cfg_text(args.profile, profile, entries, root)
    cfg_path = RIG / LOADER_CFG
    cfg_path.parent.mkdir(parents=True, exist_ok=True)
    write_file(cfg_path, cfg_data)
    managed.append(LOADER_CFG)
    decisions = dll_decisions(entries, read_dll_config(RIG))
    problems = profile_problems(profile, root, decisions)

    state.update(profile=args.profile, managed=managed, managed_dirs=managed_dirs, deployed_at=time.time(),
                 loader_cfg_sha1=sha1(cfg_path))
    save_state(state)
    if removed:
        print(f"已删除上一个方案的 Lua Mod 目录：{'、'.join(removed)}")
    for backup in stray_backups:
        print(f"测试目录里有不是 rig 生成的 {backup.name.split('.cfg.')[0]}.cfg，已改名为 {backup.name}")
    for name in managed_dirs:
        print(f"Lua Mod：mods/{name}（标题 {project_title(RIG / 'mods' / name)}）")
    print(f"受管的 {LOADER_CFG}：启用 {len(enabled)} 个" + (f"（{'、'.join(show_path(p, root) for p in enabled)}）" if enabled else "")
          + f"，显式禁用 {len(disabled)} 个" + (f"（{'、'.join(show_path(p, root) for p in disabled)}）" if disabled else ""))
    for problem in problems:
        print(f"  警告：{problem}")
    print(f"已部署 {args.profile}，dbghelp.dll SHA1 {sha1(win64 / 'dbghelp.dll')}")


def project_title(path):
    match = re.search(r"<Title>(.*?)</Title>", (path / "project.xml").read_text(encoding="utf-8", errors="replace"))
    return match.group(1) if match else "（没有标题）"


RUN_META = ".rig-run.json"  # run 写进测试目录 DDModLoader\log 的说明：启动时间、exe 的 SHA1、开关（save-log 按它分开旧文件）
CANDIDATE_ENV = "DD_LAYOUT_CANDIDATE"
ASSUME_UNKNOWN_ENV = "DD_LAYOUT_ASSUME_UNKNOWN"


def run_env(args, exe_sha1):
    """游戏进程的环境变量（U1 修复 FE）：--candidate 设 DD_LAYOUT_CANDIDATE 为测试目录里 exe 的 SHA1，--assume-unknown 设
    DD_LAYOUT_ASSUME_UNKNOWN=1。DDCore 只在 exe 在测试目录里、值等于 SHA1、构建里有这个 SHA1 的候选记录时认候选开关
    （game::DecideCandidate），这里只负责设。不给 --candidate 时去掉继承来的 DD_LAYOUT_CANDIDATE（审核 D2 备注 3：避免意外进入
    候选模式）。返回 (环境, 说明)。"""
    env = dict(os.environ)  # Windows 上 os.environ 的键是大写的，环境变量名不区分大小写
    notes = []
    if args.candidate:
        env[CANDIDATE_ENV] = exe_sha1
        notes.append(f"{CANDIDATE_ENV}={exe_sha1}")
    else:
        inherited = [key for key in env if key.upper() == CANDIDATE_ENV]
        for key in inherited:
            notes.append(f"去掉了继承的 {CANDIDATE_ENV}={env.pop(key)}（没给 --candidate，游戏进程里没有这个变量）")
    if args.assume_unknown:
        env[ASSUME_UNKNOWN_ENV] = "1"
        notes.append(f"{ASSUME_UNKNOWN_ENV}=1")
    elif ASSUME_UNKNOWN_ENV in env:
        notes.append(f"继承的 {ASSUME_UNKNOWN_ENV}={env[ASSUME_UNKNOWN_ENV]}（没给 --assume-unknown）")
    return env, notes


# ---------------------------------------------------------------- 存档备份（审核 D2 应修 2）
# 测试目录跑的是 Steam 版 exe（_windows\win64\Darkest.exe），存档经 ISteamRemoteStorage 写到 <Steam>\userdata\<账号>\262060\remote\profile_N
# 和 steam_storage 的 global.json、steam_init.json，测试目录和真实安装共用（knowledge/dd1/campaign.md「存档」）。local_user 设备
# （persist.options.json、persist.analytics.json）和离线版、-skipfeflow 路径的 profile_N 在「我的文档」\Darkest。DDCore 的存档旁路在
# 游戏根目录的 DDModLoader\save，测试目录有自己的一份。三类都备份；真实安装的 DDModLoader\save 测试目录的运行不写，不备份。
SAVE_BACKUPS = PROJECT / "build" / "rig_backup"
SAVE_TEST_ENV = "DD_RIG_SAVE_TEST_ROOT"
BACKUP_MANIFEST = "manifest.json"
STEAM_APPID = "262060"


class BackupError(Exception):
    pass


def steam_dir():
    """Steam 客户端目录：注册表 HKCU\\Software\\Valve\\Steam 的 SteamPath，读不到时用 COMMON 往上两级（steamapps 的上一级）。"""
    try:
        import winreg
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam") as key:
            value = winreg.QueryValueEx(key, "SteamPath")[0]
        if value and os.path.isdir(value):
            return Path(os.path.normpath(value))
    except OSError:
        pass
    return COMMON.parent.parent


def documents_dir():
    """「我的文档」（SHGetFolderPathW CSIDL_PERSONAL，可能被移到别的盘），失败时用 ~\\Documents。"""
    try:
        import ctypes
        buffer = ctypes.create_unicode_buffer(32768)
        if ctypes.windll.shell32.SHGetFolderPathW(None, 5, None, 0, buffer) == 0 and buffer.value:
            return Path(buffer.value)
    except (OSError, AttributeError):
        pass
    return Path.home() / "Documents"


def save_locations():
    """存档的三类位置和备份目录。环境变量 DD_RIG_SAVE_TEST_ROOT=<目录> 时（离线测试用）全部换到这个目录下：
    <目录>\\userdata\\<账号>\\262060、<目录>\\Documents\\Darkest、<目录>\\rig_save（代替测试目录的 DDModLoader\\save）、
    备份放 <目录>\\rig_backup。"""
    test = os.environ.get(SAVE_TEST_ENV)
    if test:
        base = Path(os.path.abspath(test))
        return {"test": True, "userdata": base / "userdata", "documents": base / "Documents" / "Darkest",
                "sidecar": base / "rig_save", "backups": base / "rig_backup"}
    return {"test": False, "userdata": steam_dir() / "userdata", "documents": documents_dir() / "Darkest",
            "sidecar": RIG / "DDModLoader" / "save", "backups": SAVE_BACKUPS}


def save_sources(locations):
    """存在的存档目录：[(备份里的子目录名, 说明, 路径)]。"""
    sources = []
    userdata = locations["userdata"]
    if userdata.is_dir():
        for entry in sorted(os.scandir(userdata), key=lambda e: e.name):
            path = Path(entry.path) / STEAM_APPID
            if entry.name.isdigit() and path.is_dir():
                sources.append((f"steam_{entry.name}", f"Steam 账号 {entry.name} 的 {STEAM_APPID}（remote 里是 profile_N 和 steam_storage）", path))
    if locations["documents"].is_dir():
        sources.append(("documents_Darkest", "我的文档\\Darkest（local_user 的 options、analytics，离线版和 -skipfeflow 的 profile_N）",
                        locations["documents"]))
    if locations["sidecar"].is_dir():
        sources.append(("rig_DDModLoader_save", "测试目录的 DDModLoader\\save（DDCore 的存档旁路）", locations["sidecar"]))
    return sources


def restore_target_ok(locations, kind_key, target):
    """restore-saves 只往这些位置写：<userdata>\\<数字>\\262060（子目录名和账号对得上）、文档的 Darkest、测试目录的 DDModLoader\\save，
    都按当前模式（正式或测试）的位置算。"""
    norm = lambda p: os.path.normcase(os.path.normpath(str(p)))
    match = re.fullmatch(r"steam_(\d+)", kind_key)
    if match:
        return norm(target) == norm(locations["userdata"] / match.group(1) / STEAM_APPID)
    if kind_key == "documents_Darkest":
        return norm(target) == norm(locations["documents"])
    if kind_key == "rig_DDModLoader_save":
        return norm(target) == norm(locations["sidecar"])
    return False


def tree_size(path):
    """(文件数, 总字节)，不跟随链接。"""
    files = size = 0
    for directory, dirs, names in os.walk(path, followlinks=False):
        dirs[:] = [d for d in dirs if not is_link(os.path.join(directory, d))]
        for name in names:
            files += 1
            size += os.lstat(os.path.join(directory, name)).st_size
    return files, size


def backup_saves(reason):
    """把 save_sources 的目录复制到 <备份目录>\\<时间>\\<子目录名>，核对文件数和字节数，最后写 manifest.json（没有它的目录
    restore-saves 不认）。返回 (备份目录, 记录)；出错时抛异常，留下的不完整目录没有 manifest。"""
    locations = save_locations()
    sources = save_sources(locations)
    if not any(key.startswith("steam_") for key, _, _ in sources):
        raise BackupError(f"{locations['userdata']} 下没有任何账号有 {STEAM_APPID} 目录，找不到 Steam 存档（Steam 装在别处？）")
    stamp = time.strftime("%Y%m%d-%H%M%S")
    dest = locations["backups"] / stamp
    n = 1
    while os.path.lexists(dest):
        dest = locations["backups"] / f"{stamp}-{n}"
        n += 1
    dest.mkdir(parents=True)
    records = []
    for key, what, source in sources:
        if is_link(source):
            raise BackupError(f"{source} 是联接或符号链接，不备份（先确认它指向哪里）")
        files, size = tree_size(source)
        shutil.copytree(source, dest / key, symlinks=True)
        copied = tree_size(dest / key)
        if copied != (files, size):
            raise BackupError(f"{source} 复制后对不上：来源 {files} 个文件 {size} 字节，备份 {copied[0]} 个文件 {copied[1]} 字节"
                              "（复制时有程序在写？）")
        records.append({"backup": key, "what": what, "source": str(source), "files": files, "bytes": size})
    manifest = {"created_at": time.time(), "created_at_text": text_time(time.time()), "reason": reason, "test_mode": locations["test"],
                "rig": str(RIG), "profile": load_state().get("profile") if STATE.exists() else None, "sources": records}
    (dest / BACKUP_MANIFEST).write_text(json.dumps(manifest, indent=1, ensure_ascii=False), encoding="utf-8")
    return dest, records


def print_backup(dest, records):
    total_files = sum(r["files"] for r in records)
    total_bytes = sum(r["bytes"] for r in records)
    print(f"存档已备份到 {dest}（{len(records)} 处，{total_files} 个文件，{total_bytes} 字节，清单 {BACKUP_MANIFEST}）：")
    for record in records:
        print(f"  {record['source']} → {record['backup']}（{record['files']} 个文件，{record['bytes']} 字节）")
    print(f"  恢复：python -B {Path(__file__).resolve().relative_to(PROJECT.parent).as_posix()} restore-saves \"{dest}\"（要在终端里确认）")


def cmd_backup_saves(_):
    require_stopped()  # 游戏运行时存档随时在写，备份可能是半截的
    try:
        dest, records = backup_saves("backup-saves")
    except (OSError, shutil.Error, BackupError) as error:
        sys.exit(f"存档备份失败：{error}")
    print_backup(dest, records)


def stdin_is_terminal():
    """标准输入是不是用户的终端。Windows 上 NUL 也是字符设备，isatty() 对它返回 True（代理、计划任务常把标准输入接到 NUL），
    所以再看句柄：控制台（GetConsoleMode 成功），或者 Git Bash（mintty）的伪终端管道（名字形如 \\msys-…-pty0-from-master）。
    标准输入换成了没有文件描述符的对象（测试）时只看 isatty()。"""
    stdin = sys.stdin
    if not stdin or not stdin.isatty() and os.name != "nt":
        return False
    try:
        fd = stdin.fileno()
    except (OSError, ValueError, AttributeError, io.UnsupportedOperation):
        return bool(stdin.isatty())
    if os.name != "nt":
        return os.isatty(fd)
    import ctypes
    import msvcrt
    try:
        handle = msvcrt.get_osfhandle(fd)
    except OSError:
        return False
    kernel32 = ctypes.windll.kernel32
    kernel32.GetConsoleMode.argtypes = (ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32))
    mode = ctypes.c_uint32()
    if kernel32.GetConsoleMode(ctypes.c_void_p(handle), ctypes.byref(mode)):
        return True
    # FILE_NAME_INFO：DWORD 长度 + WCHAR 名字；FileNameInfo = 2
    buffer = ctypes.create_string_buffer(4 + 2 * 1024)
    kernel32.GetFileInformationByHandleEx.argtypes = (ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p, ctypes.c_uint32)
    if not kernel32.GetFileInformationByHandleEx(ctypes.c_void_p(handle), 2, buffer, len(buffer)):
        return False
    length = int.from_bytes(buffer.raw[:4], "little")
    name = buffer.raw[4:4 + length].decode("utf-16-le", errors="replace")
    return bool(re.search(r"\\(msys|cygwin)-[0-9a-f]+-pty\d+-from-master", name))


def confirm_in_terminal(question):
    """要用户在终端里输入 yes。标准输入不是终端（代理、脚本、重定向、NUL）时直接拒绝，不读输入。"""
    if not stdin_is_terminal():
        sys.exit("拒绝：标准输入不是终端。这一步要用户自己在终端里运行并输入 yes，脚本和代理不能代为确认")
    try:
        answer = input(question)
    except EOFError:
        answer = ""
    if answer.strip() != "yes":
        sys.exit(f"没有确认（输入的是 {answer.strip()!r}，不是 yes），什么都没有改")


def cmd_restore_saves(args):
    require_stopped()
    locations = save_locations()
    if not locations["test"]:
        require_safe_root()  # 测试目录的 DDModLoader\save 也在恢复之列，测试目录本身被重定向时会写到别处
    backup = Path(os.path.abspath(args.backup))
    root = real_norm(locations["backups"])
    if not inside(real_norm(backup), root) or real_norm(backup) == root or is_link(backup):
        sys.exit(f"只接受 {locations['backups']} 下的备份目录：{backup}")
    try:
        manifest = json.loads((backup / BACKUP_MANIFEST).read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        sys.exit(f"读不了 {backup / BACKUP_MANIFEST}（备份没做完，或者不是 backup-saves / run 做的备份）：{error}")
    if bool(manifest.get("test_mode")) != locations["test"]:
        sys.exit(f"这份备份是{'测试' if manifest.get('test_mode') else '正式'}模式做的，现在是{'测试' if locations['test'] else '正式'}模式"
                 f"（环境变量 {SAVE_TEST_ENV}），拒绝恢复")
    plan = []
    for record in manifest.get("sources", []):
        key, target = record.get("backup"), record.get("source")
        if not isinstance(key, str) or not re.fullmatch(r"[A-Za-z0-9_]+", key) or not isinstance(target, str):
            sys.exit(f"manifest 里的记录不对：{record!r}")
        target = Path(target)
        if not restore_target_ok(locations, key, target):
            sys.exit(f"manifest 里 {key} 的位置 {target} 不是现在认得的存档位置，拒绝恢复")
        source = backup / key
        if not source.is_dir() or is_link(source):
            sys.exit(f"备份里没有 {key} 目录")
        have = tree_size(source)
        if have != (record.get("files"), record.get("bytes")):
            sys.exit(f"备份里的 {key} 和 manifest 对不上（manifest {record.get('files')} 个文件 {record.get('bytes')} 字节，"
                     f"现在 {have[0]} 个 {have[1]} 字节），拒绝恢复")
        for level in (target, target.parent):
            if is_link(level):
                sys.exit(f"{level} 是联接或符号链接，拒绝写入")
        plan.append((key, source, target, record))
    if not plan:
        sys.exit("manifest 里没有存档目录")
    stamp = time.strftime("%Y%m%d-%H%M%S")
    print(f"备份 {backup}（{manifest.get('created_at_text')}，{manifest.get('reason')}）将覆盖：")
    for key, source, target, record in plan:
        now = tree_size(target) if target.is_dir() else None
        print(f"  {target}")
        print(f"    现在：" + (f"{now[0]} 个文件，{now[1]} 字节，改名为 {target.name}.before-restore-{stamp} 留底" if now else "不存在"))
        print(f"    恢复成：{record['files']} 个文件，{record['bytes']} 字节（{key}）")
    if subprocess.run(["tasklist", "/FI", "IMAGENAME eq steam.exe"], capture_output=True).stdout.lower().count(b"steam.exe"):
        print("注意：Steam 正在运行。Steam 云同步可能把云端较新的存档再同步回来，或者把恢复的旧存档上传；"
              "最好先退出 Steam（或在游戏属性里关掉 Steam 云），恢复后再打开，按提示选择保留本地文件")
    confirm_in_terminal("输入 yes 恢复：")
    require_stopped()
    for key, source, target, record in plan:
        if os.path.lexists(target):
            aside = target.with_name(f"{target.name}.before-restore-{stamp}")
            os.rename(target, aside)
            print(f"{target} → {aside.name}")
        shutil.copytree(source, target, symlinks=True)
        got = tree_size(target)
        print(f"已恢复 {target}（{got[0]} 个文件，{got[1]} 字节）" +
              ("" if got == (record["files"], record["bytes"]) else "，和备份对不上！"))


def cmd_run(args):
    require_stopped()
    require_rig()
    require_own_dirs()  # 游戏往 DDModLoader\log 写日志，它是联接时日志会写到别处（审核 R3B-备注1）
    exe = RIG / "_windows" / "win64" / "Darkest.exe"
    command = [str(exe)]
    if not args.intro:
        command.append("-skipfeflowintro")
    exe_sha1 = sha1(exe)
    env, notes = run_env(args, exe_sha1)
    for note in notes:
        print(f"环境变量：{note}")
    loading = [item for item in dll_decisions(scan_dlls(str(RIG)), read_dll_config(RIG))
               if item["loads"] and item["area"] != "forced"]
    print(f"按 {LOADER_CFG} 加载的 {FORCE_FOLDER} 之外的 DLL：" +
          ("、".join(show_path(item["path"], str(RIG)) for item in loading) if loading else "没有") + f"（方案 {load_state().get('profile')}）")
    # 审核 D2 应修 2：测试目录和真实安装共用 Steam 存档，候选模式在没确认的布局上会启用写能力。先备份，备份失败不启动
    try:
        backup, records = backup_saves(f"run{' --candidate' if args.candidate else ''}")
    except (OSError, shutil.Error, BackupError) as error:
        sys.exit(f"存档备份失败，不启动游戏：{error}")
    print_backup(backup, records)
    log_dir = RIG / "DDModLoader" / "log"
    log_dir.mkdir(parents=True, exist_ok=True)
    started = time.time()
    meta = {"started_at": started, "exe_sha1": exe_sha1, "candidate": bool(args.candidate), "assume_unknown": bool(args.assume_unknown),
            "env": {k: env[k] for k in (CANDIDATE_ENV, ASSUME_UNKNOWN_ENV) if k in env}, "seconds": None if args.no_kill else args.seconds,
            "save_backup": str(backup)}
    write_text_file(log_dir / RUN_META, json.dumps(meta, indent=1, ensure_ascii=False))
    process = subprocess.Popen(command, cwd=RIG, env=env)
    try:
        code = process.wait(timeout=None if args.no_kill else args.seconds)
        print(f"游戏退出，退出码 {code:#x}，运行 {time.time() - started:.0f} 秒")
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait()
        print(f"{args.seconds} 秒到，已强杀")


def rig_written_paths():
    """rig.py 会往测试目录写、而真实安装里本不该有的文件和目录（相对游戏根目录）。
    deploy 为插件建的目录（DD Mod Lib 除外，真实安装本来就有）也在内（审核 R2B-备注6）。
    受管的 DDModLoader.cfg 除外：真实安装里有 GUI 写的同名文件，real_install_problems 另查它是不是 rig 写的。"""
    paths = {"_windows/win64/dbghelp.pdb", "start.bat", ".rig.json", f"DDModLoader/log/{RUN_META}",
             *(path for path in managed_paths() if path != LOADER_CFG)}
    for profile in PROFILES.values():
        paths.update(f"mods/{mod}" for mod in profile["mods"] if mod not in COPIED_MODS)
    return sorted(paths)


def real_install_problems():
    """真实安装里出现了 rig.py 才会写的东西（基线文件之外的部分）。"""
    problems = [f"真实安装里有 {relative}（rig.py 只往测试目录写它）" for relative in rig_written_paths() if os.path.lexists(REAL / relative)]
    # deploy 把不是它生成的 DDLua.cfg 改名备份成 DDLua.cfg.<时间>.bak（审核 R2B-备注6）
    cfg = REAL / "DDModLoader" / "cfg"
    if cfg.is_dir():
        for entry in os.scandir(cfg):
            if re.fullmatch(r"DDLua\.cfg\..*\.bak|DDModLoader\.cfg\.\d{8}-\d{6}\.bak", entry.name, re.IGNORECASE):
                problems.append(f"真实安装里有 DDModLoader/cfg/{entry.name}（rig.py deploy 备份 cfg 时的名字）")
    try:
        with open(REAL / LOADER_CFG, encoding="utf-8-sig", errors="replace") as handle:
            first = handle.readline()
    except OSError:
        first = ""
    if first.startswith(LOADER_CFG_MARK):
        problems.append(f"真实安装的 {LOADER_CFG} 是 rig.py deploy 生成的（第一行：{first.strip()}）")
    lua_names = {name for profile in PROFILES.values() for name in profile.get("lua_mods", {})}
    for entry in os.scandir(REAL / "mods"):
        if entry.name in lua_names or entry.name.startswith("DDLuaTest_"):
            problems.append(f"真实安装的 mods 里有 {entry.name}（rig 的 Lua Mod 目录名）")
        elif entry.is_dir() and os.path.lexists(Path(entry.path) / LUA_MOD_MARKER):
            problems.append(f"真实安装的 mods/{entry.name} 里有 {LUA_MOD_MARKER}（rig 复制的目录）")
    return problems


def verify_real():
    root = rig_root_problems()
    for problem in root:
        print(f"测试目录本身有问题（基线读自 {STATE}，不可信）：{problem}")
    if root:
        return False
    baseline = load_state().get("baseline")
    if not baseline:
        print("没有基线，先运行 refresh")
        return False
    changed = baseline_problems(baseline)  # 不存在、读不了、链接、和基线不同（审核 R3B-阻断1、备注1）
    for problem in changed:
        print(problem)
    problems = real_install_problems()
    for problem in problems:
        print(problem)
    if not changed and not problems:
        print(f"真实安装未被改动（基线 {len(BASELINE_FILES)} 个文件，另查了 rig 会写的 {len(rig_written_paths())} 个位置、"
              "DDLua.cfg 的备份和 mods 下的 Lua Mod 目录）")
    return not changed and not problems


def cmd_status(_):
    # 只读：测试目录本身有问题时照样列出能看到的东西，问题写在最前面
    for problem in rig_root_problems():
        print(f"测试目录本身有问题（create、refresh、deploy、run、save-log、destroy 都会拒绝）：{problem}")
    if not RIG.is_dir():
        sys.exit(f"测试目录不存在：{RIG}")
    state = load_state()
    print(f"测试目录：{RIG}")
    print(f"当前方案：{state.get('profile', '未知')}")
    when, source = deploy_time(state)
    print(f"部署时间：{text_time(when)}（{source}）")
    for name in state.get("managed_dirs", []):
        path = RIG / "mods" / name
        print(f"Lua Mod：mods/{name}" + (f"（标题 {project_title(path)}）" if path.is_dir() else "（目录不存在！）"))
    cfg = RIG / "DDModLoader" / "cfg"
    names = sorted(os.listdir(cfg)) if cfg.is_dir() else []
    print("DDModLoader\\cfg：" + ("、".join(names) if names else "（空）"))
    if (RIG / LUA_CFG).exists():
        print("  DDLua.cfg " + ("由当前方案生成" if LUA_CFG in state.get("managed", []) else "不是 rig 生成的：DDLua 不在默认配置下运行！"))
    print(f"  DDModLoader.cfg {loader_cfg_status(state)}")
    # 审核 D3-B1：每个 DLL 实际会不会加载，和加载器、DDCore 同一套判定（DD Mod Lib 强制；其余按 cfg，没列出就不加载）
    root = str(RIG)
    decisions = dll_decisions(scan_dlls(root), read_dll_config(RIG))
    print("DLL 加载判定（按测试目录现在的文件和 DDModLoader.cfg）：")
    print_decisions(decisions, root)
    if state.get("profile") in PROFILES:
        for problem in profile_problems(PROFILES[state["profile"]], root, decisions):
            print(f"  和方案 {state['profile']} 不符：{problem}")
    for problem in own_dir_problems():
        print(f"测试目录有问题：{problem}")
    for problem in state_problems(state):
        print(f".rig.json 的记录有问题（deploy 会拒绝）：{problem}")
    for problem in linked_files():
        print(f"测试目录里的 {problem}（deploy、refresh 会先移除这个名字再写新文件，不会写穿）")
    loader = RIG / "_windows" / "win64" / "dbghelp.dll"
    print(f"dbghelp.dll：{sha1(loader) if loader.is_file() else '（没有）'}")
    print(f"游戏运行中：{'是' if game_running() else '否'}")
    verify_real()


def cmd_verify_real(_):
    sys.exit(0 if verify_real() else 1)


def cmd_rebaseline_real(_):
    """审核 D3-N4：真实安装的基线文件是用户自己换的（例如 12-05 放进去的新 dbghelp.dll）时，经用户在终端里确认后重记基线。
    基线文件是链接或硬链接时拒绝：那样的话它可能就是测试目录里的文件，重记会把写穿当成正常。"""
    require_rig()
    state = load_state()
    old = state.get("baseline") or {}
    new = {}
    for name in BASELINE_FILES:
        path = REAL / name
        try:
            info = os.lstat(path)
        except FileNotFoundError:
            sys.exit(f"真实安装里没有 {name}，不能记录基线")
        if is_link(path):
            sys.exit(f"拒绝：真实安装的 {name} 是联接或符号链接，指向 {os.path.realpath(path)}")
        if info.st_nlink > 1:
            sys.exit(f"拒绝：真实安装的 {name} 有 {info.st_nlink} 个硬链接（可能和测试目录是同一个文件），先查清楚再重记")
        new[name] = sha1(path)
    print(f"基线记在 {STATE}" + (f"（上次重记：{text_time(state['baseline_recorded_at'])}）" if state.get("baseline_recorded_at") else ""))
    changed = [name for name in BASELINE_FILES if old.get(name) != new[name]]
    rig_loader = RIG / "_windows" / "win64" / "dbghelp.dll"
    for name in BASELINE_FILES:
        path = REAL / name
        line = f"  {name}：{old.get(name, '（没有）')} → {new[name]}" if name in changed else f"  {name}：{new[name]}（不变）"
        print(line + f"，修改时间 {text_time(path.stat().st_mtime)}，{path.stat().st_size} 字节")
        if name in changed and name.endswith("dbghelp.dll"):
            same = [label for label, other in (("测试目录现在的 dbghelp.dll", rig_loader), ("构建产物 DDModLoader.dll", BUILD / "DDModLoader.dll"))
                    if other.is_file() and sha1(other) == new[name]]
            print("    和" + "、".join(same) + "相同" if same else "    和测试目录的 dbghelp.dll、构建产物 DDModLoader.dll 都不同")
    others = real_install_problems()
    for problem in others:
        print(f"  另外（不在基线里，重记基线不会消掉）：{problem}")
    if not changed:
        print("真实安装的基线文件和记录一致，不用重记")
        return
    print("重记之后 verify-real 以新的指纹为准。只在确认真实安装的这些文件是用户自己换的（不是 rig.py 写穿）时重记。")
    confirm_in_terminal("输入 yes 重记基线：")
    state = load_state()  # 等输入期间别的命令可能改过 .rig.json
    state["baseline"] = new
    state["baseline_recorded_at"] = time.time()
    save_state(state)
    print(f"已重记基线：{'、'.join(changed)}")


def cmd_save_log(args):
    require_stopped()  # 游戏运行时日志还在写
    require_rig()
    name = args.name
    if not re.fullmatch(r"[\w.-]+", name) or name.startswith("."):
        sys.exit(f"名字只能用字母、数字、下划线、点和减号，不能以点开头：{name}")
    source = RIG / "DDModLoader" / "log"
    dest = SAVED_LOGS / name
    if os.path.lexists(dest):
        sys.exit(f"{dest} 已存在，换一个名字（不覆盖，也不往里面再套一层）")
    SAVED_LOGS.mkdir(parents=True, exist_ok=True)
    shutil.copytree(source, dest)  # copy2 保留修改时间，检查脚本靠它判断日志属于哪一次运行
    # 审核 C 备注 5（U1 修复 FE）：日志目录里有别的运行留下的文件（例如上一个方案的 topics.json）。有 run 写的 .rig-run.json 时，
    # 修改时间早于那次启动的文件挪进副本的 stale_not_this_run/（测试目录里的不动）
    stale = []
    run_meta = None
    if (dest / RUN_META).is_file():
        try:
            run_meta = json.loads((dest / RUN_META).read_text(encoding="utf-8"))
        except (OSError, ValueError):
            run_meta = None
    if run_meta and isinstance(run_meta.get("started_at"), (int, float)):
        for entry in sorted(dest.rglob("*")):
            if entry.is_file() and entry.name != RUN_META and entry.stat().st_mtime < run_meta["started_at"]:
                target = dest / "stale_not_this_run" / entry.relative_to(dest)
                target.parent.mkdir(parents=True, exist_ok=True)
                entry.rename(target)
                stale.append(str(entry.relative_to(dest)))
    state = load_state()
    when, when_source = deploy_time(state)
    cfg = RIG / "DDModLoader" / "cfg"
    meta = {
        "profile": state.get("profile"),
        "deployed_at": when,
        "deployed_at_source": when_source,
        "saved_at": time.time(),
        "rig": str(RIG),
        "lua_mods": state.get("managed_dirs", []),
        "cfg_files": sorted(os.listdir(cfg)) if cfg.is_dir() else [],
        "dbghelp_sha1": sha1(RIG / "_windows" / "win64" / "dbghelp.dll"),
        "run": run_meta,
        "stale_not_this_run": stale,
    }
    (dest / LOG_META).write_text(json.dumps(meta, indent=1, ensure_ascii=False), encoding="utf-8")
    print(f"已复制到 {dest}（方案 {meta['profile']}，部署时间 {text_time(when)}）")
    if run_meta is None:
        print("  没有 .rig-run.json（不是 rig.py run 启动的，或者是旧版本的 rig.py）：没有分开旧文件")
    elif stale:
        print(f"  早于这次启动的 {len(stale)} 个文件放进了 stale_not_this_run/：{'、'.join(stale[:8])}{' …' if len(stale) > 8 else ''}")
    if run_meta and (run_meta.get("candidate") or run_meta.get("assume_unknown")):
        print(f"  这次运行的开关：{run_meta.get('env')}")
    for log in ("DDCore.log", "DDLua.log", "probe_p3c.log"):
        path = dest / log
        if path.exists():
            print(f"  {log}：修改时间 {text_time(path.stat().st_mtime)}")


TAMPER_LOG = "rig_tamper.log"


def in_campaign_now():
    """DDCore.log 里最后一个进出存档的阶段是 CampaignLoad（游戏正在存档里）时返回那一行，否则 None。"""
    log = RIG / "DDModLoader" / "log" / "DDCore.log"
    if not log.is_file():
        return None
    last = None
    for line in log.read_text(encoding="utf-8-sig", errors="replace").splitlines():
        if "阶段 CampaignLoad" in line or "阶段 CampaignUnload" in line:
            last = line
    return last if last and "阶段 CampaignLoad" in last else None


def tamper_header(data, name):
    """把旁路文件头里 file <name> <哈希> <大小> 那一行的哈希最后一位改掉（数据的校验和不管头）。返回 (新内容, 旧哈希, 新哈希)。"""
    end = data.find(b"\n\n")
    if not data.startswith(b"DDSAVE ") or end < 0:
        return None
    head = data[:end].split(b"\n")
    for i, line in enumerate(head):
        parts = line.split(b" ")
        if len(parts) == 4 and parts[0] == b"file" and parts[1] == name.encode():
            old = parts[2]
            new = old[:-1] + (b"0" if old[-1:] != b"0" else b"1")
            parts[2] = new
            head[i] = b" ".join(parts)
            return b"\n".join(head) + data[end:], old.decode(), new.decode()
    return None


TAMPER_NAMES = ("persist.roster.json", "persist.raid.json")


def current_run_id():
    """游戏在运行时，测试目录 DDCore.log 第一行的运行标识（DDCore 每次启动重写这个日志）；没运行或读不到时 None。"""
    if not game_running():
        return None
    log = RIG / "DDModLoader" / "log" / "DDCore.log"
    try:
        with open(log, encoding="utf-8-sig", errors="replace") as handle:
            head = handle.readline()
    except OSError:
        return None
    m = re.search(r"运行标识 ([0-9-]+)", head)
    return m.group(1) if m else None


def tampered_by_us(path, backup):
    """path 现在的内容是不是由 backup 改出来的（tamper-persist 写的、之后游戏没有重写过）。"""
    if not path.is_file() or not backup.is_file():
        return False
    data, before = path.read_bytes(), backup.read_bytes()
    return any((r := tamper_header(before, name)) is not None and r[0] == data for name in TAMPER_NAMES)


def header_hash(data, name):
    """旁路文件头里 file <name> <哈希> <大小> 那一行的哈希（大写），没有时 None。"""
    end = data.find(b"\n\n")
    if not data.startswith(b"DDSAVE ") or end < 0:
        return None
    for line in data[:end].split(b"\n"):
        parts = line.split(b" ")
        if len(parts) == 4 and parts[0] == b"file" and parts[1] == name.encode():
            return parts[2].decode(errors="replace").upper()
    return None


def recorded_hashes():
    """rig_tamper.log 里记过的改后哈希（所有运行的）。"""
    log = RIG / "DDModLoader" / "log" / TAMPER_LOG
    out = set()
    if log.is_file():
        for raw in log.read_text(encoding="utf-8", errors="replace").splitlines():
            try:
                record = json.loads(raw)
            except ValueError:
                continue
            for item in record.get("changed", []):
                m = re.search(r"->([0-9A-Fa-f]{16})", item)
                if m:
                    out.add(m.group(1).upper())
    return out


def follow_rotation(current, prev):
    """游戏写旁路时把当前一代轮换成 .prev（审核 R2B-1）：改过的当前一代变成了 .prev 时，把它的备份也改名成 .prev 的备份，
    之后按同名的备份就能认出、恢复它。返回是否换过名。"""
    backup = current.with_name(current.name + ".before-tamper")
    prev_backup = prev.with_name(prev.name + ".before-tamper")
    if backup.is_file() and not tampered_by_us(current, backup) and tampered_by_us(prev, backup):
        # .prev 原来的备份（如果还在）对应的文件已经被轮换掉了，过时的
        if prev_backup.is_file():
            prev_backup.unlink()
        os.replace(backup, prev_backup)
        print(f"{current.name} 改过之后游戏又写了一次，改过的那一代轮换成了 {prev.name}，备份跟着改名为 {prev_backup.name}")
        return True
    return False


def tamper_log(record):
    log = RIG / "DDModLoader" / "log" / TAMPER_LOG
    record = {"time": time.time(), "run": current_run_id(), "game_running": game_running(), **record}
    with open(log, "a", encoding="utf-8") as out:
        out.write(json.dumps(record, ensure_ascii=False) + "\n")
    return log, record


def cmd_tamper_persist(args):
    require_rig()
    if not LUA_MOD_NAME.fullmatch(args.key):
        sys.exit(f"key 只能用字母、数字、下划线、减号：{args.key}")
    inside = in_campaign_now() if game_running() else None
    if inside:
        sys.exit(f"游戏正在存档里（DDCore.log 最后一个进出存档的阶段：{inside.strip()}），先退回主菜单再改旁路")
    root = RIG / "DDModLoader" / "save"
    if is_link(RIG / "DDModLoader") or is_link(root):
        sys.exit(f"{root} 或它的上一级是联接，拒绝修改")
    if args.restore:
        names = (f"{args.key}.ddsave.before-tamper", f"{args.key}.ddsave.prev.before-tamper")
        pattern = f"{args.key}.ddsave*.before-tamper"
        files = [p for p in root.glob(f"*/*/DDLua/{pattern}") if p.name in names and p.is_file() and not is_link(p)]
    else:
        pattern = f"{args.key}.ddsave"
        files = [p for p in root.glob(f"*/*/DDLua/{pattern}") if p.is_file() and not is_link(p)]
    if not files:
        if args.restore:
            sys.exit(f"{root} 下没有 */*/DDLua/{pattern}：没有可恢复的（没改过，或者已经恢复了）")
        sys.exit(f"{root} 下没有 */*/DDLua/{pattern}：这个存档还没有写过旁路（先在存档里让游戏存一次档）")
    chosen = max(files, key=lambda p: p.stat().st_mtime)
    # <账号>\<设备>\DDLua 这三级也不能是联接（审核 C-N2），文件本身经 write_file 的 detach
    for level in (chosen.parent, chosen.parent.parent, chosen.parent.parent.parent):
        if is_link(level):
            sys.exit(f"{level} 是联接，拒绝修改")
    slots = {p.parent for p in files}  # 恢复时同一个存档位可能有两个备份
    if len(slots) > 1:
        print(f"有 {len(slots)} 个存档位{'改过' if args.restore else '写过'} {args.key}，处理最近的那个：{chosen.parent.parent.name}")
    current = chosen.with_name(f"{args.key}.ddsave")
    pairs = [(current, current.with_name(current.name + ".before-tamper")),
             (current.with_name(current.name + ".prev"), current.with_name(current.name + ".prev.before-tamper"))]
    follow_rotation(pairs[0][0], pairs[1][0])
    if args.restore:
        restored = []
        for path, backup in pairs:
            if not backup.is_file():
                continue
            if tampered_by_us(path, backup):
                write_file(path, backup.read_bytes())
                backup.unlink()
                restored.append(path.name)
                print(f"{path}：恢复成改之前的内容，删掉 {backup.name}")
            else:
                print(f"{path.name}：改过的那一代已经不在了（游戏读档后存档时归档成 .mismatch-*，或者又轮换掉了），不用恢复，{backup.name} 留着")
        if not restored:
            # 第 11 步读到不一致之后游戏马上存一次档（读城镇存档时写 persist.narration.json），改过的两代在那时就归档了：
            # 通常是这样，不算出错（审核 R2B 备注 1）
            print("没有要恢复的文件：改过的旁路已经被游戏归档或轮换掉，测试目录里现在的旁路是游戏之后写的")
            return
        log, _ = tamper_log({"key": args.key, "restore": True, "device": current.parent.parent.name, "restored": restored})
        print(f"已记到 {log}")
        return
    name = "persist.roster.json" if args.what == "roster" else "persist.raid.json"
    changed = []
    known = recorded_hashes()
    targets = [(path, backup) for path, backup in pairs[: 1 if args.current_only else 2] if path.is_file()]
    for path, backup in targets:
        # 先全部检查再动手：检查到一半退出时不能留下改了一半、没有记录的文件
        if tampered_by_us(path, backup):
            # 再改一次会用改过的内容覆盖 .before-tamper，原来的就找不回了（审核 B-N5）
            sys.exit(f"{path.name} 已经改过、游戏还没重写（{backup.name} 还在），先 tamper-persist {args.key} --restore")
    for path, backup in targets:
        data = path.read_bytes()
        if header_hash(data, name) in known:
            # 备份对不上（比如轮换了两次）但头里是记过的改后哈希：已经和存档不一致了，再改一位可能正好改回原值（审核 R2B-1）
            print(f"{path.name}：头里的 {name} 哈希 {header_hash(data, name)} 是 rig_tamper.log 记过的改后的值，已经和存档不一致，不再改")
            continue
        result = tamper_header(data, name)
        if result is None:
            print(f"{path.name}：头里没有 {name} 那一行（不是地牢里写的？），没改")
            continue
        new_data, old, new = result
        write_file(backup, data)
        write_file(path, new_data)
        changed.append(f"{path.name} {old}->{new}")
        print(f"{path}：{name} 的哈希 {old} 改成 {new}（原文件另存 {backup.name}）")
    if not changed:
        sys.exit("一个文件都没改")
    log, record = tamper_log({"key": args.key, "what": args.what, "current_only": args.current_only, "device": current.parent.parent.name,
        "changed": changed})
    if record["run"] is None:
        print("游戏没在运行：这条记录（run 为 null）属于下一次启动的游戏")
    if args.current_only:
        print(f"已记到 {log}。现在从主菜单读这个存档：上一代一致时 DDCore 报 {args.key} prev，否则是 mismatch；"
              f"读到 prev 之后游戏存档时，改过的当前一代轮换成 {args.key}.ddsave.prev（--restore 照样能恢复）")
    else:
        # 地牢里的存档在读档前就读到了 raid，所以 raid 改了也是读档时就判不一致（F2，审核 S1）
        print(f"已记到 {log}。现在从主菜单读这个存档：读档时 DDCore 报 {args.key} mismatch（两代的原因都写），dd.store_status() 是 mismatch；"
              f"之后第一次存档前 DDCore 把这两代改名为 {args.key}.ddsave.mismatch-<时间>（--restore 就不用恢复了，要找回时手动改名）")


def cmd_reset_persist(_):
    """把测试目录的旁路整个改名留底（审核 R2B-3）：存档在别的方案下进过、旁路落后时，重跑场景前用。只动测试目录。"""
    require_stopped()
    require_rig()
    base = RIG / "DDModLoader"
    root = base / "save"
    if is_link(base) or is_link(root):
        sys.exit(f"{root} 或它的上一级是联接，拒绝改名")
    if not root.exists():
        print(f"{root} 不存在：还没有写过旁路，不用重置")
        return
    files = sum(1 for p in root.rglob("*") if p.is_file())
    dest = base / ("save.old-" + time.strftime("%Y%m%d-%H%M%S"))
    if os.path.lexists(dest):
        sys.exit(f"{dest} 已存在，过一秒再试")
    os.rename(root, dest)
    print(f"已把 {root} 改名为 {dest.name}（{files} 个文件，留底，不删）。下次进存档时旁路是 empty（没有旁路文件），"
          "之后照常写；要找回时把名字改回去")


# 加载器日志的两种格式（审核 D3-S4）：
#   新（b0e1864 起）：[2026-12-05 23:54:01.123] [INFO ] [模块] 文本；DDCore 和插件汇聚进来的 WARN/ERROR 同样格式，模块是 DDCore 或插件名
#   旧：[DDModLoader] 文本，或 [DDModLoader] [DDCore] 文本；没有时间和级别
LOG_NEW = re.compile(r"\[(\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}(?:\.\d+)?)\] \[([A-Z]+) ?\] \[([^\]]*)\] (.*)")
LOG_OLD = re.compile(r"\[DDModLoader\] (.*)")
# loader/dllmain.cpp 里 LogInfo/LogWarn/LogError 的模块名，加上 Log(...) 不带标签时的「加载器」
LOG_FORMAT_NAMES = {"new": "新格式", "old": "旧格式", "other": "不认得的格式"}
LOADER_MODULES = ("诊断", "配置", "扫描", "加载", "加载器", "摘要", "版本", "崩溃")
LOG_NOISE = (
    (re.compile(r"运行标识 \d{8}-\d{6}-\d+"), "运行标识 <运行>"),
    (re.compile(r"运行 \d{8}-\d{6}-\d+"), "运行 <运行>"),
    (re.compile(r"加载器版本 [0-9][0-9.]*"), "加载器版本 <版本>"),
    (re.compile(r"(成功|失败|未启用)(: | )\d+"), r"\1\2N"),  # 测试目录卸载了部分 Mod、cfg 也不同，数量和真实安装不同
    (re.compile(r"读取 \d+ 条启用规则"), "读取 N 条启用规则"),
    (re.compile(r"读取到 \d+ 条规则"), "读取到 N 条规则"),
    (re.compile(r"线程 \d+"), "线程 N"),
    (re.compile(r"\d+(\.\d+)? ?(ms|毫秒)"), "N ms"),
)


def parse_log_line(line):
    """返回 (格式, 级别, 模块, 文本)；格式是 new、old 或 other（不认得的行，按加载器的行比较）。"""
    m = LOG_NEW.fullmatch(line)
    if m:
        return "new", m.group(2), m.group(3), m.group(4)
    m = LOG_OLD.fullmatch(line)
    if m:
        text = m.group(1)
        if text.startswith("[DDCore] "):
            return "old", "", "DDCore", text[len("[DDCore] "):]
        return "old", "", "加载器", text
    return "other", "", "加载器", line


def normalized_log(path):
    """读一份加载器日志，返回 {"loader": [...], "core": [...], "aggregated": [...], "formats": {格式: 行数}}。
    loader 是加载器自己模块的行（去掉时间，保留级别，归一化路径和每次不同的内容），参与 diff；core 是 [DDCore] 模块的行
    （加载器写的 DDCore 启动信息和 DDCore 汇聚的 WARN/ERROR），aggregated 是插件汇聚进来的行，这两类只列出。
    只在正常退出时才写的行（DDModLoader 退出、「运行 … 结束」的摘要）和测试目录卸载了的 Mod 的行去掉。"""
    out = {"loader": [], "core": [], "aggregated": [], "formats": {}}
    for raw in path.read_text(encoding="utf-8-sig", errors="replace").splitlines():
        if not raw.strip():
            continue
        fmt, level, module, text = parse_log_line(raw)
        out["formats"][fmt] = out["formats"].get(fmt, 0) + 1
        if "DDModLoader 退出" in text or re.match(r"运行 \S+ 结束", text) or any(f"\\mods\\{name}\\" in text for name in UNINSTALLED_MODS):
            continue
        text = text.replace(RIG.name, REAL.name).replace("_windowsnosteam", "_windows")
        for pattern, repl in LOG_NOISE:
            text = pattern.sub(repl, text)
        shown = (f"[{level:<5}] " if level else "") + f"[{module}] {text}"
        if module in LOADER_MODULES or fmt == "other":
            out["loader"].append(shown)
        elif module == "DDCore":
            out["core"].append(shown)
        else:
            out["aggregated"].append(shown)
    return out


def dll_note(line, real_map, rig_map):
    """diff 里带 DLL 路径的行：两边现在各自的判定（真实安装的 cfg 和测试目录的受管 cfg 不同，DLL 也不同），帮助判断差异的来源。
    判定按现在的文件和 cfg 算，不是写日志那次运行时的；测试目录在那之后换过方案时可能对不上。"""
    m = re.search(r"([A-Za-z]:\\[^\r\n]*?\.dll)", line, re.IGNORECASE)
    if not m:
        return ""
    key = normalize_cfg_path(m.group(1))
    real, rig = real_map.get(key), rig_map.get(key)
    if real is None and rig is None:
        return ""
    if rig is None:
        return f"    （现在只有真实安装里有这个 DLL：{DECISION_TEXT[real['state']]}）"
    if real is None:
        return f"    （现在只有测试目录里有这个 DLL：{DECISION_TEXT[rig['state']]}）"
    return f"    （现在的判定，真实安装：{DECISION_TEXT[real['state']]}；测试目录：{DECISION_TEXT[rig['state']]}）"


def cmd_compare_log(args):
    if args.logs and len(args.logs) != 2:
        sys.exit("compare-log 要么不给参数（真实安装和测试目录），要么给两个日志文件")
    relative = Path("DDModLoader") / "log" / "DDModLoader.log"
    if args.logs:
        left, right = Path(args.logs[0]), Path(args.logs[1])
        left_name, right_name = str(left), str(right)
    else:
        require_rig()
        left, right = REAL / relative, RIG / relative
        left_name, right_name = "real", "rig"
    for path in (left, right):
        if not path.is_file():
            sys.exit(f"没有日志：{path}")
    a, b = normalized_log(left), normalized_log(right)
    for name, log in ((left_name, a), (right_name, b)):
        formats = "、".join(f"{LOG_FORMAT_NAMES[k]} {v} 行" for k, v in log["formats"].items())
        print(f"{name}：{formats}；加载器的行 {len(log['loader'])}，[DDCore] {len(log['core'])}，插件汇聚 {len(log['aggregated'])}")
    if set(a["formats"]) & {"new", "old"} != set(b["formats"]) & {"new", "old"}:
        print("注意：两份日志的格式不同（一份是 b0e1864 之前的加载器写的），文本本身改过，逐行对不上是预期的")
    for title, key in (("[DDCore] 模块的行（加载器写的 DDCore 启动信息、DDCore 汇聚的 WARN/ERROR），不参与比较", "core"),
                       ("插件汇聚进来的行，不参与比较", "aggregated")):
        for name, log in ((left_name, a), (right_name, b)):
            if log[key]:
                print(f"\n{title}（{name}，{len(log[key])} 行）：")
                for line in log[key]:
                    print("  " + line)
    print()
    diff = list(difflib.unified_diff(a["loader"], b["loader"], left_name, right_name, lineterm="", n=0))
    if not diff:
        print("加载器自己的行一致（时间、运行标识、版本号、计数和测试目录名已归一化）")
        return
    real_map = rig_map = {}
    if not args.logs:
        real_map = {normalize_cfg_path(item["path"]): item
                    for item in dll_decisions(scan_dlls(str(REAL)), read_dll_config(REAL))}
        rig_map = {normalize_cfg_path(item["path"].replace(RIG.name, REAL.name)): item
                   for item in dll_decisions(scan_dlls(str(RIG)), read_dll_config(RIG))}
    print(f"加载器自己的行有差异（{sum(1 for line in diff if line[:1] in '+-' and line[:3] not in ('---', '+++'))} 行）：")
    for line in diff:
        print(line + (dll_note(line, real_map, rig_map) if line[:1] in "+-" and line[:3] not in ("---", "+++") else ""))


def remove_tree(path):
    """逐项删除：联接只移除链接本身，绝不进入。要删的根目录本身是联接或符号链接时拒绝（审核 R2B-阻断1）。"""
    if is_link(path):
        sys.exit(f"拒绝删除：{path} 本身是联接或符号链接（指向 {os.path.realpath(path)}），删除会落到链接目标里")
    for entry in os.scandir(path):
        if entry.is_junction():
            os.rmdir(entry.path)
        elif entry.is_symlink() or entry.is_file(follow_symlinks=False):
            os.unlink(entry.path)
        else:
            remove_tree(entry.path)
    os.rmdir(path)


def cmd_destroy(_):
    require_stopped()
    require_rig()  # 名字、联接、实际位置、和真实安装的关系
    remove_tree(RIG)
    print(f"已删除 {RIG}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    for name, handler in (
        ("create", cmd_create),
        ("refresh", cmd_refresh),
        ("status", cmd_status),
        ("verify-real", cmd_verify_real),
        ("destroy", cmd_destroy),
        ("reset-persist", cmd_reset_persist),
    ):
        commands.add_parser(name).set_defaults(handler=handler)
    for name, handler, text in (
        ("backup-saves", cmd_backup_saves, "游戏没运行时备份 Steam 存档、我的文档\\Darkest、测试目录的 DDModLoader\\save 到 build/rig_backup/<时间>/"),
        ("rebaseline-real", cmd_rebaseline_real, "打印真实安装基线文件的新旧指纹，在终端里输入 yes 后重记 .rig.json 的 baseline"),
    ):
        commands.add_parser(name, help=text, description=text).set_defaults(handler=handler)
    deploy = commands.add_parser("deploy")
    deploy.add_argument("profile", choices=PROFILES)
    deploy.set_defaults(handler=cmd_deploy)
    check_cfg = commands.add_parser("check-cfg", description="离线检查（不写文件）：按测试目录现在的文件模拟部署各方案，"
                                    "列出生成的 DDModLoader.cfg 让哪些 DLL 加载；有问题时退出码为 1")
    check_cfg.add_argument("profiles", nargs="*", help="方案名，不给时检查全部")
    check_cfg.set_defaults(handler=cmd_check_cfg)
    restore = commands.add_parser("restore-saves", description="把 backup-saves 或 run 做的存档备份恢复回原位置（终端里输入 yes 确认）")
    restore.add_argument("backup", help="备份目录，build/rig_backup/<时间>")
    restore.set_defaults(handler=cmd_restore_saves)
    compare = commands.add_parser("compare-log", description="对比加载器日志：去掉时间和级别前缀，只比加载器自己的模块，"
                                  "[DDCore] 和插件汇聚的行单独列出；新旧两种格式都认")
    compare.add_argument("logs", nargs="*", help="两个 DDModLoader.log；不给时比较真实安装和测试目录")
    compare.set_defaults(handler=cmd_compare_log)
    run = commands.add_parser("run")
    run.add_argument("--seconds", type=int, default=45)
    run.add_argument("--intro", action="store_true", help="不跳过开场动画")
    run.add_argument("--candidate", action="store_true", help="设 DD_LAYOUT_CANDIDATE 为测试目录里 exe 的 SHA1（候选版本，ADR 0036）")
    run.add_argument("--assume-unknown", action="store_true", help="设 DD_LAYOUT_ASSUME_UNKNOWN=1（已知版本按未知版本处理）")
    run.add_argument("--no-kill", action="store_true", help="不强杀，等游戏自己退出（用户场景）")
    run.set_defaults(handler=cmd_run)
    tamper = commands.add_parser("tamper-persist")
    tamper.add_argument("key", help="旁路文件的 key（Lua Mod 的 id，例如 p4c_persist）")
    tamper.add_argument("--what", choices=("roster", "raid"), default="roster",
        help="改名册的哈希，或 raid 的哈希（地牢里的存档；游戏读档前已经读过 raid，两种都是读档时就不一致）")
    tamper.add_argument("--current-only", action="store_true", help="只改当前一代，上一代不动（上一代和存档一致时读档是 prev）")
    tamper.add_argument("--restore", action="store_true", help="把还没被游戏重写过的文件恢复成 .before-tamper")
    tamper.set_defaults(handler=cmd_tamper_persist)
    save_log = commands.add_parser("save-log")
    save_log.add_argument("name", help="副本目录名，放在 build/rig_logs 下")
    save_log.set_defaults(handler=cmd_save_log)
    args = parser.parse_args()
    args.handler(args)


if __name__ == "__main__":
    main()
