"""dd_update.py selftest（U1d）：一条命令跑完 U1 的自测，全部通过时退出码 0，否则 1。在 guest 上运行：

    python -B DD.ModLoader/tools/dd_update.py selftest [--only blind,mutants,mcheck,roundtrip,gate,compare] [--samples 名字,...]

  blind      跨版本盲定位（repair.blind_both）：Steam 版基线 → 离线版、离线版基线 → Steam 版，不用现有特征码，错误定位必须为 0
  mutants    变异样本（mutants.py）：生成到 build/u1d/mut/（只读 Steam 版，不运行生成的 exe），每个样本断言
               verify：失效项（名字, 类别）的集合和退出码都等于样本表里写的
               repair：逐项状态（ok / repaired / manual）和退出码都等于样本表里写的（没写的项必须是 ok 或 unverified）
             再查两条「不能给错结论」的不变式：
               修复项的新位置、新值等于样本的真值；verify 判通过、repair 判 ok 的项，现有的位置和值也要等于真值（漏报也算错）；
               U1 修复 FC（审核 B 备注 12）：repair 报需要人工的项，verify 也不能把错值判通过
               repair 预演 verify 里剩下的失效项都要是报了需要人工的项（组级失效看引起它的成员；重叠的另一项需要人工时不算）
             U1 修复 FC：样本表另写组级结论（groups），这些组里其余成员都要是 group 类失效；吸收了审核 B 的三个阻断形状
             （getter5、inst_swap_amt_dur、result_ptr8）
  mcheck     清单变异冒烟（mcheck.py）：Steam 版基线 + 离线版 exe + 故意改坏的清单副本
  confirm    （U1 修复 FF，审核 C 的阻断 1、应修 3）确认机制的单元检查，见 step_confirm
  roundtrip  往返：源码复制到 build/u1d/roundtrip/tree，对一个变异样本 repair --apply --tree --label，写候选记录、再 verify
             通过；用修复后的清单在副本里编译 DDCore（只编译不运行），编进去的清单哈希要等于工具算的；accept 往返：不带
             --confirm 时拒绝、副本不变；--confirm-template 生成的清单要列出全部 NONE 项和同组升级的项、每一项都有能用的核实
             方式；U1 修复 FF：夹具的候选运行记录、关联函数里的反汇编复核、DD_ATTEST 的人工声明填对以后能接受，20 多种空洞、
             对不上的确认（审核 B 的应修 2、审核 C 的阻断 1 的形状）都被拒绝；交互确认没有输入、输入不是 yes 时拒绝；答 yes 以后
             候选记录原地换成 DD_KNOWN_BUILD，基线、确认记录（确认人、交互、两个清单哈希、逐行改动、人工声明）按预期写；audit
             对得上时 0、证据或清单改过时 1；仓库里的清单和基线不变
  gate       （U1 修复 FB）规则自检：cpp_compare 的分类规则（self_check）；LOADER 的 GLOBAL 指向 .text 时失效（审核 A 备注 2）、
             HOOK 偷取不到 5 字节时清单检查和 verify 都报（备注 4）；GLOBAL_ANY 的命中函数换成别的模板族、候选数和基线不同时
             判误绑定（S6）；accept 的拦截（B2、B1）：enum.exe（离线依据失效）、
             inst44.exe（结构插入）带不带 --allow-optional 都拒绝，hook_entry.exe（只有运行时也会发现的失效）不带
             --allow-optional 拒绝、带了以后还要 --confirm；审核 A 的 B1 原始反例：清单副本里换回 U1 修复 FA 收紧之前的
             宽松依据（InstSubHash 是 "8B 42 ?? 89 41 44" 这一类），inst44.exe 上 verify 必须报无法确认（退出码 2，原来判 OK），
             repair 对这四项只能报需要人工或修对，accept 拒绝，verify 另报模式结尾没有锚（U1 修复 FC）。
             U1 修复 FC（审核 B）另加：未知 exe 自己的基线不能当参照（verify 报 nobaseline、repair 拒绝、baseline 命令不写进
             tools/baseline，应修 1）；模式结尾没有锚时清单检查报错（阻断 3）；InstDuration 改成和 InstAmount 同一个偏移时
             verify 报重叠、accept 拒绝（阻断 2）；基线没有虚表快照时槽里是叶函数的依据无法确认（阻断 1）；HOOK 的命中不在
             异常目录里时判失效（备注 11）。U1 修复 FD：组规则把组里的必需项拖下时（Listener 组只有可选的
             QueryListenerEntrySize 不成立），verify 退出码 2、accept 拒绝（gate_fd；U1 修复 FE 拆组以后改成：Query 表项的大小
             改错只停 QueryListenerEntry 组、退出码 1，Event 表项组里改错一项时同组的必需项被拖下、退出码 2）
  compare    C++/Python 对照（cpp_compare.py）：Steam、离线、build/u1a、u1b、u1d 的样本，退出码 0 才算过；U1 修复 FD 起逐组比较
             组级结论，并核对 C++ 的停用开关覆盖了不成立的组里全部成员的依赖表。需要已构建的 dd_layout_compare（xmake build
             dd_layout_compare），没有时这一步失败，不当作通过

输出在 build/u1d/selftest/：summary.txt（就是屏幕上的汇总）、summary.json、每一步的详细输出。全部跑完约半小时
（repair 每个样本 1–2 分钟，对照测试每个 exe 约 20 秒）。
"""
import argparse
import hashlib
import json
import re
import shutil
import subprocess
import sys
import time
import traceback
from pathlib import Path

from . import baseline as baseline_mod
from . import confirm as confirm_mod
from . import cpp_compare
from . import layoutfix as layoutfix_mod
from . import manifest as manifest_mod
from . import mcheck
from . import mutants as mutants_mod
from . import repair as repair_mod
from . import sigs as sigs_mod
from . import verify as verify_mod
from .image import Image
from .manifest import PROJECT

OUT_DIR = PROJECT / "build" / "u1d" / "selftest"
STEPS = ("blind", "mutants", "mcheck", "confirm", "roundtrip", "gate", "compare")
ROUNDTRIP_SAMPLE = "struct_shift"
TREE_PARTS = ("common", "core", "examples", "loader", "lua", "sdk", "spikes", "templates", "tests", "tools", "xmake",
              "xmake.lua", ".gitattributes")


class Step:
    def __init__(self, name):
        self.name = name
        self.ok = True
        self.lines = []
        self.data = {}
        self.seconds = 0.0

    def fail(self, text):
        self.ok = False
        self.lines.append(f"不通过：{text}")

    def log(self, text):
        self.lines.append(text)
        print(f"  {text}", flush=True)


# ---- 1. 盲定位 ----

def step_blind(step, out_dir, args):
    results = repair_mod.blind_both(workers=args.workers)
    text = "".join(repair_mod.render_blind(r) for r in results)
    (out_dir / "blind.txt").write_text(text, encoding="utf-8")
    for r in results:
        t, f = r["total"], r["functions"]
        manual = [sid for sid, row in r["rows"].items() if row["verdict"] == "manual"]
        step.log(f"{Path(r['baseline']).stem} 基线 → {Path(r['exe']).parent.parent.name}：特征码 正确 {t['correct']}、需要人工 "
                 f"{t['manual']}、错误 {t['wrong']}；函数级 正确 {f['correct']}、错误 {f['wrong']}、需要人工 {f['manual']}"
                 + (f"；需要人工的项 {manual}" if manual else ""))
        step.data[Path(r["baseline"]).stem] = {"total": t, "functions": f, "manual": manual, "exit_code": r["exit_code"]}
        if t["wrong"] or f["wrong"] or r["exit_code"]:
            step.fail(f"{Path(r['baseline']).stem} 基线方向有错误定位")


# ---- 2. 变异样本 ----

def _status_class(status):
    return "repaired" if status.startswith("repaired") else status


def check_sample(step, sample, manifest, baselines, base_res, out_dir, args):
    rec = {"category": sample.category, "simulates": sample.simulates, "unreal": sample.unreal, "notes": sample.notes,
           "problems": []}
    problems = rec["problems"]
    foreign = sigs_mod.foreign_patches()
    report = verify_mod.verify_exe(sample.path, manifest, baselines, verify_mod.SECTIONS, foreign)
    failures = {(f["name"], f["severity"]) for f in report["failures"]}
    got_groups = {gid: g["triggers"] for gid, g in report.get("groups", {}).items() if g["status"] == "fail"}
    rec["verify"] = {"exit": report["exit_code"], "failures": sorted(failures), "groups": got_groups,
                     "positions_disagree": sorted(k for k, r in report.get("positions", {}).items() if r["status"] == "disagree")}
    want = sample.verify
    if report["exit_code"] != want["exit"]:
        problems.append(f"verify 退出码 {report['exit_code']}，预期 {want['exit']}")
    # U1 修复 FC（审核 B 的阻断 2）：样本表写明哪些组不成立、因为哪些成员（groups），这些组里其余的成员按组的定义
    # （layout.inc 的 DD_GROUP）都是 group 类失效
    want_groups = want.get("groups", {})
    if got_groups != want_groups:
        problems.append(f"组级结论和预期不同：实际 {got_groups}，预期 {want_groups}")
    want_failures = set(want["failures"])
    named = {n for n, _sev in want_failures}
    for gid in want_groups:
        for member in manifest.groups[gid].members:
            if member not in named:
                want_failures.add((member, "group"))
                named.add(member)
    if failures != want_failures:
        extra, missing = sorted(failures - want_failures), sorted(want_failures - failures)
        problems.append(f"verify 的失效项和预期不同：多出 {extra}，缺少 {missing}")
    # U1 修复 FF（审核 C 的阻断 2）：verify 看不到的变化（result_tail_flag），accept 的确认清单里要有这一项
    if sample.confirm:
        _b, _r, confirm_set = repair_mod.accept_gate(report, manifest)
        lacking = [i for i in sample.confirm if i not in confirm_set]
        rec["confirm"] = {"want": list(sample.confirm), "lacking": lacking}
        if lacking:
            problems.append(f"accept 的确认清单里没有 {lacking}（verify 看不到这些变化，只能靠确认挡住）")

    result, _ = repair_mod.repair_exe(sample.path, out=str(out_dir / "repair" / sample.name), workers=args.workers)
    statuses = {sid: r["status"] for sid, r in result["sigs"].items()}
    statuses.update({iid: r["status"] for iid, r in result["layout"].items()})
    rec["repair"] = {"exit": result["exit_code"], "after_exit": result["after"]["exit_code"] if result.get("after") else None,
                     "status": {k: v for k, v in sorted(statuses.items()) if v not in ("ok", "unverified")}}
    if result["exit_code"] != sample.repair["exit"]:
        problems.append(f"repair 退出码 {result['exit_code']}，预期 {sample.repair['exit']}")
    expect = sample.repair["status"]
    for name, status in statuses.items():
        cls = _status_class(status)
        wanted = expect.get(name)
        if wanted is None and cls not in ("ok", "unverified"):
            problems.append(f"repair：{name} 是 {status}，样本表里没写（预期 ok）")
        elif wanted is not None and cls != wanted:
            problems.append(f"repair：{name} 是 {status}，预期 {wanted}")
    # U1 修复 FC：需要人工的原因（样本表的 reasons：项 -> 原因里要有的话）。repair 有两层（layoutfix 的佐证规则、预演 verify），
    # 只看最后的状态时一层坏了另一层会补上，这里核对是哪一层给出的结论
    for name, text in sample.repair.get("reasons", {}).items():
        got = result["layout"].get(name, {}).get("reasons", [])
        if not any(text in r for r in got):
            problems.append(f"repair：{name} 的原因里没有「{text}」（实际 {[r[:80] for r in got]}）")

    # 不变式 1：不能修错、不能漏报
    truth = sample.truth
    wrong = []
    sig_fail = {name for name, sev in failures if name in manifest.sigs}
    for sid, r in result["sigs"].items():
        want_loc = truth["sigs"].get(sid, {"hit": base_res[sid].hit, "resolved": base_res[sid].resolved})
        kind = manifest.sigs[sid].kind
        if r["status"].startswith("repaired"):
            got = r["new"]
            if got["resolved"] != want_loc["resolved"] or (kind in ("HOOK", "CODE") and got["hit"] != want_loc["hit"]):
                wrong.append(f"特征码 {sid} 修到 {got['hit']:#x}/{got['resolved']:#x}，真值 {want_loc['hit']:#x}/{want_loc['resolved']:#x}")
        elif r["status"] == "ok" and sid not in sig_fail:
            now = report["sigs"][sid]
            if now["resolved"] != want_loc["resolved"] or (kind in ("HOOK", "CODE") and now["hit"] != want_loc["hit"]):
                wrong.append(f"特征码 {sid} verify 判通过，解析到 {now['hit']:#x}/{now['resolved']:#x}，真值 "
                             f"{want_loc['hit']:#x}/{want_loc['resolved']:#x}")
    failing = {name for name, _sev in failures}
    for iid, r in result["layout"].items():
        item = manifest.items[iid]
        want_value = truth["layout"].get(iid, item.value if item.type != "TABLE" else list(item.names or item.values or []))
        if r["status"] in ("manual", "unverified"):
            # U1 修复 FC（审核 B 备注 12）：repair 报需要人工的项，verify 也不能把错值判通过（漏报）。verify 判通过 = 不在失效
            # 列表里（含 group）、布局一节的结论是 ok；NONE 项（unverified）本来就列进人工核实，不算
            if iid in failing or report.get("layout", {}).get(iid, {}).get("status") != "ok":
                continue
            current = list(item.names or item.values or []) if item.type == "TABLE" else item.value
            if want_value == mutants_mod.ABSENT or current != want_value:
                wrong.append(f"{iid} verify 判通过（repair 报 {r['status']}），值 {current}，真值 {want_value}")
            continue
        if want_value == mutants_mod.ABSENT:
            wrong.append(f"{iid} 在新版本里已经不存在，却判 {r['status']}")
            continue
        if isinstance(want_value, list):
            current = list(item.names or item.values or [])
            if current != want_value:
                wrong.append(f"{iid} 判 {r['status']}，表的内容和真值不同")
            continue
        final = r["new"] if r["new"] is not None else item.value
        if final != want_value:
            wrong.append(f"{iid} 判 {r['status']}，值 {final:#x}，真值 {want_value:#x}")
    rec["wrong"] = wrong
    problems += [f"给错结论：{w}" for w in wrong]

    # 不变式 2：预演 verify 剩下的失效项都要报了需要人工。组级的失效（group）看引起它的成员：组里不成立的成员要报了需要人工
    manual = {k for k, v in statuses.items() if v == "manual"}
    after = result.get("after") or {}
    # 重叠的另一项需要人工（值是旧的）时，修过的那一项的重叠算在需要人工的那一项上（repair.reconcile 的规则）
    excused = {n for o in after.get("overlaps", []) if set(o["items"]) & manual for n in o["items"]}
    leftover = sorted({f["name"] for f in after.get("failures", [])
                       if f["severity"] != "group" and not (f["severity"] == "overlap" and f["name"] in excused)} - manual)
    for gid, g in (after.get("groups") or {}).items():
        if g["status"] == "fail" and not set(g["triggers"]) <= manual:
            leftover.append(f"组 {gid} 的 {sorted(set(g['triggers']) - manual)}")
    if leftover:
        problems.append(f"repair 的预演 verify 还有失效项，但没报需要人工：{leftover}")
    return rec


