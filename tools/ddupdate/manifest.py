"""解析 signatures.inc 和 layout.inc（X-macro），并检查清单本身。格式说明在两个文件的开头。

解析器只认识清单用到的宏：行首的预处理指令整行跳过（含续行），// 和 /* */ 注释跳过，宏参数里可以有
字符串（相邻的字符串字面量拼接）、整数（十六进制、十进制、负数）、标识符和 `A | B` 形式的表达式。
"""
import re
from dataclasses import dataclass, field
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[1]
PROJECT = TOOLS.parent
ROOT = PROJECT.parent
SIGS_FILE = PROJECT / "core" / "src" / "game" / "signatures.inc"
LAYOUT_FILE = PROJECT / "core" / "src" / "game" / "layout.inc"

# DD_CANDIDATE_BUILD（U1 修复 FE 定格式，FF 接进工具）：repair --apply 写的候选记录，accept 换成同参数的 DD_KNOWN_BUILD。
# 候选版本不是已知版本：known_builds 里没有它，基线、verify、accept 都按未知版本处理（ADR 0035「候选版本」）
SIG_MACROS = ("DD_SIG", "DD_ENTRY", "DD_CHAIN_TARGET", "DD_RUNTIME_SELECT", "DD_KNOWN_BUILD", "DD_CANDIDATE_BUILD", "DD_DEPS")
# DD_FUNC、DD_ATTEST（U1 修复 FF，只给 Python 用，C++ 展开成空）：确认机制用，见 layout.inc 开头和 confirm.py
# DD_PROTO（U1 第四轮修复 FG，审核 D 的 D2-B2）：原型项的参数种类，给原型检查用，C++ 同样展开成空
LAYOUT_MACROS = ("DD_LAYOUT", "DD_EVIDENCE", "DD_OFFLINE", "DD_UNVERIFIED", "DD_NAMES", "DD_VALUES", "DD_GROUP",
                 "DD_STRUCT", "DD_FIELDS", "DD_POSITIONAL", "DD_FUNC", "DD_ATTEST", "DD_PROTO")
PROTO_KINDS = ("i", "f")  # DD_PROTO 的参数种类：i 整数类（指针、整数、bool），f 浮点；最后可以是 ...（变参）
SHA1_RE = re.compile(r"[0-9a-f]{40}")

SIG_KINDS = ("HOOK", "GLOBAL", "GLOBAL_ANY", "CODE")
SIG_REQUIRED = ("REQUIRED", "LOADER", "OPT", "ANCHOR")
ITEM_TYPES = ("OFFSET", "SIZE", "SLOT", "ENUM", "COUNT", "CONST", "TABLE")
ITEM_NEEDS = ("REQUIRED", "OPT")
ITEM_CHECKS = ("RUNTIME", "OFFLINE", "NONE")
ORIGINS = ("HIT", "TARGET", "HIT_VALUE", "VSLOT", "VSLOT_VALUE", "NOSIG")
WHERES = ("ENTRY", "WINDOW", "FUNC", "TEXT")
READS = ("NONE", "U8", "U16", "U32", "U64", "I8", "I32", "DEREF_U32", "REL32")

# DD_VALUES 里可以用的符号，C++ 一侧在包含 layout.inc 之前定义同名的 constexpr（见 layout.h）
VALUE_SYMBOLS = {"SRC_S": 1, "SRC_T": 2, "SRC_Y": 4}

# 依赖表的词汇（layout.inc 开头有说明）。topic:<名字> 不在这里，任意主题名都接受，可以用 * 结尾表示前缀
DEPENDENTS = {
    "core": "DDCore 整体（必需项，失效时 DDCore 停用，ADR 0006）",
    "loader": "加载器的早期 hook（CreateAppSystems），失效时 DDCore 不启动",
    "loader.version_ui": "加载器在主菜单显示自己的版本号（loader/version_ui.h），失效时只是不显示，加载器自己核对，DDCore 不管",
    "events.native": "原生事件桥（native.* 和映射的语义主题）",
    "events.query": "Query 桥（query.*）",
    "pvp": "PvP 判定：所有 .pre 主题、Query 写回、combat 写操作在 PvP 时停用的前提",
    "game.actor": "actor 句柄（actor_from_pointer、actor_find、actor_resolve，以及所有按句柄解析 actor 的能力）",
    "game.actor_info": "actor_info 的字段（生命、压力、最大生命、职业）",
    "game.actor_list": "party_heroes、battle_monsters",
    "game.battle": "战斗序号和战斗状态（battle_serial、battle_state，怪物句柄的有效性）",
    "game.mods": "启用 Mod 列表（mods_available、mod_count、mod_at）",
    "combat.buff_read": "buff_list、buff_get、buff_def_get",
    "combat.buff_add": "buff_add",
    "combat.buff_remove": "buff_remove",
    "combat.buff_define": "buff_define",
    "combat.effect_get": "effect_get",
    "combat.effect_apply": "effect_apply",
    "combat.effect_define": "effect_define",
    "combat.rule": "rule_register 注册的规则判定",
    "combat.skill": "skill_from_pointer、skill_info",
    "combat.enum": "enum_count、enum_name、enum_value、source_flags 和 combat 的参数校验",
    "persist": "持久化服务（persist.*、campaign.save 等主题）",
    "check": "只给校验和修复用（离线依据、锚点），DDCore 不用它的结果",
}


class ManifestError(Exception):
    pass


