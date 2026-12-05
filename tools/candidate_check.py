"""候选运行的检查工具（U1 修复 FE，审核 C 的阻断 1；ADR 0036「候选版本」，用户场景见 docs/11-candidate-scenario.md）。在 guest 上运行：

    python -B DD.ModLoader/tools/candidate_check.py <日志目录> [--scope menu|town|dungeon|battle|full] [--tree 源码副本]
        [--exe <SHA1>] [--allow-weak] [--json 输出文件]
    python -B DD.ModLoader/tools/candidate_check.py --coverage [--markdown]    覆盖表：每个没有静态依据的项怎么检查、在哪里触发
    python -B DD.ModLoader/tools/candidate_check.py --self-check [--out 目录]  离线预演：用模拟日志核对这个工具自己的结论

日志目录是 rig.py save-log 存下的副本（或者测试目录的 DDModLoader\\log），里面要有 DDCore.log，test_events.log、probe_layout.log
有就读。读出每一行结构化核对记录（LAYOUT-RECORD，格式和校验见 ddupdate/records.py），逐条核对运行标识、exe SHA1、清单哈希（按
--tree 或仓库的当前清单算）、项名和值，再按项汇总：有通过、没有不通过才算这一项在这次运行里通过。

--scope 选这次运行到过的场合（主菜单、城镇、地牢、战斗；full 是全部）：覆盖表里在这些场合能触发、而且不只有弱检查的项都要通过。
只有弱检查（看得到调用返回、内存可读，分不出错值）的项单列，要另用反汇编复核或人工声明；不能用运行记录确认的项也单列。

退出码：0 范围内的项全部通过；1 有项不通过；2 范围内有项没有记录；3 日志本身有问题（不是候选运行、记录的运行标识或清单哈希不对、
格式坏了），这时其余结论不可信。
"""
import argparse
import json
import random
import shutil
import sys
import tempfile
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
PROJECT = TOOLS.parent
sys.path.insert(0, str(TOOLS))

from ddupdate import manifest as manifest_mod  # noqa: E402
from ddupdate import records  # noqa: E402

SCENE_ORDER = ("menu", "town", "dungeon", "battle")
SCOPES = {"menu": 1, "town": 2, "dungeon": 3, "battle": 4, "full": 4}
SCENE_TEXT = {"menu": "主菜单", "town": "城镇", "dungeon": "地牢", "battle": "战斗", "any": "任意"}
EMITTERS = {  # 来源 -> 写这些记录的源文件（--self-check 核对检查名都在里面）
    "DDCore": ["core/src/core.cpp", "core/src/events/system.cpp", "core/src/combat/combat.cpp", "core/src/persist/persist.cpp",
               "core/src/game/actors.cpp"],
    "test_events": ["tests/plugins/test_events.cpp"],
    "probe_layout": ["tests/plugins/probe_layout.cpp"],
}


def load_manifest(tree=None):
    if tree:
        game = Path(tree) / "core" / "src" / "game"
        sig_file, layout_file = game / "signatures.inc", game / "layout.inc"
    else:
        sig_file, layout_file = manifest_mod.SIGS_FILE, manifest_mod.LAYOUT_FILE
    m = manifest_mod.load(str(sig_file), str(layout_file))
    values = {iid: item.value for iid, item in m.items.items()}
    return m, values, records.manifest_sha256(sig_file, layout_file)


def expected_items(scope, allow_weak):
    """范围内要通过的项：至少有一个检查在这些场合能触发，并且（不接受弱检查时）这个检查不是 weak。返回 {项: [检查]}。"""
    limit = SCOPES[scope]
    out = {}
    for c in records.COVERAGE:
        if c.item in records.NOT_CHECKABLE or c.scene == "any" or c in records.RUNTIME_EXTRA:
            continue
        if SCENE_ORDER.index(c.scene) < limit and (allow_weak or c.strength != "weak"):
            out.setdefault(c.item, []).append(c)
    return out


