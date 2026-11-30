#!/usr/bin/env python3
"""Check that a C++ file split only moved code (the "move-only check").

The script cuts the old file and the new set of files into top-level items
(every declaration or definition at namespace scope, with the comments in front
of it) and records for each item its namespace path and the stack of
preprocessor conditions (#if/#ifdef/#ifndef/#else branches) around it. Item text
is compared with all whitespace runs collapsed.

It passes when the two multisets are equal, allowing only these linkage edits:

* an anonymous namespace becomes one of the ``--detail-ns`` namespaces
  (reported item by item);
* a leading ``static`` is dropped from a namespace-scope item (reported);
* the new set adds pure declarations: items without a body ending in ``;``
  (``extern`` variables, function prototypes, ``using namespace``), reported;
* default arguments move off a definition (onto its new header declaration),
  reported so the reviewer can check the declaration carries the same values;
* a moved item's leading comment changes, or comment-only items and
  ``#pragma once`` are added (both reported with their text).

Items are matched strictest key first (exact text, then without the leading
comment, then without default arguments), so a looser key never takes an item
an exact one would match. Everything else (an item removed, changed, added with a body, or moved under a
different #if context) is a failure. Include lines are listed for information,
not checked. The scanner is a heuristic lexer (comments, string/char/raw-string
literals, braces), not a C++ parser: it assumes no macros that open or close
braces at namespace scope.

Usage:
  python3 tools/agent/check_move_only.py --old origin/main:apps/x.cpp \
      --new apps/x.cpp apps/x_part.cpp apps/x_detail.h --detail-ns x_detail

``--old`` takes a file path or ``<git-rev>:<path>``. Exit status 0 on a pure
move, 1 otherwise.
"""
from __future__ import annotations

import argparse
import collections
import re
import subprocess
import sys
from pathlib import Path

ANON = "(anonymous)"


def read_source(spec: str) -> str:
    if ":" in spec and not Path(spec).exists():
        return subprocess.run(["git", "show", spec], check=True, capture_output=True, text=True).stdout
    return Path(spec).read_text()


class Item:
    def __init__(self, text, ns, ctx, line, origin):
        self.text, self.ns, self.ctx, self.line, self.origin = text, ns, ctx, line, origin