@dataclass
class Sig:
    id: str
    kind: str
    required: str
    steal: int
    capture: int
    pattern: str
    file: str
    line: int
    entry: str | None = None
    chain: bool = False
    runtime_select: bool = False
    deps: list = field(default_factory=list)
    has_deps: bool = False

    @property
    def need(self):
        """REQUIRED 和 LOADER 缺失时是必需项失效；OPT、ANCHOR 只影响依赖它的项。注意 LOADER 在这里也是 REQUIRED，
        要区分加载器的特征码时看 required。U1 第四轮修复 FG（审核 D 的 D3-S1）：依赖表里没有 loader 的 LOADER（只有
        loader.version_ui，主菜单版本号）缺失时只是不显示版本号，按 OPT 算。"""
        if self.required == "LOADER" and self.has_deps and "loader" not in self.deps:
            return "OPT"
        return "REQUIRED" if self.required in ("REQUIRED", "LOADER") else "OPT"


@dataclass
class Evidence:
    item: str
    sig: str
    origin: str
    arg: int
    where: str
    span: int
    pattern: str
    at: int
    read: str
    mul: int
    rel: str
    add: int
    line: int
    index: int = 0  # 同一项里的序号（从 0 起），报告和基线用

    def describe(self):
        origin = {"HIT": f"{self.sig} 的命中位置", "TARGET": f"{self.sig} 的解析结果",
                  "HIT_VALUE": f"{self.sig} 的命中位置 + 常量{self.arg:+d}",
                  "VSLOT": f"{self.sig} 虚表槽 {self.arg}", "VSLOT_VALUE": f"{self.sig} 虚表槽（常量）",
                  "NOSIG": ".text"}[self.origin]
        where = {"ENTRY": "起点处", "WINDOW": f"起点后 {self.span:#x} 字节内", "FUNC": "所在函数内", "TEXT": "整个 .text"}[self.where]
        return f"{origin}，{where}匹配 {self.pattern}"


@dataclass
class Item:
    id: str
    type: str
    value: int
    need: str
    check: str
    deps: list
    line: int
    evidence: list = field(default_factory=list)
    offline: list = field(default_factory=list)
    unverified: str | None = None
    names: list | None = None
    values: list | None = None
    funcs: list = field(default_factory=list)   # DD_FUNC：反汇编复核时这一项关联到的特征码（函数）或 RUNTIME 项（它的依据所在的函数）
    attest: str | None = None                   # DD_ATTEST：允许人工声明，清单写的理由
    proto: list | None = None                   # DD_PROTO：原型项的参数种类（"i"、"f"，最后可以是 "..."），没有参数是 []


@dataclass
class Group:
    """DD_GROUP（U1 修复 FB，只给 Python 用，C++ 忽略）：同一张虚表、同一个结构、同一个函数的原型这类「一起变」的项。
    组里有运行时能核对的成员（RUNTIME 项、特征码）变了或失效时，组里没有运行时依据的成员（NONE、OFFLINE 项）
    升级成「需要人工」，accept 要求逐项确认（审核 A 的 S4）。"""
    id: str
    text: str
    members: list
    line: int


@dataclass
class Struct:
    """DD_STRUCT（U1 修复 FC，只给 Python 用，C++ 展开成空）：一个结构（或者命中位置上一段固定的代码布局）。字段用 DD_FIELDS
    登记，verify 查同一结构（连同 base 链上的结构）里的字段按 [偏移, 偏移 + 宽度) 不重叠、不超出 size（审核 B 的阻断 2）。"""
    id: str
    size: str            # SIZE 清单项的名字，没有登记大小时是 NONE
    text: str
    base: str | None     # 基类结构（派生类的字段和基类的字段一起查重叠），没有时 None
    line: int
    fields: list = field(default_factory=list)   # [(清单项, 宽度, 行号)]，宽度见 Manifest.width


@dataclass
class Manifest:
    sigs: dict = field(default_factory=dict)
    known_builds: dict = field(default_factory=dict)
    candidate_builds: dict = field(default_factory=dict)   # DD_CANDIDATE_BUILD：sha1 -> 版本名（不是已知版本）
    candidate_lines: list = field(default_factory=list)    # [(sha1, 行号)]，清单检查查重复用
    items: dict = field(default_factory=dict)
    evidence: list = field(default_factory=list)
    groups: dict = field(default_factory=dict)
    structs: dict = field(default_factory=dict)
    positional: dict = field(default_factory=dict)   # DD_POSITIONAL：清单项 -> 说明
    sig_file: str = ""
    layout_file: str | None = None

    def width(self, token):
        """DD_FIELDS 的宽度：整数、SIZE 清单项的值，或者表达式（U1 修复 FF，审核 C 备注 1）。表达式是 ("expr", [[因子, ...], ...])：
        各项相加，每项是因子相乘，因子是整数或 SIZE / COUNT / OFFSET 清单项的值（例如 InstAdditionalCount * StdVectorSize，
        HeroId + ActorIdSize）。算不出时返回 None。"""
        if isinstance(token, int):
            return token
        if isinstance(token, tuple):
            total = 0
            for term in token[1]:
                prod = 1
                for f in term:
                    if isinstance(f, int):
                        prod *= f
                    elif f in self.items and isinstance(self.items[f].value, int):
                        prod *= self.items[f].value
                    else:
                        return None
                total += prod
            return total
        item = self.items.get(token)
        return item.value if item is not None else None

    def struct_chain(self, sid):
        """结构和它的 base 链（最多 8 层，防循环）。"""
        out = []
        while sid and sid in self.structs and sid not in out and len(out) < 8:
            out.append(sid)
            sid = self.structs[sid].base
        return out

    def value(self, name):
        """依据的对象的常量：清单项是它的值，特征码名字按 0 算（同一性依据），NONE 是 0。
        rel 是特征码名字时它的值是解析结果的 RVA，要映像才知道，见 evidence.rel_value。"""
        if name == "NONE":
            return 0
        if name in self.items:
            return self.items[name].value
        if name in self.sigs:
            return 0
        raise KeyError(name)

    def dependents_of(self, name):
        if name in self.items:
            return self.items[name].deps
        if name in self.sigs:
            return self.sigs[name].deps
        return []


