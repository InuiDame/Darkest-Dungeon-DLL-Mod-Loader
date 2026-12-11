"""原型检查（proto，U1 第四轮修复 FH，审核 D 的 D2-B2、D1-S4；规则是主线在 docs/u1/fix-brief-4.md 第 5 条定的）。

原型项（Proto<函数>，COUNT）的运行检查只看得到前缀参数：游戏在末尾加一个参数时 detour 照旧按原来的个数转发，新参数在原函数里是
垃圾值，已检查的那几个参数照样合理，记录照样通过（审核 D 的 D2-B2）。这里在 exe 上做一种机器检查：从函数入口起，按清单的原型
（layout.inc 的 DD_PROTO，i 整数类、f 浮点，可以有 ... 变参）核对函数用到的参数：

  - 参数寄存器：第 p 个参数（p < 4）是整数时在 rcx/rdx/r8/r9 的第 p 个，浮点时在 xmm0-3 的第 p 个。函数在写它之前读了原型以外的参数
    寄存器（原型只有 n 个参数时的第 n 个起，或者种类不对的那一个：整数参数的位置读 xmm、浮点参数的位置读整数寄存器），不通过；
  - 栈参数：入口处 [rsp+28h] 起是第 5 个参数起。读了 [rsp+8+8*n] 及以上（n 是参数个数，至少 [rsp+28h]），不通过；
    [rsp+8h]..[rsp+20h] 是 home 区（参数寄存器的影子），读写都可以；
  - 变参（...）：固定参数之后的寄存器和栈都可以读，只核对固定参数的种类。

范围：从入口沿控制流走（条件跳转两边都走，直接 jmp 跟过去，间接 jmp、ret、int3、ud2 停下）。寄存器只看入口到第一个 call 之间（参数
寄存器是易失的，函数要在 call 之后用它，必须在 call 之前把它存到非易失寄存器或栈上，那一次就是读）；call 之后参数寄存器按被
覆盖处理，栈参数接着看到 ret（栈参数在 call 之后照样能读）。rsp 按 push/pop/sub/add/lea 跟踪，mov rax,rsp、lea rbp,[rsp+X] 这种帧
寄存器也跟踪；跟不上（and rsp、sub rsp,rax 之后）的地方不再核对栈。

这是「这个函数没有用到原型以外的参数」：游戏末尾加了参数并且函数用到它时不通过；加了但不用的参数收到垃圾值也没有后果。看不到
的情形：函数只在 call 之后经别的寄存器间接拿到参数（不可能，易失寄存器 call 之后已经变了），或者参数只经 jmp 表跳到的分支用到
（间接 jmp 停下，报告里写「分析没走完」时这一项不算确认）。
"""
from capstone.x86 import X86_OP_IMM, X86_OP_MEM, X86_OP_REG

INT_ARGS = ("rcx", "rdx", "r8", "r9")
XMM_ARGS = ("xmm0", "xmm1", "xmm2", "xmm3")
VOLATILE = ("rax", "rcx", "rdx", "r8", "r9", "r10", "r11")
STEP_LIMIT = 60000

# Hero/Monster 虚表槽里的函数：原型项 -> 槽号项（layout.inc 的 ActorVtableSlots 组）
PROTO_SLOTS = {
    "ProtoAddBuff": ("SlotAddBuff",),
    "ProtoRemoveBuffs": ("SlotRemoveBuffs",),
    "ProtoActorDamage": ("VtSlotDamage",),
    "ProtoActorHeal": ("VtSlotHeal",),
    "ProtoActorStress": ("VtSlotStress",),
    "ProtoActorPredicate": ("VtSlotDeathsDoor", "VtSlotDead"),
}
PROTO_VTABLES = ("HeroVtable", "MonsterVtable")
# 游戏调用我们的实现，没有游戏函数的入口可查
NOT_APPLICABLE = {"ProtoStdFuncDoCall": "游戏经 std::function 的实现虚表调用我们的 _Do_call，没有游戏函数的入口可查（只能看游戏的调用点）"}


def _alias_table():
    out = {}
    for full, subs in {"rax": "eax ax al ah", "rbx": "ebx bx bl bh", "rcx": "ecx cx cl ch", "rdx": "edx dx dl dh",
                       "rsi": "esi si sil", "rdi": "edi di dil", "rbp": "ebp bp bpl", "rsp": "esp sp spl"}.items():
        out[full] = full
        for s in subs.split():
            out[s] = full
    for n in range(8, 16):
        for s in (f"r{n}", f"r{n}d", f"r{n}w", f"r{n}b"):
            out[s] = f"r{n}"
    for n in range(32):
        for s in (f"xmm{n}", f"ymm{n}", f"zmm{n}"):
            out[s] = f"xmm{n}"
    return out


