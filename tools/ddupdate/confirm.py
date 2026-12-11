"""accept 的确认清单（U1 修复 FC 起；U1 修复 FF 按审核 C 的阻断 1 重写，规则是主线在 docs/u1/fix-brief-3.md 里定的）。

审核 C 的阻断 1：FC 的确认靠代用品，可以空洞地通过。运行日志按依赖表推出关键词、在任意一行做子串匹配，「停用 X」「不能核对」
这类行也算出现了主题；反汇编复核只看指令里有没有这个位移，任何函数里位移相同的指令都算，「是不是一条指令的开头」在没有异常
目录表项的地方从这个 RVA 本身开始解码、恒为真。照手册拿到的未知版本自检日志加上无关的指令，171 个 NONE 项全部确认，两个错值
被 accept。这里的规则：

  1. 绑定（同 FC）：清单文件带 exe 的 SHA1 和清单哈希（manifest_sha256），每一项带项名和生成模板时的值（RUNTIME 项还带依据的
     模式），accept 时都要和现在一样；同组升级和依据位置无法确认的项另在 verified_value 里写出核实到的值。
  2. 核实方式有四种（METHODS）。U1 第四轮修复 FH（审核 D）的原则：一种证据只有在「把值换成邻近的错值时它会不通过」时才算确认，
     区分不出时是 weak，只说明读得到（ADR 0035「证据的强度」）：
       run     候选运行的结构化核对记录（LAYOUT-RECORD，格式和校验在 records.py）。evidence 写 rig.py save-log 存下的日志目录
               （分号分隔，可以是几次候选运行）。每个目录整体核对：DDCore.log 开头有候选版本的横幅、运行标识和 exe SHA1 齐全、
               exe 是这个 exe；目录里每一条记录的运行标识、exe SHA1、清单哈希都和这次运行、当前清单一致，值等于当前清单里的值，
               检查名在覆盖表里，插件的记录带着插件自己的清单哈希。有一条不合格，整个目录不算（「日志本身有问题，其余结论不可信」）。
               这一项要有自己的、强度不是 weak 的通过记录（检查带 also 时同一次运行里那些项也通过）。没有子串匹配，没有关键词。
       disasm  反汇编复核：insns 列出读写这一项的指令 RVA，evidence 是反汇编文本，每条指令在文本里要有一行同时写着它的 RVA 和指令
               （dd_disasm.py 的输出，空格不算，审核 D 的 D1-N5）。指令只认清单把这一项关联到的函数（associated_functions：这一项
               自己的依据所在的函数和依据的起点函数、DD_FUNC 点名的特征码或 RUNTIME 项、同组的特征码和 RUNTIME 项的这些函数），
               指令边界按从函数入口开始的线性反汇编判定（有异常目录表项的函数从每个分块的起点，没有表项的叶函数从清单给出的入口
               解码到第一条 ret/jmp）。没有关联函数的项不能用反汇编复核。指令要按类型带着这一项的值（check_insn，审核 D 的 D1-S2
               收紧）：OFFSET 是内存操作数的位移，访问宽度等于 DD_FIELDS 登记的宽度（1、2、4、8 字节的字段要相等，更宽的字段不能超出），
               不认 call、jmp、nop、lea 和带索引寄存器的操作数；SLOT 是 8 字节的内存读写，位移等于槽号 * 8，同样不认 call、jmp、nop 和
               带索引的操作数；SIZE 是立即数或 lea 的位移（按 [基址+大小] 访问内存的指令说明的是对象之外的字段，不算），COUNT / CONST /
               ENUM 是立即数，这几种不认目的操作数在栈上的指令；基址不能是 rsp、作帧指针的 rbp、rip，调整 rsp 的指令不算。值是 0、1、4、8
               的项不能用反汇编复核（任何解引用、和 0 的比较、指针步长都带着这些值）。原型项（Proto*）和 TABLE 项不能用反汇编复核。
               同组升级、依据位置无法确认的项和位置型项（DD_POSITIONAL，审核 D 的 D1-S3）：引用的指令不能落在这一项任何依据的命中
               范围里，而且要在依据所在函数以外的关联函数里（例如依据在复制构造里，就引用构造函数、读写它的别的函数）；没有这样的
               函数时只能用候选运行的记录。
               近邻错值（U1 第四轮修复续 FJ，审核 D 的 D1-S2 留下的余量）：这一项能引用的函数里（同组升级时同样去掉依据所在的函数
               和命中范围），把值换成邻近的错值（±1、±2、±4、±8、两倍、一半）时只要也找得到合格的指令，反汇编复核就区分不出错值，
               不算确认（模板里也不列 disasm）。只管按立即数核对的 SIZE、COUNT、CONST、ENUM（SIZE 另认 lea 的位移）：审核 D 的
               ClassIdCap 换成 0x48、EffectNameCap 换成 0x38/0x44/0x48 都是这样。OFFSET、SLOT 不在这条规则里（相邻字段本来就按同样的
               宽度访问，见 ADR 0035「局限」）。
               宽度核对（U1 第四轮修复续 FJ，主线在 fix-brief-5.md 的决定）：宽度项（SIZE，值是 1、2、4、8，DD_FIELDS 里是某些字段的
               宽度）不按上面的立即数规则，改按访问宽度核对。能引用的指令只有「用这个宽度登记的字段自己的运行时依据读偏移的那条
               指令」：字段是 RUNTIME、不是位置型、在这个 exe 上依据成立，依据读的是这条指令的内存位移（mul 1），而且从指令开头到
               位移之前的字节（前缀、REX、操作码、ModRM）在依据的模式里都不是通配，所以依据成立就说明游戏按这个操作数大小访问
               这个字段（mov r32 / mov r64、movss / movsd、inc dword 的编码不同）。指令的内存操作数大小要等于这一项的值；把值换成
               邻近的宽度（2、4、8）时同一条指令不通过，别的指令不认（同一个位移上 8 字节的访问多半是别的对象，例如 Hero 自己 +0x1320
               的字段，所以不能在关联函数里随便找）。字段经 DD_FIELDS 和宽度项关联，不要求在同一个组里。
       proto   原型检查（只给原型项，审核 D 的 D2-B2）：按 DD_PROTO 在 exe 上核对函数用到的参数寄存器和栈参数（proto.py），evidence
               不用写。清单给不出函数入口的原型项（ProtoStdFuncDoCall：游戏调用我们）不能用。
       attest  人工声明：只限清单里 DD_ATTEST 标了的项，reason 写明核实了什么（不能照抄清单的说明），evidence 可以不写。accept 的
               输出和确认记录里单独列出。
  3. 一份证据确认一组项（batches）：
       run     items 可以用 * 通配，组里每一项照样要在这份证据里有自己的记录，没有的不算确认；
       attest  成批的人工声明（U1 第四轮修复续 FJ）：items 逐项写名字（不认通配），全部是 DD_ATTEST 的项，而且在同一个结构
               （DD_STRUCT 的字段、宽度项、大小项）或同一个 DD_GROUP 里，共用 reason 一段理由（不能照抄任何一项清单的说明）。
               确认记录、accept 的输出照样逐项列出，另记这一项来自哪份 batch。
     accept 打印每份 batch 确认了哪些项。
  4. 不通过的记录（审核 D 的 D1-B1 起）：确认清单里出现过的全部候选运行目录（batches 和逐项写的 run）里，任何一项有不通过的记录，
     这一项都不能用任何方式确认（run、disasm、proto、attest 都不行），accept 拒绝，回到 06 第 3 步；确认清单之外的项（RUNTIME 项的
     余量检查等）有不通过的记录时整个版本不接受。
  5. 接受时记下确认人（guest 的 git 身份）、是否经交互确认、时间、verify 的结论、每一项的核实方式、证据和 sha256、用到的全部候选
     运行目录；accept 把候选记录换成 DD_KNOWN_BUILD 以后清单哈希会变，确认记录同时存确认时（换之前）和接受后的哈希，以及
     signatures.inc 的逐行改动，事后用 audit 复查（ADR 0035「确认机制」）。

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

from . import proto as proto_mod
from . import records as records_mod
from .fingerprint import engine
from .manifest import PROJECT, ROOT

FORMAT = 3
METHODS = {
    "run": "候选运行的结构化核对记录（LAYOUT-RECORD）：evidence 写 rig.py save-log 存下的日志目录，分号分隔（可以是几次候选运行）",
    "disasm": "反汇编复核：insns 列出这一项关联到的函数里读写它的指令 RVA（十六进制），evidence 是反汇编文本（每条指令一行，写着 RVA 和指令）",
    "proto": "原型检查（只给原型项）：按 DD_PROTO 在 exe 上核对函数用到的参数寄存器和栈参数，evidence 不用写",
    "attest": "人工声明：只限清单里 DD_ATTEST 标了的项，reason 写明核实了什么、为什么可以接受（不能照抄清单的说明）",
}
BATCH_METHODS = ("run", "attest")
WIDTH_VALUES = (1, 2, 4, 8)
WILDCARD = re.compile(r"[*?\[]")
LINEAR_LIMIT = 0x1000
MIN_REASON = 8


def manifest_sha256(sig_file, layout_file):
    """清单的内容哈希（signatures.inc、layout.inc，换行统一成 LF）；和 records.py、xmake/native.lua 的 dd.manifest_hash 规则编进 DDCore
    和测试插件的是同一个算法。"""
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


def _stack_mem(mem, frame):
    return mem.base == X86_REG_RSP or (mem.base == X86_REG_RBP and frame)


def _stack_dest(ins, frame):
    """目的操作数（第一个）是栈上的内存：mov byte ptr [rsp+71h], 1 这类是在写局部变量，立即数说明不了对象（审核 D 的 D1-S2）。"""
    ops = ins.operands
    return bool(ops) and ops[0].type == X86_OP_MEM and _stack_mem(ops[0].mem, frame)


SMALL_VALUES = (0, 1, 4, 8)
NOT_OFFSET_EVIDENCE = ("call", "jmp")


def field_widths(manifest):
    """DD_FIELDS 登记的宽度：{清单项: 字节数}（算不出的不列）。"""
    out = {}
    for s in manifest.structs.values():
        for iid, width, _line in s.fields:
            w = manifest.width(width)
            if isinstance(w, int):
                out[iid] = w
    return out


def check_insn(item, ins, frame, width=None):
    """一条指令是不是按这一项的类型带着它的值（规则见文件开头）。width 是 DD_FIELDS 登记的宽度（OFFSET 项核对访问宽度）。
    返回问题或 None。"""
    value = item.value
    text = f"{ins.mnemonic} {ins.op_str}"
    m = ins.mnemonic
    mems = [op for op in ins.operands if op.type == X86_OP_MEM]
    imms = [op.imm for op in ins.operands if op.type == X86_OP_IMM]

    def object_base(mem):
        if mem.base == X86_REG_RIP or mem.base == 0:
            return False
        if _stack_mem(mem, frame):
            return False
        return True

    def imm_equal(v):
        return any(i == v or (i & 0xFFFFFFFFFFFFFFFF) == (v & 0xFFFFFFFFFFFFFFFF) or (i & 0xFFFFFFFF) == (v & 0xFFFFFFFF)
                   for i in imms)

    def bad(why):
        return f"{ins.address:X}（{text}）不能当 {item.id} 的证据：{why}"

    if item.type in ("OFFSET", "SLOT"):
        disp = value if item.type == "OFFSET" else value * 8
        if m in NOT_OFFSET_EVIDENCE or m.startswith("nop") or (item.type == "OFFSET" and m == "lea"):
            return bad(f"{m} 的内存操作数不是读写这个字段（虚表调用、跳转、填充、取地址；审核 D 的 D1-S2）")
        hits = [op for op in mems if op.mem.disp == disp and object_base(op.mem)]
        if not hits:
            return bad(f"没有位移 {disp:#x}、基址是对象指针（不是 rsp、作帧指针的 rbp、rip）的内存操作数")
        plain = [op for op in hits if op.mem.index == 0]
        if not plain:
            return bad("内存操作数带索引寄存器（数组下标、字符串循环里的访问，说明不了这个字段；审核 D 的 D1-S2）")
        want = 8 if item.type == "SLOT" else width
        if want in (1, 2, 4, 8) and not any(op.size == want for op in plain):
            return bad(f"访问宽度 {plain[0].size} 字节，{'虚表槽是 8 字节' if item.type == 'SLOT' else f'DD_FIELDS 登记的宽度是 {want} 字节'}")
        if want and want > 8 and not any(op.size <= want for op in plain):
            return bad(f"访问宽度 {plain[0].size} 字节超出 DD_FIELDS 登记的 {want} 字节")
        return None
    if _writes_rsp(ins):
        return bad("调整 rsp 的指令")
    if _stack_dest(ins, frame):
        return bad("目的操作数在栈上（写局部变量的立即数说明不了对象；审核 D 的 D1-S2）")
    if item.type == "SIZE":
        if imm_equal(value):
            return None
        if m == "lea" and any(op.mem.disp == value and object_base(op.mem) and op.mem.index == 0 for op in mems):
            return None
        return bad(f"没有立即数或 lea 的位移 {value:#x}（[基址+大小] 访问内存的指令说明的是对象之外的字段，不算）")
    if imm_equal(value):   # COUNT、CONST、ENUM
        return None
    return bad(f"没有立即数 {value:#x}")


# ---------------------------------------------------------------- 宽度核对（U1 第四轮修复续 FJ）

def width_fields(manifest, iid):
    """DD_FIELDS 里宽度就是这一项（单独一个名字，不是表达式）的字段，按登记的次序。"""
    out = []
    for s in manifest.structs.values():
        for fid, width, _line in s.fields:
            if width == iid and fid not in out:
                out.append(fid)
    return out


def is_width_item(manifest, item):
    """宽度项：SIZE，值是 1、2、4、8，DD_FIELDS 里至少一个字段用它当宽度。"""
    return (getattr(item, "type", None) == "SIZE" and isinstance(item.value, int) and item.value in WIDTH_VALUES
            and bool(width_fields(manifest, item.id)))


def width_insns(image, manifest, report, dis, iid):
    """宽度核对能引用的指令（规则见文件开头）：{RVA: {"field", "evidence", "insn", "size", "function", "pattern"}}，RVA 是指令的开头。
    只取用这个宽度登记、是 RUNTIME、不是位置型、在这个 exe 上依据成立的字段，依据读的是一条指令的内存位移（mul 1），从指令开头到
    位移之前的字节在模式里都不是通配。"""
    out = {}
    layout = report.get("layout", {})
    for fid in width_fields(manifest, iid):
        field_item = manifest.items.get(fid)
        rec = layout.get(fid, {})
        if field_item is None or field_item.check != "RUNTIME" or fid in manifest.positional or rec.get("status") != "ok":
            continue
        for ev, er in zip(field_item.evidence, rec.get("evidence", [])):
            hit = er.get("hit")
            if er.get("status") != "ok" or hit is None or ev.read in ("NONE", "REL32", "DEREF_U32") or ev.mul != 1:
                continue
            func = image.enclosing_function(hit)
            if func is None and ev.origin in ("VSLOT", "VSLOT_VALUE"):
                func = er.get("origin")
            if func is None:
                continue
            pos = hit + ev.at
            _ranges, decoded, frame = dis.function(func)
            starts = [a for a in decoded if a <= pos < a + decoded[a].size]
            if not starts:
                continue
            ins = decoded[starts[0]]
            toks = ev.pattern.split()
            if ins.address < hit or pos - hit >= len(toks) or any(toks[k] == "??" for k in range(ins.address - hit, pos - hit)):
                continue
            if ins.mnemonic in ("lea",) + NOT_OFFSET_EVIDENCE or ins.mnemonic.startswith("nop"):
                continue
            mems = [op for op in ins.operands if op.type == X86_OP_MEM and op.mem.disp == er.get("captured") and op.mem.index == 0
                    and op.mem.base not in (0, X86_REG_RIP) and not _stack_mem(op.mem, frame)]
            if not mems:
                continue
            out[ins.address] = {"field": fid, "evidence": ev.index, "insn": f"{ins.mnemonic} {ins.op_str}", "size": mems[0].size,
                                "function": func, "pattern": ev.pattern, "_ins": ins}
    return out


def check_width(path, item, insns, cands, fields=()):
    """宽度核对（规则 2 的宽度核对）。返回 (问题或 None, 指令记录)。"""
    if not cands:
        return (f"{item.id} 是宽度项，但用它登记宽度的字段（{', '.join(fields)}）没有一条能核对宽度的运行时依据指令（字段要是 RUNTIME、"
                "不是位置型、依据成立，依据读的是指令的内存位移、操作码不是通配），不能用反汇编复核"), None
    if not insns:
        return "disasm 要在 insns 里列出读写这一项的指令 RVA", None
    lines = Path(path).read_text(encoding="utf-8", errors="replace").splitlines()
    out = []
    listed = "、".join(f"{a:X} {c['insn']}（{c['field']}，{c['size']} 字节）" for a, c in sorted(cands.items())[:6])
    for raw in insns:
        try:
            rva = int(str(raw), 16)
        except ValueError:
            return f"insns 里的 {raw!r} 不是十六进制 RVA", None
        c = cands.get(rva)
        if c is None:
            return (f"{rva:X} 不是用 {item.id} 登记宽度的字段自己的运行时依据读偏移的那条指令：宽度项只认这些指令（别处同一个位移的访问"
                    f"可能是别的对象的字段），能用的是 {listed}"), None
        if not _evidence_line(lines, rva, c["_ins"]):
            return f"证据 {path} 里没有一行同时写着 {rva:X} 和指令「{c['insn']}」", None
        if c["size"] != item.value:
            return (f"{rva:X}（{c['insn']}）不能当 {item.id} 的证据：{c['field']} 的依据这条指令的访问宽度是 {c['size']} 字节，清单的值是"
                    f" {item.value}"), None
        out.append({"rva": f"{rva:X}", "insn": c["insn"], "function": f"{c['function']:X}",
                    "why_associated": [f"宽度核对：{c['field']} 的依据 {c['evidence']}（模式 {c['pattern']}），访问 {c['size']} 字节"]})
    return None, out


IMM_TYPES = ("SIZE", "COUNT", "CONST", "ENUM")


def neighbor_values(v):
    """近邻错值（U1 第四轮修复续 FJ）：±1、±2、±4、±8、两倍、一半（正数、不等于 v）。"""
    return sorted({x for x in (v - 8, v - 4, v - 2, v - 1, v + 1, v + 2, v + 4, v + 8, v * 2, v // 2) if x > 0 and x != v})


def imm_ambiguity(item, funcs, avoid, dis):
    """近邻错值规则（U1 第四轮修复续 FJ）：按立即数核对的项（IMM_TYPES，不是宽度项）把值换成近邻错值时，这些函数里（不算 avoid
    范围）有没有 check_insn 认的指令。返回 {近邻值: 第一条合格指令的 RVA}；空表示区分得出。OFFSET、SLOT 不在这条规则里（见 ADR 0035
    「局限」）。"""
    if item.type not in IMM_TYPES or not isinstance(item.value, int):
        return {}
    import types  # noqa: PLC0415
    probes = {n: types.SimpleNamespace(id=item.id, type=item.type, value=n) for n in neighbor_values(item.value)}
    found = {}
    for entry in sorted(funcs):
        _ranges, decoded, frame = dis.function(entry)
        for rva in sorted(decoded):
            ins = decoded[rva]
            if any(b < rva + ins.size and rva < e for b, e in avoid):
                continue
            vals = set()
            for op in ins.operands:
                if op.type == X86_OP_IMM:
                    vals |= {op.imm, op.imm & 0xFFFFFFFFFFFFFFFF, op.imm & 0xFFFFFFFF}
                elif op.type == X86_OP_MEM and ins.mnemonic == "lea":
                    vals.add(op.mem.disp)
            for n in probes:
                if n not in found and n in vals and check_insn(probes[n], ins, frame) is None:
                    found[n] = rva
    return found


def disasm_allowed(item, funcs):
    """这一项能不能用反汇编复核。返回问题或 None。"""
    if item.type == "TABLE":
        return "TABLE 项不能用反汇编复核（用候选运行的记录，或者清单允许时人工声明）"
    if is_proto(item):
        return "原型项不能用反汇编复核：call 指令、函数入口看不出参数个数（用 proto 原型检查，或者清单允许时人工声明）"
    if isinstance(item.value, int) and item.value in SMALL_VALUES:
        return (f"值是 {item.value} 的项不能用反汇编复核（0、1、4、8 在任何解引用、比较、指针步长里都有，带着它说明不了这一项；"
                "审核 D 的 D1-S2）")
    if not funcs:
        return ("清单没有把这一项关联到任何函数（它没有依据、不在有特征码或 RUNTIME 项的组里、也没有 DD_FUNC），不能用反汇编复核")
    return None


def disasm_scope(image, manifest, report, iid, kinds, funcs):
    """反汇编复核能引用的函数和要避开的范围（审核 D 的 D1-S3）。同组升级、依据位置无法确认的项（kinds 有 group、unconfirmed）和位置
    型项（DD_POSITIONAL）：依据在这里不可信，用依据自己命中的那条指令确认就是循环论证。去掉这一项依据所在的函数（命中位置和起点的
    函数），并且不认落在依据命中范围 [命中, 命中 + 模式长度) 里的指令。返回 (函数 {入口: 来源}, 范围 [(起, 止)], 说明或 None)。"""
    item = manifest.items[iid]
    if not (set(kinds) & {"group", "unconfirmed"} or iid in manifest.positional):
        return funcs, [], None
    own = {entry for entry, _why in _evidence_functions(image, manifest, report, iid)}
    ranges = []
    for ev, er in zip(item.evidence, report.get("layout", {}).get(iid, {}).get("evidence", [])):
        if er.get("hit") is not None:
            ranges.append((er["hit"], er["hit"] + len(ev.pattern.split())))
    kept = {f: why for f, why in funcs.items() if f not in own}
    note = ("同组升级、依据位置无法确认、位置型的项：反汇编复核只认依据所在函数（"
            + "、".join(f"{f:X}" for f in sorted(own)) + "）以外的关联函数，并且不认依据命中范围里的指令")
    return kept, ranges, note


def _evidence_line(lines, rva, ins):
    """反汇编文本里有没有一行同时写着这个 RVA 和这条指令（审核 D 的 D1-N5：原来只要文本里有这个 RVA 的十六进制子串）。"""
    pat = re.compile(rf"(?<![0-9A-F]){rva:X}(?![0-9A-F])")
    want = f"{ins.mnemonic}{ins.op_str}".replace(" ", "").lower()
    return any(pat.search(ln.upper()) and want in ln.replace(" ", "").lower() for ln in lines)


def check_disasm(path, item, insns, image, dis, funcs, widths=None, avoid=()):
    """反汇编复核（规则 2）。返回 (问题或 None, 指令记录)。"""
    why = disasm_allowed(item, funcs)
    if why:
        return why, None
    if not insns:
        return "disasm 要在 insns 里列出读写这一项的指令 RVA", None
    lines = Path(path).read_text(encoding="utf-8", errors="replace").splitlines()
    out = []
    for raw in insns:
        try:
            rva = int(str(raw), 16)
        except ValueError:
            return f"insns 里的 {raw!r} 不是十六进制 RVA", None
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
        if any(b < ins.address + ins.size and ins.address < e for b, e in avoid):
            return (f"{rva:X} 落在 {item.id} 自己依据的命中范围里：同组升级、依据位置无法确认、位置型的项不能用依据命中的那条指令确认"
                    "（循环论证，审核 D 的 D1-S3）"), None
        if not _evidence_line(lines, rva, ins):
            return f"证据 {path} 里没有一行同时写着 {rva:X} 和指令「{ins.mnemonic} {ins.op_str}」", None
        why = check_insn(item, ins, frame, (widths or {}).get(item.id))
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
    if e["status"] == "needs_also":
        return f"{item.id} 的通过记录要同一次运行里 {', '.join(e.get('also', []))} 也通过才算（覆盖表的 also）", None
    if e["status"] != "pass":
        return f"{item.id} 只有弱检查的通过记录，不算确认", None
    where = {id(r): p for p, r in good}
    picked = [r for r in e["counted"] if (r.item, r.source, r.check) in {(c.item, c.source, c.check) for c in strong}]
    return None, {"evidence": evidence,
                  "records": [{"dir": where.get(id(r)), "file": r.file, "line": r.line, "run": r.run, "source": r.source,
                               "check": r.check, "scene": r.scene, "observed": r.observed} for r in picked[:3]]}


# ---------------------------------------------------------------- 一项的核对

def split_parts(text):
    return [x.strip() for x in str(text or "").split(";") if x.strip()]


def check_source(source, item, ctx, kinds=()):
    """一个证据来源（method、evidence、insns、reason）对一项的核对。kinds 是这一项要确认的原因（none、group、unconfirmed）。
    返回 (问题, 记录)。"""
    method = str(source.get("method", "")).strip()
    if method not in METHODS:
        return f"method 只能是 {'、'.join(METHODS)}（写的是 {method!r}）", None
    parts = split_parts(source.get("evidence"))
    if method == "run":
        if not parts:
            return "run 要在 evidence 里写候选运行的日志目录", None
        why, rec = check_run(parts, item, ctx["runs"])
        return why, (dict(rec, method="run", dirs=parts) if rec else None)
    if method == "proto":
        if not is_proto(item):
            return "proto 只给原型项（Proto*）", None
        return proto_mod.check(ctx["image"], ctx["cs"], ctx["manifest"], ctx["report"], item)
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
    cands = ctx["width"](item.id)
    if cands is not None:
        why, insns = check_width(files[0]["_p"], item, source.get("insns") or [], cands, width_fields(ctx["manifest"], item.id))
        if why:
            return why, None
        return None, {"method": "disasm", "width": True, "insns": insns,
                      "evidence": [{k: v for k, v in f.items() if k != "_p"} for f in files]}
    funcs, avoid, _note = ctx["scope"](item.id, kinds)
    full = ctx["funcs"](item.id)
    if not funcs and full and disasm_allowed(item, full) is None:
        return (f"{_note}；{item.id} 的关联函数都是它自己依据所在的函数，只能用候选运行的记录确认（审核 D 的 D1-S3）"), None
    for raw in source.get("insns") or []:
        try:
            rva = int(str(raw), 16)
        except ValueError:
            continue
        for f in sorted(set(full) - set(funcs)):
            if any(b <= rva < e for b, e in ctx["dis"].function(f)[0]):
                return (f"{rva:X} 在 {item.id} 自己依据所在的函数 {f:X} 里：同组升级、依据位置无法确认、位置型的项要引用依据所在函数以外的"
                        "关联函数里的指令（用依据自己命中的那条指令确认是循环论证，审核 D 的 D1-S3）"), None
    why, insns = check_disasm(files[0]["_p"], item, source.get("insns") or [], ctx["image"], ctx["dis"], funcs, ctx["widths"], avoid)
    if why:
        return why, None
    amb = ctx["ambiguity"](item, kinds)
    if amb:
        return (f"{item.id} 按立即数核对：能引用的函数里把值换成邻近的错值 "
                + "、".join(f"{n:#x}（{a:X}）" for n, a in sorted(amb.items())[:4])
                + " 也找得到合格的指令，反汇编复核区分不出错值，不算确认（U1 第四轮修复续 FJ，审核 D 的 D1-S2 留下的余量）"), None
    return None, {"method": "disasm", "insns": insns, "evidence": [{k: v for k, v in f.items() if k != "_p"} for f in files]}


def allowed_methods(item, funcs, proto_functions=None, scope_note=None, width=None, ambiguous=None):
    """模板里给确认人看的：这一项能用哪几种方式。funcs 是按 disasm_scope 筛过的关联函数，proto_functions 是 proto.describe 的结果，
    width 是宽度项的 width_insns 结果（不是宽度项时 None），ambiguous 是 imm_ambiguity 的结果（非空时不列 disasm）。"""
    can = {}
    if item.id in records_mod.DERIVED:
        can["run"] = [f"由 {records_mod.DERIVED[item.id].split()[0]}… 等项推出（它们全部通过才算）"]
    elif item.id not in records_mod.NOT_CHECKABLE:
        strong = [c for c in records_mod.COVERAGE if c.item == item.id and c.strength != "weak" and c not in records_mod.RUNTIME_EXTRA]
        if strong:
            can["run"] = [f"{c.scene} {c.source}/{c.check}（{c.strength}）：{c.how}"
                          + (f"（同一次运行里 {', '.join(c.also)} 也要通过）" if c.also else "") for c in strong]
    if width is not None:
        fit = {a: c for a, c in width.items() if c["size"] == item.value}
        if fit:
            can["disasm"] = ["宽度核对：只认用这个宽度登记的字段自己的运行时依据读偏移的那条指令，访问宽度要等于值（规则见 confirm.py）"] + [
                f"{a:X} {c['insn']}（函数 {c['function']:X}；{c['field']} 的依据 {c['evidence']}，{c['size']} 字节）" for a, c in sorted(fit.items())]
    elif disasm_allowed(item, funcs) is None and not ambiguous:
        can["disasm"] = ([scope_note] if scope_note else []) + [f"{entry:X}：{'；'.join(why[:2])}" for entry, why in sorted(funcs.items())[:12]]
    if proto_functions:
        can["proto"] = proto_functions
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

    def scope(iid, kinds):
        return disasm_scope(image, manifest, report, iid, kinds, funcs(iid))

    dis = Disassembly(image, cs)
    width_cache = {}
    amb_cache = {}

    def ambiguity(item, kinds=()):
        """imm_ambiguity（按这一项要确认的原因筛过的函数和范围），按 (项, 值, 原因) 缓存。"""
        key = (item.id, item.value, tuple(sorted(kinds)))
        if key not in amb_cache:
            if item.type not in IMM_TYPES or (item.id in manifest.items and width(item.id) is not None):
                amb_cache[key] = {}
            else:
                fs, avoid, _note = scope(item.id, kinds)
                amb_cache[key] = imm_ambiguity(item, fs, avoid, dis)
        return amb_cache[key]

    def width(iid):
        """宽度项的 width_insns（缓存），不是宽度项时 None。"""
        if iid not in width_cache:
            item = manifest.items.get(iid)
            width_cache[iid] = width_insns(image, manifest, report, dis, iid) if item is not None and is_width_item(manifest, item) else None
        return width_cache[iid]

    digest = manifest_sha256(sig_file, layout_file)
    return {"image": image, "dis": dis, "funcs": funcs, "scope": scope, "runs": RunEvidence(manifest, image, digest), "width": width,
            "ambiguity": ambiguity,
            "digest": digest, "cs": cs, "manifest": manifest, "report": report, "widths": field_widths(manifest)}


def can_confirm(item, kinds, ctx):
    """这一项（按这些原因要确认时）能用哪几种方式（模板的 can），给模板和 no_method_items 用。"""
    funcs, _avoid, note = ctx["scope"](item.id, kinds)
    protos = proto_mod.describe(ctx["image"], ctx["manifest"], ctx["report"], item) if is_proto(item) else None
    amb = ctx["ambiguity"](item, kinds) if disasm_allowed(item, funcs) is None else {}
    return allowed_methods(item, funcs, protos, note, ctx["width"](item.id), amb)


def template(report, manifest, image, label, confirm, sig_file, layout_file):
    ctx = _context(report, manifest, image, sig_file, layout_file)
    items = {}
    for iid, why in sorted(confirm.items()):
        item = manifest.items[iid]
        kinds = sorted({k for k, _w in why})
        can = can_confirm(item, kinds, ctx)
        entry = {"why": [w for _k, w in why], "kinds": kinds, "type": item.type, "value": item_value(item),
                 "can": can or {"注意": "这一项现在没有能用的核实方式（覆盖表里只有弱检查、反汇编复核用不上、不是原型项、清单没有允许"
                                       "人工声明），accept 接受不了，要先补检查或改清单" + ("（DDCore 按它写游戏内存，见 records.WRITABLE）"
                                                                         if iid in records_mod.WRITABLE else "")},
                 "method": "", "evidence": "", "insns": [], "reason": ""}
        if item.check == "RUNTIME":
            entry["patterns"] = item_patterns(item)
        funcs_, _avoid, _note = ctx["scope"](iid, kinds)
        if disasm_allowed(item, funcs_) is None and ctx["width"](iid) is None:
            amb = ctx["ambiguity"](item, kinds)
            if amb:
                entry["不能反汇编复核"] = ("关联函数里把值换成邻近的错值 " + "、".join(f"{n:#x}（{a:X}）" for n, a in sorted(amb.items())[:4])
                                    + " 也找得到合格的指令，区分不出错值（confirm.py 的近邻错值规则）")
        if set(kinds) & {"group", "unconfirmed"}:
            entry["verified_value"] = ""
        items[iid] = entry
    attestable = [iid for iid, e in items.items() if "attest" in e["can"]]
    return {"tool": "dd_update accept 的确认清单（U1 修复 FF，审核 C 的阻断 1；U1 第四轮修复 FH，审核 D）", "format": FORMAT, "sha1": image.sha1,
            "label": label, "manifest_sha256": ctx["digest"],
            "verify": {"exit_code": report["exit_code"], "failures": [[f["name"], f["severity"]] for f in report["failures"]]},
            "methods": METHODS,
            "说明": ("每项从 can 列出的方式里选一种写进 method：run 在 evidence 写候选运行的日志目录（rig.py save-log 存下的，分号分隔），"
                     "disasm 在 evidence 写反汇编文本（每条指令一行，写着 RVA 和指令）、在 insns 列出关联函数里读写这一项的指令 RVA，"
                     "proto（原型项）不用写 evidence，attest 在 reason 写明核实了什么。确认清单里出现的候选运行目录里，任何一项有不通过的"
                     "记录，这一项用什么方式都不能确认。"
                     "kinds 有 group 或 unconfirmed 的项还要在 verified_value 里写出核实到的值。几项共用一份候选运行的日志时写进 "
                     "batches（method run，items 可以用 * 通配，每一项照样要有自己的记录）；同一个结构或组里允许人工声明的几项可以"
                     "共用一段理由，写进 batches（method attest，items 逐项写名字，reason 写核实了什么；attest_groups 是按结构、组分好"
                     "的建议）。value、patterns、sha1、manifest_sha256 不要改：清单或值变了要重新生成模板。规则见 tools/ddupdate/confirm.py"),
            "items": items,
            "attest_groups": attest_suggestions(manifest, attestable),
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
    # 规则 4（审核 D 的 D1-B1）：确认清单里出现过的全部候选运行目录先读进来，不管它们是被哪一项、哪份 batch 用的
    used_dirs = []
    for source in list(batches) + [e for e in items.values() if isinstance(e, dict)]:
        if isinstance(source, dict) and str(source.get("method", "")).strip() == "run":
            for part in split_parts(source.get("evidence")):
                folder = resolve_path(part, want_dir=True)
                if folder is not None and (folder / records_mod.SOURCES["DDCore"]).is_file():
                    ctx["runs"].load(folder)
                    used_dirs.append(part)
    usable = set()
    for n, b in enumerate(batches):
        if not isinstance(b, dict) or not b.get("items"):
            problems.append(f"batches[{n}]：要有 method、items 和 evidence（run）或 reason（attest）")
            b = {}
        elif str(b.get("method", "")).strip() not in BATCH_METHODS:
            problems.append(f"batches[{n}]：batch 的 method 只能是 {'、'.join(BATCH_METHODS)}（disasm 要逐项列指令）")
        elif str(b.get("method", "")).strip() == "attest":
            why, unit = check_attest_batch(b, manifest)
            if why:
                problems.append(f"batches[{n}]：{why}")
            else:
                usable.add(n)
                b = dict(b, unit=unit)
        else:
            usable.add(n)
        batch_records.append({"method": b.get("method"), "evidence": b.get("evidence"), "items": b.get("items"), "confirmed": []}
                             | ({"unit": b["unit"], "reason": b.get("reason")} if b.get("unit") else {}))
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
            why, rec = check_source(entry, item, ctx, kinds)
            if rec:
                done = dict(rec, via="item")
            else:
                tried.append(why)
        if done is None:
            for n, b in enumerate(batches):
                if n not in usable:
                    continue
                if str(b.get("method", "")).strip() == "attest":
                    if iid not in [str(p) for p in b.get("items") or []]:
                        continue
                elif not any(fnmatch.fnmatchcase(iid, str(p)) for p in b.get("items") or []):
                    continue
                why, rec = check_source(b, item, ctx, kinds)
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
    # 规则 4（审核 D 的 D1-B1）：用到的候选运行里有不通过的记录。确认清单里的项不能用任何方式确认（原来只查用 run 确认的项，改写成
    # disasm、attest 就绕过了自己的 FAIL）；确认清单之外的项（RUNTIME 项的余量检查等）整个版本不接受
    failed_items = fail_records(ctx["runs"].dirs.values())
    for iid, (folder, r) in sorted(failed_items.items()):
        if iid in confirm:
            how = out_items.get(iid, {}).get("method")
            problems.append(f"{iid}：候选运行 {folder} 里有不通过的记录（{r.file}:{r.line} {r.source}/{r.check}：{r.observed}），"
                            f"有不通过的记录时这一项不能用任何方式确认（{'写的是 ' + how + '，' if how else ''}run、disasm、proto、attest 都不行）。"
                            "这一项多半真的变了，回到 06 第 3 步核对它")
            if iid in out_items:
                summary["by_method"][out_items[iid]["method"]].remove(iid)
                summary["unconfirmed"].append(iid)
                del out_items[iid]
        else:
            problems.append(f"候选运行 {folder} 里 {iid} 的检查不通过（{r.source}/{r.check}：{r.observed}），这个版本不能接受")
    summary["batches"] = batch_records
    summary["attest_declarations"] = attest_declarations(out_items)
    if problems:
        return None, problems, summary
    attested = {iid: {"reason": out_items[iid]["reason"], "attest_allowed": out_items[iid]["attest_allowed"], "via": out_items[iid]["via"]}
                for iid in summary["by_method"]["attest"]}
    record = {"format": FORMAT, "sha1": image.sha1, "manifest_sha256_confirmed": digest,
              "confirmed_by": who,
              "verify": {"exit_code": report["exit_code"], "failures": [[f["name"], f["severity"]] for f in report["failures"]]},
              "methods": {m: len(v) for m, v in summary["by_method"].items()},
              "attested": attested, "attest_declarations": summary["attest_declarations"],
              "items": out_items, "batches": batch_records,
              "run_dirs": sorted(set(used_dirs))}
    return record, [], summary


def attest_units(manifest):
    """成批人工声明的单位（规则 3）：{"struct:<结构>" 或 "group:<组>": 成员集合}。结构的成员是 DD_FIELDS 的字段、字段的宽度项（单独
    一个名字的宽度）和结构的大小项；组的成员是 DD_GROUP 列的项。"""
    from .manifest import width_names  # noqa: PLC0415
    units = {}
    for sid, st in manifest.structs.items():
        members = set()
        if st.size and st.size != "NONE":
            members.add(st.size)
        for fid, width, _line in st.fields:
            members.add(fid)
            if isinstance(width, str):
                members.update(width_names(width))
        units[f"struct:{sid}"] = members
    for gid, group in manifest.groups.items():
        units[f"group:{gid}"] = set(group.members)
    return units


def check_attest_batch(b, manifest):
    """成批的人工声明（规则 3）：items 逐项写名字、都允许人工声明、在同一个结构或组里，reason 写了、不照抄。返回 (问题或 None, 单位)。"""
    names = [str(x) for x in b.get("items") or []]
    if any(WILDCARD.search(x) for x in names):
        return "成批的人工声明要逐项写名字，不认通配（确认人要看到自己声明了哪些项）", None
    if len(set(names)) != len(names):
        return "items 里有重复的项", None
    unknown = [x for x in names if x not in manifest.items]
    if unknown:
        return f"清单里没有 {unknown[:4]}", None
    no_attest = [x for x in names if manifest.items[x].attest is None]
    if no_attest:
        return f"清单没有标 {', '.join(no_attest[:6])} 允许人工声明（DD_ATTEST），不能成批声明", None
    reason = str(b.get("reason", "")).strip()
    if len(reason) < MIN_REASON:
        return "成批的人工声明要在 reason 里写明核实了什么、为什么可以接受", None
    copied = [x for x in names if reason == manifest.items[x].attest.strip()]
    if copied:
        return f"reason 照抄了 {copied[0]} 在清单里的说明，要写你自己核实了什么", None
    if len(names) == 1:
        return None, f"item:{names[0]}"
    units = [u for u, members in attest_units(manifest).items() if set(names) <= members]
    if not units:
        return (f"成批的人工声明只能列同一个结构（DD_STRUCT）或同一个组（DD_GROUP）里的项：{', '.join(names[:6])} 不在同一个结构或组里，"
                "分成几份写"), None
    return None, sorted(units, key=lambda u: (not u.startswith("struct:"), u))[0]


def attest_suggestions(manifest, iids):
    """模板里给确认人的分组建议：要人工声明的项按结构或组分成尽量少的几份 batch（贪心：每次取盖住剩下的项最多的单位，一样多时结构
    优先），{单位: [项]}；不在任何结构、组里的单独一份（item:<项>）。"""
    units = attest_units(manifest)
    left = set(iids)
    out = {}
    while left:
        best = max(units.items(), key=lambda kv: (len(kv[1] & left), kv[0].startswith("struct:"), kv[0]), default=None)
        if best is None or not best[1] & left:
            break
        out[best[0]] = sorted(best[1] & left)
        left -= best[1]
    for iid in sorted(left):
        out[f"item:{iid}"] = [iid]
    return out


def attest_declarations(out_items):
    """这份确认清单里人工声明的条数：逐项写的每项一条，成批的每份 batch 一条。"""
    vias = {r["via"] for r in out_items.values() if r.get("method") == "attest"}
    return len(vias - {"item"}) + sum(1 for r in out_items.values() if r.get("method") == "attest" and r.get("via") == "item")


def fail_records(entries):
    """候选运行目录（RunEvidence.load 的结果）里有不通过记录的项：{项: (目录, 第一条不通过的记录)}。"""
    out = {}
    for entry in entries:
        for iid, e in sorted(records_mod.verdicts(entry["good"]).items()):
            if e["status"] == "fail" and iid not in out:
                out[iid] = (entry["folder"], e["fail"][0])
    return out


def print_summary(summary, out):
    """accept 的输出：按方式列出确认了哪些项，人工声明的单独列，每份 batch 确认了哪些项。"""
    by = summary["by_method"]
    out.write(f"确认：运行记录 {len(by['run'])} 项、反汇编复核 {len(by['disasm'])} 项、原型检查 {len(by['proto'])} 项、"
              f"人工声明 {len(by['attest'])} 项；"
              f"没确认 {len(summary['unconfirmed'])} 项\n")
    if by["attest"]:
        out.write(f"  人工声明的项（只限清单的 DD_ATTEST，{summary.get('attest_declarations', len(by['attest']))} 条声明）："
                  f"{', '.join(by['attest'])}\n")
    for n, b in enumerate(summary["batches"]):
        where = f"{b.get('unit')}，理由：{str(b.get('reason'))[:60]}" if b.get("method") == "attest" else b.get("evidence")
        out.write(f"  batches[{n}]（{b.get('method')}，{where}）确认了 {len(b['confirmed'])} 项"
                  + (f"：{', '.join(b['confirmed'][:40])}{' …' if len(b['confirmed']) > 40 else ''}" if b["confirmed"] else "") + "\n")


# ---------------------------------------------------------------- 交互确认

def ask(question, out, stdin=None):
    """在终端里问确认人。返回 (答复, 标准输入是不是终端)。标准输入重定向到空（< /dev/null、代理没给输入）时答复是 None；脚本往标准
    输入灌进去的 yes 分辨不出来，照样是 yes，只是「标准输入是不是终端」为假，确认记录里 stdin_is_terminal 写 false（审核 D 的 D1-N3；
    Git Bash 的 mintty 下原生 Python 看到的也是管道，真人输入同样记成 false，ADR 0035「局限」）。"""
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
      2. 按记录里 signatures.inc 的逐行改动（accept_edit）把清单还原成确认时的样子：改动只能是把这个 SHA1、这个版本名的
         DD_CANDIDATE_BUILD 换成同参数的 DD_KNOWN_BUILD（--replace 时另去掉同名的旧 DD_KNOWN_BUILD；审核 D 的 D1-N2），还原出来的
         哈希等于确认时的哈希（manifest_sha256_confirmed），也就是候选运行的记录里写的哈希；
      3. 证据文件还在的，sha256 和记录的一样；运行记录的目录还在的，按还原出来的清单重新核对一遍（记录的运行标识、SHA1、哈希、
         值），用 run 确认的项仍然有自己的通过记录；用到的全部目录里不能有任何一项的不通过记录（审核 D 的 D1-B1，不管那一项是
         怎么确认的）；
      4. 列出人工声明的项和理由（原型检查要在 exe 上重做，audit 不重做，只列出来）。
    返回退出码：0 全部对得上；1 有对不上的；2 记录本身读不了、或者不是 FF 之后的格式；3 记录本身对得上，但有证据（文件、日志目录）
    已经不在、没法核对（审核 D 的 D1-N1：原来这种情形也报「对得上」、退出码 0）。"""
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
    sha1, label = str(rec.get("sha1", "")).lower(), rec.get("label")
    known_line = f'DD_KNOWN_BUILD("{sha1}", "{label}")'
    cand_line = f'DD_CANDIDATE_BUILD("{sha1}", "{label}")'
    old_known = re.compile(r'^DD_KNOWN_BUILD\("([0-9a-fA-F]{40})", "' + re.escape(str(label)) + r'"\)\s*$')
    for e in edits:
        for ln in e.get("after", []):
            if ln.strip() != known_line:
                bad.append(f"accept 的改动加了不是 {known_line} 的行：{ln!r}（accept 只把这个 SHA1 的候选记录换成已知版本）")
        for ln in e.get("before", []):
            m = old_known.match(ln.strip())
            if ln.strip() != cand_line and not (m and m.group(1).lower() != sha1):
                bad.append(f"accept 的改动去掉了不是 {cand_line}（或 --replace 去掉的同名旧版本）的行：{ln!r}")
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
    dirs = set(rec.get("run_dirs") or [])
    for item_rec in (rec.get("items") or {}).values():
        if item_rec.get("method") == "run":
            dirs.update(item_rec.get("dirs") or [])
    for b in rec.get("batches") or []:
        if b.get("method") == "run":
            dirs.update(split_parts(b.get("evidence")))
    gone_dirs = sorted(d for d in dirs if resolve_path(d, want_dir=True) is None)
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
        for d in sorted(dirs):
            folder = resolve_path(d, want_dir=True)
            if folder is not None and (folder / records_mod.SOURCES["DDCore"]).is_file():
                runs.load(folder)
        for iid, (folder, r) in sorted(fail_records(runs.dirs.values()).items()):
            how = (rec.get("items") or {}).get(iid, {}).get("method", "不在确认清单里")
            bad.append(f"{iid}（{how}）：候选运行 {folder} 里有不通过的记录 {r.file}:{r.line} {r.source}/{r.check}：{r.observed}"
                       "（有不通过的记录时任何方式都不能确认，审核 D 的 D1-B1）")
        out.write(f"  运行记录：重新核对 {redone} 项，目录已经不在 {gone} 项；用到的候选运行目录 {len(dirs)} 个，已经不在 {len(gone_dirs)} 个，"
                  "其余目录里查过不通过的记录\n")
    protos = sorted(i for i, r in (rec.get("items") or {}).items() if r.get("method") == "proto")
    if protos:
        out.write(f"  原型检查 {len(protos)} 项（audit 不重做，要在 exe 上重做时跑 accept --confirm-template）：{', '.join(protos)}\n")
    attested = rec.get("attested") or {}
    if attested:
        out.write(f"  人工声明 {len(attested)} 项：\n" + "".join(f"    {iid}：{a.get('reason')}\n" for iid, a in sorted(attested.items())))
    for b in bad:
        out.write(f"  不对：{b}\n")
    if bad:
        out.write("结论：有对不上的（退出码 1）\n")
        return 1
    if missing or gone_dirs:
        out.write(f"结论：记录本身对得上，但有 {len(set(missing))} 份证据文件、{len(gone_dirs)} 个候选运行目录已经不在，没法核对"
                  "（退出码 3；在保留了 build/ 的机器上复查，或者按记录里的 sha256 找别处的副本）\n")
        return 3
    out.write("结论：对得上（退出码 0）\n")
    return 0