# ---- 词法 ----

_IDENT = re.compile(r"[A-Za-z_]\w*")
_INT = re.compile(r"-?(?:0[xX][0-9A-Fa-f]+|\d+)[uUlL]*")
_STRING = re.compile(r'"((?:[^"\\]|\\.)*)"')


def _skip_comment(text, i):
    if text.startswith("//", i):
        end = text.find("\n", i)
        return len(text) if end < 0 else end
    if text.startswith("/*", i):
        end = text.find("*/", i + 2)
        return len(text) if end < 0 else end + 2
    return i


def iter_macros(text, names):
    """返回 [(宏名, [原始参数文本...], 行号)]。"""
    out = []
    i, n = 0, len(text)
    line_start = True
    while i < n:
        c = text[i]
        if c == "\n":
            line_start = True
            i += 1
            continue
        if c in " \t\r":
            i += 1
            continue
        j = _skip_comment(text, i)
        if j != i:
            i = j
            continue
        if c == "#" and line_start:
            # 预处理指令整行跳过（含反斜杠续行）
            while i < n:
                end = text.find("\n", i)
                end = n if end < 0 else end
                if text[i:end].rstrip().endswith("\\"):
                    i = end + 1
                    continue
                i = end
                break
            continue
        line_start = False
        if c == '"':
            m = _STRING.match(text, i)
            i = m.end() if m else i + 1
            continue
        m = _IDENT.match(text, i)
        if not m:
            i += 1
            continue
        name = m.group()
        i = m.end()
        if name not in names:
            continue
        k = i
        while k < n and text[k] in " \t":
            k += 1
        if k >= n or text[k] != "(":
            continue
        line = text.count("\n", 0, m.start()) + 1
        args, i = _parse_args(text, k + 1)
        out.append((name, args, line))
    return out


def _parse_args(text, i):
    args, current, depth = [], [], 0
    n = len(text)
    while i < n:
        c = text[i]
        j = _skip_comment(text, i)
        if j != i:
            current.append(" ")
            i = j
            continue
        if c == '"':
            m = _STRING.match(text, i)
            if not m:
                raise ManifestError(f"字符串没有结束（偏移 {i}）")
            current.append(m.group())
            i = m.end()
            continue
        if c == "(":
            depth += 1
        elif c == ")":
            if depth == 0:
                args.append("".join(current).strip())
                return args, i + 1
            depth -= 1
        elif c == "," and depth == 0:
            args.append("".join(current).strip())
            current = []
            i += 1
            continue
        current.append(c)
        i += 1
    raise ManifestError("宏参数没有结束")


def _unescape(body):
    return re.sub(r"\\(.)", lambda m: {"n": "\n", "t": "\t", "0": "\0"}.get(m.group(1), m.group(1)), body)


def literal(raw):
    """参数文本转成 Python 值：字符串、整数或标识符（str）。其他形式原样返回（表达式）。"""
    raw = raw.strip()
    if raw.startswith('"'):
        parts = _STRING.findall(raw)
        rest = _STRING.sub("", raw).strip()
        if rest:
            raise ManifestError(f"字符串参数里有多余的内容：{raw!r}")
        return "".join(_unescape(p) for p in parts)
    if _INT.fullmatch(raw):
        return int(raw.rstrip("uUlL"), 0)
    return raw


def _int(raw, what):
    value = literal(raw)
    if not isinstance(value, int):
        raise ManifestError(f"{what} 应该是整数：{raw!r}")
    return value


def _ident(raw, what, choices=None):
    value = literal(raw)
    if not isinstance(value, str) or not _IDENT.fullmatch(value) or raw.strip().startswith('"'):
        raise ManifestError(f"{what} 应该是标识符：{raw!r}")
    if choices and value not in choices:
        raise ManifestError(f"{what} 只能是 {'/'.join(choices)}：{value}")
    return value


def _string(raw, what):
    if not raw.strip().startswith('"'):
        raise ManifestError(f"{what} 应该是字符串：{raw!r}")
    return literal(raw)


def eval_value(raw):
    """DD_VALUES 的一项：整数或用 | 连接的整数和 VALUE_SYMBOLS。"""
    total = 0
    for part in raw.split("|"):
        part = part.strip()
        if part in VALUE_SYMBOLS:
            total |= VALUE_SYMBOLS[part]
        elif _INT.fullmatch(part):
            total |= int(part.rstrip("uUlL"), 0)
        else:
            raise ManifestError(f"DD_VALUES 里不认识的值：{raw!r}")
    return total


def split_deps(text):
    return [t for t in text.split() if t]


def parse_width(raw):
    """DD_FIELDS 的宽度：整数、清单项的名字，或者 `A * B`、`A + B` 的表达式（U1 修复 FF，审核 C 备注 1：InstAdditional 是 25 个
    vector 的数组，内嵌的子对象按 DDCore 读到的最远字段登记）。表达式返回 ("expr", [[因子, ...], ...])，先乘后加。"""
    value = literal(raw)
    if isinstance(value, int):
        return value
    if isinstance(value, str) and _IDENT.fullmatch(value) and not raw.strip().startswith('"'):
        return value
    text = raw.strip()
    if not re.fullmatch(r"[\w\s*+]+", text):
        raise ManifestError(f"DD_FIELDS 的宽度要写整数、清单项的名字或 A * B、A + B：{raw!r}")
    terms = []
    for term in text.split("+"):
        factors = []
        for f in term.split("*"):
            f = f.strip()
            if _INT.fullmatch(f):
                factors.append(int(f.rstrip("uUlL"), 0))
            elif _IDENT.fullmatch(f):
                factors.append(f)
            else:
                raise ManifestError(f"DD_FIELDS 的宽度表达式里不认识的 {f!r}：{raw!r}")
        terms.append(factors)
    return ("expr", terms)