def scan(src: str, origin: str):
    """Return (items, includes) for one file."""
    items, includes = [], []
    ns_stack = []           # namespace names
    ctx_stack = []          # [condition, branch]
    i, n, line = 0, len(src), 1
    buf, buf_line = [], None    # text of the current item (and leading comments)
    depth = 0                   # brace depth inside the current item
    head_kind = None            # 'aggregate' (struct/class/enum/union/= init) or 'plain'
    at_line_start = True

    def flush():
        nonlocal buf, buf_line
        text = "".join(buf).strip()
        if text:
            items.append(Item(text, tuple(ns_stack), tuple(tuple(c) for c in ctx_stack), buf_line, origin))
        buf, buf_line = [], None

    def significant(text):
        # text without comments, for statement-head analysis
        return re.sub(r"//[^\n]*|/\*.*?\*/", " ", text, flags=re.S)

    while i < n:
        c = src[i]
        # preprocessor directive at line start
        if at_line_start and c in " \t":
            j = i
            while j < n and src[j] in " \t":
                j += 1
            if j < n and src[j] == "#":
                buf.append(src[i:j])
                i = j
                c = src[i]
        if at_line_start and c == "#":
            j = src.find("\n", i)
            j = n if j < 0 else j
            while src[j - 1] == "\\" and j < n:
                k = src.find("\n", j + 1)
                j = n if k < 0 else k
            directive = src[i:j]
            if depth > 0 or significant("".join(buf)).strip():
                buf.append(directive)       # inside an item: part of its text
            else:
                d = directive[1:].strip()
                word = d.split()[0] if d.split() else ""
                if word in ("if", "ifdef", "ifndef"):
                    ctx_stack.append([" ".join(d.split()), "then"])
                elif word in ("elif", "else"):
                    ctx_stack[-1][1] = " ".join(d.split())
                elif word == "endif":
                    ctx_stack.pop()
                elif word == "include":
                    includes.append((" ".join(d.split()), tuple(tuple(c) for c in ctx_stack)))
                else:
                    items.append(Item(directive, tuple(ns_stack), tuple(tuple(c) for c in ctx_stack), line, origin))
                # drop whitespace-only buffer before a directive; keep comments
                if not "".join(buf).strip():
                    buf, buf_line = [], None
            i = j
            continue
        at_line_start = False
        # comments and literals
        if src.startswith("//", i):
            j = src.find("\n", i)
            j = n if j < 0 else j
            if buf_line is None:
                buf_line = line
            buf.append(src[i:j])
            i = j
            continue
        if src.startswith("/*", i):
            j = src.find("*/", i + 2) + 2
            if buf_line is None:
                buf_line = line
            buf.append(src[i:j])
            line += src.count("\n", i, j)
            i = j
            continue
        m = re.match(r'(?:u8|u|U|L)?R"([^(\s]*)\(', src[i:i + 40])
        if m and (i == 0 or not (src[i - 1].isalnum() or src[i - 1] == "_")):
            end = src.find(")" + m.group(1) + '"', i + m.end())
            j = end + len(m.group(1)) + 2
            buf.append(src[i:j])
            line += src.count("\n", i, j)
            i = j
            continue
        if c in "\"'":
            if c == "'" and i > 0 and (src[i - 1].isalnum()) and src[i + 1:i + 2].isalnum():
                buf.append(c)       # digit separator 1'000
                i += 1
                continue
            j = i + 1
            while j < n and src[j] != c:
                j += 2 if src[j] == "\\" else 1
            j += 1
            if buf_line is None:
                buf_line = line
            buf.append(src[i:j])
            i = j
            continue
        if c == "\n":
            line += 1
            at_line_start = True
            buf.append(c)
            i += 1
            continue
        if c.isspace():
            buf.append(c)
            i += 1
            continue
        if buf_line is None:
            buf_line = line
        if depth == 0 and c == "}":
            # namespace close
            if significant("".join(buf)).strip():
                raise SystemExit(f"{origin}:{line}: unterminated item before namespace close")
            flush()
            ns_stack.pop()
            i += 1
            continue
        if c == "{":
            if depth == 0:
                head = significant("".join(buf)).strip()
                m = re.fullmatch(r"(?:inline\s+)?namespace\s*([A-Za-z_][\w:]*)?", head)
                if m:
                    comment = "".join(buf)
                    lead = comment[: comment.rfind("namespace")]
                    if lead.strip():
                        lead_text = lead.strip()
                        items.append(Item(lead_text, tuple(ns_stack), tuple(tuple(c) for c in ctx_stack), buf_line, origin))
                    buf, buf_line = [], None
                    ns_stack.append(m.group(1) or ANON)
                    i += 1
                    continue
                h = re.sub(r"^(template\s*<.*?>\s*)", "", head, flags=re.S)
                h = re.sub(r'"(?:\\.|[^"\\])*"', '""', h)
                while True:     # drop parenthesised parts (default arguments contain '=')
                    h2 = re.sub(r"\([^()]*\)", "@", h)
                    if h2 == h:
                        break
                    h = h2
                head_kind = "aggregate" if (re.match(r"(?:\[\[[^\]]*\]\]\s*)?(?:typedef\s+)?(struct|class|enum|union)\b", h)
                                            or "=" in re.sub(r"(operator\s*[=!<>]=?|[=!<>]=)", "", h)) else "plain"
            depth += 1
            buf.append(c)
            i += 1
            continue
        if c == "}":
            depth -= 1
            buf.append(c)
            i += 1
            if depth == 0:
                rest = src[i:]
                m = re.match(r"[ \t]*;", rest)
                if m:
                    buf.append(m.group(0))
                    i += m.end()
                    flush()
                elif head_kind == "plain":
                    flush()
            continue
        if c == ";" and depth == 0:
            buf.append(c)
            i += 1
            flush()
            continue
        buf.append(c)
        i += 1
    if significant("".join(buf)).strip():
        raise SystemExit(f"{origin}: trailing text after the last item")
    if ns_stack or ctx_stack:
        raise SystemExit(f"{origin}: unbalanced namespaces {ns_stack} or #if {ctx_stack}")
    return items, includes


