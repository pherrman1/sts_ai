#!/usr/bin/env python3
"""Run tools/az_bench/selfplay.py from a checked-in config profile (additive wrapper; selfplay.py is unchanged).

A profile (tools/az_bench/profiles/*.args) holds one selfplay.py option per line with its value, '#' comments. It
holds the recipe only: machine paths, the seed base, the device and the run length stay on the command line
(MACHINE_FLAGS and PATH_FLAGS below are refused inside a profile).

    tools/seed_guard.sh python3 tools/az_bench/sp_profile.py --config live_0p44m_s875 \\
        --module-dir BUILD --device cuda --out-dir OUT --seed-base N --hours H ...
    python3 tools/az_bench/sp_profile.py --print --config bench_a20_128 --module-dir ... # print, do not run

--config FILE (repeatable; a bare name means profiles/NAME.args) is replaced by the profile's tokens, placed before
the remaining command-line tokens, so argparse's last-wins gives the command line precedence for valued options
(e.g. --lr). A store_true flag set in a profile cannot be turned off from the command line. Without --config the
argv is passed through unchanged. Before running, the expanded argv is checked against selfplay.py's own parser and
its cross-flag checks, both rebuilt from selfplay.py's source with ast (no torch import), and one JSON line
(profile paths, sha256, expanded argv) is appended to <out-dir>/profile_provenance.jsonl. Then this process execs
selfplay.py with the expanded argv. --print prints the command (shell-quoted) instead and writes nothing.
"""

import argparse
import ast
import datetime
import hashlib
import json
import os
import shlex
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SELFPLAY = os.path.join(HERE, "selfplay.py")
PROFILE_DIR = os.path.join(HERE, "profiles")
PROVENANCE_NAME = "profile_provenance.jsonl"

# Machine- or run-specific options: always on the command line, never in a profile.
MACHINE_FLAGS = frozenset({"--module-dir", "--device", "--out-dir", "--seed-base", "--hours",
                           "--replay-save", "--replay-load", "--teacher-ckpt"})
# Options whose value is a file or directory: also command line only.
PATH_FLAGS = frozenset({"--resume", "--init-net", "--init-counters", "--fight-roots", "--fight-log", "--fight-dump",
                        "--death-log"})
WRAPPER_FLAGS = frozenset({"--config", "--print"})


class ProfileError(ValueError):
    pass


def _main_def(tree):
    for node in tree.body:
        if isinstance(node, ast.FunctionDef) and node.name == "main":
            return node
    raise ProfileError(f"{SELFPLAY}: no main()")


def _is_add_argument(node):
    return (isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute) and node.func.attr == "add_argument"
            and isinstance(node.func.value, ast.Name) and node.func.value.id == "ap")


_TYPES = {"int": int, "float": float, "str": str}


def selfplay_options(path=SELFPLAY):
    """[(option strings, kwargs)] of every ap.add_argument call in selfplay.main, from the source (no import).
    help is dropped; a non-literal default (the device's torch expression) becomes None."""
    with open(path) as fh:
        main = _main_def(ast.parse(fh.read(), path))
    out = []
    for node in ast.walk(main):
        if not _is_add_argument(node):
            continue
        names = [ast.literal_eval(a) for a in node.args]
        kw = {}
        for k in node.keywords:
            if k.arg == "help":
                continue
            if k.arg == "type":
                kw["type"] = _TYPES[ast.unparse(k.value)]
                continue
            try:
                kw[k.arg] = ast.literal_eval(k.value)
            except ValueError:
                if k.arg != "default":
                    raise ProfileError(f"{path}:{node.lineno}: cannot rebuild {names} {k.arg}=")
                kw[k.arg] = None
        out.append((names, kw))
    return out


def build_parser(path=SELFPLAY):
    """An argparse parser equivalent to selfplay.main's (option names, types, choices, actions, required)."""
    ap = argparse.ArgumentParser(prog="selfplay.py", allow_abbrev=False)
    for names, kw in selfplay_options(path):
        ap.add_argument(*names, **kw)
    return ap


def option_table(path=SELFPLAY):
    """{option string: takes_value} for every selfplay.py option."""
    table = {}
    for names, kw in selfplay_options(path):
        takes = kw.get("action") not in ("store_true", "store_false")
        for n in names:
            table[n] = takes
    return table


def cross_checks(args, path=SELFPLAY):
    """Run selfplay.main's cross-flag checks (each top-level `if <test on args>: ap.error(...)` after parse_args) on
    a parsed namespace; raises ProfileError with selfplay.py's own message."""
    with open(path) as fh:
        main = _main_def(ast.parse(fh.read(), path))
    started = False
    for stmt in main.body:
        if (isinstance(stmt, ast.Assign) and isinstance(stmt.value, ast.Call)
                and isinstance(stmt.value.func, ast.Attribute) and stmt.value.func.attr == "parse_args"):
            started = True
            continue
        if not (started and isinstance(stmt, ast.If) and not stmt.orelse and len(stmt.body) == 1):
            continue
        call = stmt.body[0].value if isinstance(stmt.body[0], ast.Expr) else None
        if not (isinstance(call, ast.Call) and isinstance(call.func, ast.Attribute) and call.func.attr == "error"):
            continue
        if {n.id for n in ast.walk(stmt.test) if isinstance(n, ast.Name)} != {"args"}:
            continue
        test = compile(ast.Expression(stmt.test), path, "eval")
        if eval(test, {"__builtins__": {}}, {"args": args}):
            msg = call.args[0]
            raise ProfileError(f"{path}:{stmt.lineno}: " + (ast.literal_eval(msg) if isinstance(msg, ast.Constant)
                                                              else ast.unparse(msg)))
    if not started:
        raise ProfileError(f"{path}: no parse_args in main()")