def width_names(width):
    """宽度里引用的清单项名字。"""
    if isinstance(width, int):
        return []
    if isinstance(width, tuple):
        return [f for term in width[1] for f in term if isinstance(f, str)]
    return [width]


def width_text(width):
    if isinstance(width, tuple):
        return " + ".join(" * ".join(str(f) for f in term) for term in width[1])
    return str(width)


# ---- 加载 ----

def load(sig_file=None, layout_file=None, use_layout=True):
    """读清单。sig_file 默认 signatures.inc；layout_file 为 None 且 use_layout 时读默认的 layout.inc。"""
    m = Manifest()
    sig_path = Path(sig_file) if sig_file else SIGS_FILE
    m.sig_file = str(sig_path)
    _load_sigs(m, sig_path)
    if not m.known_builds and sig_path != SIGS_FILE and SIGS_FILE.exists():
        # 插件自己的特征码文件通常不写 DD_KNOWN_BUILD，版本名沿用主清单的
        for name, args, _line in iter_macros(SIGS_FILE.read_text(encoding="utf-8"), ("DD_KNOWN_BUILD",)):
            m.known_builds[literal(args[0]).lower()] = literal(args[1])
    if use_layout:
        layout_path = Path(layout_file) if layout_file else LAYOUT_FILE
        if layout_path.exists():
            m.layout_file = str(layout_path)
            _load_layout(m, layout_path)
        elif layout_file:
            raise ManifestError(f"布局清单不存在：{layout_path}")
    return m


def _where(path, line):
    return f"{Path(path).name}:{line}"


def _load_sigs(m, path):
    text = path.read_text(encoding="utf-8")
    pending = []
    for name, args, line in iter_macros(text, SIG_MACROS):
        at = _where(path, line)
        try:
            if name == "DD_SIG":
                if len(args) != 6:
                    raise ManifestError("DD_SIG 要 6 个参数")
                sig = Sig(_ident(args[0], "id"), _ident(args[1], "kind", SIG_KINDS), _ident(args[2], "required", SIG_REQUIRED),
                          _int(args[3], "steal"), _int(args[4], "capture"), _string(args[5], "pattern"), str(path), line)
                if sig.id in m.sigs:
                    raise ManifestError(f"特征码 {sig.id} 重复")
                m.sigs[sig.id] = sig
            elif name == "DD_KNOWN_BUILD":
                sha, label = _string(args[0], "sha1"), _string(args[1], "label")
                m.known_builds[sha.lower()] = label
            elif name == "DD_CANDIDATE_BUILD":
                if len(args) != 2:
                    raise ManifestError("DD_CANDIDATE_BUILD 要 SHA1 和版本名两个参数")
                sha, label = _string(args[0], "sha1"), _string(args[1], "label")
                m.candidate_builds[sha.lower()] = label
                m.candidate_lines.append((sha, line))
            else:
                pending.append((name, args, line))
        except ManifestError as e:
            raise ManifestError(f"{at}: {e}") from None
    for name, args, line in pending:
        at = _where(path, line)
        try:
            sid = _ident(args[0], "id")
            if sid not in m.sigs:
                raise ManifestError(f"{name} 引用了不存在的特征码 {sid}")
            sig = m.sigs[sid]
            if name == "DD_ENTRY":
                sig.entry = _string(args[1], "bytes")
            elif name == "DD_CHAIN_TARGET":
                sig.chain = True
            elif name == "DD_RUNTIME_SELECT":
                sig.runtime_select = True
            elif name == "DD_DEPS":
                sig.deps = split_deps(_string(args[1], "deps"))
                sig.has_deps = True
        except ManifestError as e:
            raise ManifestError(f"{at}: {e}") from None
    if not m.sigs:
        raise ManifestError(f"{path} 里没有 DD_SIG")