def strip_static(text: str) -> str:
    """Drop a `static` that starts the first code line of an item (not static_assert)."""
    lines = text.split("\n")
    for k, ln in enumerate(lines):
        st = ln.strip()
        if not st or st.startswith("//"):
            continue
        if re.match(r"static\s", st):
            lines[k] = re.sub(r"static\s+", "", ln, count=1)
        break
    return "\n".join(lines)


def split_lead_comment(text: str):
    """(leading comment lines, the rest) of an item's text."""
    lines = text.split("\n")
    k = 0
    while k < len(lines) and (not lines[k].strip() or lines[k].strip().startswith("//")):
        k += 1
    return "\n".join(lines[:k]), "\n".join(lines[k:])


def strip_default_args(code: str) -> str:
    """Drop `= value` default arguments from the outermost parameter list of a function head."""
    brace = code.find("{")
    head, body = (code, "") if brace < 0 else (code[:brace], code[brace:])
    open_ = head.find("(")
    if open_ < 0:
        return code
    out, depth, skipping = [], 0, False
    for ch in head[open_:]:
        if ch in "([<":
            depth += 1
        elif ch in ")]>":
            depth -= 1
            if depth == 0:
                skipping = False
        if depth == 1 and ch == "=":
            skipping = True
            continue
        if depth == 1 and ch == ",":
            skipping = False
        if not skipping or depth == 0:
            out.append(ch)
    return head[:open_] + "".join(out) + body


def keys_of(item: Item, detail: set[str]):
    """Match keys, strictest first: exact text; without the leading comment; without default arguments."""
    ns = tuple(ANON if part in detail else part for part in item.ns)
    text = strip_static(item.text)
    _, code = split_lead_comment(text)
    return [(0, ns, item.ctx, " ".join(text.split())),
            (1, ns, item.ctx, " ".join(code.split())),
            (2, ns, item.ctx, re.sub(r"\s+([,)])", r"\1", " ".join(strip_default_args(code).split())))]


def is_declaration(item: Item) -> bool:
    code = re.sub(r"//[^\n]*|/\*.*?\*/", " ", item.text, flags=re.S).strip()
    return "{" not in code and code.endswith(";")