def step_mutants(step, out_dir, args):
    selected = [s for s in mutants_mod.SAMPLES if not args.samples or s.name in args.samples]
    samples = mutants_mod.generate(selected, log=step.log)
    manifest = manifest_mod.load()
    baselines = [baseline_mod.load(p) for p in baseline_mod.default_files()]
    base = Image(mutants_mod.STEAM)
    base_res = sigs_mod.resolve_all(base, manifest, "steam", [])
    categories = {}
    for sample in samples:
        started = time.time()
        try:
            rec = check_sample(step, sample, manifest, baselines, base_res, out_dir, args)
        except Exception as e:  # noqa: BLE001 - 一个样本出错不影响其他样本，记为不通过
            rec = {"category": sample.category, "problems": [f"出错：{type(e).__name__}: {e}"],
                   "traceback": traceback.format_exc()}
        rec["seconds"] = round(time.time() - started, 1)
        step.data[sample.name] = rec
        categories.setdefault(sample.category, []).append(sample.name)
        v, r = rec.get("verify", {}), rec.get("repair", {})
        step.log(f"{sample.name:<18} [{sample.category}] verify 退出码 {v.get('exit')}（失效 {len(v.get('failures', []))} 项）；"
                 f"repair 退出码 {r.get('exit')}，非 ok 的项 {r.get('status')}；{rec['seconds']} 秒"
                 + ("；通过" if not rec["problems"] else ""))
        for p in rec["problems"]:
            step.fail(f"{sample.name}：{p}")
    required = ("结构偏移整体变化", "特征码被破坏", "多处命中", "静默误绑定", "函数搬迁", "枚举表变化", "hook 入口不安全",
                "虚表槽位变化", "依据误绑定", "字段换序", "对象插入字段")
    missing = [c for c in required if c not in categories]
    step.data["_categories"] = categories
    if missing and not args.samples:
        step.fail(f"缺少这些类别的样本：{missing}")


# ---- 3. 清单变异冒烟 ----

def step_mcheck(step, out_dir, args):
    ok, summary = mcheck.run(out_dir / "mcheck", log=step.log)
    step.data = {k: v for k, v in summary.items() if k != "rows"}
    if not ok:
        step.fail("；".join(summary["problems"]))


# ---- 4. 往返 ----

def _hash_files(paths):
    out = {}
    for p in paths:
        p = Path(p)
        out[str(p)] = hashlib.sha256(p.read_bytes()).hexdigest() if p.is_file() else None
    return out


def _repo_files():
    return [manifest_mod.SIGS_FILE, manifest_mod.LAYOUT_FILE] + list(baseline_mod.default_files()) + \
        sorted((baseline_mod.BASELINE_DIR / repair_mod.CONFIRM_DIR).glob("*.json"))


def copy_tree(dest):
    shutil.rmtree(dest, ignore_errors=True)
    dest.mkdir(parents=True)
    ignore = shutil.ignore_patterns("__pycache__", "*.pyc", "build", ".xmake")
    for part in TREE_PARTS:
        src = PROJECT / part
        if src.is_dir():
            shutil.copytree(src, dest / part, ignore=ignore)
        elif src.is_file():
            shutil.copy2(src, dest / part)


def _candidate_check():
    """tools/candidate_check.py（FE 写的检查工具，模拟日志的 write_run 给确认机制的夹具用）。"""
    sys.path.insert(0, str(PROJECT / "tools"))
    import candidate_check  # noqa: PLC0415
    return candidate_check


def write_candidate_run(folder, manifest, manifest_hash, sha1, label, items=None, mutate=None, run_id="20261125-120000-4242"):
    """确认机制的测试夹具（不是游戏跑出来的）：照覆盖表给 items（默认全部）里每个检查写一条通过的 LAYOUT-RECORD，格式同 DDCore、
    插件写的（candidate_check.write_run）。mutate(dict) 可以改记录（返回 None 去掉）。"""
    cc = _candidate_check()
    from . import records as records_mod  # noqa: PLC0415
    checks = [c for c in records_mod.COVERAGE if c not in records_mod.RUNTIME_EXTRA and (items is None or c.item in items)]
    values = {iid: it.value for iid, it in manifest.items.items()}
    shutil.rmtree(folder, ignore_errors=True)
    cc.write_run(Path(folder), run_id, sha1, label, manifest_hash, values, checks, mutate)
    return Path(folder)


def find_insn(image, manifest, report, iid, want_ok=True, ctx=None):
    """在这一项关联到的函数里找一条按 confirm.check_insn 带着它的值的指令（want_ok=False 时找一条内存操作数位移等于值、但
    check_insn 不认的指令，给 SIZE 项的反例用）。返回 (rva, 指令文本, 函数入口) 或 None。"""
    ctx = ctx or confirm_mod._context(report, manifest, image, None, None)
    item = manifest.items[iid]
    for entry in sorted(ctx["funcs"](iid)):
        _ranges, insns, frame = ctx["dis"].function(entry)
        for rva in sorted(insns):
            ins = insns[rva]
            ok = confirm_mod.check_insn(item, ins, frame) is None
            if want_ok and ok:
                return rva, f"{ins.mnemonic} {ins.op_str}", entry
            if not want_ok and not ok and ins.mnemonic != "lea" and any(
                    op.type == confirm_mod.X86_OP_MEM and op.mem.disp == item.value
                    and op.mem.base not in (0, confirm_mod.X86_REG_RSP, confirm_mod.X86_REG_RIP, confirm_mod.X86_REG_RBP)
                    for op in ins.operands):
                return rva, f"{ins.mnemonic} {ins.op_str}", entry
    return None


def fill_confirm(data, manifest, report, image, logs, sha1, label, manifest_hash):
    """按模板填一份能通过的确认清单（测试用）：覆盖表里有强检查的项写进一份 batch（夹具的候选运行目录，items ["*"]），只能反汇编
    复核的项在关联的函数里找一条带着值的指令，清单允许人工声明的项写理由。返回 (清单, 夹具目录, 各方式的项数)。"""
    filled = json.loads(json.dumps(data))
    run_dir = write_candidate_run(logs / "candidate_run", manifest, manifest_hash, sha1, label)
    filled["batches"] = [{"method": "run", "evidence": str(run_dir), "items": ["*"]}]
    dump_lines, counts = [], {"run": 0, "disasm": 0, "attest": 0, "none": []}
    ctx = confirm_mod._context(report, manifest, image, None, None)
    for iid, entry in filled["items"].items():
        if "verified_value" in entry:
            v = entry["value"]
            entry["verified_value"] = f"{v:#x}" if isinstance(v, int) else v
        if "run" in entry["can"]:
            counts["run"] += 1
            continue
        if "disasm" in entry["can"]:
            hit = find_insn(image, manifest, report, iid, ctx=ctx)
            if hit:
                rva, text, func = hit
                dump_lines.append(f"{rva:X}  {text}    ; 函数 {func:X}（{iid}）")
                entry.update(method="disasm", evidence=str(logs / "disasm.txt"), insns=[f"{rva:X}"])
                counts["disasm"] += 1
                continue
        if "attest" in entry["can"]:
            entry.update(method="attest", reason=f"selftest 夹具：模拟确认人核实过 {iid}（{entry['can']['attest'][:20]}…）")
            counts["attest"] += 1
            continue
        counts["none"].append(iid)
    (logs / "disasm.txt").write_text("\n".join(dump_lines) + "\n", encoding="utf-8")
    return filled, run_dir, counts