def resolve(name):
    if os.path.exists(name) or os.sep in name or name.endswith(".args"):
        return name
    return os.path.join(PROFILE_DIR, name + ".args")


def read_profile(path, table=None):
    """The tokens of one profile, validated line by line; errors name file:line."""
    table = option_table() if table is None else table
    if not os.path.isfile(path):
        raise ProfileError(f"profile not found: {path}")
    tokens, seen = [], {}
    with open(path) as fh:
        for lineno, line in enumerate(fh, 1):
            where = f"{path}:{lineno}"
            try:
                toks = shlex.split(line, comments=True)
            except ValueError as e:
                raise ProfileError(f"{where}: {e}")
            if not toks:
                continue
            flag = toks[0].split("=", 1)[0]
            if "=" in toks[0]:
                raise ProfileError(f"{where}: write '{flag} VALUE', not '{toks[0]}'")
            if flag == "--config":
                raise ProfileError(f"{where}: nested --config is not allowed")
            if flag in MACHINE_FLAGS or flag in PATH_FLAGS:
                raise ProfileError(f"{where}: {flag} is machine/path specific; give it on the command line")
            if flag not in table:
                raise ProfileError(f"{where}: unknown selfplay.py option {toks[0]!r}")
            want = 2 if table[flag] else 1
            if len(toks) != want:
                raise ProfileError(f"{where}: {flag} takes {'one value' if table[flag] else 'no value'}: {line.strip()!r}")
            if flag in seen:
                raise ProfileError(f"{where}: {flag} repeats line {seen[flag]}")
            seen[flag] = lineno
            tokens += toks
    return tokens


def sha256(path):
    with open(path, "rb") as fh:
        return hashlib.sha256(fh.read()).hexdigest()


def split_wrapper(argv):
    """(profile paths, print flag, remaining selfplay argv)."""
    configs, rest, show = [], [], False
    i = 0
    while i < len(argv):
        a = argv[i]
        if a == "--config":
            if i + 1 >= len(argv):
                raise ProfileError("--config needs a FILE")
            configs.append(resolve(argv[i + 1]))
            i += 2
            continue
        if a.startswith("--config="):
            configs.append(resolve(a.split("=", 1)[1]))
        elif a == "--print":
            show = True
        else:
            rest.append(a)
        i += 1
    return configs, show, rest


def expand(argv):
    """(expanded selfplay argv, [(profile path, sha256)]): profile tokens first, then the rest of argv."""
    configs, _, rest = split_wrapper(argv)
    if not configs:
        return list(argv), []
    table = option_table()
    tokens, used = [], []
    for path in configs:
        tokens += read_profile(path, table)
        used.append((os.path.abspath(path), sha256(path)))
    return tokens + rest, used


def overridden(expanded, n_profile_tokens):
    """Valued options set by a profile and again on the command line (the command line wins)."""
    table = option_table()
    prof = {t for t in expanded[:n_profile_tokens] if t in table}
    return sorted({t.split("=", 1)[0] for t in expanded[n_profile_tokens:]} & prof)


def check(expanded):
    """Parse the expanded argv with the rebuilt parser and run the cross-flag checks; returns the namespace."""
    ap = build_parser()
    try:
        args = ap.parse_args(expanded)
    except SystemExit as e:
        raise ProfileError(f"selfplay.py would reject the expanded argv (exit {e.code})")
    cross_checks(args)
    return args


def provenance(expanded, used, cli):
    return {"time_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds"),
            "profiles": [{"path": p, "sha256": h} for p, h in used],
            "cli_argv": list(cli), "expanded_argv": list(expanded),
            "selfplay": SELFPLAY, "selfplay_sha256": sha256(SELFPLAY)}


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    try:
        _, show, _ = split_wrapper(argv)
        expanded, used = expand(argv)
        if used:
            n_prof = len(expanded) - len(split_wrapper(argv)[2])
            for flag in overridden(expanded, n_prof):
                print(f"sp_profile: command line overrides the profile's {flag}", file=sys.stderr)
            args = check(expanded)
    except ProfileError as e:
        print(f"sp_profile: error: {e}", file=sys.stderr)
        return 2
    cmd = [sys.executable, SELFPLAY] + expanded
    if show:
        print(shlex.join(cmd))
        return 0
    if used:
        os.makedirs(args.out_dir, exist_ok=True)
        with open(os.path.join(args.out_dir, PROVENANCE_NAME), "a") as fh:
            fh.write(json.dumps(provenance(expanded, used, argv)) + "\n")
    sys.stdout.flush()
    os.execv(sys.executable, cmd)


if __name__ == "__main__":
    sys.exit(main())