ALIAS = _alias_table()
ZEROING = {"xor", "sub", "sbb", "pxor", "xorps", "xorpd", "vpxor", "vxorps", "vxorpd", "pcmpeqd"}
# 目的操作数是 xmm 时只写低位、保留高位的指令：高位不是参数，按只写处理（否则 cvtsi2ss xmm0, eax 会被算成读了 xmm0）
MERGE_WRITE = {"cvtsi2ss", "cvtsi2sd", "cvtss2sd", "cvtsd2ss", "movss", "movsd", "sqrtss", "sqrtsd", "rcpss", "rsqrtss", "roundss",
               "roundsd", "movlps", "movlpd", "movhps", "movhpd", "cvtsi2ssl", "cvtsi2sdl", "cvtsi2ssq", "cvtsi2sdq", "pinsrd", "pinsrq",
               "insertps", "movd", "movq"}


def parse_kinds(kinds):
    """DD_PROTO 的种类表 -> (固定参数的种类列表, 是不是变参)。"""
    fixed = [k for k in kinds if k != "..."]
    return fixed, bool(kinds) and kinds[-1] == "..."


def allowed_regs(kinds):
    """按原型能读的参数寄存器（规则见文件开头）。"""
    fixed, variadic = parse_kinds(kinds)
    out = set()
    for p in range(4):
        if p < len(fixed):
            out.add(INT_ARGS[p] if fixed[p] == "i" else XMM_ARGS[p])
        elif variadic:
            out.update((INT_ARGS[p], XMM_ARGS[p]))
    return out


def stack_limit(kinds):
    """入口处 rsp 的偏移达到它（含）就是原型以外的栈参数；变参没有上限（None）。"""
    fixed, variadic = parse_kinds(kinds)
    return None if variadic else max(0x28, 8 + 8 * len(fixed))


def _reg(ins, rid):
    return ALIAS.get(ins.reg_name(rid), ins.reg_name(rid))


FRAME_REGS = ("rbp", "rax", "r10", "r11")   # MSVC 的帧寄存器：mov rax,rsp / mov r11,rsp 之后经它存参数，lea rbp,[rsp-X] 当帧指针
PURE_STORE = {"mov", "movups", "movaps", "movupd", "movapd", "movdqu", "movdqa", "movss", "movsd", "movq", "movd", "movlps", "movhps",
              "movlpd", "movhpd", "movntps", "movntdq", "movnti", "vmovups", "vmovaps", "vmovdqu", "vmovdqa", "vmovss", "vmovsd",
              "pextrb", "pextrw", "pextrd", "pextrq", "extractps", "stosb", "stosw", "stosd", "stosq", "pop"}