def _load_layout(m, path):
    text = path.read_text(encoding="utf-8")
    pending = []
    pending_fields = []
    for name, args, line in iter_macros(text, LAYOUT_MACROS):
        at = _where(path, line)
        try:
            if name == "DD_LAYOUT":
                if len(args) != 6:
                    raise ManifestError("DD_LAYOUT 要 6 个参数")
                item = Item(_ident(args[0], "id"), _ident(args[1], "type", ITEM_TYPES), _int(args[2], "value"),
                            _ident(args[3], "need", ITEM_NEEDS), _ident(args[4], "check", ITEM_CHECKS),
                            split_deps(_string(args[5], "deps")), line)
                if item.id in m.items:
                    raise ManifestError(f"清单项 {item.id} 重复")
                if item.id in m.sigs:
                    raise ManifestError(f"清单项 {item.id} 和特征码同名")
                m.items[item.id] = item
            else:
                pending.append((name, args, line))
        except ManifestError as e:
            raise ManifestError(f"{at}: {e}") from None
    for name, args, line in pending:
        at = _where(path, line)
        try:
            iid = _ident(args[0], "id")
            if name == "DD_EVIDENCE":
                if len(args) != 12:
                    raise ManifestError("DD_EVIDENCE 要 12 个参数")
                ev = Evidence(iid, _ident(args[1], "sig"), _ident(args[2], "origin", ORIGINS), _int(args[3], "arg"),
                              _ident(args[4], "where", WHERES), _int(args[5], "span"), _string(args[6], "pattern"),
                              _int(args[7], "at"), _ident(args[8], "read", READS), _int(args[9], "mul"), _ident(args[10], "rel"),
                              _int(args[11], "add"), line)
                if iid not in m.items and iid not in m.sigs:
                    raise ManifestError(f"DD_EVIDENCE 的对象 {iid} 既不是清单项也不是特征码")
                owner = m.items[iid].evidence if iid in m.items else [e for e in m.evidence if e.item == iid]
                ev.index = len(owner)
                if iid in m.items:
                    m.items[iid].evidence.append(ev)
                m.evidence.append(ev)
                continue
            if name == "DD_GROUP":
                if len(args) < 3:
                    raise ManifestError("DD_GROUP 要组名、说明和至少一个成员")
                if iid in m.groups:
                    raise ManifestError(f"组 {iid} 重复")
                m.groups[iid] = Group(iid, _string(args[1], "说明"), [_ident(a, "成员") for a in args[2:]], line)
                continue
            if name == "DD_STRUCT":
                if len(args) not in (3, 4):
                    raise ManifestError("DD_STRUCT 要结构名、大小项（没有写 NONE）、说明，可以再加基类结构")
                if iid in m.structs:
                    raise ManifestError(f"结构 {iid} 重复")
                m.structs[iid] = Struct(iid, _ident(args[1], "大小项"), _string(args[2], "说明"),
                                        _ident(args[3], "基类结构") if len(args) == 4 else None, line)
                continue
            if name == "DD_FIELDS":
                if len(args) < 3:
                    raise ManifestError("DD_FIELDS 要结构名、宽度和至少一个字段")
                width = parse_width(args[1])
                pending_fields.append((iid, width, [_ident(a, "字段") for a in args[2:]], line))
                continue
            if name == "DD_FUNC":
                if len(args) < 2:
                    raise ManifestError("DD_FUNC 要清单项和至少一个特征码或 RUNTIME 清单项")
                if iid not in m.items:
                    raise ManifestError(f"DD_FUNC 引用了不存在的清单项 {iid}")
                m.items[iid].funcs += [_ident(a, "关联的特征码或清单项") for a in args[1:]]
                continue
            if name == "DD_ATTEST":
                if len(args) != 2:
                    raise ManifestError("DD_ATTEST 要清单项和理由")
                if iid not in m.items:
                    raise ManifestError(f"DD_ATTEST 引用了不存在的清单项 {iid}")
                m.items[iid].attest = _string(args[1], "理由")
                continue
            if name == "DD_PROTO":
                if len(args) != 2:
                    raise ManifestError("DD_PROTO 要原型项和参数种类")
                if iid not in m.items:
                    raise ManifestError(f"DD_PROTO 引用了不存在的清单项 {iid}")
                if m.items[iid].proto is not None:
                    raise ManifestError(f"{iid} 的 DD_PROTO 重复")
                m.items[iid].proto = _string(args[1], "参数种类").split()
                continue
            if name == "DD_POSITIONAL":
                if len(args) != 2:
                    raise ManifestError("DD_POSITIONAL 要清单项和说明")
                if iid not in m.items:
                    raise ManifestError(f"DD_POSITIONAL 引用了不存在的清单项 {iid}")
                m.positional[iid] = _string(args[1], "说明")
                continue
            if iid not in m.items:
                raise ManifestError(f"{name} 引用了不存在的清单项 {iid}")
            item = m.items[iid]
            if name == "DD_OFFLINE":
                item.offline.append(_ident(args[1], "check"))
            elif name == "DD_UNVERIFIED":
                item.unverified = _string(args[1], "说明")
            elif name == "DD_NAMES":
                item.names = [_string(a, "名字") for a in args[1:]]
            elif name == "DD_VALUES":
                item.values = [eval_value(a) for a in args[1:]]
        except ManifestError as e:
            raise ManifestError(f"{at}: {e}") from None
    for sid, width, members, line in pending_fields:
        if sid not in m.structs:
            raise ManifestError(f"{_where(path, line)}: DD_FIELDS 引用了没有 DD_STRUCT 的结构 {sid}")
        m.structs[sid].fields += [(member, width, line) for member in members]


# ---- 检查清单本身 ----