def evaluate(folder, scope="full", tree=None, exe=None, allow_weak=False):
    """检查一次运行。返回 (退出码, 报告 dict)。"""
    m, values, manifest_hash = load_manifest(tree)
    run = records.parse_dir(folder)
    good, bad, problems = records.validate(run, values, manifest_hash, exe)
    per_item = records.verdicts(good, allow_weak)
    want = expected_items(scope, allow_weak)
    report = {"folder": str(folder), "scope": scope, "run_id": run.run_id, "exe_sha1": run.exe_sha1, "candidate_label": run.candidate_label,
              "manifest_sha256": manifest_hash, "files": run.files, "records": len(run.records), "bad_records": [], "problems": problems,
              "items": {}, "derived": {}, "weak_only": [], "not_checkable": dict(records.NOT_CHECKABLE)}
    for r, why in bad:
        report["bad_records"].append({"file": r.file, "line": r.line, "item": r.item, "check": r.check, "why": why})
    none_items = {iid for iid, item in m.items.items() if item.check == "NONE"}
    for iid in sorted(none_items | set(per_item)):
        e = per_item.get(iid)
        status = e["status"] if e else "missing"
        report["items"][iid] = {
            "status": status, "expected": iid in want, "none": iid in none_items,
            "pass": [{"source": r.source, "check": r.check, "scene": r.scene, "observed": r.observed} for r in (e or {}).get("pass", [])[:3]],
            "fail": [{"source": r.source, "check": r.check, "scene": r.scene, "observed": r.observed} for r in (e or {}).get("fail", [])[:3]],
        }
    # 覆盖表里只有弱检查的项（看得到调用返回、内存可读，分不出错值）：要另用反汇编复核或人工声明
    by_item = records.coverage_by_item()
    report["weak_only"] = sorted(i for i, cs in by_item.items() if i in none_items and all(c.strength == "weak" for c in cs))
    for iid in records.DERIVED:
        status, members = records.derived_status(iid, per_item)
        report["derived"][iid] = {"status": status, "missing": sorted(k for k, v in members.items() if v not in ("pass", "weak_only"))[:12]}
    failed = sorted(i for i, e in report["items"].items() if e["status"] == "fail")
    missing = sorted(i for i in want if report["items"].get(i, {}).get("status") != "pass" and i not in failed)
    report["failed"], report["missing"] = failed, missing
    if problems or bad:
        code = 3
    elif failed:
        code = 1
    elif missing:
        code = 2
    else:
        code = 0
    report["exit_code"] = code
    return code, report


def print_report(report, out=sys.stdout):
    w = out.write
    w(f"日志目录：{report['folder']}\n")
    w(f"运行标识 {report['run_id']}，exe {report['exe_sha1']}，候选版本 {report['candidate_label'] or '（不是候选运行）'}\n")
    w(f"当前清单哈希 {report['manifest_sha256']}；读到记录 {report['records']} 条（{'、'.join(Path(p).name for p in report['files'].values())}）\n")
    for p in report["problems"]:
        w(f"  日志问题：{p}\n")
    for b in report["bad_records"][:20]:
        w(f"  不合格的记录 {b['file']}:{b['line']} {b['item']}/{b['check']}：{b['why']}\n")
    if len(report["bad_records"]) > 20:
        w(f"  ……不合格的记录共 {len(report['bad_records'])} 条\n")
    items = report["items"]
    passed = [i for i, e in items.items() if e["status"] == "pass"]
    w(f"范围 {report['scope']}：要通过的项 {sum(1 for e in items.values() if e['expected'])} 个；通过 {len(passed)} 个（含范围外的）\n")
    for iid in report["failed"]:
        f = items[iid]["fail"][0]
        w(f"  FAIL {iid:<40} {f['source']}/{f['check']}（{SCENE_TEXT.get(f['scene'], f['scene'])}）：{f['observed']}\n")
    for iid in report["missing"]:
        how = [c for c in records.COVERAGE if c.item == iid and c.strength != "weak"]
        scenes = "、".join(sorted({SCENE_TEXT[c.scene] for c in how}, key=lambda s: list(SCENE_TEXT.values()).index(s)))
        w(f"  MISS {iid:<40} 没有通过的记录（{scenes}：{how[0].source}/{how[0].check}）\n" if how else f"  MISS {iid}\n")
    for iid, d in report["derived"].items():
        w(f"  推出 {iid:<40} {d['status']}" + (f"（还没通过的：{', '.join(d['missing'])}…）" if d["missing"] else "") + "\n")
    if report["weak_only"]:
        w(f"  只有弱检查的项（要另用反汇编复核或人工声明）：{', '.join(report['weak_only'])}\n")
    w(f"  不能用运行记录确认的项：{', '.join(report['not_checkable'])}\n")
    code = report["exit_code"]
    w(f"结论：{['范围内的项全部通过', '有项不通过', '范围内有项没有记录', '日志本身有问题'][code]}（退出码 {code}）\n")


