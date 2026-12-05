"""accept 的确认清单（U1 修复 FC 起；U1 修复 FF 按审核 C 的阻断 1 重写，规则是主线在 docs/u1/fix-brief-3.md 里定的）。

审核 C 的阻断 1：FC 的确认靠代用品，可以空洞地通过。运行日志按依赖表推出关键词、在任意一行做子串匹配，「停用 X」「不能核对」
这类行也算出现了主题；反汇编复核只看指令里有没有这个位移，任何函数里位移相同的指令都算，「是不是一条指令的开头」在没有异常
目录表项的地方从这个 RVA 本身开始解码、恒为真。照手册拿到的未知版本自检日志加上无关的指令，171 个 NONE 项全部确认，两个错值
被 accept。这里的规则：

  1. 绑定（同 FC）：清单文件带 exe 的 SHA1 和清单哈希（manifest_sha256），每一项带项名和生成模板时的值（RUNTIME 项还带依据的
     模式），accept 时都要和现在一样；同组升级和依据位置无法确认的项另在 verified_value 里写出核实到的值。
  2. 核实方式只有三种（METHODS）：
       run     候选运行的结构化核对记录（LAYOUT-RECORD，格式和校验在 records.py）。evidence 写 rig.py save-log 存下的日志目录
               （分号分隔，可以是几次候选运行）。每个目录整体核对：DDCore.log 开头有候选版本的横幅、运行标识和 exe SHA1 齐全、
               exe 是这个 exe；目录里每一条记录的运行标识、exe SHA1、清单哈希都和这次运行、当前清单一致，值等于当前清单里的值，
               检查名在覆盖表里。有一条不合格，整个目录不算（「日志本身有问题，其余结论不可信」）。这一项要有自己的、强度不是
               weak 的通过记录，并且这些目录里没有它的不通过记录。没有子串匹配，没有关键词。
       disasm  反汇编复核：insns 列出读写这一项的指令 RVA，evidence 是包含这些 RVA 的反汇编文本。指令只认清单把这一项关联到的
               函数（associated_functions：这一项自己的依据所在的函数和依据的起点函数、DD_FUNC 点名的特征码或 RUNTIME 项、同组的
               特征码和 RUNTIME 项的这些函数），指令边界按从函数入口开始的线性反汇编判定（有异常目录表项的函数从每个分块的起点，
               没有表项的叶函数从清单给出的入口解码到第一条 ret/jmp）。没有关联函数的项不能用反汇编复核。指令要按类型带着这一项
               的值（check_insn）：OFFSET 是内存操作数的位移，SLOT 是内存操作数的位移等于槽号 * 8，SIZE 是立即数或 lea 的位移
               （按 [基址+大小] 访问内存的指令说明的是对象之外的字段，不算），COUNT / CONST / ENUM 是立即数；基址不能是 rsp、
               作帧指针的 rbp，调整 rsp 的指令不算。原型项（Proto*）和 TABLE 项不能用反汇编复核（call、函数入口看不出参数个数）。
       attest  人工声明：只限清单里 DD_ATTEST 标了的项，reason 写明核实了什么（不能照抄清单的说明），evidence 可以不写。accept 的
               输出和确认记录里单独列出。
  3. 一份证据确认一组项（batches，method 只能是 run）：items 可以用 * 通配，组里每一项照样要在这份证据里有自己的记录，没有的
     不算确认；accept 打印每份 batch 确认了哪些项。
  4. 证据目录里另有清单项的不通过记录（例如 RUNTIME 项的余量检查 function_slack_untouched）时，不接受。
  5. 接受时记下确认人（guest 的 git 身份）、是否经交互确认、时间、verify 的结论、每一项的核实方式、证据和 sha256；accept 把候选
     记录换成 DD_KNOWN_BUILD 以后清单哈希会变，确认记录同时存确认时（换之前）和接受后的哈希，以及 signatures.inc 的逐行改动，
     事后用 audit 复查（ADR 0035「确认机制」）。

工具不能证明日志不是伪造的（照记录的格式手写一份照样能过），也不能证明引用的指令确实在读写这个字段；这一层保证确认不能空洞
地通过、每一项都有自己的证据、事后能追溯到具体文件、具体记录和具体指令（ADR 0035 的局限）。
"""
import datetime
import fnmatch
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path

from capstone.x86 import X86_OP_IMM, X86_OP_MEM, X86_OP_REG, X86_REG_RBP, X86_REG_RIP, X86_REG_RSP

from . import records as records_mod
from .fingerprint import engine
from .manifest import PROJECT, ROOT

FORMAT = 3
METHODS = {
    "run": "候选运行的结构化核对记录（LAYOUT-RECORD）：evidence 写 rig.py save-log 存下的日志目录，分号分隔（可以是几次候选运行）",
    "disasm": "反汇编复核：insns 列出这一项关联到的函数里读写它的指令 RVA（十六进制），evidence 是包含这些 RVA 的反汇编文本",
    "attest": "人工声明：只限清单里 DD_ATTEST 标了的项，reason 写明核实了什么、为什么可以接受（不能照抄清单的说明）",
}
BATCH_METHODS = ("run",)
LINEAR_LIMIT = 0x1000
MIN_REASON = 8