def analyze(image, cs, entry, kinds, debug=None):
    """在 exe 上从 entry 起做原型检查。返回 dict：ok、violations [(rva, 指令, 原因)]、used（读到的参数位置）、incomplete、steps。
    状态：written（入口之后写过的参数寄存器）、off（rsp 相对入口的偏移，跟不上时 None）、frames（帧寄存器 -> 相对入口的偏移）、
    chk（上一条 mov eax, imm 的立即数：__chkstk 的调用约定是 mov eax, 大小；call __chkstk；sub rsp, rax，它不改参数寄存器）。"""
    allowed = allowed_regs(kinds)
    limit = stack_limit(kinds)
    arg_regs = frozenset(INT_ARGS) | frozenset(XMM_ARGS)
    violations, used = [], set()
    seen = set()
    work = [(entry, frozenset(), 0, (), None)]
    steps = 0
    incomplete = False
    decoded = {}

    def decode(addr):
        if addr not in decoded:
            decoded[addr] = next(cs.disasm(image.bytes_at(addr, 16), addr), None)
        return decoded[addr]

    def note(ins, why, pos):
        if not any(v[0] == ins.address for v in violations):
            violations.append((ins.address, f"{ins.mnemonic} {ins.op_str}", why))
        if pos is not None:
            used.add(pos)

    while work:
        addr, written, off, frames, chk = work.pop()
        while True:
            key = (addr, written, off, frames, chk)
            if key in seen:
                break
            seen.add(key)
            steps += 1
            if debug is not None:
                debug[addr] = debug.get(addr, 0) + 1
            if steps > STEP_LIMIT:
                incomplete = True
                work = []
                break
            if not image.in_text(addr):
                break
            ins = decode(addr)
            if ins is None:
                incomplete = True
                break
            frame = dict(frames)
            m = ins.mnemonic
            ops = ins.operands
            try:
                reads, writes = ins.regs_access()
            except Exception:  # noqa: BLE001 - capstone 不认的指令
                reads, writes = [], []
            rnames = {_reg(ins, r) for r in reads}
            wnames = {_reg(ins, r) for r in writes}
            if m in ZEROING and len(ops) == 2 and all(o.type == X86_OP_REG for o in ops) and _reg(ins, ops[0].reg) == _reg(ins, ops[1].reg):
                rnames.discard(_reg(ins, ops[0].reg))
            if m in MERGE_WRITE and ops and ops[0].type == X86_OP_REG and _reg(ins, ops[0].reg).startswith("xmm"):
                rnames.discard(_reg(ins, ops[0].reg))
            # 参数寄存器的读
            for r in sorted(rnames & arg_regs):
                if r in written:
                    continue
                pos = INT_ARGS.index(r) if r in INT_ARGS else XMM_ARGS.index(r)
                if r in allowed:
                    used.add(pos)
                else:
                    note(ins, f"读了原型以外的参数寄存器 {r}（第 {pos + 1} 个参数的位置）", pos)
            # 栈参数的读（只认 rsp 和帧寄存器作基址的）。capstone 5 对 movups/movaps 这类存储的目的内存操作数也标 READ，这里自己判断：
            # 第一个操作数是内存、指令是纯存储（PURE_STORE、setcc）时只是写
            if m != "lea":
                for n, o in enumerate(ops):
                    if o.type != X86_OP_MEM or o.mem.index != 0:
                        continue
                    if n == 0 and (m in PURE_STORE or m.startswith("set")):
                        continue
                    base = _reg(ins, o.mem.base) if o.mem.base else None
                    at = (off + o.mem.disp) if base == "rsp" and off is not None else (frame[base] + o.mem.disp if base in frame else None)
                    if at is None or at < 0x28:
                        continue
                    pos = (at - 8) // 8
                    if limit is not None and at >= limit:
                        note(ins, f"读了原型以外的栈参数 [入口 rsp+{at:#x}]（第 {pos + 1} 个参数）", pos)
                    else:
                        used.add(pos)
            # rsp
            nxt = ins.address + ins.size
            new_off = off
            dst = _reg(ins, ops[0].reg) if ops and ops[0].type == X86_OP_REG else None
            if m in ("push", "pushfq"):
                new_off = None if off is None else off - 8
            elif m in ("pop", "popfq"):
                new_off = None if off is None else off + 8
            elif m in ("sub", "add") and dst == "rsp" and len(ops) == 2:
                if ops[1].type == X86_OP_IMM and off is not None:
                    new_off = off + (ops[1].imm if m == "add" else -ops[1].imm)
                elif m == "sub" and ops[1].type == X86_OP_REG and _reg(ins, ops[1].reg) == "rax" and chk is not None and off is not None:
                    new_off = off - chk
                else:
                    new_off = None
            elif m == "lea" and dst == "rsp":
                base = _reg(ins, ops[1].mem.base) if ops[1].mem.base else None
                src = off if base == "rsp" else frame.get(base)
                new_off = None if src is None or ops[1].mem.index else src + ops[1].mem.disp
            elif m == "mov" and dst == "rsp":
                new_off = frame.get(_reg(ins, ops[1].reg)) if ops[1].type == X86_OP_REG else None
            elif m == "leave":
                new_off = None if "rbp" not in frame else frame["rbp"] + 8
            elif "rsp" in wnames and m not in ("call", "ret", "push", "pop"):
                new_off = None
            # 帧寄存器
            for w in wnames:
                frame.pop(w, None)
            if dst in FRAME_REGS and len(ops) == 2 and m in ("mov", "lea"):
                if m == "mov" and ops[1].type == X86_OP_REG:
                    src = _reg(ins, ops[1].reg)
                    if src == "rsp" and off is not None:
                        frame[dst] = off
                    elif src in frames_dict(frames) and dst == "rbp":
                        frame[dst] = frames_dict(frames)[src]
                elif m == "lea" and not ops[1].mem.index:
                    base = _reg(ins, ops[1].mem.base) if ops[1].mem.base else None
                    if base == "rsp" and off is not None:
                        frame[dst] = off + ops[1].mem.disp
                    elif base in frames_dict(frames) and dst == "rbp":
                        frame[dst] = frames_dict(frames)[base] + ops[1].mem.disp
            new_chk = ops[1].imm if (m == "mov" and dst == "rax" and len(ops) == 2 and ops[1].type == X86_OP_IMM) else \
                (chk if "rax" not in wnames else None)
            if m == "mov" and ins.op_str.startswith("eax,") and ops[1].type == X86_OP_IMM:
                new_chk = ops[1].imm
            new_written = written | (wnames & arg_regs)
            # 控制流
            if m in ("ret", "retf", "int3", "ud2", "hlt"):
                break
            if m == "call":
                after = decode(nxt)
                probe = chk is not None and after is not None and after.mnemonic == "sub" and after.op_str.replace(" ", "") == "rsp,rax"
                if not probe:
                    # 参数寄存器在 call 之后都按被覆盖处理（之后再读不是参数），易失的帧寄存器作废
                    new_written = arg_regs
                    for v in VOLATILE:
                        frame.pop(v, None)
                    new_chk = None
                addr, written, off, frames, chk = nxt, frozenset(new_written), new_off, tuple(sorted(frame.items())), new_chk
                continue
            state = (frozenset(new_written), new_off, tuple(sorted(frame.items())), new_chk)
            if m == "jmp":
                if ops and ops[0].type == X86_OP_IMM and image.in_text(ops[0].imm):
                    addr, written, off, frames, chk = ops[0].imm, *state
                    continue
                break
            if m.startswith("j") or m.startswith("loop"):
                if ops and ops[0].type == X86_OP_IMM and image.in_text(ops[0].imm):
                    work.append((ops[0].imm, *state))
                addr, written, off, frames, chk = nxt, *state
                continue
            addr, written, off, frames, chk = nxt, *state
    return {"ok": not violations and not incomplete, "violations": violations, "used": sorted(used), "incomplete": incomplete,
            "steps": steps}