def coverage_text(markdown=False):
    lines = []
    by_item = records.coverage_by_item()
    if markdown:
        lines.append("| 项 | 来源 | 检查 | 场合 | 强度 | 检查的内容 |")
        lines.append("| --- | --- | --- | --- | --- | --- |")
    for item in sorted(by_item):
        for c in by_item[item]:
            if markdown:
                lines.append(f"| `{item}` | {c.source} | `{c.check}` | {SCENE_TEXT[c.scene]} | {c.strength} | {c.how} |")
            else:
                lines.append(f"{item:<42} {c.source:<13} {c.check:<30} {c.scene:<8} {c.strength:<7} {c.how}")
    for item, why in records.NOT_CHECKABLE.items():
        lines.append(f"| `{item}` | — | — | — | — | 不能用运行记录确认：{why} |" if markdown else f"{item:<42} 不能用运行记录确认：{why}")
    for item, prefixes in records.DERIVED.items():
        text = f"由 {prefixes.split()[0]}… 等项推出：它们全部通过才算通过"
        lines.append(f"| `{item}` | 检查工具 | — | — | — | {text} |" if markdown else f"{item:<42} {text}")
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------- 离线预演

def write_run(folder, run_id, sha1, label, manifest_hash, values, checks, mutate=None):
    """按覆盖表写一份模拟的候选运行日志：checks 里的每个检查一条记录（mutate(dict) 可以改记录）。"""
    folder.mkdir(parents=True, exist_ok=True)
    texts = {source: [] for source in records.SOURCES}
    texts["DDCore"] += [
        f"[12:00:00.000] [INFO] DDCore 1.0.0 启动，运行标识 {run_id}，主线程 100，游戏根目录 D:\\rig",
        f"[12:00:00.001] [WARN] ==================== 候选版本 {label}，仅限测试目录 ====================",
        f"[12:00:00.002] [WARN] 候选版本：exe SHA1 {sha1}，没有静态依据的项写结构化核对记录（{records.TAG}）",
        f"[12:00:00.300] [INFO] Darkest.exe {label}，SHA1 {sha1}，svn_revision=00",
    ]
    for source in ("test_events", "probe_layout"):
        texts[source].append(f"[12:00:01.000] [INFO] 日志开始，DDCore 1.0.0，运行标识 {run_id}，插件 D:\\rig\\mods\\x\\{source}.dll")
    for i, c in enumerate(checks):
        data = {"v": 1, "run": run_id, "exe_sha1": sha1, "manifest_sha256": manifest_hash, "mode": "candidate", "label": label if c.source == "DDCore" else "",
                "source": c.source, "scene": c.scene, "item": c.item, "value": values.get(c.item), "check": c.check, "observed": "模拟", "verdict": "pass"}
        if mutate:
            data = mutate(dict(data))
            if data is None:
                continue
        texts[data.get("source", c.source) if data.get("source") in texts else c.source].append(
            f"[12:00:{2 + i // 1000:02d}.{i % 1000:03d}] [INFO] {records.TAG} " + json.dumps(data, ensure_ascii=False))
    for source, lines in texts.items():
        (folder / records.SOURCES[source]).write_text("\n".join(lines) + "\n", encoding="utf-8")


