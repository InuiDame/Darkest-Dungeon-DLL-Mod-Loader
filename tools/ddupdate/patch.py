"""清单文件（signatures.inc、layout.inc）的文本改写和 unified diff。只改宏的参数，注释和排版不动。

宏按 manifest 解析器记下的行号定位（Sig.line、Item.line、Evidence.line），从那一行里找宏名，用解析器的参数切分得到
宏的结束位置，整段换成新的宏调用（参数之间用「, 」）。DD_ENTRY、DD_KNOWN_BUILD 没有记行号，按 id 查找。
"""
import difflib
import re
from pathlib import Path

from .manifest import ManifestError, _parse_args


def _line_offset(text, line):
    pos = 0
    for _ in range(line - 1):
        pos = text.index("\n", pos) + 1
    return pos


def _find_macro(text, name, line=None, first_arg=None):
    """返回 (宏名起点, 参数列表, 结束位置)。"""
    if line is not None:
        start = _line_offset(text, line)
        m = re.compile(rf"\b{name}\s*\(").search(text, start)
        if not m or text.count("\n", start, m.start()):
            raise ManifestError(f"第 {line} 行没有 {name}")
    else:
        pattern = re.compile(rf"^\s*{name}\s*\(\s*{re.escape(first_arg)}\s*,", re.M)
        m = pattern.search(text)
        if not m:
            return None
        m = re.compile(rf"\b{name}\s*\(").search(text, m.start())
    args, end = _parse_args(text, m.end())
    return m.start(), args, end


def _replace(text, name, start, end, args):
    return text[:start] + f"{name}(" + ", ".join(args) + ")" + text[end:]


def fmt_int(value, like):
    """按原参数的写法（十六进制 / 十进制）写整数。"""
    like = like.strip()
    if re.fullmatch(r"-?0[xX][0-9A-Fa-f]+", like):
        digits = len(like.lstrip("-")) - 2
        body = f"{abs(value):0{digits}X}" if digits >= 2 and len(f"{abs(value):X}") <= digits else f"{abs(value):X}"
        return ("-" if value < 0 else "") + "0x" + body
    return str(value)


def set_sig(text, sig, pattern, steal, capture, entry):
    start, args, end = _find_macro(text, "DD_SIG", sig.line)
    args = list(args)
    args[3], args[4], args[5] = str(steal), str(capture), f'"{pattern}"'
    text = _replace(text, "DD_SIG", start, end, args)
    if entry is not None:
        found = _find_macro(text, "DD_ENTRY", first_arg=sig.id)
        if found:
            s, a, e = found
            text = _replace(text, "DD_ENTRY", s, e, [a[0], f'"{entry}"'])
    return text


def set_item_value(text, item, value):
    start, args, end = _find_macro(text, "DD_LAYOUT", item.line)
    args = list(args)
    args[2] = fmt_int(value, args[2])
    return _replace(text, "DD_LAYOUT", start, end, args)


def set_evidence(text, ev, pattern, at, read):
    start, args, end = _find_macro(text, "DD_EVIDENCE", ev.line)
    args = list(args)
    if args[0].strip() != ev.item:
        raise ManifestError(f"第 {ev.line} 行的 DD_EVIDENCE 不是 {ev.item} 的")
    args[6], args[7], args[8] = f'"{pattern}"', str(at), read
    return _replace(text, "DD_EVIDENCE", start, end, args)


def add_known_build(text, sha1, label, line=None):
    line = line or f'DD_KNOWN_BUILD("{sha1}", "{label}")'
    matches = list(re.finditer(r"^DD_(?:KNOWN|CANDIDATE)_BUILD\(.*\)[ \t]*$", text, re.M))
    if matches:
        pos = matches[-1].end()
        return text[:pos] + "\n" + line + text[pos:]
    return text.rstrip("\n") + "\n" + line + "\n"


_CANDIDATE_LINE = r'^DD_CANDIDATE_BUILD\(\s*"{sha}"\s*,\s*"[^"]*"\s*\)[ \t]*$'


def set_candidate_build(text, sha1, label):
    """写候选记录（U1 修复 FF，格式是 FE 定的 DD_CANDIDATE_BUILD("<SHA1>", "<版本名>")）：这个 SHA1 已有一行时换掉（版本名可能
    变了），没有时放在最后一个 DD_KNOWN_BUILD 之后（没有 DD_KNOWN_BUILD 时放在文件末尾）。每个 SHA1 至多一行。"""
    line = f'DD_CANDIDATE_BUILD("{sha1}", "{label}")'
    pattern = re.compile(_CANDIDATE_LINE.format(sha=re.escape(sha1)), re.M | re.I)
    if pattern.search(text):
        return pattern.sub(line, text, count=1)
    return add_known_build(text, sha1, label, line=line)


def convert_candidate_build(text, sha1, label):
    """accept 把这个 SHA1 的候选记录原地换成同参数的 DD_KNOWN_BUILD。返回 (新文本, 换了没有)。"""
    pattern = re.compile(_CANDIDATE_LINE.format(sha=re.escape(sha1)), re.M | re.I)
    if not pattern.search(text):
        return text, False
    return pattern.sub(f'DD_KNOWN_BUILD("{sha1}", "{label}")', text, count=1), True


def line_edits(old, new):
    """两份文本（换行按 LF）逐行的改动：[{"at": 改之前的行号（从 1 起）, "before": [行...], "after": [行...]}]。accept 记进确认记录，
    事后按它把 accept 之后的清单还原成确认时的清单（confirm.audit）。"""
    a, b = old.replace("\r\n", "\n").split("\n"), new.replace("\r\n", "\n").split("\n")
    out = []
    for tag, i1, i2, j1, j2 in difflib.SequenceMatcher(None, a, b, autojunk=False).get_opcodes():
        if tag != "equal":
            out.append({"at": i1 + 1, "at_after": j1 + 1, "before": a[i1:i2], "after": b[j1:j2]})
    return out


def undo_edits(new, edits):
    """line_edits 的反操作：从改之后的文本还原改之前的文本。对不上（改之后的文本又被改过）时抛 ValueError。"""
    lines = new.replace("\r\n", "\n").split("\n")
    for e in sorted(edits, key=lambda e: e["at_after"], reverse=True):
        j = e["at_after"] - 1
        if lines[j:j + len(e["after"])] != e["after"]:
            raise ValueError(f"第 {e['at_after']} 行起和 accept 时写的内容不同")
        lines[j:j + len(e["after"])] = e["before"]
    return "\n".join(lines)


def diff(old, new, path):
    return "".join(difflib.unified_diff(old.splitlines(keepends=True), new.splitlines(keepends=True),
                                        fromfile=f"a/{path}", tofile=f"b/{path}"))


def write_keep_newlines(path, text):
    """把改过的清单写回文件，换行保持原文件的写法（CRLF 或 LF；Windows 上 write_text 会把 LF 全改成 CRLF）。
    text 是 read_text 读进来再改的，里面只有 LF。"""
    path = Path(path)
    newline = "\r\n" if path.is_file() and b"\r\n" in path.read_bytes() else "\n"
    with open(path, "w", encoding="utf-8", newline=newline) as f:
        f.write(text.replace("\r\n", "\n"))