def confirm_negatives(filled, manifest, report, image, logs, sha1, label, manifest_hash):
    """几种空洞、对不上的确认清单（审核 B 的应修 2、审核 C 的阻断 1 的形状）：(说明, 清单, 问题里要有的话)。"""
    out = []

    def variant(fn):
        d = json.loads(json.dumps(filled))
        fn(d)
        return d

    def batch_dir(path):
        return lambda d: d["batches"][0].update(evidence=str(path))

    def hollow(d):
        d["batches"] = []
        for e in d["items"].values():
            e.update(method="x", evidence=".", insns=[], reason="")
    out.append(("每项 method=x、evidence=.（审核 B 应修 2 的空洞确认）", variant(hollow), "method 只能是"))
    out.append(("run 的证据是一个文件、不是候选运行的日志目录", variant(batch_dir(logs / "candidate_run" / "DDCore.log")), "不是目录"))
    # 审核 C 阻断 1：未知版本自检的 DDCore.log，主题和能力只出现在「停用」「不能核对」「照常」的行里，没有候选横幅、没有记录
    hollow_dir = logs / "hollow_selfcheck"
    hollow_dir.mkdir(parents=True, exist_ok=True)
    stamp = "[21:00:00.000] [INFO] "
    (hollow_dir / "DDCore.log").write_text(
        f"{stamp}DDCore 1.0.0 启动，运行标识 20261125-210000-1，主线程 1，游戏根目录 D:\\rig\n"
        f"{stamp}Darkest.exe 未知版本，SHA1 {sha1}，svn_revision=00\n"
        f"[21:00:00.001] [WARN] 布局核对：未知版本，停用 persist、combat.buff_add、game.actor\n"
        f"[21:00:00.002] [WARN] 主题 query.CurioInteractionBuffQuery 停用\n"
        f"[21:00:00.003] [WARN] 只读能力 game.actor_info 照常，依赖的布局项不能核对\n", encoding="utf-8")
    out.append(("未知版本自检的日志，关键词只在停用、不能核对、照常的行里（审核 C 阻断 1）", variant(batch_dir(hollow_dir)), "候选版本的横幅"))
    wrong_hash = write_candidate_run(logs / "wrong_hash", manifest, "0" * 64, sha1, label)
    out.append(("记录的清单哈希不是当前清单的", variant(batch_dir(wrong_hash)), "清单哈希"))
    other = write_candidate_run(logs / "other_exe", manifest, manifest_hash, "1" * 40, label)
    out.append(("记录是别的 exe 跑出来的", variant(batch_dir(other)), "不是要确认的"))
    # 审核 C：插件日志的运行标识要和同目录 DDCore.log 的一致（旧运行的 test_events.log 混进来）
    mixed = write_candidate_run(logs / "mixed", manifest, manifest_hash, sha1, label)
    old = write_candidate_run(logs / "mixed_old", manifest, manifest_hash, sha1, label, run_id="20261115-100000-1")
    shutil.copy(old / "test_events.log", mixed / "test_events.log")
    out.append(("旧运行的 test_events.log 混进这次的目录", variant(batch_dir(mixed)), "运行标识"))
    midline = write_candidate_run(logs / "midline", manifest, manifest_hash, sha1, label)
    with (midline / "test_events.log").open("a", encoding="utf-8") as f:
        f.write('[12:59:00.000] [INFO] 收到 event topic=x 字段: name=\'LAYOUT-RECORD {"v":1}\'\n')
    out.append(("记录藏在一行日志的中间", variant(batch_dir(midline)), "不在一行日志的开头"))
    one = write_candidate_run(logs / "only_ugcpath", manifest, manifest_hash, sha1, label, items={"UgcPath"})
    out.append(("batch 夹带：目录里只有 UgcPath 的记录，items [\"*\"]", variant(batch_dir(one)), "自己的记录"))
    wrong_value = write_candidate_run(logs / "wrong_value", manifest, manifest_hash, sha1, label,
                                      mutate=lambda d: {**d, "value": (d["value"] or 0) + 8} if d["item"] == "UgcPath" else d)
    out.append(("一条记录的值和当前清单不同（整个目录不算）", variant(batch_dir(wrong_value)), "和当前清单的"))
    failed = write_candidate_run(logs / "one_fail", manifest, manifest_hash, sha1, label,
                                 mutate=lambda d: {**d, "verdict": "fail", "observed": "夹具：不通过"} if d["item"] == "UgcPath" else d)
    out.append(("一项有不通过的记录", variant(batch_dir(failed)), "不通过的记录"))
    extra = write_candidate_run(logs / "runtime_extra_fail", manifest, manifest_hash, sha1, label)
    with (extra / "DDCore.log").open("a", encoding="utf-8") as f:
        rec = {"v": 1, "run": "20261125-120000-4242", "exe_sha1": sha1, "manifest_sha256": manifest_hash, "mode": "candidate",
               "label": label, "source": "DDCore", "scene": "town", "item": "StdFunctionSize",
               "value": manifest.items["StdFunctionSize"].value, "check": "function_slack_untouched", "observed": "夹具：余量被写",
               "verdict": "fail"}
        f.write(f"[12:58:00.000] [INFO] LAYOUT-RECORD {json.dumps(rec, ensure_ascii=False)}\n")
    out.append(("候选运行里 RUNTIME 项的余量检查不通过", variant(batch_dir(extra)), "这个版本不能接受"))
    weak = [i for i, e in filled["items"].items() if e.get("method") == "attest" and i.startswith("Proto")]
    if weak:
        def weak_run(d):
            d["items"][weak[0]].update(method="run", evidence=str(write_candidate_run(logs / "weak", manifest, manifest_hash, sha1, label)),
                                       reason="")
        out.append((f"{weak[0]} 只有弱检查，写成 run", variant(weak_run), "弱检查"))
        copied = manifest.items[weak[0]].attest

        def attest_copy(d):
            d["items"][weak[0]]["reason"] = copied
        out.append(("人工声明的理由照抄清单的说明", variant(attest_copy), "照抄"))

    def attest_not_allowed(d):
        d["items"]["UgcPath"].update(method="attest", reason="selftest：没有 DD_ATTEST 的项写人工声明")
        d["batches"] = []
    out.append(("清单没有允许人工声明的项写 attest", variant(attest_not_allowed), "不能人工声明"))
    disasm_items = [i for i, e in filled["items"].items() if e.get("method") == "disasm"]
    if disasm_items:
        iid = disasm_items[0]
        rva = int(filled["items"][iid]["insns"][0], 16)
        dump = logs / "disasm_mid.txt"
        dump.write_text(f"{rva + 1:X}  指令中间\n", encoding="utf-8")

        def mid(d):
            d["items"][iid].update(evidence=str(dump), insns=[f"{rva + 1:X}"])
        out.append((f"{iid} 的反汇编复核指向指令中间", variant(mid), "不是一条指令的开头"))
        far = _unrelated_insn(image, manifest, report, iid)
        if far:
            dump2 = logs / "disasm_far.txt"
            dump2.write_text(f"{far[0]:X}  {far[1]}  ; 无关的函数 {far[2]:X}\n", encoding="utf-8")

            def unrelated(d):
                d["items"][iid].update(evidence=str(dump2), insns=[f"{far[0]:X}"])
            out.append((f"{iid} 的反汇编复核引用无关函数里位移相同的指令（审核 C 阻断 1）", variant(unrelated), "不在清单把"))
    grouped = [i for i in disasm_items if "verified_value" in filled["items"][i]]
    if grouped:
        def no_verified(d):
            d["items"][grouped[0]]["verified_value"] = ""
        out.append((f"同组升级的 {grouped[0]} 没写核实到的值", variant(no_verified), "verified_value"))
    proto = next((i for i in sorted(filled["items"]) if i.startswith("Proto") and filled["items"][i].get("method") != "attest"), None)
    if proto:
        dump3 = logs / "disasm_proto.txt"
        dump3.write_text("1000  函数入口\n", encoding="utf-8")

        def proto_disasm(d):
            d["items"][proto].update(method="disasm", evidence=str(dump3), insns=["1000"])
            d["batches"] = []
        out.append((f"原型项 {proto} 用反汇编复核", variant(proto_disasm), "原型项不能用反汇编复核"))
    ev_item = next((i for i in sorted(filled["items"]) if i.startswith("Ev") and i.endswith("_id")), None)
    if ev_item:
        def ev_disasm(d):
            d["items"][ev_item].update(method="disasm", evidence=str(dump3), insns=["1000"])
            d["batches"] = []
        out.append((f"没有关联函数的 {ev_item} 用反汇编复核", variant(ev_disasm), "没有把这一项关联到任何函数"))

    def digest(d):
        d["manifest_sha256"] = "0" * 64
    out.append(("清单在生成模板之后改过", variant(digest), "清单在生成模板之后改过"))

    def old_format(d):
        d["format"] = 2
    out.append(("FC 的旧格式", variant(old_format), "格式"))
    return out