def manifest_sha256(sig_file, layout_file):
    """清单的内容哈希（signatures.inc、layout.inc，换行统一成 LF）；和 records.py、core/xmake.lua 编进 DDCore 的是同一个算法。"""
    return records_mod.manifest_sha256(sig_file, layout_file)


def manifest_sha256_text(sig_text, layout_text):
    """同 manifest_sha256，参数是文件内容（audit 用还原出来的 signatures.inc 算确认时的哈希）。"""
    h = hashlib.sha256()
    for name, text in (("signatures.inc", sig_text), ("layout.inc", layout_text)):
        h.update(name.encode() + b"\0")
        if text is not None:
            h.update(text.replace("\r\n", "\n").encode("utf-8"))
        h.update(b"\0")
    return h.hexdigest()


def item_value(item):
    if item.type == "TABLE":
        return list(item.names if item.names is not None else (item.values or []))
    return item.value


def item_patterns(item):
    return [f"{ev.pattern} @{ev.at} {ev.read}" for ev in item.evidence]


def parse_value(raw):
    if isinstance(raw, int):
        return raw
    if isinstance(raw, str) and re.fullmatch(r"-?(0[xX][0-9A-Fa-f]+|\d+)", raw.strip()):
        return int(raw.strip(), 0)
    return raw


def git_identity():
    """guest 上的 git 身份（确认人）。取不到时返回 None。"""
    try:
        name = subprocess.run(["git", "config", "user.name"], cwd=PROJECT, capture_output=True, text=True).stdout.strip()
        email = subprocess.run(["git", "config", "user.email"], cwd=PROJECT, capture_output=True, text=True).stdout.strip()
    except OSError:
        return None
    return f"{name} <{email}>" if name and email else None


def resolve_path(part, want_dir=False):
    for p in (Path(part), ROOT / part, PROJECT / part):
        if (p.is_dir() if want_dir else p.is_file()):
            return p
    return None