def is_comment_or_pragma(item: Item) -> bool:
    code = re.sub(r"//[^\n]*|/\*.*?\*/", " ", item.text, flags=re.S).strip()
    return not code or code == "#pragma once"


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--old", required=True, help="old file: path or <git-rev>:<path>")
    ap.add_argument("--new", required=True, nargs="+", help="new set of files (sources and headers)")
    ap.add_argument("--detail-ns", action="append", default=[], help="named namespace that replaces an anonymous one")
    ap.add_argument("--quiet", action="store_true", help="only print the summary")
    args = ap.parse_args(argv)
    detail = set(args.detail_ns)

    old_items, old_inc = scan(read_source(args.old), args.old)
    new_items, new_inc = [], []
    for path in args.new:
        it, inc = scan(Path(path).read_text(), path)
        new_items += it
        new_inc += [(path,) + x for x in inc]

    # match in passes, strictest key first, so a looser key never steals an exact match
    unmatched_old, unmatched_new, pairs = list(old_items), list(new_items), []
    for level in range(3):
        pool = collections.defaultdict(list)
        for it in unmatched_old:
            pool[keys_of(it, detail)[level]].append(it)
        rest = []
        for it in unmatched_new:
            k = keys_of(it, detail)[level]
            if pool.get(k):
                old = pool[k].pop(0)
                unmatched_old.remove(old)
                pairs.append((level, old, it))
            else:
                rest.append(it)
        unmatched_new = rest
    ns_changed = [(o, n) for _, o, n in pairs if o.ns != n.ns]
    static_dropped = [(o, n) for _, o, n in pairs if strip_static(o.text) != o.text and strip_static(n.text) == n.text]
    comment_changed = [(o, n) for lvl, o, n in pairs if lvl == 1]
    defaults_moved = [(o, n) for lvl, o, n in pairs if lvl == 2]
    decls_added = [it for it in unmatched_new if is_declaration(it)]
    comments_added = [it for it in unmatched_new if is_comment_or_pragma(it)]
    unexpected_added = [it for it in unmatched_new if it not in decls_added and it not in comments_added]
    # a removed pure declaration is allowed when the same declaration text is still present elsewhere
    new_decl_norms = {" ".join(it.text.split()) for it in new_items}
    removed_ok = [it for it in unmatched_old if is_declaration(it) and " ".join(it.text.split()) in new_decl_norms]
    removed_bad = [it for it in unmatched_old if it not in removed_ok]

    def first_line(it):
        code = [ln for ln in it.text.splitlines() if ln.strip() and not ln.strip().startswith("//")]
        return (code[0] if code else it.text.splitlines()[0]).strip()[:110]

    def where(old, new):
        return f"{old.origin}:{old.line} -> {new.origin}:{new.line}"

    print(f"old items: {len(old_items)}  new items: {len(new_items)}  matched: {len(pairs)} "
          f"(exact {sum(1 for p in pairs if p[0] == 0)})")
    print(f"namespace linkage edits (anonymous -> detail): {len(ns_changed)}")
    if not args.quiet:
        for old, new in ns_changed:
            print(f"  {where(old, new)}  {first_line(new)}")
    print(f"'static' dropped: {len(static_dropped)}")
    for old, new in static_dropped:
        print(f"  {where(old, new)}  {first_line(new)}")
    print(f"default arguments moved off a definition (check the new declaration carries them): {len(defaults_moved)}")
    for old, new in defaults_moved:
        print(f"  {where(old, new)}  {first_line(new)}")
    print(f"leading comment changed (code identical): {len(comment_changed)}")
    for old, new in comment_changed:
        oc, nc = split_lead_comment(old.text)[0].strip(), split_lead_comment(new.text)[0].strip()
        print(f"  {where(old, new)}  {first_line(new)}\n    old: {oc!r}\n    new: {nc!r}")
    print(f"declarations added (extern / prototypes / using): {len(decls_added)}")
    if not args.quiet:
        for it in decls_added:
            print(f"  {it.origin}:{it.line}  {' '.join(it.text.split())[:140]}")
    print(f"comments / #pragma once added: {len(comments_added)}")
    for it in comments_added:
        print(f"  {it.origin}:{it.line}  {first_line(it)}")
    print(f"declarations dropped but still present elsewhere: {len(removed_ok)}")
    for it in removed_ok:
        print(f"  {it.origin}:{it.line}  {first_line(it)}")
    print(f"UNEXPECTED added items: {len(unexpected_added)}")
    for it in unexpected_added:
        print(f"  {it.origin}:{it.line}  ns={'::'.join(it.ns)} ctx={it.ctx}  {first_line(it)}")
    print(f"UNEXPECTED removed/changed items: {len(removed_bad)}")
    for it in removed_bad:
        print(f"  {it.origin}:{it.line}  ns={'::'.join(it.ns)} ctx={it.ctx}  {first_line(it)}")
    old_inc_set = collections.Counter(x[0] for x in old_inc)
    new_inc_set = collections.Counter(x[1] for x in new_inc)
    extra = sorted(set(new_inc_set) - set(old_inc_set))
    print(f"includes (informational): old {len(old_inc)}, new {len(new_inc)}; new include targets not in old: {extra}")
    ok = not unexpected_added and not removed_bad
    print("RESULT:", "PASS (move-only)" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