def _unrelated_insn(image, manifest, report, iid):
    """一条和这一项无关、但按 check_insn 带着它的值的指令（审核 C 的「引用无关的指令」）：从 .text 中段找，跳过关联的函数。"""
    ctx = confirm_mod._context(report, manifest, image, None, None)
    item = manifest.items[iid]
    funcs = set(ctx["funcs"](iid))
    starts = [s for s in sorted(image.func_primary.values()) if image.is_function_start(s)]
    for f in starts[len(starts) // 2: len(starts) // 2 + 4000]:
        if f in funcs:
            continue
        _ranges, insns, frame = ctx["dis"].function(f)
        for rva in sorted(insns):
            if confirm_mod.check_insn(item, insns[rva], frame) is None:
                return rva, f"{insns[rva].mnemonic} {insns[rva].op_str}", f
    return None


def _ddcore_hash(tree):
    """副本里构建 DDCore 时编进去的清单哈希：core/xmake.lua 的 on_load 写的 manifest_hash_input.bin 的 sha256。"""
    files = sorted((tree / "build").rglob("manifest_hash_input.bin"), key=lambda p: p.stat().st_mtime)
    return hashlib.sha256(files[-1].read_bytes()).hexdigest() if files else None


def step_roundtrip(step, out_dir, args):
    import io
    name = args.roundtrip_sample
    sample = next(s for s in mutants_mod.SAMPLES if s.name == name)
    exe = mutants_mod.OUT_DIR / f"{name}.exe"
    if not exe.is_file():
        mutants_mod.generate([sample], log=step.log)
    before = _hash_files(_repo_files())
    work = out_dir / "roundtrip"
    shutil.rmtree(work, ignore_errors=True)
    tree = work / "tree"
    copy_tree(tree)
    step.log(f"源码复制到 {tree}（{', '.join(TREE_PARTS)}）")
    label = f"u1d_{name}"
    sha1 = Image(str(exe)).sha1
    tree_sigs = tree / "core" / "src" / "game" / "signatures.inc"
    tree_layout = tree / "core" / "src" / "game" / "layout.inc"
    cand_line = f'DD_CANDIDATE_BUILD("{sha1}", "{label}")'
    known_line = f'DD_KNOWN_BUILD("{sha1}", "{label}")'

    # repair --apply --tree --label：补丁和候选记录（U1 修复 FF），再 verify
    result, report = repair_mod.repair_exe(str(exe), tree=str(tree), apply=True, out=str(work / "repair"), workers=args.workers,
                                           label=label)
    diff_sig = result["patch"].get("signatures", "")
    diff_layout = result["patch"].get("layout") or ""
    sig_text = tree_sigs.read_text(encoding="utf-8")
    cand_ok = sig_text.count(cand_line) == 1 and known_line not in sig_text and report.get("candidate") == label and not report["known"]
    step.log(f"repair --apply --tree --label {label}：退出码 {result['exit_code']}，补丁 signatures.inc {diff_sig.count(chr(10) + '+')} 行、"
             f"layout.inc {diff_layout.count(chr(10) + '+')} 行；候选记录 {'已写' if cand_ok else '没写对'}；apply 后 verify 退出码 "
             f"{report['exit_code']}（{'候选版本 ' + str(report.get('candidate')) if report.get('candidate') else '不是候选版本'}）")
    step.data["repair"] = {"exit": result["exit_code"], "verify_after_apply": report["exit_code"], "candidate": report.get("candidate"),
                           "failures_after_apply": report["failures"]}
    if report["exit_code"] != 0:
        step.fail(f"apply 之后 verify 退出码 {report['exit_code']}：{report['failures']}")
    if not diff_sig and not diff_layout:
        step.fail("补丁是空的，往返没有测到东西")
    if not cand_ok:
        step.fail("--apply 应当写一行候选记录 DD_CANDIDATE_BUILD，verify 报候选版本、仍按未知版本校验")
    cand_lineno = next(i for i, ln in enumerate(sig_text.splitlines(), 1) if ln.strip() == cand_line) if cand_ok else None

    # 用修复后的清单编译 DDCore（只编译）；编进去的清单哈希要等于工具算的（候选运行的记录里写的就是它）
    env_sh = (PROJECT / "tools" / "env.sh").as_posix()
    tree_posix = tree.as_posix()
    cmd = (f"source '{env_sh}' >/dev/null 2>&1; cd '{tree_posix}' && xmake f -P . -p windows -a x64 -m releasedbg -y && "
           f"xmake build -P . DDCore")
    started = time.time()
    proc = subprocess.run(["bash", "-lc", cmd], capture_output=True, text=True, encoding="utf-8", errors="replace")
    (work / "build_ddcore.txt").write_text(proc.stdout + proc.stderr, encoding="utf-8")
    dll = tree / "build" / "windows" / "x64" / "releasedbg" / "DDCore.dll"
    built = dll.is_file() and dll.stat().st_mtime >= started - 1
    tool_hash = confirm_mod.manifest_sha256(tree_sigs, tree_layout)
    built_hash = _ddcore_hash(tree)
    step.log(f"副本里 xmake build DDCore：退出码 {proc.returncode}，{round(time.time() - started)} 秒，"
             f"{dll.name} {'已生成' if built else '没有生成'}；编进去的清单哈希 {str(built_hash)[:12]}…，工具算的 {tool_hash[:12]}…"
             f"（输出在 {work / 'build_ddcore.txt'}）")
    step.data["build"] = {"exit": proc.returncode, "dll": str(dll), "built": built, "hash_built": built_hash, "hash_tool": tool_hash}
    if proc.returncode != 0 or not built:
        step.fail("副本里编译 DDCore 失败")
    if built_hash != tool_hash:
        step.fail("DDCore 编进去的清单哈希和 confirm.manifest_sha256 算的不同（候选运行的记录会对不上）")

    def accept(stdin_text=None, **extra):
        ns = argparse.Namespace(exe=str(exe), label=None, replace=False, allow_optional=False, tree=str(tree), baseline=None,
                                out=None, sigs=None, layout=None, confirm=None, confirm_template=None, yes=stdin_text is None)
        for k, v in extra.items():
            setattr(ns, k, v)
        buf = io.StringIO()
        saved = sys.stdin
        sys.stdin = io.StringIO(stdin_text or "")
        try:
            return repair_mod.cmd_accept(ns, buf), buf.getvalue()
        finally:
            sys.stdin = saved

    def unchanged():
        text = tree_sigs.read_text(encoding="utf-8")
        return cand_line in text and known_line not in text and not (tree / "tools" / "baseline" / f"{label}.json").exists()

    code0, text0 = accept()
    (work / "accept_noconfirm.txt").write_text(text0, encoding="utf-8")
    refused = code0 != 0 and unchanged()
    step.log(f"accept 不带 --confirm：退出码 {code0}，{'拒绝、副本没变' if refused else '没有按预期拒绝'}")
    if not refused:
        step.fail("accept 不带 --confirm 时应当拒绝、不改副本")
    template = work / "confirm_template.json"
    code_t, text_t = accept(confirm_template=str(template))
    (work / "accept_template.txt").write_text(text_t, encoding="utf-8")
    data = json.loads(template.read_text(encoding="utf-8")) if template.is_file() else {"items": {}, "manifest_sha256": None}
    tree_manifest = manifest_mod.load(str(tree_sigs), str(tree_layout))
    nones = sorted(i for i, it in tree_manifest.items.items() if it.check == "NONE")
    missing_none = [i for i in nones if i not in data["items"]]
    grouped = sorted(i for i, e in data["items"].items() if "group" in e.get("kinds", []))
    stuck = sorted(i for i, e in data["items"].items() if "注意" in e.get("can", {}))
    # struct_shift apply 之后和基线比：Instance 组、GroupEntry 组的值变了，BuffGroupAdd 的特征码重新生成过；别的组不该触发。
    # U1 修复 FC：Instance 组里只有位置型依据的 RUNTIME 项（DD_POSITIONAL）也要确认（审核 B 的阻断 2、应修 5）
    want_grouped = {"InstStat", "InstScalarSize", "InstFlagSize", "GameTextCap", "BuffEntryGuid", "BuffGuidSize",
                    "ProtoBuffGroupAdd"} | {i for i in tree_manifest.positional if i.startswith("Inst")}
    step.log(f"确认清单模板：{len(data['items'])} 项（NONE {len(nones)} 个，缺 {len(missing_none)}；带同组原因的 {len(grouped)} 个："
             f"{', '.join(grouped[:10])}{' …' if len(grouped) > 10 else ''}；没有能用的核实方式的 {len(stuck)} 个）；模板的清单哈希 "
             f"{'等于' if data['manifest_sha256'] == tool_hash else '不等于'}编进 DDCore 的")
    step.data["confirm_template"] = {"items": len(data["items"]), "missing_none": missing_none, "grouped": grouped, "stuck": stuck}
    if code_t != 0 or missing_none or want_grouped != set(grouped) or stuck or data["manifest_sha256"] != tool_hash:
        step.fail(f"确认清单模板不对：退出码 {code_t}，缺 NONE 项 {missing_none[:5]}，同组升级的项缺 "
                  f"{sorted(want_grouped - set(grouped))}、多出 {sorted(set(grouped) - want_grouped)}，没有核实方式的 {stuck[:5]}")
    # 确认清单（U1 修复 FF，审核 C 的阻断 1）：夹具的候选运行记录（照覆盖表，每个检查一条），只能反汇编复核的项在关联函数里找指令，
    # 清单允许人工声明的项写理由。先查各种空洞、对不上的确认都被拒绝（直接调 confirm.check，副本不变），再填对、接受
    logs = work / "fixture_logs"
    image = Image(str(exe))
    gate_report = verify_mod.verify_exe(str(exe), tree_manifest, [baseline_mod.load(p) for p in sorted((tree / "tools" / "baseline").glob("*.json"))],
                                        verify_mod.SECTIONS, sigs_mod.foreign_patches())
    _b, _r, confirm_set = repair_mod.accept_gate(gate_report, tree_manifest)
    filled_data, run_dir, counts = fill_confirm(data, tree_manifest, gate_report, image, logs, sha1, label, tool_hash)
    step.log(f"填确认清单：运行记录 {counts['run']} 项（一份 batch，夹具 {run_dir.name}）、反汇编复核 {counts['disasm']} 项、"
             f"人工声明 {counts['attest']} 项；没法填的 {counts['none']}")
    if counts["none"]:
        step.fail(f"这些项没法填：{counts['none']}")
    neg_results = []
    for what, bad, expect in confirm_negatives(filled_data, tree_manifest, gate_report, image, logs, sha1, label, tool_hash):
        path = work / f"confirm_bad_{len(neg_results)}.json"
        path.write_text(json.dumps(bad, ensure_ascii=False, indent=1), encoding="utf-8")
        rec, problems, _summary = confirm_mod.check(path, gate_report, tree_manifest, image, confirm_set, tree_sigs, tree_layout)
        good = rec is None and any(expect in p for p in problems)
        neg_results.append((what, good))
        (work / f"confirm_bad_{len(neg_results) - 1}.txt").write_text("\n".join(problems), encoding="utf-8")
        step.log(f"确认清单（{what}）：{'按预期拒绝' if good else '没有按预期拒绝（问题里要有「' + expect + '」）：' + str(problems[:2])}")
        if not good:
            step.fail(f"确认清单（{what}）应当被拒绝")
    step.data["confirm_negatives"] = neg_results
    if not unchanged():
        step.fail("核对确认清单不应改副本")
    filled = work / "confirm.json"
    filled.write_text(json.dumps(filled_data, ensure_ascii=False, indent=1), encoding="utf-8")
    # 交互确认（U1 修复 FF）：没有输入、输入不是 yes 都不接受
    code_e, text_e = accept(stdin_text="", confirm=str(filled))
    code_n, text_n = accept(stdin_text="no\n", confirm=str(filled))
    ok_prompt = code_e != 0 and "没有读到输入" in text_e and code_n != 0 and "不是 yes" in text_n and unchanged()
    step.log(f"accept 交互确认：没有输入时退出码 {code_e}、输入 no 时 {code_n}，{'都拒绝、副本没变' if ok_prompt else '不符合预期'}")
    if not ok_prompt:
        step.fail("accept 没有读到 yes 时应当拒绝、不改副本")
    code, text_a = accept(stdin_text="yes\n", confirm=str(filled))
    (work / "accept.txt").write_text(text0 + "\n----\n" + text_t + "\n----\n" + text_e + "\n----\n" + text_n + "\n----\n" + text_a,
                                     encoding="utf-8")
    text = tree_sigs.read_text(encoding="utf-8")
    lines = text.splitlines()
    in_place = cand_lineno is not None and lines[cand_lineno - 1].strip() == known_line and cand_line not in text
    new_baseline = tree / "tools" / "baseline" / f"{label}.json"
    ok_baseline = new_baseline.is_file() and baseline_mod.load(new_baseline)["exe"]["sha1"] == sha1
    record = tree / "tools" / "baseline" / repair_mod.CONFIRM_DIR / f"{label}.json"
    rec_data = json.loads(record.read_text(encoding="utf-8")) if record.is_file() else {}
    after_hash = confirm_mod.manifest_sha256(tree_sigs, tree_layout)
    conf = rec_data.get("confirmation", {})
    ok_record = rec_data.get("sha1") == sha1 and bool(conf.get("by")) and conf.get("interactive") is True \
        and conf.get("stdin_is_terminal") is False and rec_data.get("manifest_sha256_confirmed") == tool_hash \
        and rec_data.get("manifest_sha256") == after_hash and after_hash != tool_hash and rec_data.get("candidate_converted") is True \
        and len(rec_data.get("items", {})) == len(data["items"]) and len(rec_data.get("attested", {})) == counts["attest"] \
        and all(e.get("evidence") or e.get("method") == "attest" for e in rec_data.get("items", {}).values())
    step.log(f"accept（输入 yes）：退出码 {code}；候选记录{'原地换成' if in_place else '没有换成'} DD_KNOWN_BUILD（第 {cand_lineno} 行），基线 "
             f"{new_baseline.name} {'已生成' if ok_baseline else '没有生成'}；确认记录{'齐全' if ok_record else '缺字段或不对'}（确认人 "
             f"{conf.get('by')}，交互 {conf.get('interactive')}，终端 {conf.get('stdin_is_terminal')}，人工声明 {len(rec_data.get('attested', {}))} 项，"
             f"清单哈希 确认时 {str(rec_data.get('manifest_sha256_confirmed'))[:12]}… → 接受后 {str(rec_data.get('manifest_sha256'))[:12]}…）")
    if code != 0 or not in_place or not ok_baseline or not ok_record:
        step.fail("accept 往返没有按预期更新（候选记录原地转换、基线、确认记录的确认人、交互、两个清单哈希、人工声明）")
    # 事后复查（audit）：对得上；证据改过、清单在 accept 之后改过时对不上
    audit_ok = confirm_mod.audit(record, tree_sigs, tree_layout, io.StringIO()) == 0
    victim = run_dir / "probe_layout.log"
    saved = victim.read_bytes()
    victim.write_bytes(saved + b"\n")
    audit_tamper = confirm_mod.audit(record, tree_sigs, tree_layout, io.StringIO())
    victim.write_bytes(saved)
    raw = tree_sigs.read_bytes()
    tree_sigs.write_bytes(raw + "// selftest：accept 之后又改了一行\n".encode("utf-8"))
    audit_later = confirm_mod.audit(record, tree_sigs, tree_layout, io.StringIO())
    tree_sigs.write_bytes(raw)
    buf = io.StringIO()
    audit_again = confirm_mod.audit(record, tree_sigs, tree_layout, buf)
    (work / "audit.txt").write_text(buf.getvalue(), encoding="utf-8")
    step.log(f"audit：对得上时退出码 {0 if audit_ok else 1}；证据文件改过时 {audit_tamper}；清单在 accept 之后改过时 {audit_later}；"
             f"复原后 {audit_again}")
    if not audit_ok or audit_tamper != 1 or audit_later != 1 or audit_again != 0:
        step.fail("audit 应当在对得上时退出码 0、证据或清单改过时 1")
    tree_manifest = manifest_mod.load(str(tree_sigs), str(tree_layout))
    tree_baselines = [baseline_mod.load(p) for p in sorted((tree / "tools" / "baseline").glob("*.json"))]
    again = verify_mod.verify_exe(str(exe), tree_manifest, tree_baselines, verify_mod.SECTIONS, sigs_mod.foreign_patches())
    step.log(f"再 verify：{again['known'] or '未知版本'}，退出码 {again['exit_code']}，候选记录 {tree_manifest.candidate_builds or '没有了'}")
    step.data["accept"] = {"exit": code, "in_place": in_place, "baseline": ok_baseline, "record": ok_record,
                           "verify_known": again["known"], "verify_exit": again["exit_code"]}
    if again["known"] != label or again["exit_code"] != 0 or tree_manifest.candidate_builds:
        step.fail("accept 之后应当是已知版本、verify 退出码 0、没有候选记录")
    after = _hash_files(_repo_files())
    changed = [p for p in set(before) | set(after) if before.get(p) != after.get(p)]
    step.log("仓库里的清单和基线" + ("没有变化" if not changed else f"变了：{changed}"))
    if changed:
        step.fail(f"仓库里的文件被改了：{changed}")


# ---- 4b. 确认机制（U1 修复 FF，审核 C 的阻断 1 和应修 3） ----

def step_confirm(step, out_dir, args):
    """确认机制的单元级检查，在 Steam 版和仓库的清单上跑（不写仓库）：
    1. 反汇编复核：关联函数里带着值的指令通过；指令中间、无关函数里位移相同的指令、没有表项的地方（审核 C 的 0x1000/1001/1002）、
       原型项、没有关联函数的项、SIZE 项的 [基址+大小] 内存访问都不通过；
    2. result_tail_flag（审核 C 的阻断 2）：EffectApplyResultSize 关联的函数里，没有一条指令能给出 0x20 这个大小；
    3. 运行记录：正确的夹具通过；审核 C 的空洞形状（未知版本自检日志、旧运行混进来、别的 exe、清单哈希不对、只有弱检查）不通过；
       guest 上有 u1fd-unknown-noshield 的真实日志时，它对任何一项都不通过；有 FE 的 u1fe-candidate 时，按 FE 的清单副本正向确认
       菜单层面的 18 项；
    4. 人工声明只限 DD_ATTEST 的项，理由不能照抄；
    5. accept 在仓库的主清单上不能 --yes（accept 是用户的步骤）；
    6. accept 的逐行改动能还原确认时的清单（undo_edits），候选记录换成 DD_KNOWN_BUILD 时清单哈希变、还原后等于原来的。"""
    import io
    work = out_dir / "confirm"
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    manifest = manifest_mod.load()
    steam = Image(mutants_mod.STEAM)
    baselines = [baseline_mod.load(p) for p in baseline_mod.default_files()]
    foreign = sigs_mod.foreign_patches()
    report = verify_mod.verify_exe(mutants_mod.STEAM, manifest, baselines, verify_mod.SECTIONS, foreign)
    ctx = confirm_mod._context(report, manifest, steam, manifest_mod.SIGS_FILE, manifest_mod.LAYOUT_FILE)
    digest = ctx["digest"]

    def dis(iid, rvas, text=None):
        dump = work / f"disasm_{iid}.txt"
        dump.write_text(text or "".join(f"{r:X}\n" for r in rvas), encoding="utf-8")
        why, _rec = confirm_mod.check_source({"method": "disasm", "evidence": str(dump), "insns": [f"{r:X}" for r in rvas]},
                                            manifest.items[iid], ctx)
        return why

    results = []

    def expect(what, why, want):
        good = (why is None) if want is None else (why is not None and want in why)
        results.append((what, good))
        step.log(f"{what}：{'通过' if why is None else why[:150]}{'' if good else '  ← 不符合预期'}")
        if not good:
            step.fail(what)

    # 1. 反汇编复核
    hit = find_insn(steam, manifest, report, "InstAmount", ctx=ctx)
    expect("InstAmount 在复制构造里读 +0x48 的指令", dis("InstAmount", [hit[0]]) if hit else "没找到", None)
    if hit:
        expect("同一条指令的下一个字节（指令中间）", dis("InstAmount", [hit[0] + 1]), "不是一条指令的开头")
    far = _unrelated_insn(steam, manifest, report, "InstAmount")
    expect("无关函数里位移相同的指令（审核 C 阻断 1）", dis("InstAmount", [far[0]]) if far else "没找到无关的指令：不在清单把", "不在清单把")
    for rva in (0x1000, 0x1001, 0x1002):
        expect(f"{rva:X}（审核 C：没有表项的地方原来恒为指令开头）", dis("InstAmount", [rva]), "不在清单把")
    expect("原型项 ProtoListenerAdd 用反汇编复核", dis("ProtoListenerAdd", [0x1000]), "原型项不能用反汇编复核")
    expect("没有关联函数的 EvHeroDeath_hero_id", dis("EvHeroDeath_hero_id", [0x1000]), "没有把这一项关联到任何函数")
    mem = find_insn(steam, manifest, report, "GameTextCap", want_ok=False, ctx=ctx)
    if mem:
        expect(f"SIZE 项 GameTextCap 引用 [基址+0x40] 的内存访问（{mem[1]}）", dis("GameTextCap", [mem[0]]), "没有 GameTextCap 的值")
    rva_ok = find_insn(steam, manifest, report, "EffectListBuffIds", ctx=ctx)
    expect("DD_FUNC 关联的 ParseEffectFile 里带着 EffectListBuffIds 的立即数", dis("EffectListBuffIds", [rva_ok[0]]) if rva_ok else "没找到", None)
    # 2. result_tail_flag
    tail = mutants_mod.OUT_DIR / "result_tail_flag.exe"
    if not tail.is_file():
        mutants_mod.generate([s for s in mutants_mod.SAMPLES if s.name == "result_tail_flag"], log=step.log)
    timg = Image(str(tail))
    trep = verify_mod.verify_exe(str(tail), manifest, baselines, verify_mod.SECTIONS, foreign)
    tctx = confirm_mod._context(trep, manifest, timg, manifest_mod.SIGS_FILE, manifest_mod.LAYOUT_FILE)
    _b, _r, tconfirm = repair_mod.accept_gate(trep, manifest)
    funcs = tctx["funcs"]("EffectApplyResultSize")
    passing = []
    total = 0
    for entry in sorted(funcs):
        _rg, insns, frame = tctx["dis"].function(entry)
        for rva in sorted(insns):
            total += 1
            if confirm_mod.check_insn(manifest.items["EffectApplyResultSize"], insns[rva], frame) is None:
                passing.append(f"{rva:X} {insns[rva].mnemonic} {insns[rva].op_str}")
    ok_tail = "EffectApplyResultSize" in tconfirm and trep["exit_code"] == 0 and not passing and bool(funcs)
    step.log(f"result_tail_flag：verify 退出码 {trep['exit_code']}，EffectApplyResultSize {'在' if 'EffectApplyResultSize' in tconfirm else '不在'}"
             f"确认清单里；关联的函数 {len(funcs)} 个（{', '.join(f'{f:X}' for f in sorted(funcs))}）、指令 {total} 条，能给出 0x20 的 "
             f"{len(passing)} 条{(': ' + '; '.join(passing[:3])) if passing else ''}")
    results.append(("result_tail_flag", ok_tail))
    if not ok_tail:
        step.fail("result_tail_flag：EffectApplyResultSize 要在确认清单里，关联函数里的指令不能给出 0x20")
    # 3. 运行记录
    runs = confirm_mod.RunEvidence(manifest, steam, digest)
    good_dir = write_candidate_run(work / "run_good", manifest, digest, steam.sha1, "steam")

    def run(iid, folder):
        why, _rec = confirm_mod.check_run([str(folder)], manifest.items[iid], runs)
        return why
    expect("夹具的候选运行：UgcPath", run("UgcPath", good_dir), None)
    expect("夹具的候选运行：推出的 NativePayloadFields", run("NativePayloadFields", good_dir), None)
    expect("夹具的候选运行：只有弱检查的 ProtoCreateAppSystems", run("ProtoCreateAppSystems", good_dir), "弱检查")
    expect("夹具的候选运行：不能用运行记录确认的 BuiltinStatus", run("BuiltinStatus", good_dir), "不能用运行记录确认")
    only = write_candidate_run(work / "run_only_ugc", manifest, digest, steam.sha1, "steam", items={"UgcPath"})
    expect("只有 UgcPath 记录的目录确认 UgcObjectId（batch 夹带）", run("UgcObjectId", only), "自己的记录")
    hollow = work / "run_hollow"
    hollow.mkdir()
    (hollow / "DDCore.log").write_text(
        "[21:00:00.000] [INFO] DDCore 1.0.0 启动，运行标识 20261125-210000-1，主线程 1，游戏根目录 D:\\rig\n"
        f"[21:00:00.001] [INFO] Darkest.exe 未知版本，SHA1 {steam.sha1}，svn_revision=00\n"
        "[21:00:00.002] [WARN] 布局核对：未知版本，停用 game.mods、persist\n"
        "[21:00:00.003] [WARN] 只读能力 game.mods 照常，依赖的布局项 UgcPath 不能核对\n", encoding="utf-8")
    expect("未知版本自检的日志确认 UgcPath（审核 C 阻断 1：关键词只在停用、照常的行里）", run("UgcPath", hollow), "候选版本的横幅")
    mixed = write_candidate_run(work / "run_mixed", manifest, digest, steam.sha1, "steam")
    old = write_candidate_run(work / "run_mixed_old", manifest, digest, steam.sha1, "steam", run_id="20261115-100000-1")
    shutil.copy(old / "probe_layout.log", mixed / "probe_layout.log")
    expect("旧运行的 probe_layout.log 混进这次的目录（审核 C：运行标识不比）", run("UgcPath", mixed), "运行标识")
    real = PROJECT / "build" / "rig_logs" / "u1fd-unknown-noshield"
    if (real / "DDCore.log").is_file():
        nonone = [iid for iid, it in manifest.items.items() if it.check == "NONE" and run(iid, real) is None]
        step.log(f"审核 C 的真实未知版本日志 {real.name}：确认了 {len(nonone)} 个 NONE 项{(' ' + str(nonone[:5])) if nonone else ''}")
        results.append(("u1fd-unknown-noshield", not nonone))
        if nonone:
            step.fail("未知版本自检的真实日志不能确认任何一项")
    fe_logs = PROJECT / "build" / "rig_logs" / "u1fe-candidate"
    fe_manifest = PROJECT / "build" / "u1ff" / "fe_manifest"
    if (fe_logs / "DDCore.log").is_file() and (fe_manifest / "layout.inc").is_file():
        fm = manifest_mod.load(str(fe_manifest / "signatures.inc"), str(fe_manifest / "layout.inc"))
        fdigest = confirm_mod.manifest_sha256(fe_manifest / "signatures.inc", fe_manifest / "layout.inc")
        fruns = confirm_mod.RunEvidence(fm, steam, fdigest)
        okfe = sorted(iid for iid, it in fm.items.items() if it.check == "NONE"
                      and confirm_mod.check_run([str(fe_logs)], it, fruns)[0] is None)
        menu = {"ProtoListenerAdd", "ProtoQueryListenerAdd", "ProtoStdFuncDoCall", "ProtoStorageReadFile", "ProtoUpdateStateInternal",
                "RttiTypeDescriptorName", "RttiObjectLocatorSize", "RttiClassHierarchySize", "RttiBaseClassDescriptorSize",
                "StdVectorFirst", "StdVectorLast", "UgcIdNameCap", "UgcIdSource", "UgcIdSourceCap", "UgcObjectId", "UgcPath",
                "UgcPathCap", "UserServicesInstalled"}
        now = sorted(iid for iid, it in manifest.items.items() if it.check == "NONE" and run(iid, fe_logs) is None)
        step.log(f"FE 的候选运行 {fe_logs.name}：按 FE 的清单（{fdigest[:12]}…）正向确认 {len(okfe)} 项"
                 f"{'，正是菜单层面的 18 项' if set(okfe) == menu else '：' + str(okfe)}；按现在的清单（哈希不同）确认 {len(now)} 项")
        results.append(("u1fe-candidate", set(okfe) == menu and not now))
        if set(okfe) != menu or now:
            step.fail("FE 的候选运行应当按 FE 的清单确认菜单层面的 18 项，按别的清单一项也不确认")
    # 4. 人工声明
    item = manifest.items["ProtoCreateAppSystems"]
    expect("人工声明 ProtoCreateAppSystems（DD_ATTEST）", confirm_mod.check_source(
        {"method": "attest", "reason": "selftest：看过加载器 detour 只转发 rcx"}, item, ctx)[0], None)
    expect("人工声明照抄清单的理由", confirm_mod.check_source({"method": "attest", "reason": item.attest}, item, ctx)[0], "照抄")
    expect("人工声明没有 DD_ATTEST 的 UgcPath", confirm_mod.check_source(
        {"method": "attest", "reason": "selftest：没有标的项"}, manifest.items["UgcPath"], ctx)[0], "不能人工声明")
    # 5. 主清单不能 --yes
    before = _hash_files(_repo_files())
    ns = argparse.Namespace(exe=mutants_mod.STEAM, label=None, replace=False, allow_optional=False, tree=None, baseline=None, out=None,
                            sigs=None, layout=None, confirm=None, confirm_template=None, yes=True)
    buf = io.StringIO()
    code = repair_mod.cmd_accept(ns, buf)
    after = _hash_files(_repo_files())
    ok5 = code != 0 and "不能用 --yes" in buf.getvalue() and before == after
    step.log(f"主清单 accept --yes：退出码 {code}，{'拒绝、仓库没变' if ok5 else '不符合预期'}")
    results.append(("main --yes", ok5))
    if not ok5:
        step.fail("仓库的主清单 accept 不能 --yes")
    # 6. accept 的逐行改动
    from . import patch as patch_mod  # noqa: PLC0415
    text = manifest_mod.SIGS_FILE.read_text(encoding="utf-8")
    fake = "a" * 40
    cand = patch_mod.set_candidate_build(text, fake, "selftest")
    known, converted = patch_mod.convert_candidate_build(cand, fake, "selftest")
    edits = patch_mod.line_edits(cand, known)
    layout_text = manifest_mod.LAYOUT_FILE.read_text(encoding="utf-8")
    h_cand = confirm_mod.manifest_sha256_text(cand, layout_text)
    h_known = confirm_mod.manifest_sha256_text(known, layout_text)
    back = confirm_mod.manifest_sha256_text(patch_mod.undo_edits(known, edits), layout_text)
    ok6 = converted and h_cand != h_known and back == h_cand and len(edits) == 1 and edits[0]["before"] == [f'DD_CANDIDATE_BUILD("{fake}", "selftest")']
    step.log(f"accept 的逐行改动：候选记录换成 DD_KNOWN_BUILD {len(edits)} 处，清单哈希 {h_cand[:12]}… → {h_known[:12]}…，"
             f"还原后 {'等于' if back == h_cand else '不等于'}确认时的")
    results.append(("undo_edits", ok6))
    if not ok6:
        step.fail("accept 的逐行改动应当能还原确认时的清单")
    step.data = {"results": results}


# ---- 5. 规则自检（U1 修复 FB） ----

def _mini_tree(dest):
    """只有清单和基线的源码副本（accept 在里面改，不碰仓库）。"""
    shutil.rmtree(dest, ignore_errors=True)
    (dest / "core" / "src" / "game").mkdir(parents=True)
    shutil.copy(manifest_mod.SIGS_FILE, dest / "core" / "src" / "game" / "signatures.inc")
    shutil.copy(manifest_mod.LAYOUT_FILE, dest / "core" / "src" / "game" / "layout.inc")
    shutil.copytree(baseline_mod.BASELINE_DIR, dest / "tools" / "baseline")
    return dest


def step_gate(step, out_dir, args):
    import io
    import dataclasses
    work = out_dir / "gate"
    work.mkdir(parents=True, exist_ok=True)
    # 1. cpp_compare 的分类规则
    problems = cpp_compare.self_check()
    step.log(f"cpp_compare 分类规则自检：{'通过' if not problems else '；'.join(problems)}")
    if problems:
        step.fail("cpp_compare 的分类规则：" + "；".join(problems))
    # 2. LOADER 的 GLOBAL 指向 .text；HOOK 偷取不到 5 字节
    manifest = manifest_mod.load()
    steam = Image(mutants_mod.STEAM)
    base = manifest.sigs["StateLast"]
    loader_global = dataclasses.replace(base, id="ProbeLoaderGlobal", required="LOADER")
    res = sigs_mod.resolve(steam, loader_global)
    # StateLast 解析到 .data；把 capture 指到同一条模式里一条 rel32（jz 的位移），解析出的地址落在 .text
    text_capture = dataclasses.replace(loader_global, capture=16)
    res_text = sigs_mod.resolve(steam, text_capture)
    ok_loader = res.status == "ok" and res_text.status == "fail" and "section" in res_text.kinds
    step.log(f"LOADER 的 GLOBAL：指向 .data 时 {res.status}；指向 {res_text.section} 时 {res_text.status} {res_text.kinds}")
    if not ok_loader:
        step.fail("LOADER 的 GLOBAL 指向 .text 时应当失效（类别 section）")
    hook = manifest.sigs["UpdateStateInternal"]
    short = dataclasses.replace(hook, steal=3)
    fake = manifest_mod.Manifest(sigs={short.id: short}, sig_file=hook.file)
    lint = [x for x in manifest_mod.lint(fake, require_deps=False) if "steal" in x]
    r = sigs_mod.resolve(steam, short)
    sigs_mod.check_hook(steam, sigs_mod.engine(), short, r, [], None)
    ok_steal = bool(lint) and any("小于 5" in x for x in r.problems)
    step.log(f"HOOK 偷取 3 字节：清单检查 {lint[:1]}；verify {r.problems}")
    if not ok_steal:
        step.fail("HOOK 偷取不到 5 字节时清单检查和 verify 都要报")
    # 2b. GLOBAL_ANY 的同一性（审核 A 的 S6）：换成别的模板族的命中函数代表、改掉候选数，都要判误绑定
    steam_base = baseline_mod.load(baseline_mod.BASELINE_DIR / "steam.json")
    steam_res = sigs_mod.resolve_all(steam, manifest, "steam", [])
    cs = sigs_mod.engine()
    imports = verify_mod.Imports(steam)

    def global_any(base):
        rec = {"problems": [], "notes": []}
        verify_mod._global_any(steam, "EventTypeCount", steam_res["EventTypeCount"], [base], cs, imports, rec)
        return rec

    same = global_any(steam_base)
    alien = {"sigs": {"EventTypeCount": dict(steam_base["sigs"]["EventTypeCount"],
                                             hit_reps=steam_base["sigs"]["EventClassNames"]["hit_reps"])}}
    other_family = global_any(alien)
    fewer = {"sigs": {"EventTypeCount": dict(steam_base["sigs"]["EventTypeCount"], candidates=[0, 1])}}
    count = global_any(fewer)
    ok_s6 = not same["problems"] and any("都不像" in x for x in other_family["problems"]) \
        and any("候选数" in x for x in count["problems"])
    step.log(f"GLOBAL_ANY（EventTypeCount）：和自己的基线 {same['problems'] or '通过'}；代表换成 EventClassNames 的 "
             f"{other_family['problems'][:1]}；基线候选数改成 2 {count['problems'][:1]}")
    if not ok_s6:
        step.fail("GLOBAL_ANY 的同一性检查没有按预期判误绑定")
    # 3. accept 的拦截
    need = [s for s in mutants_mod.SAMPLES if s.name in ("enum", "inst44", "hook_entry")
            and not (mutants_mod.OUT_DIR / f"{s.name}.exe").is_file()]
    if need:
        mutants_mod.generate(need, log=step.log)

    def accept(exe, **extra):
        tree = _mini_tree(work / "tree")
        before = (tree / "core" / "src" / "game" / "signatures.inc").read_bytes()
        ns = argparse.Namespace(exe=str(exe), label="gate_probe", replace=False, allow_optional=False, tree=str(tree),
                                baseline=None, out=None, sigs=None, layout=None, confirm=None, confirm_template=None)
        for k, v in extra.items():
            setattr(ns, k, v)
        buf = io.StringIO()
        code = repair_mod.cmd_accept(ns, buf)
        after = (tree / "core" / "src" / "game" / "signatures.inc").read_bytes()
        return code, buf.getvalue(), before != after

    cases = []
    for name in ("enum", "inst44"):
        exe = mutants_mod.OUT_DIR / f"{name}.exe"
        for allow in (False, True):
            code, text, changed = accept(exe, allow_optional=allow)
            tail = text[text.rfind(" 结论："):]
            (work / f"{name}{'_allow' if allow else ''}.txt").write_text(text, encoding="utf-8")
            good = code != 0 and not changed and "一律" not in tail and "不接受" in tail \
                and "--allow-optional 接受" not in tail and "运行时发现不了" in tail
            cases.append((f"{name}{' --allow-optional' if allow else ''}", code, good, tail.splitlines()[1] if "\n" in tail else tail))
    exe = mutants_mod.OUT_DIR / "hook_entry.exe"
    code, text, changed = accept(exe)
    (work / "hook_entry.txt").write_text(text, encoding="utf-8")
    good = code != 0 and not changed and "--allow-optional" in text and "运行时自己会发现" in text
    cases.append(("hook_entry", code, good, "要 --allow-optional"))
    code, text, changed = accept(exe, allow_optional=True)
    (work / "hook_entry_allow.txt").write_text(text, encoding="utf-8")
    good = code != 0 and not changed and "--confirm" in text
    cases.append(("hook_entry --allow-optional", code, good, "还要 --confirm"))
    for label, code, good, why in cases:
        step.log(f"accept {label}：退出码 {code}，{'按预期拒绝' if good else '不符合预期'}（{why.strip()[:120]}）")
        if not good:
            step.fail(f"accept {label} 没有按预期拒绝")
    step.data = {"cases": [(c[0], c[1], c[2]) for c in cases]}
    # 4. B1 的原始反例：审核时的宽松依据（U1 修复 FA 收紧之前），位置核对没法对照时不能判通过
    loose = {"InstSubHash": "8B 42 ?? 89 41 44", "InstAmount": "8B 42 ?? 89 41 48", "InstSource": "8B 42 ?? 89 41 54",
             "InstSourceData": "8B 42 ?? 89 41 58"}
    tree = _mini_tree(work / "loose")
    layout = tree / "core" / "src" / "game" / "layout.inc"
    text = layout.read_text(encoding="utf-8")
    for iid, pattern in loose.items():
        text, n = re.subn(rf'^(DD_EVIDENCE\({iid}, BuffInstanceCopy, TARGET, 0, FUNC, 0, )"[^"]*"', rf'\1"{pattern}"', text,
                          count=1, flags=re.M)
        if n != 1:
            step.fail(f"清单副本里没找到 {iid} 的复制构造依据")
    layout.write_text(text, encoding="utf-8", newline="")
    exe = mutants_mod.OUT_DIR / "inst44.exe"
    loose_manifest = manifest_mod.load(str(tree / "core" / "src" / "game" / "signatures.inc"), str(layout))
    loose_baselines = [baseline_mod.load(p) for p in sorted((tree / "tools" / "baseline").glob("*.json"))]
    report = verify_mod.verify_exe(str(exe), loose_manifest, loose_baselines, verify_mod.SECTIONS, sigs_mod.foreign_patches())
    unconfirmed = sorted(f["name"] for f in report["failures"] if f["severity"] == "unconfirmed")
    anchors = sorted({f["name"] for f in report["failures"] if f["severity"] == "anchor"})
    ok_items = sorted(i for i in loose if report["layout"][i]["status"] == "ok")
    step.log(f"B1 原始反例（宽松依据 + inst44.exe）：verify 退出码 {report['exit_code']}，无法确认 {unconfirmed}；"
             f"依据本身成立的 {ok_items}；模式结尾没有锚（U1 修复 FC，看实际代码）{anchors}")
    step.data["b1_loose"] = {"verify_exit": report["exit_code"], "unconfirmed": unconfirmed, "evidence_ok": ok_items,
                             "anchor": anchors}
    if report["exit_code"] != 2 or not {"InstSubHash", "InstAmount"} <= set(unconfirmed):
        step.fail("宽松依据在 inst44.exe 上应当报无法确认（InstSubHash、InstAmount 的依据成立、位置没法对照），退出码 2")
    if not {"InstSubHash", "InstAmount", "InstSource", "InstSourceData"} <= set(anchors):
        step.fail("宽松依据（只带一对复制）停在一串复制的中间，verify 应当报模式结尾没有锚（审核 B 的阻断 3）")
    result, _ = repair_mod.repair_exe(str(exe), tree=str(tree), out=str(work / "loose_repair"), workers=args.workers)
    wrong = []
    for iid in loose:
        r = result["layout"][iid]
        final = r["new"] if r["new"] is not None else r["old"]
        if r["status"] != "manual" and final != r["old"] + 4:
            wrong.append(f"{iid} {r['status']} {final:#x}（真值 {r['old'] + 4:#x}）")
    step.log("B1 原始反例的 repair：" + "，".join(f"{i} {result['layout'][i]['status']}" for i in loose)
             + (f"；修错 {wrong}" if wrong else "；没有修错"))
    if wrong:
        step.fail(f"B1 原始反例 repair 修错：{wrong}")
    code, text_a, changed = accept(exe)
    (work / "loose_accept.txt").write_text(text_a, encoding="utf-8")
    good = code != 0 and not changed
    step.log(f"B1 原始反例的 accept（宽松依据的副本另算，这里用正式清单的副本）：退出码 {code}，{'拒绝' if good else '没有拒绝'}")
    if not good:
        step.fail("inst44.exe 不应被 accept")
    gate_fc(step, work, args, loose_manifest, loose_baselines, exe)


def gate_fc(step, work, args, loose_manifest, loose_baselines, inst44):
    """U1 修复 FC 的规则自检（审核 B）：应修 1 的自己基线绕过、阻断 3 的锚定检查、阻断 2 的重叠、阻断 1 的「没有虚表快照时叶函数
    槽不算对上」、备注 11 的 HOOK 入口不在异常目录、baseline 命令拒绝未知 exe。"""
    import dataclasses
    foreign = sigs_mod.foreign_patches()
    # 1. 应修 1：宽松依据 + inst44.exe + 它自己的基线（审核 B 的 accept/loose.verify_ownbl 复现）
    image = Image(str(inst44))
    own = baseline_mod.generate(image, loose_manifest, sigs_mod.resolve_all(image, loose_manifest, None, foreign), None)
    own_path = work / "own_bl" / f"{image.sha1[:12]}.json"
    baseline_mod.write(own, own_path)
    own_bl = baseline_mod.load(own_path)
    alone = verify_mod.verify_exe(str(inst44), loose_manifest, [own_bl], verify_mod.SECTIONS, foreign)
    with_others = verify_mod.verify_exe(str(inst44), loose_manifest, [own_bl] + loose_baselines, verify_mod.SECTIONS, foreign)
    sev_alone = {f["severity"] for f in alone["failures"]}
    unconf = sorted(f["name"] for f in with_others["failures"] if f["severity"] == "unconfirmed")
    try:
        repair_mod.repair_exe(str(inst44), sigs=str(work / "loose" / "core" / "src" / "game" / "signatures.inc"),
                              layout=str(work / "loose" / "core" / "src" / "game" / "layout.inc"), baselines=[str(own_path)],
                              out=str(work / "own_bl_repair"), workers=args.workers)
        repair_refused = False
    except manifest_mod.ManifestError as e:
        repair_refused = "没有可用的基线" in str(e)
    ok1 = alone["exit_code"] == 2 and "nobaseline" in sev_alone and bool(alone["baselines_rejected"]) and repair_refused \
        and {"InstSubHash", "InstAmount"} <= set(unconf)
    step.log(f"应修 1（自己的基线）：只给自己的基线时 verify 退出码 {alone['exit_code']}、{sorted(sev_alone)}、不用的基线 "
             f"{[r['file'] for r in alone['baselines_rejected']]}；repair --baseline 自己的基线 {'拒绝' if repair_refused else '没有拒绝'}；"
             f"和已知版本的基线放在一起时无法确认 {unconf}")
    if not ok1:
        step.fail("未知 exe 自己的基线应当不能当参照（verify 报 nobaseline、repair 拒绝，审核 B 的应修 1）")
    proc = subprocess.run([sys.executable, "-B", str(PROJECT / "tools" / "dd_update.py"), "baseline", str(inst44)],
                          capture_output=True, text=True, encoding="utf-8", errors="replace")
    leaked = (baseline_mod.BASELINE_DIR / f"{image.sha1[:12]}.json").exists()
    step.log(f"baseline 命令对未知 exe、不带 --out：退出码 {proc.returncode}，{'写进了 tools/baseline' if leaked else '没有写'}")
    if proc.returncode == 0 or leaked:
        step.fail("baseline 命令不能把未知 exe 的基线写进 tools/baseline")
    # 2. 阻断 3：模式结尾没有锚（FA 收紧时的 EffectApplyResultGuids）时清单检查报错
    manifest = manifest_mod.load()
    ev = next(e for e in manifest.evidence if e.item == "EffectApplyResultGuids")
    old = dataclasses.replace(ev, pattern="89 11 48 89 51 ?? 48 89 51 10 48 89 51 18")
    fake = manifest_mod.Manifest(sigs=manifest.sigs, items=manifest.items, evidence=[old], layout_file=manifest.layout_file)
    lint = [p for p in manifest_mod.lint(fake, require_deps=False) if "没有锚" in p]
    last = dataclasses.replace(ev, pattern="89 11 48 89 51 ??", at=5)
    fake2 = manifest_mod.Manifest(sigs=manifest.sigs, items=manifest.items, evidence=[last], layout_file=manifest.layout_file)
    lint2 = [p for p in manifest_mod.lint(fake2, require_deps=False) if "没有锚" in p]
    step.log(f"阻断 3（锚定）：FA 的模式 {lint[:1]}；读的是最后一条指令 {lint2[:1]}")
    if not lint or not lint2:
        step.fail("捕获字节之后没有锚的依据应当被清单检查报出来（审核 B 的阻断 3）")
    # 3. 阻断 2：InstDuration 改成和 InstAmount 同一个偏移，verify 报重叠（退出码 2），accept 一律拒绝
    steam = Image(mutants_mod.STEAM)
    swapped = manifest_mod.load()
    swapped.items["InstDuration"] = dataclasses.replace(swapped.items["InstDuration"], value=0x48)
    report = verify_mod.verify_exe(mutants_mod.STEAM, swapped, [baseline_mod.load(p) for p in baseline_mod.default_files()],
                                   verify_mod.SECTIONS, foreign)
    overlap = sorted(f["name"] for f in report["failures"] if f["severity"] == "overlap")
    blocking, _ro, _cf = repair_mod.accept_gate(report, swapped)
    ok3 = report["exit_code"] == 2 and {"InstAmount", "InstDuration"} <= set(overlap) \
        and {"InstAmount", "InstDuration"} <= {n for n, _w in blocking}
    step.log(f"阻断 2（重叠）：InstDuration = 0x48 时 verify 退出码 {report['exit_code']}，重叠 {overlap}，accept 一律拒绝 "
             f"{sorted(n for n, _w in blocking if n in overlap)}")
    if not ok3:
        step.fail("同一结构里字段重叠应当判失效、accept 拒绝（审核 B 的阻断 2）")
    # 4. 阻断 1：没有虚表快照的旧基线上，槽里是叶函数的依据（HeroId 槽 5）位置没法对照，不算对上
    vslot = mutants_mod.OUT_DIR / "vslot.exe"
    if not vslot.is_file():
        mutants_mod.generate([s for s in mutants_mod.SAMPLES if s.name == "vslot"], log=step.log)
    stale = baseline_mod.load(baseline_mod.BASELINE_DIR / "steam.json")
    stale.pop("vtables", None)
    rep4 = verify_mod.verify_exe(str(vslot), manifest, [stale], verify_mod.SECTIONS, foreign)
    unconf4 = sorted(f["name"] for f in rep4["failures"] if f["severity"] == "unconfirmed")
    ok4 = {"HeroId", "MonsterGuid", "HeroClass"} <= set(unconf4)
    step.log(f"阻断 1（旧基线没有虚表快照）：vslot.exe 上无法确认 {unconf4}")
    if not ok4:
        step.fail("基线没有虚表快照时，槽里是叶函数的依据应当是无法确认（原来按 skip 当成对上，审核 B 的阻断 1）")
    # 5. 备注 11：HOOK 的命中不在异常目录里时不算通过
    hook = manifest.sigs["UpdateStateInternal"]
    res = sigs_mod.resolve(steam, hook)
    leaf = next(rva for rva in baseline_mod.read_vtable(steam, sigs_mod.resolve(steam, manifest.sigs["HeroVtable"]).resolved)
                if steam.enclosing_function(rva) is None)
    res.hit = res.resolved = leaf
    sigs_mod.check_hook(steam, sigs_mod.engine(), dataclasses.replace(hook, steal=5), res, [], None)
    ok5 = res.status != "ok" and any("异常目录" in p for p in res.problems)
    step.log(f"备注 11（HOOK 入口不在异常目录里）：{res.status} {res.problems[-1:] if res.problems else ''}")
    if not ok5:
        step.fail("HOOK 的命中不在异常目录里时应当判失效（原来只记一笔）")
    # 6. 应修 5：RUNTIME 项只是依据模式重新生成（值没变）也触发同组升级。verify：基线里 InstRuleFloat 的依据模式和清单不同；
    # repair：InstRuleFloat 只有模式重新生成（repaired、没有新值）
    patched = baseline_mod.load(baseline_mod.BASELINE_DIR / "steam.json")
    for r in patched["evidence"]:
        if r["item"] == "InstRuleFloat":
            r["pattern"] = r["pattern"] + " 00"
    rep6 = verify_mod.verify_exe(mutants_mod.STEAM, manifest, [patched], verify_mod.SECTIONS, foreign)
    flagged6 = sorted(rep6.get("group_flags", {}))
    want6 = {"InstStat", "InstScalarSize", "InstFlagSize", "GameTextCap"} | {i for i in manifest.positional if i.startswith("Inst")}
    fixes = {iid: layoutfix_mod.ItemFix(iid, it.need, it.check, it.value) for iid, it in manifest.items.items()}
    fixes["InstRuleFloat"].status = "repaired-中"
    repair_mod.group_upgrade(manifest, fixes, {})
    upgraded = sorted(i for i, f in fixes.items() if f.status == "manual")
    ok6 = want6 <= set(flagged6) and rep6["exit_code"] == 0 and {"InstStat", "InstScalarSize", "InstSubHash"} <= set(upgraded)
    step.log(f"应修 5（依据模式重新生成）：verify 同组有变化 {len(flagged6)} 项（退出码 {rep6['exit_code']}）；repair 的同组升级 "
             f"{len(upgraded)} 项（{', '.join(upgraded[:6])} …）")
    if not ok6:
        step.fail("RUNTIME 项的依据模式重新生成、值没变时也要触发同组升级（审核 B 的应修 5）")
    gate_fd(step, foreign)
    gate_ff_widths(step, foreign)
    gate_ff_layoutfix_guard(step, work, args)


def gate_ff_widths(step, foreign):
    """U1 修复 FF（审核 C 的应修 3、备注 1）：重叠检查的两条分支和宽度登记的缺口。
    1. 字段超出大小项：EffectApplyResultGuids 修到 0x10、EffectApplyResultSize 还是 0x20（审核 C 建议的样本），要报「超出大小」，
       verify 退出码 2、accept 一律拒绝（原来去掉这条分支 selftest 抓不到，brk3）；
    2. 宽度登记的缺口：InstClearOnRule 落进 25 个 vector 的 InstAdditional 里、InstAdditionalCount 改成 26、Raid 的模式名落进内嵌的
       Battle 里、事件负载的字段落进字符串里、负载字段落在 Event 基类的时间戳上等，都要报重叠。"""
    import dataclasses
    baselines = [baseline_mod.load(p) for p in baseline_mod.default_files()]

    def overlapped(changes):
        m = manifest_mod.load()
        for iid, value in changes.items():
            m.items[iid] = dataclasses.replace(m.items[iid], value=value)
        return m, manifest_mod.overlaps(m)

    m, ov = overlapped({"EffectApplyResultGuids": 0x10})
    size_hits = [o for o in ov if set(o["items"]) == {"EffectApplyResultGuids", "EffectApplyResultSize"} and "超出大小" in o["why"]]
    report = verify_mod.verify_exe(mutants_mod.STEAM, m, baselines, verify_mod.SECTIONS, foreign)
    blocking, _ro, _cf = repair_mod.accept_gate(report, m)
    blocked = {n for n, _w in blocking}
    ok1 = bool(size_hits) and report["exit_code"] == 2 and "EffectApplyResultGuids" in blocked
    step.log(f"重叠检查（超出大小项）：EffectApplyResultGuids = 0x10 时 {size_hits[0]['why'] if size_hits else '没报'}；verify 退出码 "
             f"{report['exit_code']}，accept 一律拒绝的 {'有' if 'EffectApplyResultGuids' in blocked else '没有'} EffectApplyResultGuids")
    if not ok1:
        step.fail("字段超出结构的大小项时，重叠检查要报「超出大小」、accept 拒绝（审核 C 的应修 3）")
    base = manifest_mod.load()
    if manifest_mod.overlaps(base):
        step.fail(f"仓库的清单本身有重叠：{manifest_mod.overlaps(base)[:2]}")
    cases = [
        ("InstClearOnRule 落进 InstAdditional 的数组里", {"InstClearOnRule": 0x200}, {"InstAdditional", "InstClearOnRule"}),
        ("InstAdditionalCount 改成 26", {"InstAdditionalCount": 26}, {"InstAdditional", "InstClearOnRule"}),
        ("RaidPvpName 落进内嵌的 Battle 里", {"RaidPvpName": base.items["RaidBattle"].value + 0x100}, {"RaidBattle", "RaidPvpName"}),
        ("EvBuildingStateChanged_value 落进 name 里", {"EvBuildingStateChanged_value": 0x40},
         {"EvBuildingStateChanged_name", "EvBuildingStateChanged_value"}),
        ("EvHeroDeath_hero_id 落在 Event 基类的时间戳上", {"EvHeroDeath_hero_id": 0x08}, {"EvHeroDeath_hero_id", "EventTime"}),
        ("QyIsDisabled_disabled 落在 hero_id 上", {"QyIsDisabled_disabled": 0x0A}, {"QyIsDisabled_hero_id", "QyIsDisabled_disabled"}),
        ("SkillLevel 落进 SkillId 的字符串里", {"SkillLevel": 0x40}, {"SkillId", "SkillLevel"}),
        ("UgcIdSource 超出 UGCId 的大小", {"UgcIdSource": 0x90}, {"UgcIdSource", "UgcIdSize"}),
    ]
    for what, changes, want in cases:
        _m, ov = overlapped(changes)
        got = [o for o in ov if set(o["items"]) == want]
        step.log(f"宽度登记（{what}）：{got[0]['why'] if got else '没报'}")
        if not got:
            step.fail(f"宽度登记的缺口：{what} 时重叠检查要报 {sorted(want)}（审核 C 备注 1）")


def gate_ff_layoutfix_guard(step, work, args):
    """U1 修复 FF（审核 C 的应修 3）：layoutfix 的虚表平移守卫（由虚表槽读出来的值变了，整张虚表没有平移才当作字段变化）。在现在的
    表上它是位置核对之后的第二道，第一道（槽里的函数和基线的是不是同一个）先挡住了，所以去掉它 selftest 抓不到（审核 C 的 brk1）。
    这里把第一道换成一律对上（position.PositionCheck.check 对虚表槽起点的依据返回 agree），用 getter5 样本只测第二道：HeroId、
    MonsterGuid 不能被修成新 getter 读的位移（真值不变），要报需要人工。"""
    from . import position as position_mod  # noqa: PLC0415
    exe = mutants_mod.OUT_DIR / "getter5.exe"
    if not exe.is_file():
        mutants_mod.generate([s for s in mutants_mod.SAMPLES if s.name == "getter5"], log=step.log)
    original = position_mod.PositionCheck.check

    def always_agree(self, view, sig_results, ev, hit):
        if ev.origin in ("VSLOT", "VSLOT_VALUE"):
            return position_mod.AGREE, "selftest：位置核对的第一道一律当作对上（只测虚表平移守卫）"
        return original(self, view, sig_results, ev, hit)

    position_mod.PositionCheck.check = always_agree
    try:
        result, _ = repair_mod.repair_exe(str(exe), out=str(work / "guard_getter5"), workers=args.workers)
    finally:
        position_mod.PositionCheck.check = original
    manifest = manifest_mod.load()
    wrong = []
    for iid in ("HeroId", "MonsterGuid"):
        r = result["layout"][iid]
        final = r["new"] if r["new"] is not None else manifest.items[iid].value
        if r["status"] != "manual" and final != manifest.items[iid].value:
            wrong.append(f"{iid} {r['status']} {final:#x}（真值 {manifest.items[iid].value:#x}）")
        elif r["status"] != "manual":
            wrong.append(f"{iid} 是 {r['status']}，要报需要人工")
    reasons = [x for iid in ("HeroId", "MonsterGuid") for x in result["layout"][iid].get("reasons", []) if "槽里的函数可能换了" in x]
    step.log(f"layoutfix 的虚表平移守卫（第一道一律对上，getter5）：HeroId {result['layout']['HeroId']['status']}、MonsterGuid "
             f"{result['layout']['MonsterGuid']['status']}" + (f"；不对 {wrong}" if wrong else "；没有修错")
             + f"；原因里有「槽里的函数可能换了」的 {len(reasons)} 条")
    if wrong:
        step.fail("位置核对的第一道失守时，虚表平移守卫要挡住由虚表槽读出来的值变化（审核 C 的应修 3）")


def gate_fd(step, foreign):
    """U1 修复 FD 的规则自检，U1 修复 FE（审核 C 的应修 1）按拆开的组改写：
    1. 原来的 Listener 组按结构拆开以后，Query 表项的大小 QueryListenerEntrySize 改成错的值时只有 QueryListenerEntry 组不成立，
       组里没有必需项被拖下：verify 退出码 1（只有可选项失效），这一项在 accept 里是要 --allow-optional 的那类，不是一律拒绝；
    2. 组规则把组里的必需项一起拖下时（Event 表项组 ListenerEntry 里改错 ListenerEntryListener，同组的 ListenerEntrySize、
       ListenerEntryActive 是必需项），verify 照旧按必需项失效算（退出码 2）、带 required，accept 一律拒绝。
       ListenerEntryListener 加 0x10（到 +0x18），不加 8：+0x10 是 ListenerEntryActive，加 8 时它按重叠失效、不是被组拖下。"""
    import dataclasses
    baselines = [baseline_mod.load(p) for p in baseline_mod.default_files()]

    def run(item_id, group_id, delta=8):
        manifest = manifest_mod.load()
        item = manifest.items[item_id]
        manifest.items[item.id] = dataclasses.replace(item, value=item.value + delta)
        report = verify_mod.verify_exe(mutants_mod.STEAM, manifest, baselines, verify_mod.SECTIONS, foreign)
        group = report["groups"][group_id]
        dragged = {f["name"] for f in report["failures"] if f["severity"] == "group" and f.get("required")}
        blocking, runtime_only, _cf = repair_mod.accept_gate(report, manifest)
        want = {m for m in manifest.groups[group_id].members if m in manifest.items and manifest.items[m].need == "REQUIRED" and m != item_id}
        return manifest, report, group, dragged, {n for n, _w in blocking}, {n for n, _w in runtime_only}, want

    _m, report, group, dragged, blocked, runtime_only, _want = run("QueryListenerEntrySize", "QueryListenerEntry")
    ok1 = group["status"] == "fail" and group["triggers"] == ["QueryListenerEntrySize"] and report["exit_code"] == 1 and not dragged \
        and "QueryListenerEntrySize" in runtime_only and "QueryListenerEntrySize" not in blocked and "Listener" not in report["groups"]
    step.log(f"拆开的组（U1 修复 FE）：QueryListenerEntrySize 改错时 QueryListenerEntry 组 {group['status']} {group['triggers']}，verify 退出码 "
             f"{report['exit_code']}，带 required 的 {sorted(dragged) or '无'}，accept 要 --allow-optional：{'QueryListenerEntrySize' in runtime_only}")
    _m, report, group, dragged, blocked, _runtime_only, want = run("ListenerEntryListener", "ListenerEntry", 0x10)
    ok2 = group["status"] == "fail" and group["triggers"] == ["ListenerEntryListener"] and report["exit_code"] == 2 \
        and want and dragged >= want and want <= blocked
    step.log(f"组规则拖下必需项（U1 修复 FD）：ListenerEntryListener 改错时 ListenerEntry 组 {group['status']} {group['triggers']}，"
             f"verify 退出码 {report['exit_code']}，带 required 的 {sorted(dragged)}，accept 一律拒绝的里有 {sorted(blocked & want)}")
    if not ok1:
        step.fail("Query 表项的大小改错时应当只停 Query 那一组、verify 退出码 1（不再经必需项拖下 DDCore）")
    if not ok2:
        step.fail("组规则把必需项拖下时 verify 应当退出码 2、accept 拒绝（运行时 DDCore 整体停用）")


# ---- 6. C++/Python 对照 ----

def step_compare(step, out_dir, args):
    binary = cpp_compare.DEFAULT_BIN
    if not binary.is_file():
        step.fail(f"没有 {binary}：先 source DD.ModLoader/tools/env.sh; dd_config; xmake build dd_layout_compare（没有构建不能当作通过）")
        return
    u1b = PROJECT / "build" / "u1b" / "mut"
    if not any(u1b.glob("*.exe")):
        step.log("build/u1b/mut 没有样本，先跑 tests/layout_compare/make_mutants.py")
        subprocess.run([sys.executable, "-B", str(PROJECT / "tests" / "layout_compare" / "make_mutants.py")], check=False)
    exes = cpp_compare.default_exes()
    step.log(f"比较 {len(exes)} 个 exe：{', '.join(tag for tag, _p in exes)}")
    code = cpp_compare.main(["--out", str(out_dir / "compare"), "--bin", str(binary)])
    text = (out_dir / "compare" / "compare.txt").read_text(encoding="utf-8") if (out_dir / "compare" / "compare.txt").is_file() else ""
    summary = [ln for ln in text.splitlines() if ln.startswith(("汇总", "结果"))]
    for ln in summary:
        step.log(ln)
    step.data = {"exit": code, "exes": [t for t, _p in exes]}
    if code != 0:
        step.fail(f"cpp_compare 退出码 {code}")


RUNNERS = {"blind": step_blind, "mutants": step_mutants, "mcheck": step_mcheck, "confirm": step_confirm, "roundtrip": step_roundtrip,
           "gate": step_gate, "compare": step_compare}
TITLES = {"blind": "跨版本盲定位", "mutants": "变异样本", "mcheck": "清单变异冒烟", "confirm": "确认机制（反汇编复核、运行记录、人工声明）",
          "roundtrip": "往返（repair --apply、候选记录、编译、确认、accept、audit）",
          "gate": "规则自检（对照分类、LOADER GLOBAL、偷取字节、accept 的拦截）", "compare": "C++/Python 对照"}


def run(args, out):
    steps = [s for s in STEPS if not args.only or s in args.only]
    out_dir = Path(args.out) if args.out else OUT_DIR
    out_dir.mkdir(parents=True, exist_ok=True)
    results = []
    started = time.time()
    for name in steps:
        step = Step(name)
        print(f"== {TITLES[name]}", flush=True)
        t = time.time()
        try:
            RUNNERS[name](step, out_dir, args)
        except Exception as e:  # noqa: BLE001 - 一步出错记为不通过，接着跑下一步
            step.fail(f"出错：{type(e).__name__}: {e}")
            step.data["traceback"] = traceback.format_exc()
            print(step.data["traceback"], flush=True)
        step.seconds = round(time.time() - t, 1)
        print(f"   {'通过' if step.ok else '不通过'}（{step.seconds} 秒）", flush=True)
        results.append(step)
    lines = [f"dd_update.py selftest：{len(steps)} 步，{round(time.time() - started)} 秒"]
    for step in results:
        lines.append(f"== {TITLES[step.name]}：{'通过' if step.ok else '不通过'}（{step.seconds} 秒）")
        lines += [f"   {ln}" for ln in step.lines]
    code = 0 if all(s.ok for s in results) else 1
    lines.append(f"结果：{'全部通过' if code == 0 else '有不通过的步骤'}，退出码 {code}")
    text = "\n".join(lines) + "\n"
    (out_dir / "summary.txt").write_text(text, encoding="utf-8")
    (out_dir / "summary.json").write_text(json.dumps({"exit_code": code, "steps": {s.name: {"ok": s.ok, "seconds": s.seconds,
                                                                                          "lines": s.lines, "data": s.data}
                                                                                 for s in results}},
                                                     ensure_ascii=False, indent=1, default=str), encoding="utf-8")
    out.write("\n" + text)
    out.write(f"汇总：{out_dir / 'summary.txt'}、summary.json\n")
    return code


def add_parser(sub):
    p = sub.add_parser("selftest", help="U1 的自测：盲定位、变异样本、清单变异、往返、C++/Python 对照")
    p.add_argument("--only", type=lambda s: s.split(","), help=f"只跑这几步：{','.join(STEPS)}")
    p.add_argument("--samples", type=lambda s: s.split(","), help="只跑这几个变异样本（mutants.py 的 SAMPLES）")
    p.add_argument("--roundtrip-sample", default=ROUNDTRIP_SAMPLE, help=f"往返用的样本，默认 {ROUNDTRIP_SAMPLE}")
    p.add_argument("--out", help=f"输出目录，默认 {OUT_DIR}")
    p.add_argument("--workers", type=int, help="函数索引的进程数")