def lint(m, require_deps=True):
    """返回问题列表（字符串）。require_deps：每条特征码都要有 DD_DEPS（主清单要求，插件的 --sigs 文件不要求）。"""
    problems = []

    def dep_ok(token):
        return token in DEPENDENTS or (token.startswith("topic:") and len(token) > 6)

    for sig in m.sigs.values():
        at = _where(sig.file, sig.line)
        try:
            compile_check(sig.pattern)
        except ValueError as e:
            problems.append(f"{at} {sig.id}：{e}")
        if require_deps and not sig.has_deps:
            problems.append(f"{at} {sig.id}：没有 DD_DEPS")
        for token in sig.deps:
            if not dep_ok(token):
                problems.append(f"{at} {sig.id}：依赖表里不认识的 {token}")
        if sig.need == "REQUIRED" and sig.has_deps and not ({"core", "loader"} & set(sig.deps)):
            problems.append(f"{at} {sig.id}：必需的特征码，依赖表里要有 core 或 loader")
        if sig.kind == "HOOK" and sig.steal < 5:
            # jmp rel32 要 5 字节：加载器编译期断言、DDCore 的 hook 引擎装的时候拒绝（审核 A 备注 4，verify 也查）
            problems.append(f"{at} {sig.id}：HOOK 的 steal 至少 5（放得下 jmp rel32）")
        if sig.kind in ("GLOBAL", "GLOBAL_ANY") and sig.capture + 4 > len(sig.pattern.split()):
            problems.append(f"{at} {sig.id}：capture 超出特征码长度")
        if sig.runtime_select and sig.kind != "GLOBAL_ANY":
            problems.append(f"{at} {sig.id}：DD_RUNTIME_SELECT 只用于 GLOBAL_ANY")
    # 候选记录（U1 修复 FF）：SHA1 是 40 位小写十六进制，每个 SHA1 至多一行，不能同时是已知版本
    seen_cand = {}
    for sha, line in m.candidate_lines:
        at = f"{Path(m.sig_file).name}:{line}"
        if not SHA1_RE.fullmatch(sha):
            problems.append(f"{at} DD_CANDIDATE_BUILD：SHA1 要写 40 位小写十六进制（{sha!r}）")
        if sha.lower() in seen_cand:
            problems.append(f"{at} DD_CANDIDATE_BUILD：{sha} 已经在第 {seen_cand[sha.lower()]} 行有一条候选记录")
        seen_cand.setdefault(sha.lower(), line)
        if sha.lower() in m.known_builds:
            problems.append(f"{at} DD_CANDIDATE_BUILD：{sha} 已经是已知版本 {m.known_builds[sha.lower()]}，候选记录要删掉")
    for item in m.items.values():
        at = f"{Path(m.layout_file).name}:{item.line}" if m.layout_file else str(item.line)
        if not item.deps:
            problems.append(f"{at} {item.id}：依赖表为空")
        for token in item.deps:
            if not dep_ok(token):
                problems.append(f"{at} {item.id}：依赖表里不认识的 {token}")
        if item.need == "REQUIRED" and "core" not in item.deps:
            problems.append(f"{at} {item.id}：必需项的依赖表里要有 core")
        if item.check == "RUNTIME" and not item.evidence:
            problems.append(f"{at} {item.id}：标成 RUNTIME 但没有 DD_EVIDENCE")
        if item.check == "OFFLINE" and (item.evidence or not item.offline):
            problems.append(f"{at} {item.id}：标成 OFFLINE 时要有 DD_OFFLINE、不能有 DD_EVIDENCE")
        if item.check == "NONE" and (item.evidence or item.offline or not item.unverified):
            problems.append(f"{at} {item.id}：标成 NONE 时只能有 DD_UNVERIFIED（写明怎么核实）")
        if item.check != "NONE" and item.unverified:
            problems.append(f"{at} {item.id}：有依据的项不要写 DD_UNVERIFIED")
        if item.type == "TABLE":
            content = item.names if item.names is not None else item.values
            if content is None:
                problems.append(f"{at} {item.id}：TABLE 要有 DD_NAMES 或 DD_VALUES")
            elif len(content) != item.value:
                problems.append(f"{at} {item.id}：TABLE 的值 {item.value} 和表的项数 {len(content)} 不一致")
        elif item.names is not None or item.values is not None:
            problems.append(f"{at} {item.id}：只有 TABLE 能带 DD_NAMES / DD_VALUES")
        # 确认机制的声明（U1 修复 FF）：DD_FUNC 关联到特征码或 RUNTIME 项；DD_ATTEST 只给 NONE 项，要写理由
        for ref in item.funcs:
            if ref not in m.sigs and not (ref in m.items and m.items[ref].check == "RUNTIME"):
                problems.append(f"{at} {item.id}：DD_FUNC 的 {ref} 要是特征码或 RUNTIME 清单项（反汇编复核看它的函数）")
        if item.attest is not None and item.check != "NONE":
            problems.append(f"{at} {item.id}：DD_ATTEST 只用于 NONE 项（有依据的项不靠人工声明）")
        if item.attest is not None and len(item.attest.strip()) < 8:
            problems.append(f"{at} {item.id}：DD_ATTEST 要写明为什么可以人工声明")
        # 原型项的参数种类（U1 第四轮修复 FG）：主清单的每个 Proto<函数> 都要有；COUNT 是 C++ 转发或传入的个数，不能少于固定参数
        if item.proto is not None:
            kinds = item.proto
            fixed = kinds[:-1] if kinds and kinds[-1] == "..." else kinds
            bad = [k for k in fixed if k not in PROTO_KINDS]
            if bad:
                problems.append(f"{at} {item.id}：DD_PROTO 里不认识的参数种类 {bad}（只能是 i、f，最后可以是 ...）")
            if not item.id.startswith("Proto") or item.type != "COUNT":
                problems.append(f"{at} {item.id}：DD_PROTO 只用于原型项（Proto<函数>，COUNT）")
            elif len(fixed) > item.value:
                problems.append(f"{at} {item.id}：DD_PROTO 有 {len(fixed)} 个固定参数，多于 C++ 转发或传入的 {item.value} 个")
        elif require_deps and item.id.startswith("Proto") and item.type == "COUNT":
            problems.append(f"{at} {item.id}：原型项要有 DD_PROTO（参数种类，给原型检查用）")
    for group in m.groups.values():
        at = f"{Path(m.layout_file).name}:{group.line}" if m.layout_file else str(group.line)
        for member in group.members:
            if member not in m.items and member not in m.sigs:
                problems.append(f"{at} 组 {group.id}：成员 {member} 既不是清单项也不是特征码")
        if len(set(group.members)) != len(group.members):
            problems.append(f"{at} 组 {group.id}：成员重复")
        # U1 修复 FC：组同时是运行时的组规则（一项不成立整组停用，审核 B 的阻断 2）和同组升级的单位，只要有运行时能核对的
        # 成员就起作用（FB 原来要求同时有没有运行时依据的成员，EffectApplyResultSize 有了运行时依据以后那个组只剩 RUNTIME 项）
        triggers = [x for x in group.members if x in m.sigs or (x in m.items and m.items[x].check == "RUNTIME")]
        if not triggers or len(group.members) < 2:
            problems.append(f"{at} 组 {group.id}：至少两个成员，其中要有运行时能核对的成员（RUNTIME 项或特征码），否则这个组不起作用")
    grouped = {x for g in m.groups.values() for x in g.members}
    for iid, text in m.positional.items():
        item = m.items[iid]
        at = f"{Path(m.layout_file).name}:{item.line}" if m.layout_file else str(item.line)
        if item.check != "RUNTIME":
            problems.append(f"{at} {iid}：DD_POSITIONAL 只用于 RUNTIME 项（只有位置型的运行时依据）")
        if iid not in grouped:
            problems.append(f"{at} {iid}：DD_POSITIONAL 的项要在某个 DD_GROUP 里（同组有变化时升级成需要人工）")
    problems += lint_structs(m)
    for ev in m.evidence:
        at = f"{Path(m.layout_file).name}:{ev.line}" if m.layout_file else str(ev.line)
        what = f"{at} {ev.item} 的依据 {ev.index}"
        try:
            length = compile_check(ev.pattern)
        except ValueError as e:
            problems.append(f"{what}：{e}")
            continue
        if ev.origin == "NOSIG":
            if ev.sig != "NONE" or ev.where != "TEXT":
                problems.append(f"{what}：NOSIG 只能配 sig=NONE、where=TEXT")
        else:
            if ev.sig not in m.sigs:
                problems.append(f"{what}：特征码 {ev.sig} 不存在")
            elif ev.origin in ("VSLOT", "VSLOT_VALUE") and m.sigs[ev.sig].kind != "GLOBAL":
                problems.append(f"{what}：虚表起点要求 GLOBAL 特征码")
            elif ev.origin in ("TARGET", "VSLOT", "VSLOT_VALUE") and m.sigs[ev.sig].runtime_select:
                # 按内容选的候选只有运行时才选得出来（文件里的表是空的），离线和运行时的起点会不同
                problems.append(f"{what}：DD_RUNTIME_SELECT 的特征码只能用 HIT 当起点")
            if ev.where == "TEXT":
                problems.append(f"{what}：where=TEXT 时 origin 要写 NOSIG")
        if ev.origin in ("VSLOT_VALUE", "HIT_VALUE") and ev.item not in m.items:
            problems.append(f"{what}：{ev.origin} 只能用于清单项")
        if ev.arg and ev.origin not in ("VSLOT", "HIT_VALUE"):
            problems.append(f"{what}：arg 只用于 VSLOT 和 HIT_VALUE，其余写 0")
        if ev.where == "WINDOW" and ev.span <= 0:
            problems.append(f"{what}：WINDOW 要给 span")
        if ev.rel != "NONE" and ev.rel not in m.items and ev.rel not in m.sigs:
            problems.append(f"{what}：rel {ev.rel} 不存在")
        width = {"NONE": 0, "U8": 1, "I8": 1, "U16": 2, "U32": 4, "I32": 4, "U64": 8, "DEREF_U32": 4, "REL32": 4}[ev.read]
        if ev.read != "NONE" and not 0 <= ev.at <= length - width:
            problems.append(f"{what}：读取位置 {ev.at} 超出特征码")
        if ev.read == "NONE" and (ev.mul or ev.add or ev.rel != "NONE"):
            problems.append(f"{what}：read=NONE 时 mul、rel、add 要写 0 / NONE / 0")
        if ev.read == "REL32" and ev.rel not in m.sigs:
            problems.append(f"{what}：REL32 读出的是 RVA，rel 要写特征码名字")
        if ev.read not in ("NONE", "REL32") and (ev.rel == "NONE" or ev.rel in m.items):
            expected = m.value(ev.item) * ev.mul + m.value(ev.rel) + ev.add
            bits = 8 * width
            low, high = (-(1 << (bits - 1)), 1 << (bits - 1)) if ev.read in ("I8", "I32") else (0, 1 << bits)
            if not low <= expected < high:
                problems.append(f"{what}：期望值 {expected:#x} 超出 {ev.read} 的范围（读取不截断，换更宽的读取或有符号读取）")
        if ev.read != "NONE" and 0 <= ev.at <= length - width:
            # U1 修复 FC（审核 B 的阻断 3）：捕获字节之后要有锚，规则见 align.tail_anchor
            why = _tail_anchor(ev.pattern, ev.at)
            if why:
                problems.append(f"{what}：捕获字节之后没有锚：{why}")
    return problems


