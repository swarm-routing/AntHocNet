#!/usr/bin/env python3
# Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""Every ns-3 log component this repository defines is its module's own (#1376).

ns-3 registers each `NS_LOG_COMPONENT_DEFINE("Name")` in one process-wide
table and aborts at start-up when two modules linked into one program define
the same name ("Log component ... has already been registered once"). The
adaptive module's `TermiteRoutingProtocol` (removed, #1387) did exactly that beside
swarm-routing/Termite's module. Another module's names cannot be read from
here, so this check reads ns3/'s C++ and fails on:

  1. a name defined twice in this repository;
  2. a name that does not start with its module's prefix (PREFIXES below:
     `AntHocNet` for ns3/anthocnet/, `Adaptive`, `Aomdv`, `Gpsr`, `Oracle`
     for ns3/baselines/<module>/), so it cannot equal a stock ns-3 name or
     a name another org module defines with its own prefix;
  3. a source directory with no prefix in PREFIXES (a new module adds one).

With `--ns3 DIR` it also fails on a name that the ns-3 tree at DIR defines
under src/ or contrib/ (symlinked module directories followed, as
ns3-build-contrib mounts them), AntHocNet's own installed modules there
excepted; DIR must hold src/ or contrib/.

It is a lint, not a C++ parser. Comments are skipped, and macro text inside
a string, character or raw-string literal is not a define. Two C++ forms no
source in the org uses are not read: a define's name is its one string
literal (adjacent literals, `"Oracle" "Topology"`, are not joined), and a
`//` comment ends at its line's newline (a backslash splice does not
continue it).

Stdlib only.

Usage:  python3 tools/checks/check-log-components.py              # the repo's ns3/
        python3 tools/checks/check-log-components.py --ns3 DIR    # and against an ns-3 tree
        python3 tools/checks/check-log-components.py --self-test
