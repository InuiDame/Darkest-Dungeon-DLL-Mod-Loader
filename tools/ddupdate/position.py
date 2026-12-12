"""依据位置核对（U1d）：依据唯一命中时，命中位置要和基线里这条依据的指令位置对上。verify 的同一性检查和修复共用。

为什么要有：依据的模式常靠字面量里的邻居偏移区分（例如「下一个字段是 0x140」）。结构中间插入字段、偏移整体后移时，
模式可能唯一命中邻居字段的代码，读到的值又恰好等于旧常量：依据求值（evidence.py，和 DDCore 同义）报成立，值却是错的。
这种「依据误绑定」只在 Python 侧核对，evidence.py 的求值语义不变（C++ 照它实现，运行时不做这一层）。

结论只有三种：agree（对上）、disagree（对不上，疑似依据误绑定）、unknown（没法对照）。U1 修复 FC（审核 B 的阻断 1）去掉了
「按定义不用核对」的 skip：原来 ENTRY 范围、起点依赖这一项的值（HIT_VALUE）的依据和槽里是叶函数的虚表依据都不核对，调用方
把它当成对上，repair 由此给出高可信度的错值。现在每种依据都给出 agree / disagree / unknown，unknown 一律不算对上
（verify 记为无法确认，repair 最多给需要人工）。skip 只剩「没有唯一命中」这一种（依据本身不成立，调用方不会走到这里）。

  1. 只核对唯一命中的依据（成立的，和唯一命中但值变了的）。
  2. 要有参照：基线里这条依据当时成立，记了命中所在的函数和指令下标（insn_index），基线也存了那个函数的 token 序列
     （format 2 的特征码函数和 functions）。没有参照时结论是 unknown。
  3. 新函数：FUNC、WINDOW、ENTRY 是起点所在的函数；TEXT 是命中所在的函数，它必须和基线里那个函数指纹相似度不低于
     SIMILARITY_THRESHOLD，而且和已确认的对应关系（特征码通过同一性检查得到的新旧对应）不冲突，否则就是「命中落在别的
     函数里」（disagree）。
  4. 指令对齐（align.Aligner，和修复工具同一套）把基线里的指令下标映射到新函数，命中必须落在映射到的那条指令里（agree）；
     落在别处是 disagree，对齐不可用是 unknown。
  5. ENTRY（模式只在起点处匹配）：起点所在的函数要是基线里这条依据所在函数的对应函数（已确认的对应关系，没有时按指纹相似度），
     再按 4 核对起点落在对齐到的那条指令上。起点就是特征码的命中位置或解析结果（HIT、TARGET）、函数已经确认时，指令对齐
     给不出结果也算对上（位置由特征码决定）；起点依赖这一项的值（HIT_VALUE）时对齐给不出结果就是 unknown。起点是特征码
     解析到的只读数据（例如 BuildNumberCall 解析到的字符串，U1 第四轮修复 FH）时没有函数可比，位置就是特征码的解析结果，
     算对上；U1 第四轮修复续 FJ 按主线的决定收窄成：这条依据是这个特征码自己的同一性依据（依据的对象就是它的起点特征码，只要求
     唯一命中、不读值，命中就是成立），起点是 HIT/TARGET，解析到只读数据节（已初始化、可读、不可写、不可执行），基线里这条
     依据当时也不在函数里。起点在 .text 里但不在任何函数里、在可写的数据节里、或者依据是清单项的依据时，仍然是无法确认。
  6. 起点是虚表槽（VSLOT、VSLOT_VALUE）的依据，先核对槽里的函数和基线里这条依据当时用的那个函数是同一个函数。基线
     （U1 修复 FC 起）存了每张虚表每一槽的函数（baseline.vtables）：有异常目录表项的函数比开头的规范化指令（相似度不低于
     阈值），叶函数比机器码（rip 位移、分支 rel 掩掉）。机器码相同是同一个函数；只是形状相同（取字段的 getter 换了位移，或者
     换成了另一个形状相同的 getter，审核 B 的 getter5 样本）时分不清，要整张虚表没有平移（槽数相同、每一槽的函数都还在原来的
     槽号上）才算对上，否则 unknown（「槽里的函数可能换了」）。没有虚表快照的旧基线：有表项的函数按指纹比，叶函数 unknown。
     VSLOT 加 FUNC / WINDOW 范围的依据，槽里的函数对上以后再按 4 核对命中位置。

disagree 在 verify 里归为误绑定（退出码 2）。修复工具把它当作「模式命中的不是原来那条指令」，按放宽模式和指令对齐重新找；
槽里的函数对不上时不在那个函数里重新找（报需要人工），按依据搜索槽号时要求槽里的函数对上（agree）。由虚表槽读出来的值
变了时，修复工具另外要求整张虚表没有平移才把它当作字段变化（layoutfix.py）。
"""
from . import baseline as baseline_mod
from . import evidence as evidence_mod
from .fingerprint import SIMILARITY_THRESHOLD, fingerprint, fp_similarity, similarity