_CS = None


def _tail_anchor(pattern, at):
    global _CS
    from . import align
    from .fingerprint import engine
    if _CS is None:
        _CS = engine()
    return align.tail_anchor(pattern, at, _CS)


def overlaps(m):
    """同一结构里字段的重叠和越界（U1 修复 FC，审核 B 的阻断 2）。字段区间是 [值, 值 + 宽度)，结构连同 base 链上的字段一起查
    （只报至少一方是这个结构自己的字段的那一对，基类里的字段对在基类里报）；结构有大小项时自己的字段不能超出它。
    返回 [{"struct", "items": [字段...], "why"}]，清单声明有错（lint_structs 会报）的字段跳过。"""
    out = []

    def usable(member, width):
        return member in m.items and m.items[member].type == "OFFSET" and _width_ok(m, width) and (m.width(width) or 0) > 0

    for s in m.structs.values():
        own = [(member, m.items[member].value, m.width(width)) for member, width, _line in s.fields if usable(member, width)]
        inherited = []
        for base in m.struct_chain(s.base) if s.base else []:
            inherited += [(member, m.items[member].value, m.width(width)) for member, width, _line in m.structs[base].fields
                          if usable(member, width)]
        pairs = [(a, b) for i, a in enumerate(own) for b in own[i + 1:]] + [(a, b) for a in own for b in inherited]
        for (na, va, wa), (nb, vb, wb) in pairs:
            if na != nb and va < vb + wb and vb < va + wa:
                out.append({"struct": s.id, "items": [na, nb],
                            "why": f"结构 {s.id} 里 {na} [{va:#x}, {va + wa:#x}) 和 {nb} [{vb:#x}, {vb + wb:#x}) 重叠"})
        if s.size != "NONE" and s.size in m.items:
            size = m.items[s.size].value
            for name, value, width in own:
                if value + width > size:
                    out.append({"struct": s.id, "items": [name, s.size],
                                "why": f"结构 {s.id} 里 {name} [{value:#x}, {value + width:#x}) 超出大小 {s.size} = {size:#x}"})
    return out


