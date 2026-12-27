#!/usr/bin/env python3
# Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""benchmark-cell.yml's build-mode dependencies name the locks' commits.

The `cell-build` job of .github/workflows/benchmark-cell.yml builds AntHocNet
on the two modules its `dependencies: |` block names, by commit. A release
benchmark run copies that block into its plan (swarm-routing/benchmarks#213),
so a commit left behind by a lock bump would measure AntHocNet on a swarm-core
it was not released with. This fails unless the block holds exactly:

  swarm-core=<ADAPTER_REPO>@<ADAPTER_COMMIT>        (swarm-adapter-ns3.lock)
  routing-bench=<NS3_TOOLS_REPO>@<NS3_TOOLS_COMMIT>:ns3/routing-bench
                                                    (ns3-tools.lock)

Stdlib only.

Usage:  python3 tools/checks/check-cell-deps.py
        python3 tools/checks/check-cell-deps.py --self-test
"""

import os
import re
import sys

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
WORKFLOW = ".github/workflows/benchmark-cell.yml"
# module -> (lock file, key prefix, subdirectory in the repository)
LOCKS = {
    "swarm-core": ("swarm-adapter-ns3.lock", "ADAPTER", ""),
    "routing-bench": ("ns3-tools.lock", "NS3_TOOLS", ":ns3/routing-bench"),
}


def blocks(workflow):
    """The lines of every `dependencies: |` block."""
    out, lines = [], workflow.splitlines()
    for i, line in enumerate(lines):
        if not re.match(r"\s*dependencies:\s*\|\s*$", line):
            continue
        indent = len(line) - len(line.lstrip())
        block = []
        for dep in lines[i + 1:]:
            if dep.strip() and len(dep) - len(dep.lstrip()) <= indent:
                break
            if dep.strip():
                block.append(dep.strip())
        out.append(block)
    return out


def problems(workflow, locks):
    """What disagrees; `locks` maps a lock file's name to its text."""
    want = []
    for name, (lock, prefix, subdir) in LOCKS.items():
        v = dict(ln.split("=", 1) for ln in locks[lock].splitlines() if re.match(r"\w+=", ln))
        want.append(f"{name}={v[prefix + '_REPO']}@{v[prefix + '_COMMIT']}{subdir}")
    found = blocks(workflow)
    if len(found) != 1:
        return [f"expected one `dependencies: |` block, found {len(found)}"]
    return ([f"missing: {w}" for w in want if w not in found[0]]
            + [f"not what the locks name: {d}" for d in found[0] if d not in want])


def self_test():
    a, b, c = "a" * 40, "b" * 40, "c" * 40
    locks = {"swarm-adapter-ns3.lock": f"# x\nADAPTER_REPO=o/ad\nADAPTER_COMMIT={a}\n",
             "ns3-tools.lock": f"NS3_TOOLS_REPO=o/st\nNS3_TOOLS_COMMIT={b}\n"}
    good = (f"    with:\n      dependencies: |\n        swarm-core=o/ad@{a}\n"
            f"        routing-bench=o/st@{b}:ns3/routing-bench\n\n  next:\n")
    cases = [("the locks' commits pass", good, 0),
             ("a stale commit fails", good.replace(a, c), 2),
             ("a missing subdirectory fails", good.replace(":ns3/routing-bench", ""), 2),
             ("a missing module fails", good.replace(f"        swarm-core=o/ad@{a}\n", ""), 1),
             ("an extra module fails", good.replace("\n\n", f"\n        x=o/x@{c}\n\n"), 1),
             ("no block fails", "jobs: {}\n", 1)]
    for name, text, n in cases:
        got = problems(text, locks)
        if len(got) != n:
            sys.exit(f"check-cell-deps self-test: FAIL {name}: {got}")
    print(f"check-cell-deps self-test: ok ({len(cases)} cases)")


def main():
    if sys.argv[1:] == ["--self-test"]:
        self_test()
        return
    texts = {}
    for path in [WORKFLOW, *(lock for lock, _p, _s in LOCKS.values())]:
        with open(os.path.join(REPO, path)) as f:
            texts[path] = f.read()
    bad = problems(texts[WORKFLOW], texts)
    for b in bad:
        print(f"{WORKFLOW}: {b}")
    if bad:
        sys.exit("check-cell-deps: move the block with the locks (swarm-adapter-ns3.lock, ns3-tools.lock)")
    print("check-cell-deps: ok (the build-mode dependencies are the locks' commits)")


if __name__ == "__main__":
    main()
