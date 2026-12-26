#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
# Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
# Copyright (C) 2026 Daniel Henrique Joppi
"""Self-test of the provenance stamp ns3/tools/update-benchmarks.py writes.

Usage: python3 tools/bench/test_update_benchmarks.py
"""
import importlib.util
import os

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, "..", "..", "ns3", "tools", "update-benchmarks.py")
spec = importlib.util.spec_from_file_location("update_benchmarks", SCRIPT)
ub = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ub)

COMMIT = "a" * 40
IMAGE = "ghcr.io/swarm-routing/anthocnet-dev@sha256:" + "1" * 64
BASE = "sha256:" + "2" * 64
AT = f"[`aaaaaaa`](https://github.com/swarm-routing/AntHocNet/commit/{COMMIT})"


def stamp(*args):
    ub._set_provenance(*args)
    return ub._PROVENANCE


def expect(name, got, want):
    if got != want:
        raise SystemExit(f"FAIL {name}:\n  got  {got!r}\n  want {want!r}")
    print(f"ok   {name}")


expect("campaign image, ns3-dev base and release (#999)",
       stamp(COMMIT, "https://run", IMAGE, "3.49", BASE),
       f"_Measured at {AT} on `{IMAGE}` (built from "
       f"`ghcr.io/swarm-routing/ns3-dev@{BASE}`), ns-3 3.49, [run](https://run)._")
expect("no base digest: the #977 sentence", stamp(COMMIT, "", IMAGE, "3.49"),
       f"_Measured at {AT} on `{IMAGE}`, ns-3 3.49._")
expect("no commit: no stamp (#365)", stamp("", "https://run", IMAGE, "3.49", BASE), "")