def self_check(out_dir=None):
    """离线预演（不需要游戏）：返回问题列表，空表示通过。"""
    problems = []
    m, values, manifest_hash = load_manifest()
    # 1. 覆盖表本身：每个 NONE 项都有着落（覆盖表、不能确认、推出），覆盖表的项都在清单里，检查名在写记录的源文件里
    none_items = {iid for iid, item in m.items.items() if item.check == "NONE"}
    placed = {c.item for c in records.COVERAGE} | set(records.NOT_CHECKABLE) | set(records.DERIVED)
    if none_items - placed:
        problems.append(f"覆盖表漏了这些 NONE 项：{sorted(none_items - placed)}")
    unknown = sorted({c.item for c in records.COVERAGE} - set(m.items))
    if unknown:
        problems.append(f"覆盖表里有清单没有的项：{unknown}")
    sources = {s: "".join((PROJECT / f).read_text(encoding="utf-8") for f in EMITTERS[s]) for s in records.SOURCES}
    for c in records.COVERAGE:
        if f'"{c.check}"' not in sources[c.source]:
            problems.append(f"{c.source} 的源文件里找不到检查名 \"{c.check}\"（{c.item}）")
    # 清单哈希和 confirm.py 的同一个算法
    try:
        from ddupdate import confirm  # noqa: PLC0415
        if confirm.manifest_sha256(manifest_mod.SIGS_FILE, manifest_mod.LAYOUT_FILE) != manifest_hash:
            problems.append("records.manifest_sha256 和 confirm.manifest_sha256 不一致")
    except ImportError:
        pass
    # 2. 模拟日志的各种情形
    temp = Path(out_dir) if out_dir else Path(tempfile.mkdtemp(prefix="candidate_check_"))
    if temp.exists() and out_dir:
        shutil.rmtree(temp)
    sha1, run_id, label = "9db2d73b89aa034e2055df65a139403e18df641f", "20261125-120000-4242", "steam"
    checks = [c for c in records.COVERAGE if c not in records.RUNTIME_EXTRA]
    menu = [c for c in checks if c.scene == "menu"]
    no_battle = [c for c in checks if c.scene != "battle"]

    def case(name, scope, want_code, checks_=checks, mutate=None, expect=None, **kw):
        folder = temp / name
        write_run(folder, kw.get("run_id", run_id), sha1, label, kw.get("manifest", manifest_hash), values, checks_, mutate)
        if kw.get("no_banner"):
            core = folder / "DDCore.log"
            core.write_text("\n".join(ln for ln in core.read_text(encoding="utf-8").splitlines() if "候选版本" not in ln) + "\n", encoding="utf-8")
        if kw.get("broken"):
            with (folder / "probe_layout.log").open("a", encoding="utf-8") as f:
                f.write(f"[12:59:00.000] [INFO] {records.TAG} {{坏的 JSON\n")
        code, report = evaluate(folder, scope)
        with (folder / "report.txt").open("w", encoding="utf-8") as f:
            print_report(report, f)
        if code != want_code:
            problems.append(f"预演 {name}：退出码 {code}，预期 {want_code}（{report['problems'][:2]} {report['bad_records'][:2]} "
                            f"{report['failed'][:3]} {report['missing'][:3]}）")
        if expect and not expect(report):
            problems.append(f"预演 {name}：报告的内容不对")
        return report

    full = case("all_pass", "full", 0, expect=lambda r: r["derived"]["NativePayloadFields"]["status"] == "pass" and
                "ProtoAppShutdown" in r["weak_only"] and not r["failed"])
    if any(e["status"] != "pass" for i, e in full["items"].items() if e["expected"]):
        problems.append("预演 all_pass：有要通过的项没通过")
    case("menu_only_scope_menu", "menu", 0, menu)
    case("menu_only_scope_full", "full", 2, menu, expect=lambda r: "EffectApplyResultSize" in r["missing"] and "ProtoActorDamage" in r["missing"])
    case("no_battle_scope_dungeon", "dungeon", 0, no_battle)
    case("no_battle_scope_full", "full", 2, no_battle, expect=lambda r: "ProtoApplyHit" in r["missing"] and "EffectApplyResultSize" not in r["missing"])

    def fail_one(d):
        if d["item"] == "ProtoListenerAdd":
            d["verdict"] = "fail"
        return d
    case("one_fail", "menu", 1, menu, fail_one, expect=lambda r: r["failed"] == ["ProtoListenerAdd"])

    # 同一项另有一条不通过的记录：这一项不通过
    folder = temp / "pass_and_fail"
    write_run(folder, run_id, sha1, label, manifest_hash, values, menu)
    with (folder / "DDCore.log").open("a", encoding="utf-8") as f:
        bad = {"v": 1, "run": run_id, "exe_sha1": sha1, "manifest_sha256": manifest_hash, "mode": "candidate", "label": label, "source": "DDCore",
               "scene": "town", "item": "ProtoStdFuncDoCall", "value": values["ProtoStdFuncDoCall"], "check": "do_call_query_args",
               "observed": "模拟", "verdict": "fail"}
        f.write(f"[12:30:00.000] [INFO] {records.TAG} {json.dumps(bad, ensure_ascii=False)}\n")
    code, report = evaluate(folder, "menu")
    if code != 1 or report["failed"] != ["ProtoStdFuncDoCall"]:
        problems.append(f"预演 pass_and_fail：退出码 {code}、不通过 {report['failed']}，预期 1、ProtoStdFuncDoCall")
    case("wrong_run_id", "menu", 3, menu, lambda d: {**d, "run": "20200101-000000-1"} if d["item"] == "EntryHero" or d["source"] == "probe_layout" else d)
    case("wrong_manifest", "menu", 3, menu, manifest="0" * 64)
    case("wrong_value", "menu", 3, menu, lambda d: {**d, "value": 3} if d["item"] == "ProtoListenerAdd" else d)
    case("wrong_sha1", "menu", 3, menu, lambda d: {**d, "exe_sha1": "1" * 40} if d["source"] == "test_events" or d["item"] == "UgcPath" else d)
    case("unknown_check", "menu", 3, menu, lambda d: {**d, "check": "anything"} if d["item"] == "UgcPath" else d)
    case("source_not_in_coverage", "menu", 3, menu, lambda d: {**d, "source": "DDCore"} if d["item"] == "UgcPath" else d)
    # 插件的记录抄进 DDCore.log（来源和文件对不上）
    folder = temp / "source_file_mismatch"
    write_run(folder, run_id, sha1, label, manifest_hash, values, menu)
    with (folder / "DDCore.log").open("a", encoding="utf-8") as f:
        forged = {"v": 1, "run": run_id, "exe_sha1": sha1, "manifest_sha256": manifest_hash, "mode": "candidate", "label": "", "source": "probe_layout",
                  "scene": "menu", "item": "UgcPath", "value": values["UgcPath"], "check": "installed_ugc_paths", "observed": "模拟", "verdict": "pass"}
        f.write(f"[12:30:00.000] [INFO] {records.TAG} {json.dumps(forged, ensure_ascii=False)}\n")
    if evaluate(folder, "menu")[0] != 3:
        problems.append("预演 source_file_mismatch：插件的记录写在 DDCore.log 里没有被拒绝")
    case("mode_known", "menu", 3, menu, lambda d: {**d, "mode": "known"} if d["item"] == "ProtoQueryListenerAdd" else d)
    case("not_candidate", "menu", 3, menu, no_banner=True)
    case("broken_json", "menu", 3, menu, broken=True)
    # 记录藏在一行的中间（不是 DDCore、插件按格式写的）：拒绝
    folder = temp / "record_mid_line"
    write_run(folder, run_id, sha1, label, manifest_hash, values, menu)
    with (folder / "test_events.log").open("a", encoding="utf-8") as f:
        f.write(f"[12:31:00.000] [INFO] 收到 event topic=x 字段: name='{records.TAG} {{\"v\":1}}'\n")
    if evaluate(folder, "menu")[0] != 3:
        problems.append("预演 record_mid_line：一行中间的记录没有被当作问题")
    case("missing_one", "menu", 2, menu, lambda d: None if d["item"] == "ProtoQueryListenerAdd" else d,
         expect=lambda r: r["missing"] == ["ProtoQueryListenerAdd"])
    # 弱检查：只有弱检查的项不算要通过的，也不会让退出码变成 0 以外
    weak = [c for c in checks if c.strength == "weak"]
    case("weak_only", "menu", 2, weak, expect=lambda r: "ProtoCreateAppSystems" in r["weak_only"])
    # 推出的项：Ev* 里缺一项时 NativePayloadFields 是 missing
    case("derived_missing", "full", 2, checks, lambda d: None if d["item"] == "EvHeroDeath_hero_id" else d,
         expect=lambda r: r["derived"]["NativePayloadFields"]["status"] == "missing" and r["derived"]["QueryPayloadFields"]["status"] == "pass")
    # 记录的顺序打乱、重复：结论不变
    shuffled = list(checks) + random.Random(7).sample(checks, 20)
    random.Random(11).shuffle(shuffled)
    case("shuffled_duplicates", "full", 0, shuffled)
    if not out_dir:
        shutil.rmtree(temp, ignore_errors=True)
    return problems