def _width_ok(m, width):
    """宽度的声明成立：整数大于 0；单个名字是 SIZE 清单项；表达式里的名字是 SIZE、COUNT 或 OFFSET 清单项（OFFSET 用于「到某个
    字段之后」这类下界，例如内嵌的 Hero 至少到 HeroId + ActorIdSize）。"""
    if isinstance(width, int):
        return width > 0
    if isinstance(width, tuple):
        return all(n in m.items and m.items[n].type in ("SIZE", "COUNT", "OFFSET") for n in width_names(width))
    return width in m.items and m.items[width].type == "SIZE"


def lint_structs(m):
    """DD_STRUCT / DD_FIELDS 的声明是否成立（重叠本身是 verify 的失效，见 verify.overlaps）。"""
    problems = []
    groups_of = {}
    for g in m.groups.values():
        for x in g.members:
            groups_of.setdefault(x, set()).add(g.id)
    for s in m.structs.values():
        at = f"{Path(m.layout_file).name}:{s.line}" if m.layout_file else str(s.line)
        if s.size != "NONE" and (s.size not in m.items or m.items[s.size].type != "SIZE"):
            problems.append(f"{at} 结构 {s.id}：大小项 {s.size} 要是 SIZE 清单项（没有登记大小时写 NONE）")
        if s.base is not None and s.base not in m.structs:
            problems.append(f"{at} 结构 {s.id}：基类结构 {s.base} 没有 DD_STRUCT")
        if s.base is not None and s.id in m.struct_chain(s.base):
            problems.append(f"{at} 结构 {s.id}：基类链有循环")
        if not s.fields:
            problems.append(f"{at} 结构 {s.id}：没有 DD_FIELDS")
        seen = set()
        common = None
        for member, width, line in s.fields:
            fat = f"{Path(m.layout_file).name}:{line}" if m.layout_file else str(line)
            if member in seen:
                problems.append(f"{fat} 结构 {s.id}：字段 {member} 重复")
            seen.add(member)
            if member not in m.items or m.items[member].type != "OFFSET":
                problems.append(f"{fat} 结构 {s.id}：字段 {member} 要是 OFFSET 清单项")
                continue
            if isinstance(width, int):
                if width <= 0:
                    problems.append(f"{fat} 结构 {s.id}：{member} 的宽度要大于 0")
            elif not _width_ok(m, width):
                problems.append(f"{fat} 结构 {s.id}：{member} 的宽度 {width_text(width)} 要是整数、SIZE 清单项，或者由整数和"
                                " SIZE / COUNT / OFFSET 清单项组成的 A * B、A + B")
            elif not (m.width(width) or 0) > 0:
                problems.append(f"{fat} 结构 {s.id}：{member} 的宽度 {width_text(width)} 算出来不大于 0")
            mine = groups_of.get(member, set())
            common = set(mine) if common is None else common & mine
        # U1 修复 FF：只有字段里有 RUNTIME 项时才要求同组（组规则只管运行时核对的项）；全是 NONE、OFFLINE 的结构（事件和 Query 的
        # 负载、技能对象）不编组，也可以登记字段宽度，让重叠检查管到它们（审核 C 备注 1）
        runtime = any(member in m.items and m.items[member].check == "RUNTIME" for member, _w, _l in s.fields)
        if s.fields and runtime and not common:
            problems.append(f"{at} 结构 {s.id}：字段要都在同一个 DD_GROUP 里（运行时一项不成立整组停用，审核 B 的阻断 2）")
    # 有 RUNTIME 偏移的组，组里的 OFFSET 项都要登记宽度（否则重叠检查漏掉它）
    declared = {member for s in m.structs.values() for member, _w, _l in s.fields}
    for g in m.groups.values():
        offsets = [x for x in g.members if x in m.items and m.items[x].type == "OFFSET"]
        if not any(m.items[x].check == "RUNTIME" for x in offsets):
            continue
        for x in offsets:
            if x not in declared:
                item = m.items[x]
                at = f"{Path(m.layout_file).name}:{item.line}" if m.layout_file else str(item.line)
                problems.append(f"{at} {x}：组 {g.id} 里有运行时核对的偏移，这一项要用 DD_FIELDS 登记属于哪个结构、占几个字节")
    return problems


def compile_check(pattern):
    tokens = pattern.split()
    if not tokens:
        raise ValueError("空特征码")
    for t in tokens:
        if t != "??" and not re.fullmatch(r"[0-9A-Fa-f]{2}", t):
            raise ValueError(f"特征码里有无效的字节 {t!r}")
    return len(tokens)