ORIGIN_BY_VALUE = ("VSLOT_VALUE", "HIT_VALUE")
AGREE, DISAGREE, UNKNOWN, SKIP = "agree", "disagree", "unknown", "skip"
EXACT, SHAPE, DIFFER = "exact", "shape", "differ"       # 虚表一槽和基线比的结论
TABLE_SAME, TABLE_CHANGED, TABLE_UNKNOWN = "same", "changed", "unknown"


def old_functions(baseline):
    """基线里存了 token 序列的函数：rva -> 指纹（特征码函数、目标函数、format 2 的 functions）。"""
    out = {}
    if not baseline:
        return out
    for entry in baseline["sigs"].values():
        for fp in (entry.get("function"), entry.get("target_function")):
            if fp:
                out.setdefault(fp["rva"], fp)
    for fp in baseline.get("functions", []):
        out.setdefault(fp["rva"], fp)
    return out


class PositionCheck:
    """matcher 是 locate.Matcher（提供 aligner、new_of、cs、imports），已用确认的新旧对应关系播种。"""

    def __init__(self, image, baseline, matcher):
        self.image = image
        self.baseline = baseline
        self.matcher = matcher
        self.base_ev = {(r["item"], r["index"]): r for r in baseline["evidence"]} if baseline else {}
        self.old_fps = old_functions(baseline)
        self.vtables = (baseline or {}).get("vtables")
        self._aligners = {}
        self._sims = {}
        self._slots = {}
        self._tables = {}

    def record(self, ev):
        return self.base_ev.get((ev.item, ev.index))

    def aligner(self, old_rva, new_rva):
        key = (old_rva, new_rva)
        got = self._aligners.get(key)
        if got is None:
            got = self._aligners[key] = self.matcher.aligner(self.old_fps[old_rva], new_rva)
        return got

    def similarity(self, old_rva, new_rva):
        key = (old_rva, new_rva)
        if key not in self._sims:
            fp = fingerprint(self.image, new_rva, self.matcher.cs, self.matcher.imports)
            self._sims[key] = fp_similarity(fp, self.old_fps[old_rva])
        return self._sims[key]

    # ---- 虚表 ----

    def new_slot(self, rva):
        got = self._slots.get(rva)
        if got is None:
            got = self._slots[rva] = baseline_mod.slot_entry(self.image, rva, self.matcher.cs)
        return got

    def slot_compare(self, old, new_rva):
        """基线虚表里的一槽 old 和新 exe 里 new_rva 处的函数比：(exact / shape / differ, 说明)。"""
        new = self.new_slot(new_rva)
        if old["pdata"] != new["pdata"]:
            return DIFFER, "一个有异常目录表项、一个是叶函数"
        if not old["pdata"]:
            if old.get("bytes") == new.get("bytes"):
                return EXACT, ""
            if old["head"] == new["head"] and old["n"] == new["n"]:
                return SHAPE, "叶函数形状相同、机器码不同"
            return DIFFER, "叶函数的指令不同"
        sim = similarity(old["head"], new["head"])
        if sim >= SIMILARITY_THRESHOLD:
            return EXACT, ""
        return DIFFER, f"开头 {len(old['head'])} 条指令相似度 {sim:.3f}"

    def table_status(self, sig_results, sid):
        """整张虚表和基线比有没有平移：(same / changed / unknown, 说明)。same 要求槽数相同、每一槽的函数都对得上（机器码相同、
        指纹相似，或者叶函数形状相同而且它的机器码不等于基线里别的槽）。"""
        if sid in self._tables:
            return self._tables[sid]
        vt = (self.vtables or {}).get(sid)
        res = sig_results.get(sid)
        if vt is None:
            out = (TABLE_UNKNOWN, f"基线里没有虚表 {sid} 的快照（旧格式的基线）")
        elif res is None or res.status != "ok":
            out = (TABLE_UNKNOWN, f"特征码 {sid} 失效")
        else:
            old = vt["slots"]
            new = baseline_mod.read_vtable(self.image, res.resolved)
            diffs = []
            for i in range(min(len(old), len(new))):
                cmp, _why = self.slot_compare(old[i], new[i])
                if cmp == SHAPE:
                    now = self.new_slot(new[i]).get("bytes")
                    if any(j != i and o.get("bytes") == now and o.get("bytes") != old[i].get("bytes") for j, o in enumerate(old)):
                        cmp = DIFFER
                if cmp == DIFFER:
                    diffs.append(i)
            if len(old) != len(new) or diffs:
                parts = []
                if len(old) != len(new):
                    parts.append(f"槽数 {len(old)} → {len(new)}")
                if diffs:
                    moved = []
                    for i in diffs[:4]:
                        to = [j for j in range(len(new)) if j != i and self.slot_compare(old[i], new[j])[0] == EXACT]
                        moved.append(f"第 {i} 槽" + (f"（基线的函数现在在第 {to[0]} 槽）" if len(to) == 1 else ""))
                    parts.append(f"{len(diffs)} 个槽的函数和基线不同：" + "、".join(moved) + ("……" if len(diffs) > 4 else ""))
                out = (TABLE_CHANGED, f"虚表 {sid} 和基线比有变化（{'；'.join(parts)}）")
            else:
                out = (TABLE_SAME, f"虚表 {sid} 和基线比没有平移（{len(new)} 槽都对得上）")
        self._tables[sid] = out
        return out

    def slot_identity(self, view, sig_results, ev):
        """起点是虚表槽的依据：槽里的函数和基线里这条依据当时用的函数是不是同一个函数。返回 (agree / disagree / unknown, 说明)。"""
        rec = self.record(ev)
        if not rec or rec.get("status") != "ok":
            return UNKNOWN, "基线里这条依据当时不成立或没有记录"
        origin, error = evidence_mod.origin_of(self.image, view, sig_results, ev)
        if error or origin is None:
            return UNKNOWN, error or "没有起点"
        slot = ev.arg if ev.origin == "VSLOT" else view.value(ev.item)
        vt = (self.vtables or {}).get(ev.sig)
        if vt is not None:
            old_slots = vt["slots"]
            candidates = [i for i, s in enumerate(old_slots) if s["rva"] == rec.get("origin")]
            if not candidates:
                return UNKNOWN, f"基线的虚表 {ev.sig} 里找不到这条依据当时用的函数 {rec.get('origin')}"
            old_index = ev.arg if ev.origin == "VSLOT" and ev.arg in candidates else candidates[0]
            old = old_slots[old_index]
            cmp, why = self.slot_compare(old, origin)
            if cmp == EXACT:
                return AGREE, ""
            if cmp == DIFFER:
                return DISAGREE, (f"虚表槽 {slot} 的函数 {origin:X} 和基线里这条依据用的函数（第 {old_index} 槽 {old['rva']:X}）"
                                  f"不是同一个函数：{why}（槽位可能变了）")
            status, text = self.table_status(sig_results, ev.sig)
            if status == TABLE_SAME:
                return AGREE, f"槽里是形状相同的叶函数，{text}"
            return UNKNOWN, f"槽里是形状相同的叶函数，分不清是字段挪了还是槽里换了函数：{text}"
        # 没有虚表快照的旧基线：有表项的函数按指纹比，叶函数没法核对
        if rec.get("function") not in self.old_fps or self.matcher is None:
            return UNKNOWN, "基线里没有这个槽位函数的指纹（旧格式的基线没有虚表快照）"
        func = self.image.enclosing_function(origin) or origin
        sim = self.similarity(rec["function"], func)
        if sim < SIMILARITY_THRESHOLD:
            return DISAGREE, (f"虚表槽 {slot} 的函数 {func:X} 和基线里这条依据所在的函数 {rec['function']:X} 指纹相似度"
                              f" {sim:.3f} 低于阈值 {SIMILARITY_THRESHOLD}（槽位可能变了）")
        return AGREE, ""

    # ---- 函数和指令 ----

    def text_function(self, ev, hit):
        """TEXT 依据的新函数：命中所在的函数。返回 (函数, 不成立时的原因)。"""
        rec = self.record(ev)
        here = self.image.enclosing_function(hit)
        if here is None:
            return None, f"命中 {hit:X} 不在异常目录记录的任何函数里（基线里在 {rec['function']:X} 里）"
        mapped = self.matcher.new_of(rec["function"]) if self.matcher is not None else None
        if mapped is not None and mapped != here:
            return None, f"命中落在 {here:X}，基线里这条依据所在的函数 {rec['function']:X} 在新 exe 里对应 {mapped:X}"
        sim = self.similarity(rec["function"], here)
        if sim < SIMILARITY_THRESHOLD:
            return None, (f"命中落在 {here:X}，和基线里这条依据所在的函数 {rec['function']:X} 指纹相似度 {sim:.3f}"
                          f" 低于阈值 {SIMILARITY_THRESHOLD}")
        return here, None

    def new_function(self, view, sig_results, ev, hit=None):
        """修复工具找要读的指令时用：这条依据在新 exe 里所在的函数，找不到时 None。"""
        if ev.where == "TEXT":
            rec = self.record(ev)
            if rec and rec.get("function") is not None and self.matcher is not None:
                mapped = self.matcher.new_of(rec["function"])
                if mapped is not None:
                    return mapped
            if hit is not None and rec and rec.get("function") in self.old_fps:
                here, _why = self.text_function(ev, hit)
                return here
            return None
        origin, error = evidence_mod.origin_of(self.image, view, sig_results, ev)
        if error or origin is None:
            return None
        return self.image.enclosing_function(origin)

    def readonly_identity(self, ev, hit):
        """规则 5 的数据起点（U1 第四轮修复续 FJ，主线在 fix-brief-5.md 的决定）：这条依据是特征码 ev.sig 自己的同一性依据（ev.item 就是
        ev.sig，只要求唯一命中、不读值，所以走到这里就是成立的），起点是它的命中或解析结果（HIT、TARGET），ENTRY 的起点就是 hit，
        hit 在只读数据节里。"""
        return (ev.item == ev.sig and ev.read == "NONE" and ev.origin in ("HIT", "TARGET") and ev.where == "ENTRY"
                and not self.image.in_text(hit) and self.image.in_readonly_data(hit))

    def entry_position(self, view, sig_results, ev, hit):
        """ENTRY 依据（规则 5）。"""
        rec = self.record(ev)
        if not rec or rec.get("status") != "ok":
            return UNKNOWN, "基线里这条依据当时不成立或没有记录"
        old_func = rec.get("function")
        new_func = self.image.enclosing_function(hit)
        if old_func is None and new_func is None and self.readonly_identity(ev, hit):
            # U1 第四轮修复 FH：起点是特征码解析到的数据（BuildNumberCall 的同一性依据在 .rdata 的 str_build_number 上按 ENTRY 匹配），
            # 不在任何函数里，位置就是特征码的解析结果（规则 5 的「位置由特征码决定」），特征码本身另有同一性检查。原来这里一律
            # unknown，任何未知版本上 BuildNumberCall 都是「依据位置无法确认」，accept 一律拒绝。U1 第四轮修复续 FJ 收窄（readonly_identity）
            return AGREE, "起点是特征码自己的同一性依据解析到的只读数据，位置由特征码决定"
        if old_func is None or new_func is None:
            return UNKNOWN, "起点不在异常目录记录的函数里，没法和基线对照"
        mapped = self.matcher.new_of(old_func) if self.matcher is not None else None
        if mapped is not None and mapped != new_func:
            return DISAGREE, f"起点落在 {new_func:X}，基线里这条依据所在的函数 {old_func:X} 在新 exe 里对应 {mapped:X}"
        if mapped is None:
            if old_func not in self.old_fps or self.matcher is None:
                return UNKNOWN, "基线里没有这条依据所在函数的指纹，新旧函数的对应也没有确认"
            sim = self.similarity(old_func, new_func)
            if sim < SIMILARITY_THRESHOLD:
                return DISAGREE, (f"起点落在 {new_func:X}，和基线里这条依据所在的函数 {old_func:X} 指纹相似度 {sim:.3f}"
                                  f" 低于阈值 {SIMILARITY_THRESHOLD}")
        by_sig = ev.origin in ("HIT", "TARGET") and mapped is not None
        if rec.get("insn_index") is None or old_func not in self.old_fps:
            return (AGREE, "") if by_sig else (UNKNOWN, "基线里没有这条依据所在函数的指令序列")
        aligner, insns = self.aligner(old_func, new_func)
        j, why = aligner.map(rec["insn_index"])
        if j is None:
            return (AGREE, "") if by_sig else (UNKNOWN, f"指令对齐不可用：{why}")
        ins = insns[j]
        if ins.address <= hit < ins.address + ins.size:
            return AGREE, ""
        return DISAGREE, f"起点 {hit:X}，基线里这条依据的指令（函数内第 {rec['insn_index']} 条）对齐到 {ins.address:X}"

    def check(self, view, sig_results, ev, hit):
        """唯一命中 hit 和基线对齐的位置比较。返回 (agree / disagree / unknown, 说明)；hit 是 None 时 skip（依据本身不成立）。"""
        if hit is None:
            return SKIP, "没有唯一命中"
        if ev.origin in ("VSLOT", "VSLOT_VALUE"):
            status, why = self.slot_identity(view, sig_results, ev)
            if status != AGREE or ev.where == "ENTRY" or ev.origin == "VSLOT_VALUE":
                return status, why
        if ev.where == "ENTRY":
            return self.entry_position(view, sig_results, ev, hit)
        rec = self.record(ev)
        if not rec or rec.get("status") != "ok" or rec.get("insn_index") is None or rec.get("function") not in self.old_fps \
                or self.matcher is None:
            return UNKNOWN, "基线里没有这条依据所在函数的指令序列"
        if ev.where == "TEXT":
            new_func, why = self.text_function(ev, hit)
            if new_func is None:
                return DISAGREE, why
        else:
            new_func = self.new_function(view, sig_results, ev)
            if new_func is None:
                return UNKNOWN, "新 exe 里这条依据的起点不在异常目录记录的函数里"
        aligner, insns = self.aligner(rec["function"], new_func)
        j, why = aligner.map(rec["insn_index"])
        if j is None:
            return UNKNOWN, f"指令对齐不可用：{why}"
        ins = insns[j]
        if ins.address <= hit < ins.address + ins.size:
            return AGREE, ""
        return DISAGREE, f"命中 {hit:X}，基线里这条依据的指令（函数内第 {rec['insn_index']} 条）对齐到 {ins.address:X}"