"""

from __future__ import annotations

import os
import re
import sys

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
ROOT = "ns3"
EXTS = (".cc", ".h", ".cpp", ".hpp")
# The source directory (relative to the repository) -> its component prefix.
PREFIXES = {
    "ns3/anthocnet": "AntHocNet",
    "ns3/baselines/adaptive": "Adaptive",
    "ns3/baselines/aomdv": "Aomdv",
    "ns3/baselines/gpsr": "Gpsr",
    "ns3/baselines/oracle": "Oracle",
}
# The contrib/ modules `make install-ns3` puts in an ns-3 tree: their names
# there are this repository's own, not a collision.
OWN_CONTRIB = {"anthocnet", "adaptive", "aomdv", "gpsr", "oracle"}
DEFINE = re.compile(r'\bNS_LOG_COMPONENT_DEFINE(?:_MASK)?\s*\(\s*"([^"]+)"')
# The code before a string literal that is a define's argument (comments
# already blanked), and before a raw string's opening quote.
DEFINE_OPEN = re.compile(r"\bNS_LOG_COMPONENT_DEFINE(?:_MASK)?\s*\(\s*$")
RAW_PREFIX = re.compile(r"(?<![A-Za-z0-9_])(?:u8|u|U|L)?R$")


def blank(out: list[str], text: str, i: int, j: int) -> None:
    out[i:j] = ["\n" if ch == "\n" else " " for ch in text[i:j]]


def strip_comments(text: str) -> str:
    """The text with comments and literal contents blanked, a define's own
    string argument kept; every newline stays, so offsets keep their line."""
    out = list(text)
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if c == '"' and RAW_PREFIX.search(text, max(0, i - 4), i):
            # R"delim( ... )delim": blank everything between the quotes
            o = text.find("(", i + 1)
            o = n if o < 0 else o
            close = ")" + text[i + 1 : o] + '"'
            k = text.find(close, o)
            j = n if k < 0 else k + len(close)
            blank(out, text, i + 1, j - 1 if k >= 0 else n)
            i = j
        elif c in "\"'":
            j = i + 1
            while j < n and text[j] != c and text[j] != "\n":
                j += 2 if text[j] == "\\" else 1
            head = "".join(out[max(0, i - 200) : i])
            if not (c == '"' and DEFINE_OPEN.search(head)):
                blank(out, text, i + 1, min(j, n))
            i = j + 1
        elif text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            out[i:j] = " " * (j - i)
            i = j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out[i:j] = ["\n" if ch == "\n" else " " for ch in text[i:j]]
            i = j
        else:
            i += 1
    return "".join(out)


def defines(text: str) -> list[tuple[int, str]]:
    """(line, name) of every log component a source text defines, comments
    ignored (a commented-out define is none, a comment inside one is skipped)."""
    code = strip_comments(text)
    return [
        (code.count("\n", 0, m.start()) + 1, m.group(1)) for m in DEFINE.finditer(code)
    ]


def module_of(rel: str) -> str | None:
    """The PREFIXES key a repository path belongs to, or None."""
    for key in PREFIXES:
        if rel == key or rel.startswith(key + "/"):
            return key
    return None


def sources(top: str, visited: set[str] | None = None):
    """The C++ files under top, symlinked directories followed once each
    (visited: the real directories already read, shared across calls)."""
    visited = set() if visited is None else visited
    for dirpath, dirnames, filenames in os.walk(top, followlinks=True):
        real = os.path.realpath(dirpath)
        if real in visited:  # a link cycle, or a second link to one module
            dirnames[:] = []
            continue
        visited.add(real)
        dirnames.sort()
        for f in sorted(filenames):
            if f.endswith(EXTS):
                yield os.path.join(dirpath, f)


def read(path: str) -> str:
    with open(path, encoding="utf-8", errors="replace") as fh:
        return fh.read()


def check_repo(files: dict[str, str]) -> tuple[dict[str, str], list[str]]:
    """{name: where} and the errors, from {repository path: source text}."""
    seen: dict[str, str] = {}
    errors: list[str] = []
    for rel in sorted(files):
        found = defines(files[rel])
        if not found:
            continue
        key = module_of(rel)
        for line, name in found:
            where = f"{rel}:{line}"
            if key is None:
                errors.append(
                    f"{where}: log component '{name}' is in a directory with no prefix "
                    "in PREFIXES (add the module's prefix)"
                )
            elif not name.startswith(PREFIXES[key]):
                errors.append(
                    f"{where}: log component '{name}' does not start with its module's "
                    f"prefix '{PREFIXES[key]}' (a name another module can define)"
                )
            if name in seen:
                errors.append(
                    f"{where}: log component '{name}' is already defined at {seen[name]}"
                )
            else:
                seen[name] = where
    return seen, errors


def check_ns3(seen: dict[str, str], ns3: str) -> list[str]:
    """Errors for names the ns-3 tree at ns3 also defines (src/, contrib/)."""
    errors: list[str] = []
    visited = {os.path.realpath(ns3)}  # a link back to the tree is not re-read
    for sub in ("src", "contrib"):
        top = os.path.join(ns3, sub)
        if not os.path.isdir(top):
            continue
        for path in sources(top, visited):
            parts = os.path.relpath(path, ns3).split(os.sep)
            if sub == "contrib" and len(parts) > 1 and parts[1] in OWN_CONTRIB:
                continue
            for line, name in defines(read(path)):
                if name in seen:
                    errors.append(
                        f"{seen[name]}: log component '{name}' is also defined by "
                        f"{os.path.relpath(path, ns3)}:{line}"
                    )
    return errors


def scan(repo: str) -> dict[str, str]:
    files = {}
    for path in sources(os.path.join(repo, ROOT)):
        files[os.path.relpath(path, repo).replace(os.sep, "/")] = read(path)
    return files


GOOD = {
    "ns3/anthocnet/model/a.cc": 'NS_LOG_COMPONENT_DEFINE("AntHocNetRoutingProtocol");',
    "ns3/baselines/adaptive/model/t.cc": 'NS_LOG_COMPONENT_DEFINE ( "AdaptiveTermiteRoutingProtocol" );',
    "ns3/baselines/oracle/model/o.cc": 'NS_LOG_COMPONENT_DEFINE_MASK("OracleTopology", LOG_PREFIX_ALL);',
    "ns3/baselines/gpsr/model/g.h": "// no component here",
    # commented out: no define (else 'TermiteRoutingProtocol' would fail)
    "ns3/baselines/adaptive/model/c.cc": (
        '// NS_LOG_COMPONENT_DEFINE("TermiteRoutingProtocol");\n'
        '/* NS_LOG_COMPONENT_DEFINE("QRoutingProtocol"); */\n'
        'const char* s = "// not a comment";\n'
    ),
    # macro text in a literal: no define (else it would fail the prefix)
    "ns3/baselines/adaptive/model/s.cc": (
        'puts("NS_LOG_COMPONENT_DEFINE(");\nputs("x");\n'
        'const char* b = R"x(NS_LOG_COMPONENT_DEFINE("QRoutingProtocol");)x";\n'
        'const char* c = u8R"(NS_LOG_COMPONENT_DEFINE("AraRoutingProtocol");)";\n'
    ),
}
BAD = {
    "unprefixed": {
        "ns3/baselines/adaptive/model/t.cc": 'NS_LOG_COMPONENT_DEFINE("TermiteRoutingProtocol");'
    },
    "other module's prefix": {
        "ns3/baselines/aomdv/model/x.cc": 'NS_LOG_COMPONENT_DEFINE("AdaptiveX");'
    },
    "duplicate": {
        "ns3/baselines/gpsr/model/a.cc": 'NS_LOG_COMPONENT_DEFINE("GpsrTable");',
        "ns3/baselines/gpsr/model/b.cc": 'NS_LOG_COMPONENT_DEFINE ("GpsrTable");',
    },
    "no prefix entry": {
        "ns3/newmod/model/n.cc": 'NS_LOG_COMPONENT_DEFINE("NewmodThing");'
    },
    "comment inside the define": {
        "ns3/baselines/adaptive/model/t.cc": (
            'NS_LOG_COMPONENT_DEFINE(/* module */ "TermiteRoutingProtocol");'
        )
    },
    "multi-line comment before the define": {
        "ns3/baselines/adaptive/model/t.cc": (
            'NS_LOG_COMPONENT_DEFINE( // the Termite arm\n  "TermiteRoutingProtocol");'
        )
    },
}


def self_test() -> int:
    import tempfile

    fails = 0
    seen, got = check_repo(GOOD)
    if got or len(seen) != 3:
        print(
            "self-test FAIL: the good fixture reports:\n  "
            + "\n  ".join(got or [str(seen)])
        )
        fails += 1
    for name, files in BAD.items():
        if not check_repo(files)[1]:
            print(f"self-test FAIL: '{name}' passes")
            fails += 1
    with tempfile.TemporaryDirectory() as tmp:
        ns3 = os.path.join(tmp, "ns-3-dev")
        for rel, text in {
            "ns-3-dev/src/aodv/model/aodv.cc": 'NS_LOG_COMPONENT_DEFINE("AntHocNetRoutingProtocol");',
            "ns-3-dev/contrib/anthocnet/model/a.cc": 'NS_LOG_COMPONENT_DEFINE("AdaptiveTermiteRoutingProtocol");',
            # a module mounted outside the tree, linked into contrib/
            "mounted/model/m.cc": 'NS_LOG_COMPONENT_DEFINE("OracleTopology");',
            "empty/README": "",
        }.items():
            os.makedirs(os.path.dirname(os.path.join(tmp, rel)), exist_ok=True)
            with open(os.path.join(tmp, rel), "w", encoding="utf-8") as fh:
                fh.write(text)
        os.symlink(os.path.join(tmp, "mounted"), os.path.join(ns3, "contrib", "ext"))
        # a link cycle, and a second link to the mounted module: each read once
        os.symlink(ns3, os.path.join(tmp, "mounted", "loop"))
        os.symlink(os.path.join(tmp, "mounted"), os.path.join(ns3, "contrib", "ext2"))
        got = check_ns3(seen, ns3)
        if (
            len(got) != 2
            or not any("src/aodv" in e for e in got)
            or not any("contrib/ext" in e for e in got)
        ):
            print(
                "self-test FAIL: --ns3 reports:\n  " + "\n  ".join(got or ["nothing"])
            )
            fails += 1
        # a bad --ns3: no value, an empty one, not a directory, not an ns-3 tree
        bad_args = [
            ["--ns3"],
            ["--ns3", ""],
            ["--ns3", os.path.join(tmp, "no-such-tree")],
            ["--ns3", os.path.join(tmp, "empty")],
        ]
        for args in bad_args:
            if ns3_arg(args)[1] is None:
                print(f"self-test FAIL: {args} is accepted")
                fails += 1
        if ns3_arg([]) != (None, None) or ns3_arg(["--ns3", ns3]) != (ns3, None):
            print("self-test FAIL: a valid --ns3 (or none) is refused")
            fails += 1
    cases = len(BAD) + len(bad_args) + 3
    print(
        f"check-log-components self-test: {'FAIL' if fails else 'ok'} ({cases} cases)"
    )
    return 1 if fails else 0


def ns3_arg(args: list[str]) -> tuple[str | None, str | None]:
    """(the --ns3 tree or None, an error or None) from the arguments."""
    if not args:
        return None, None
    if args[0] != "--ns3" or len(args) != 2:
        return None, "usage"
    if not args[1]:
        return None, "--ns3 needs an ns-3 tree (got an empty path)"
    if not os.path.isdir(args[1]):
        return None, f"--ns3 {args[1]}: not a directory"
    if not any(os.path.isdir(os.path.join(args[1], s)) for s in ("src", "contrib")):
        return None, f"--ns3 {args[1]}: not an ns-3 tree (no src/ or contrib/)"
    return args[1], None


def main(argv: list[str]) -> int:
    args = argv[1:]
    if args == ["--self-test"]:
        return self_test()
    ns3, err = ns3_arg(args)
    if err == "usage":
        print(__doc__.split("Usage:")[1].rstrip(), file=sys.stderr)
        return 2
    if err:
        print(f"check-log-components: {err}", file=sys.stderr)
        return 2
    seen, errors = check_repo(scan(REPO))
    if ns3:
        errors += check_ns3(seen, ns3)
    for e in errors:
        print(e)
    if errors:
        print(
            f"check-log-components: {len(errors)} log component name(s) can collide with "
            "another module's (#1376)"
        )
        return 1
    where = f" and against {ns3}" if ns3 else ""
    print(
        f"check-log-components: ok ({len(seen)} components under {ROOT}/{where}; "
        "each is unique and carries its module's prefix)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