def main(argv=None):
    parser = argparse.ArgumentParser(prog="candidate_check.py", description="候选运行的结构化核对记录检查")
    parser.add_argument("folder", nargs="?", help="日志目录（rig.py save-log 的副本）")
    parser.add_argument("--scope", choices=SCOPES, default="full", help="这次运行到过的场合，默认 full")
    parser.add_argument("--tree", help="源码副本：按副本里的清单算哈希和值")
    parser.add_argument("--exe", help="要确认的 exe 的 SHA1（给了就要求日志是它跑出来的）")
    parser.add_argument("--allow-weak", action="store_true", help="弱检查的通过也算")
    parser.add_argument("--json", help="把报告写成 JSON")
    parser.add_argument("--coverage", action="store_true", help="打印覆盖表")
    parser.add_argument("--markdown", action="store_true", help="覆盖表用 Markdown 表格")
    parser.add_argument("--self-check", action="store_true", help="离线预演")
    parser.add_argument("--out", help="--self-check 的模拟日志放在这里（默认临时目录，跑完删掉）")
    args = parser.parse_args(argv)
    if args.coverage:
        sys.stdout.write(coverage_text(args.markdown))
        return 0
    if args.self_check:
        problems = self_check(args.out)
        print("离线预演：" + ("通过" if not problems else "不通过"))
        for p in problems:
            print(f"  {p}")
        return 0 if not problems else 1
    if not args.folder:
        parser.error("要给日志目录")
    if not (Path(args.folder) / "DDCore.log").is_file():
        print(f"{args.folder} 里没有 DDCore.log")
        return 3
    code, report = evaluate(args.folder, args.scope, args.tree, args.exe, args.allow_weak)
    print_report(report)
    if args.json:
        Path(args.json).write_text(json.dumps(report, ensure_ascii=False, indent=1), encoding="utf-8")
    return code


if __name__ == "__main__":
    sys.exit(main())