def frames_dict(frames):
    return dict(frames)


def entries(image, manifest, report, iid):
    """原型项对应的游戏函数入口：[(入口 RVA, 说明)]，以及问题（找不到时）。函数是 Fn<函数> 组里的 HOOK、CODE 特征码（解析结果）和
    指向 .text 的 GLOBAL（call 的目标，例如 BuffInstanceCopy）；Hero/Monster 虚表槽里的函数按 PROTO_SLOTS 读两张虚表。"""
    if iid in NOT_APPLICABLE:
        return [], NOT_APPLICABLE[iid]
    out = []
    sigs = report.get("sigs", {})
    if iid in PROTO_SLOTS:
        for vt in PROTO_VTABLES:
            r = sigs.get(vt)
            if not r or r.get("status") != "ok" or r.get("resolved") is None:
                return [], f"虚表 {vt} 的特征码失效，找不到槽里的函数"
            for slot in PROTO_SLOTS[iid]:
                item = manifest.items.get(slot)
                if item is None:
                    return [], f"清单里没有槽号项 {slot}"
                va = image.u64(r["resolved"] + item.value * 8)
                rva = va - image.base
                if not image.in_text(rva):
                    return [], f"{vt} 槽 {item.value}（{slot}）里的指针 {va:#x} 不在 .text"
                out.append((rva, f"{vt} 槽 {item.value}（{slot}）"))
        return sorted(set(out)), None
    for group in manifest.groups.values():
        if iid not in group.members:
            continue
        for member in group.members:
            sig = manifest.sigs.get(member)
            if sig is None:
                continue
            r = sigs.get(member)
            if not r or r.get("status") != "ok" or r.get("resolved") is None:
                return [], f"组 {group.id} 的特征码 {member} 失效，找不到函数"
            if sig.kind in ("HOOK", "CODE") or (sig.kind == "GLOBAL" and image.in_text(r["resolved"])):
                out.append((r["resolved"], f"组 {group.id} 的特征码 {member}（{sig.kind}）"))
    if not out:
        return [], "清单没有给这个原型项的函数（Fn<函数> 组里没有 HOOK、CODE 或指向代码的 GLOBAL 特征码）"
    return sorted(set(out)), None


def check(image, cs, manifest, report, item):
    """原型项的 proto 检查：返回 (问题或 None, 记录)。"""
    if item.proto is None:
        return f"{item.id} 没有 DD_PROTO（清单要写原型的参数种类）", None
    funcs, why = entries(image, manifest, report, item.id)
    if why:
        return f"原型检查不适用：{why}", None
    rows = []
    for entry, text in funcs:
        res = analyze(image, cs, entry, item.proto)
        rows.append({"function": f"{entry:X}", "from": text, "used": res["used"], "steps": res["steps"],
                     "violations": [f"{a:X} {t}：{w}" for a, t, w in res["violations"][:6]], "incomplete": res["incomplete"]})
        if res["incomplete"]:
            return f"{entry:X}（{text}）的原型检查没走完（{res['steps']} 步），不能确认", None
        if res["violations"]:
            a, t, w = res["violations"][0]
            return (f"{entry:X}（{text}）用到了原型 {' '.join(item.proto) or '（没有参数）'} 以外的参数：{a:X} {t}：{w}"
                    "（游戏多了参数或者种类变了，改 DD_PROTO、COUNT 和 C++ 的声明）"), None
    return None, {"method": "proto", "proto": " ".join(item.proto), "functions": rows}


def describe(image, manifest, report, item):
    """模板里给确认人看的：proto 能不能用、查哪些函数。不能用时返回 None。"""
    if item.proto is None:
        return None
    funcs, why = entries(image, manifest, report, item.id)
    if why:
        return None
    return [f"{e:X}：{t}；原型 {' '.join(item.proto) or '（没有参数）'}" for e, t in funcs]