def sha256_file(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def is_proto(item):
    return item.id.startswith("Proto")


# ---------------------------------------------------------------- 关联的函数（反汇编复核）

def _sig_function(image, report, sid):
    """特征码在这个 exe 上的函数入口：HOOK、CODE 是解析结果（函数入口），GLOBAL、GLOBAL_ANY 是命中位置所在的函数（引用这个
    全局变量的代码）。失效或者找不到函数时 None。"""
    r = report.get("sigs", {}).get(sid)
    if not r or r.get("status") != "ok":
        return None
    if r["kind"] in ("HOOK", "CODE") and r.get("resolved") is not None:
        return image.enclosing_function(r["resolved"]) or r["resolved"]
    if r.get("hit") is not None:
        return image.enclosing_function(r["hit"])
    return None


def _evidence_functions(image, manifest, report, iid):
    """RUNTIME 项的依据所在的函数和依据的起点函数：[(入口, 说明)]。VSLOT 的起点是槽里的函数（可能是没有表项的叶函数，入口就是
    虚表里的指针）。"""
    out = []
    item = manifest.items.get(iid)
    rec = report.get("layout", {}).get(iid, {})
    if item is None or item.check != "RUNTIME":
        return out
    for ev, er in zip(item.evidence, rec.get("evidence", [])):
        origin, hit = er.get("origin"), er.get("hit")
        if origin is not None:
            if ev.origin in ("VSLOT", "VSLOT_VALUE"):
                out.append((image.enclosing_function(origin) or origin, f"{iid} 的依据 {ev.index} 的起点（{ev.sig} 的虚表槽）"))
            elif ev.origin != "NOSIG":
                f = image.enclosing_function(origin)
                if f is not None:
                    out.append((f, f"{iid} 的依据 {ev.index} 的起点（{ev.sig}）"))
        if hit is not None:
            f = image.enclosing_function(hit)
            if f is None and origin is not None and ev.origin in ("VSLOT", "VSLOT_VALUE"):
                f = origin
            if f is not None:
                out.append((f, f"{iid} 的依据 {ev.index} 的命中位置"))
    return out


def associated_functions(image, manifest, report, iid):
    """这一项关联到的函数：{入口 RVA: [来源说明]}。来源（都是清单写的关联）：
      1. 这一项自己的依据（RUNTIME 项，同组升级、依据位置无法确认时用）；
      2. DD_FUNC 点名的特征码（它的函数）和 RUNTIME 项（它的依据所在的函数）；
      3. 这一项所在的组（DD_GROUP：同一个结构、同一张虚表、同一个函数和它的原型）里的特征码和 RUNTIME 项。
    位置都按这个 exe 上 verify 的结果（特征码的命中、依据的命中），所以函数挪了也跟着走；失效的特征码、不成立的依据不给函数。"""
    out = {}

    def add(entry, why):
        if entry is not None and image.in_text(entry):
            out.setdefault(entry, []).append(why)

    def add_ref(ref, why):
        if ref in manifest.sigs:
            add(_sig_function(image, report, ref), f"{why}特征码 {ref} 的函数")
        elif ref in manifest.items:
            for entry, text in _evidence_functions(image, manifest, report, ref):
                add(entry, why + text)

    item = manifest.items[iid]
    for entry, text in _evidence_functions(image, manifest, report, iid):
        add(entry, text)
    for ref in item.funcs:
        add_ref(ref, "DD_FUNC：")
    for group in manifest.groups.values():
        if iid not in group.members:
            continue
        for member in group.members:
            if member != iid:
                add_ref(member, f"组 {group.id}：")
    return out


class Disassembly:
    """按函数入口线性反汇编（缓存）。有异常目录表项的函数取全部分块，每个分块从起点解码（分块的起点是表项给的指令边界）；
    没有表项的叶函数从入口解码到第一条 ret / jmp / int3 / ud2（最多 LINEAR_LIMIT 字节）。"""

    def __init__(self, image, cs):
        self.image, self.cs = image, cs
        self.cache = {}

    def function(self, entry):
        if entry in self.cache:
            return self.cache[entry]
        image, insns = self.image, {}
        chunks = image.function_ranges(entry)
        if chunks:
            ranges = list(chunks)
            for begin, end in ranges:
                for ins in self.cs.disasm(image.bytes_at(begin, end - begin), begin):
                    insns[ins.address] = ins
        else:
            end = entry
            for ins in self.cs.disasm(image.bytes_at(entry, LINEAR_LIMIT), entry):
                insns[ins.address] = ins
                end = ins.address + ins.size
                if ins.mnemonic in ("ret", "int3", "jmp", "ud2"):
                    break
            ranges = [(entry, end)]
        frame = _uses_frame_pointer([insns[a] for a in sorted(insns)[:24]])
        self.cache[entry] = (ranges, insns, frame)
        return self.cache[entry]


def _uses_frame_pointer(head):
    """函数开头有 lea rbp,[rsp+..] 或 mov rbp,rsp：rbp 是帧指针，[rbp+X] 是栈上的槽，不是对象的字段。"""
    for ins in head:
        ops = ins.operands
        if ins.mnemonic in ("lea", "mov") and len(ops) == 2 and ops[0].type == X86_OP_REG and ops[0].reg == X86_REG_RBP:
            src = ops[1]
            if (src.type == X86_OP_MEM and src.mem.base == X86_REG_RSP) or (src.type == X86_OP_REG and src.reg == X86_REG_RSP):
                return True
    return False


def _writes_rsp(ins):
    ops = ins.operands
    return bool(ops) and ops[0].type == X86_OP_REG and ops[0].reg == X86_REG_RSP


def check_insn(item, ins, frame):
    """一条指令是不是按这一项的类型带着它的值（规则见文件开头）。返回问题或 None。"""
    value = item.value
    text = f"{ins.mnemonic} {ins.op_str}"
    mems = [op.mem for op in ins.operands if op.type == X86_OP_MEM]
    imms = [op.imm for op in ins.operands if op.type == X86_OP_IMM]

    def object_base(mem):
        if mem.base == X86_REG_RIP or mem.base == 0:
            return False
        if mem.base == X86_REG_RSP or (mem.base == X86_REG_RBP and frame):
            return False
        return True

    def imm_equal(v):
        return any(i == v or (i & 0xFFFFFFFFFFFFFFFF) == (v & 0xFFFFFFFFFFFFFFFF) or (i & 0xFFFFFFFF) == (v & 0xFFFFFFFF)
                   for i in imms)

    if item.type == "OFFSET":
        if any(m.disp == value and object_base(m) for m in mems):
            return None
        why = "内存操作数的位移（基址不能是 rsp、作帧指针的 rbp、rip）"
    elif item.type == "SLOT":
        if any(m.disp == value * 8 and object_base(m) for m in mems):
            return None
        why = f"内存操作数的位移 {value * 8:#x}（槽号 * 8）"
    elif item.type == "SIZE":
        if not _writes_rsp(ins) and imm_equal(value):
            return None
        if ins.mnemonic == "lea" and any(m.disp == value and object_base(m) for m in mems):
            return None
        why = "立即数或 lea 的位移（[基址+大小] 访问内存的指令说明的是对象之外的字段，不算）"
    else:   # COUNT、CONST、ENUM
        if not _writes_rsp(ins) and imm_equal(value):
            return None
        why = "立即数"
    return f"{ins.address:X}（{text}）里没有 {item.id} 的值 {value:#x}（{item.type} 要求{why}）"


def disasm_allowed(item, funcs):
    """这一项能不能用反汇编复核。返回问题或 None。"""
    if item.type == "TABLE":
        return "TABLE 项不能用反汇编复核（用候选运行的记录，或者清单允许时人工声明）"
    if is_proto(item):
        return "原型项不能用反汇编复核：call 指令、函数入口看不出参数个数（用候选运行的记录，或者清单允许时人工声明）"
    if not funcs:
        return ("清单没有把这一项关联到任何函数（它没有依据、不在有特征码或 RUNTIME 项的组里、也没有 DD_FUNC），不能用反汇编复核")
    return None


def check_disasm(path, item, insns, image, dis, funcs):
    """反汇编复核（规则 2）。返回 (问题或 None, 指令记录)。"""
    why = disasm_allowed(item, funcs)
    if why:
        return why, None
    if not insns:
        return "disasm 要在 insns 里列出读写这一项的指令 RVA", None
    text = Path(path).read_text(encoding="utf-8", errors="replace").upper()
    out = []
    for raw in insns:
        try:
            rva = int(str(raw), 16)
        except ValueError:
            return f"insns 里的 {raw!r} 不是十六进制 RVA", None
        if f"{rva:X}" not in text:
            return f"证据 {path} 里找不到 RVA {rva:X}", None
        if not image.in_text(rva):
            return f"{rva:X} 不在 .text", None
        owner, inside = None, None
        for entry in sorted(funcs):
            ranges, decoded, frame = dis.function(entry)
            if rva in decoded:
                owner = (entry, decoded[rva], frame)
                break
            if any(b <= rva < e for b, e in ranges):
                inside = entry
        if owner is None:
            if inside is not None:
                return (f"{rva:X} 在关联的函数 {inside:X} 里，但不是一条指令的开头（从函数入口线性反汇编得到的指令边界里没有它）"), None
            listed = "、".join(f"{f:X}" for f in sorted(funcs)[:8]) + ("…" if len(funcs) > 8 else "")
            return f"{rva:X} 不在清单把 {item.id} 关联到的函数里（{listed}）", None
        entry, ins, frame = owner
        why = check_insn(item, ins, frame)
        if why:
            return why, None
        out.append({"rva": f"{rva:X}", "insn": f"{ins.mnemonic} {ins.op_str}", "function": f"{entry:X}",
                    "why_associated": funcs[entry][:3]})
    return None, out


# ---------------------------------------------------------------- 运行记录

class RunEvidence:
    """候选运行的日志目录（records.parse_dir + validate），一个目录读一次。"""

    def __init__(self, manifest, image, manifest_hash):
        self.values = {iid: it.value for iid, it in manifest.items.items()}
        self.image, self.hash = image, manifest_hash
        self.dirs = {}

    def load(self, folder):
        key = str(Path(folder).resolve())
        if key in self.dirs:
            return self.dirs[key]
        run = records_mod.parse_dir(folder)
        good, bad, problems = records_mod.validate(run, self.values, self.hash, self.image.sha1)
        problems = list(problems) + [f"{r.file}:{r.line} {r.item}/{r.check}：{why}" for r, why in bad[:6]]
        if len(bad) > 6:
            problems.append(f"……不合格的记录共 {len(bad)} 条")
        files = [{"path": str(p), "sha256": sha256_file(p)} for p in run.files.values()]
        entry = {"folder": str(folder), "run": run, "good": good, "problems": problems, "files": files}
        self.dirs[key] = entry
        return entry


def check_run(parts, item, runs):
    """运行记录的核对（规则 2 的 run）。返回 (问题或 None, 记录)。"""
    if item.id in records_mod.NOT_CHECKABLE:
        return f"覆盖表写明不能用运行记录确认：{records_mod.NOT_CHECKABLE[item.id]}", None
    loaded = []
    for part in parts:
        folder = resolve_path(part, want_dir=True)
        if folder is None:
            return f"run 的 evidence 要是候选运行的日志目录（rig.py save-log 存下的，里面有 DDCore.log）：{part} 不是目录", None
        entry = runs.load(folder)
        if entry["problems"]:
            return f"日志目录 {part} 有问题，整个目录不算：" + "；".join(entry["problems"][:4]), None
        loaded.append((part, entry))
    good = [(part, r) for part, e in loaded for r in e["good"]]
    per_item = records_mod.verdicts([r for _p, r in good])
    evidence = [f for _p, e in loaded for f in e["files"]]
    if item.id in records_mod.DERIVED:
        status, members = records_mod.derived_status(item.id, per_item)
        if status != "pass":
            missing = sorted(k for k, v in members.items() if v not in ("pass", "weak_only"))
            return f"由别的项推出（{records_mod.DERIVED[item.id].split()[0]}…）：{status}，还没通过的 {missing[:6]}", None
        return None, {"evidence": evidence, "derived_from": sorted(members)}
    strong = [c for c in records_mod.COVERAGE if c.item == item.id and c.strength != "weak" and c not in records_mod.RUNTIME_EXTRA]
    if not strong:
        weak = [c for c in records_mod.COVERAGE if c.item == item.id]
        return ("覆盖表里这一项只有弱检查（看得到调用返回、内存可读，分不出错值），不能用运行记录确认" if weak
                else "覆盖表里没有这一项的检查，不能用运行记录确认"), None
    e = per_item.get(item.id)
    if e is None:
        scenes = sorted({c.scene for c in strong})
        return f"这些目录里没有 {item.id} 自己的记录（覆盖表：{', '.join(f'{c.source}/{c.check}' for c in strong[:3])}，场合 {scenes}）", None
    if e["status"] == "fail":
        r = e["fail"][0]
        return f"有不通过的记录 {r.file}:{r.line} {r.source}/{r.check}：{r.observed}", None
    if e["status"] != "pass":
        return f"{item.id} 只有弱检查的通过记录，不算确认", None
    where = {id(r): p for p, r in good}
    picked = [r for r in e["pass"] if (r.item, r.source, r.check) in {(c.item, c.source, c.check) for c in strong}]
    return None, {"evidence": evidence,
                  "records": [{"dir": where.get(id(r)), "file": r.file, "line": r.line, "run": r.run, "source": r.source,
                               "check": r.check, "scene": r.scene, "observed": r.observed} for r in picked[:3]]}


# ---------------------------------------------------------------- 一项的核对

def split_parts(text):
    return [x.strip() for x in str(text or "").split(";") if x.strip()]


def check_source(source, item, ctx):
    """一个证据来源（method、evidence、insns、reason）对一项的核对。返回 (问题, 记录)。"""
    method = str(source.get("method", "")).strip()
    if method not in METHODS:
        return f"method 只能是 {'、'.join(METHODS)}（写的是 {method!r}）", None
    parts = split_parts(source.get("evidence"))
    if method == "run":
        if not parts:
            return "run 要在 evidence 里写候选运行的日志目录", None
        why, rec = check_run(parts, item, ctx["runs"])
        return why, (dict(rec, method="run", dirs=parts) if rec else None)
    files = []
    for part in parts:
        p = resolve_path(part)
        if p is None:
            return f"证据文件不存在（目录不算）：{part}", None
        files.append({"path": part, "sha256": sha256_file(p), "_p": p})
    if method == "attest":
        if item.attest is None:
            return f"清单没有标 {item.id} 允许人工声明（DD_ATTEST），这一项不能人工声明", None
        reason = str(source.get("reason", "")).strip()
        if len(reason) < MIN_REASON:
            return "人工声明要在 reason 里写明核实了什么、为什么可以接受", None
        if reason == item.attest.strip():
            return "reason 照抄了清单的说明，要写你自己核实了什么", None
        return None, {"method": "attest", "reason": reason, "attest_allowed": item.attest,
                      "evidence": [{k: v for k, v in f.items() if k != "_p"} for f in files]}
    if not files:
        return "disasm 要在 evidence 里写反汇编文本", None
    funcs = ctx["funcs"](item.id)
    why, insns = check_disasm(files[0]["_p"], item, source.get("insns") or [], ctx["image"], ctx["dis"], funcs)
    if why:
        return why, None
    return None, {"method": "disasm", "insns": insns, "evidence": [{k: v for k, v in f.items() if k != "_p"} for f in files]}


def allowed_methods(item, funcs):
    """模板里给确认人看的：这一项能用哪几种方式。"""
    can = {}
    if item.id in records_mod.DERIVED:
        can["run"] = [f"由 {records_mod.DERIVED[item.id].split()[0]}… 等项推出（它们全部通过才算）"]
    elif item.id not in records_mod.NOT_CHECKABLE:
        strong = [c for c in records_mod.COVERAGE if c.item == item.id and c.strength != "weak" and c not in records_mod.RUNTIME_EXTRA]
        if strong:
            can["run"] = [f"{c.scene} {c.source}/{c.check}（{c.strength}）：{c.how}" for c in strong]
    if disasm_allowed(item, funcs) is None:
        can["disasm"] = [f"{entry:X}：{'；'.join(why[:2])}" for entry, why in sorted(funcs.items())[:12]]
    if item.attest is not None:
        can["attest"] = item.attest
    return can


def _context(report, manifest, image, sig_file, layout_file):
    cs = engine()
    funcs_cache = {}

    def funcs(iid):
        if iid not in funcs_cache:
            funcs_cache[iid] = associated_functions(image, manifest, report, iid)
        return funcs_cache[iid]

    digest = manifest_sha256(sig_file, layout_file)
    return {"image": image, "dis": Disassembly(image, cs), "funcs": funcs, "runs": RunEvidence(manifest, image, digest),
            "digest": digest}


def template(report, manifest, image, label, confirm, sig_file, layout_file):
    ctx = _context(report, manifest, image, sig_file, layout_file)
    items = {}
    for iid, why in sorted(confirm.items()):
        item = manifest.items[iid]
        kinds = sorted({k for k, _w in why})
        can = allowed_methods(item, ctx["funcs"](iid))
        entry = {"why": [w for _k, w in why], "kinds": kinds, "type": item.type, "value": item_value(item),
                 "can": can or {"注意": "这一项现在没有能用的核实方式（覆盖表里没有强检查、没有关联的函数、清单没有允许人工声明），"
                                       "accept 接受不了，要先补检查或改清单"},
                 "method": "", "evidence": "", "insns": [], "reason": ""}
        if item.check == "RUNTIME":
            entry["patterns"] = item_patterns(item)
        if set(kinds) & {"group", "unconfirmed"}:
            entry["verified_value"] = ""
        items[iid] = entry
    return {"tool": "dd_update accept 的确认清单（U1 修复 FF，审核 C 的阻断 1）", "format": FORMAT, "sha1": image.sha1,
            "label": label, "manifest_sha256": ctx["digest"],
            "verify": {"exit_code": report["exit_code"], "failures": [[f["name"], f["severity"]] for f in report["failures"]]},
            "methods": METHODS,
            "说明": ("每项从 can 列出的方式里选一种写进 method：run 在 evidence 写候选运行的日志目录（rig.py save-log 存下的，分号分隔），"
                     "disasm 在 evidence 写反汇编文本、在 insns 列出关联函数里读写这一项的指令 RVA，attest 在 reason 写明核实了什么。"
                     "kinds 有 group 或 unconfirmed 的项还要在 verified_value 里写出核实到的值。几项共用一份候选运行的日志时写进 "
                     "batches（method 只能是 run，items 可以用 * 通配，每一项照样要有自己的记录）。value、patterns、sha1、"
                     "manifest_sha256 不要改：清单或值变了要重新生成模板。规则见 tools/ddupdate/confirm.py"),
            "items": items,
            "batches": []}


def check(path, report, manifest, image, confirm, sig_file, layout_file):
    """核对确认清单。返回 (记录 dict 或 None, 问题列表, 汇总)。confirm 是 {清单项: [(种类, 原因)]}。汇总
    {"by_method": {方式: [项]}, "batches": [...], "unconfirmed": [项]} 在不接受时也给出，accept 打印它。"""
    summary = {"by_method": {m: [] for m in METHODS}, "batches": [], "unconfirmed": []}
    try:
        data = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        return None, [f"确认清单读不了：{e}"], summary
    problems = []
    if data.get("format") != FORMAT:
        return None, [f"确认清单的格式是 {data.get('format')}，要 {FORMAT}（U1 修复 FF 改了核实方式：run / disasm / attest，"
                      "用 --confirm-template 重新生成）"], summary
    if str(data.get("sha1", "")).lower() != image.sha1:
        problems.append(f"确认清单的 sha1 {data.get('sha1')} 不是这个 exe 的 {image.sha1}")
    ctx = _context(report, manifest, image, sig_file, layout_file)
    digest = ctx["digest"]
    if data.get("manifest_sha256") != digest:
        problems.append(f"清单在生成模板之后改过（manifest_sha256 {str(data.get('manifest_sha256'))[:12]}… ≠ 现在的 {digest[:12]}…），"
                        "重新生成模板、重新确认")
    who = git_identity()
    if who is None:
        problems.append("取不到 guest 的 git 身份（git config user.name / user.email），确认人记不下来")
    if problems:
        return None, problems, summary
    items = data.get("items") or {}
    batches = data.get("batches") or []
    out_items = {}
    batch_records = []
    for n, b in enumerate(batches):
        if not isinstance(b, dict) or not b.get("items"):
            problems.append(f"batches[{n}]：要有 method、evidence 和 items")
            b = {}
        elif str(b.get("method", "")).strip() not in BATCH_METHODS:
            problems.append(f"batches[{n}]：batch 的 method 只能是 {'、'.join(BATCH_METHODS)}（disasm 要逐项列指令，attest 要逐项写理由）")
        batch_records.append({"method": b.get("method"), "evidence": b.get("evidence"), "items": b.get("items"), "confirmed": []})
    for iid in sorted(confirm):
        item = manifest.items[iid]
        kinds = sorted({k for k, _w in confirm[iid]})
        entry = items.get(iid)
        if not isinstance(entry, dict):
            problems.append(f"{iid}：清单里没有这一项")
            summary["unconfirmed"].append(iid)
            continue
        if parse_value(entry.get("value")) != item_value(item):
            problems.append(f"{iid}：确认时的值 {entry.get('value')} 和现在的 {item_value(item)} 不同，要重新确认")
            summary["unconfirmed"].append(iid)
            continue
        if item.check == "RUNTIME" and entry.get("patterns") != item_patterns(item):
            problems.append(f"{iid}：确认时的依据模式和现在的不同，要重新确认")
            summary["unconfirmed"].append(iid)
            continue
        if set(kinds) & {"group", "unconfirmed"} and parse_value(entry.get("verified_value")) != item_value(item):
            problems.append(f"{iid}：同组升级、依据位置无法确认的项要在 verified_value 里写出核实到的值"
                            f"（写的是 {entry.get('verified_value')!r}，现在的值 {item_value(item)}）")
            summary["unconfirmed"].append(iid)
            continue
        tried = []
        done = None
        if any(str(entry.get(k, "")).strip() for k in ("method", "evidence", "reason")):
            why, rec = check_source(entry, item, ctx)
            if rec:
                done = dict(rec, via="item")
            else:
                tried.append(why)
        if done is None:
            for n, b in enumerate(batches):
                if not isinstance(b, dict) or str(b.get("method", "")).strip() not in BATCH_METHODS \
                        or not any(fnmatch.fnmatchcase(iid, str(p)) for p in b.get("items") or []):
                    continue
                why, rec = check_source(b, item, ctx)
                if rec:
                    done = dict(rec, via=f"batches[{n}]")
                    batch_records[n]["confirmed"].append(iid)
                    break
                tried.append(f"batches[{n}]：{why}")
        if done is None:
            problems.append(f"{iid}：" + ("；".join(tried) if tried else "没写 method / evidence，也不在任何 batches 里"))
            summary["unconfirmed"].append(iid)
            continue
        out_items[iid] = dict(done, kinds=kinds, value=item_value(item))
        summary["by_method"][done["method"]].append(iid)
    # 规则 4：用到的候选运行里，确认清单之外的项有不通过的记录（RUNTIME 项的余量检查等）
    for entry in ctx["runs"].dirs.values():
        per_item = records_mod.verdicts(entry["good"])
        for iid, e in sorted(per_item.items()):
            if e["status"] == "fail" and iid not in confirm:
                r = e["fail"][0]
                problems.append(f"候选运行 {entry['folder']} 里 {iid} 的检查不通过（{r.source}/{r.check}：{r.observed}），"
                                "这个版本不能接受")
    summary["batches"] = batch_records
    if problems:
        return None, problems, summary
    attested = {iid: {"reason": out_items[iid]["reason"], "attest_allowed": out_items[iid]["attest_allowed"]}
                for iid in summary["by_method"]["attest"]}
    record = {"format": FORMAT, "sha1": image.sha1, "manifest_sha256_confirmed": digest,
              "confirmed_by": who,
              "verify": {"exit_code": report["exit_code"], "failures": [[f["name"], f["severity"]] for f in report["failures"]]},
              "methods": {m: len(v) for m, v in summary["by_method"].items()},
              "attested": attested,
              "items": out_items, "batches": batch_records}
    return record, [], summary


def print_summary(summary, out):
    """accept 的输出：按方式列出确认了哪些项，人工声明的单独列，每份 batch 确认了哪些项。"""
    by = summary["by_method"]
    out.write(f"确认：运行记录 {len(by['run'])} 项、反汇编复核 {len(by['disasm'])} 项、人工声明 {len(by['attest'])} 项；"
              f"没确认 {len(summary['unconfirmed'])} 项\n")
    if by["attest"]:
        out.write(f"  人工声明的项（只限清单的 DD_ATTEST）：{', '.join(by['attest'])}\n")
    for n, b in enumerate(summary["batches"]):
        out.write(f"  batches[{n}]（{b.get('method')}，{b.get('evidence')}）确认了 {len(b['confirmed'])} 项"
                  + (f"：{', '.join(b['confirmed'][:40])}{' …' if len(b['confirmed']) > 40 else ''}" if b["confirmed"] else "") + "\n")


# ---------------------------------------------------------------- 交互确认

def ask(question, out, stdin=None):
    """在终端里问确认人。返回 (答复, 标准输入是不是终端)；没有输入（代理、脚本、重定向到空）时答复是 None。"""
    stdin = stdin or sys.stdin
    is_tty = bool(getattr(stdin, "isatty", lambda: False)())
    out.write(question)
    if hasattr(out, "flush"):
        out.flush()
    try:
        line = stdin.readline()
    except (OSError, ValueError):
        return None, is_tty
    if not line:
        return None, is_tty
    return line.strip(), is_tty


# ---------------------------------------------------------------- 事后复查

def audit(record_path, sig_file, layout_file, out=sys.stdout):
    """复查一份确认记录（tools/baseline/confirm/<版本名>.json，U1 修复 FF）。在 accept 那次的清单上跑（git checkout 那次提交，或者
    用 --tree 指向它的副本）：
      1. 现在的清单哈希等于记录里 accept 之后的哈希（manifest_sha256）；
      2. 按记录里 signatures.inc 的逐行改动（accept_edit）把清单还原成确认时的样子：改动只能是 DD_KNOWN_BUILD / DD_CANDIDATE_BUILD
         这几行，还原出来的哈希等于确认时的哈希（manifest_sha256_confirmed），也就是候选运行的记录里写的哈希；
      3. 证据文件还在的，sha256 和记录的一样；运行记录的目录还在的，按还原出来的清单重新核对一遍（记录的运行标识、SHA1、哈希、
         值），这一项仍然有自己的通过记录；
      4. 列出人工声明的项和理由。
    返回退出码：0 全部对得上；1 有对不上的；2 记录本身读不了、或者不是 FF 之后的格式。"""
    from . import manifest as manifest_mod
    from . import patch as patch_mod
    try:
        rec = json.loads(Path(record_path).read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        out.write(f"确认记录读不了：{e}\n")
        return 2
    if rec.get("format") != FORMAT:
        out.write(f"确认记录的格式是 {rec.get('format')}，FF 之前的记录没有确认时的哈希和逐行改动，只能核对证据的 sha256\n")
        return 2
    bad = []
    sig_text = Path(sig_file).read_text(encoding="utf-8")
    layout_text = Path(layout_file).read_text(encoding="utf-8") if layout_file and Path(layout_file).is_file() else None
    now = manifest_sha256_text(sig_text, layout_text)
    out.write(f"确认记录：{record_path}\n  版本 {rec.get('label')}，exe {rec.get('sha1')}，确认人 {rec.get('confirmed_by')}，"
              f"交互确认 {rec.get('confirmation', {}).get('interactive')}，时间 {rec.get('accepted_at')}\n")
    if now != rec.get("manifest_sha256"):
        bad.append(f"现在的清单哈希 {now[:12]}… 不是 accept 之后的 {str(rec.get('manifest_sha256'))[:12]}…：清单在 accept 之后改过，"
                   "在 accept 那次提交上复查（git checkout / git worktree），或者用 --tree 指向那次的副本")
    else:
        out.write(f"  清单哈希 = accept 之后的 {now[:12]}…：对得上\n")
    edits = rec.get("accept_edit") or []
    build_line = re.compile(r'^DD_(KNOWN|CANDIDATE)_BUILD\("[0-9a-fA-F]{40}", "[^"]*"\)\s*$')
    for e in edits:
        for ln in list(e.get("before", [])) + list(e.get("after", [])):
            if not build_line.match(ln):
                bad.append(f"accept 的改动里有不是 DD_KNOWN_BUILD / DD_CANDIDATE_BUILD 的行：{ln!r}")
    try:
        before = patch_mod.undo_edits(sig_text, edits)
    except ValueError as e:
        before = None
        bad.append(f"按记录的逐行改动还原不了确认时的 signatures.inc：{e}")
    confirmed_hash = None
    if before is not None:
        confirmed_hash = manifest_sha256_text(before, layout_text)
        if confirmed_hash != rec.get("manifest_sha256_confirmed"):
            bad.append(f"还原出来的清单哈希 {confirmed_hash[:12]}… 不是确认时的 {str(rec.get('manifest_sha256_confirmed'))[:12]}…")
        else:
            out.write(f"  按 {len(edits)} 处改动还原：确认时的清单哈希 {confirmed_hash[:12]}…，对得上（候选运行的记录绑定的就是它）\n")
    # 证据文件
    missing, changed, checked = [], [], 0
    for iid, item_rec in sorted((rec.get("items") or {}).items()):
        for f in item_rec.get("evidence", []):
            p = resolve_path(f["path"]) if not Path(f["path"]).is_file() else Path(f["path"])
            if p is None:
                missing.append(f["path"])
                continue
            checked += 1
            if sha256_file(p) != f["sha256"]:
                changed.append(f"{iid}：{f['path']}")
    if changed:
        bad.append(f"{len(changed)} 份证据文件的 sha256 和记录的不同：{changed[:4]}")
    out.write(f"  证据文件：核对 {checked} 份，sha256 不同 {len(changed)} 份，已经不在 {len(set(missing))} 份"
              + ("（build/ 清掉了；记录里的 sha256 仍可和别处的副本比对）" if missing else "") + "\n")
    # 运行记录按还原出来的清单重新核对
    if before is not None and confirmed_hash == rec.get("manifest_sha256_confirmed"):
        tmp = Path(sig_file).with_name(".audit_signatures.inc")
        tmp.write_text(before, encoding="utf-8")
        try:
            m = manifest_mod.load(str(tmp), str(layout_file))
        finally:
            tmp.unlink(missing_ok=True)

        class _Img:
            sha1 = rec.get("sha1")
        runs = RunEvidence(m, _Img(), confirmed_hash)
        redone, gone = 0, 0
        for iid, item_rec in sorted((rec.get("items") or {}).items()):
            if item_rec.get("method") != "run":
                continue
            parts = item_rec.get("dirs") or []
            if not all(resolve_path(p, want_dir=True) for p in parts):
                gone += 1
                continue
            why, _r = check_run(parts, m.items[iid], runs)
            redone += 1
            if why:
                bad.append(f"{iid}：按确认时的清单重新核对运行记录不通过：{why}")
        out.write(f"  运行记录：重新核对 {redone} 项，目录已经不在 {gone} 项\n")
    attested = rec.get("attested") or {}
    if attested:
        out.write(f"  人工声明 {len(attested)} 项：\n" + "".join(f"    {iid}：{a.get('reason')}\n" for iid, a in sorted(attested.items())))
    for b in bad:
        out.write(f"  不对：{b}\n")
    out.write(f"结论：{'对得上' if not bad else '有对不上的'}（退出码 {0 if not bad else 1}）\n")
    return 0 if not bad else 1
