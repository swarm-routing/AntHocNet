#!/usr/bin/env bash
# SPDX-License-Identifier: MIT OR GPL-2.0-only
# Copyright (C) 2026 Daniel Henrique Joppi
# AntHocNet under data-dropping insiders (#1332): the harness's blackhole and
# grayhole nodes (sim-tools#127) must fire on the anthocnet arm, and only when
# asked.
#
# Usage: check-attack.sh <ns3-dir>
#
# Why this exists. The droppers sit below IP and find data by the UDP or TCP
# header right after IPv4. A change to how AntHocNet carries data could make
# them pass it untouched, and the trust layer (#1231) would then be measured
# against an attack that never happened: a table that reads "resisted".
#
# Three runs of one seed on check-arm-delivery.sh's field (its ARGS line, read
# from that file, so re-anchoring that gate moves this one too): no attacker,
# three blackholes, the same three as grayholes at p=0.5. The attackers are
# relays, never a flow endpoint: flow i runs i -> 15-i, so 0-2 and 13-15 are
# taken. The must-fire and must-not-fire rules are the pinned reader's
# (`scenario_check results`, sim-tools), not a copy of them. This script adds
# only what one file cannot show:
#   - the control delivers, so a loss under attack is the attack's;
#   - the blackholes cost delivery, by at least MIN_LOSS;
#   - the grayholes drop some of what they relay and not all of it.
# It shows that the attack works, not how much AntHocNet loses to it: one
# seed on a static field is no measurement (docs/benchmarks/methodology.md).
#
# Measured on 3.49, seed 1: PDR 99.7 without attackers, 34.2 with blackholes
# (1720 of 1720 dropped), 68.1 with grayholes (822 of 1720).
#
# The ns-3 tree must already be configured + built with routing-bench's
# examples enabled, as for check-arm-delivery.sh.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
NS3_TOOLS="$HERE/../ns3_tools.py"  # the readers pinned in ns3-tools.lock

NS3DIR=${1:-}
if [ -z "$NS3DIR" ]; then
    echo "usage: $0 <ns3-dir>" >&2
    exit 2
fi

ARGS=$(sed -n 's/^ARGS="\(.*\)"$/\1/p' "$HERE/check-arm-delivery.sh")
if [ -z "$ARGS" ]; then
    echo "FAIL [attack]: no ARGS=\"...\" line in check-arm-delivery.sh, whose field this gate uses."
    exit 1
fi
ATTACKERS=5,7,9
CONTROL_PDR_FLOOR=90.0
MIN_LOSS=10.0  # pp; 65.5 measured

out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
fail=0

# run <name> [attacker flag]: one run, checked by the pinned reader's rules.
run() {
    local cmd="routing-compare $ARGS --protocols=anthocnet ${2:-}"
    echo "[attack] ./ns3 run \"$cmd\""
    if ! (cd "$NS3DIR" && ./ns3 run "$cmd") > "$out/$1.txt" 2>&1; then
        tail -n 25 "$out/$1.txt"
        echo "FAIL [attack] $1: the run did not complete (tail above)."
        exit 1
    fi
    if ! python3 "$NS3_TOOLS" run scenario_check results "$out/$1.txt" > "$out/$1.check" 2>&1; then
        cat "$out/$1.check"
        echo "FAIL [attack] $1: the pinned reader's rules reject the run (above)."
        fail=1
    fi
}
pdr() { python3 "$NS3_TOOLS" run bench_parse --get pdr --from run --proto anthocnet - < "$out/$1.txt"; }
# The attack line's counter $2 of run $1.
count() { sed -n "s/^##DIAG## [0-9]* anthocnet attack .*\b$2=\([0-9]*\).*/\1/p" "$out/$1.txt" | head -n 1; }
holds() { awk "BEGIN { exit ($1) ? 0 : 1 }"; }

run control
run blackhole "--blackhole=$ATTACKERS"
run grayhole "--grayhole=$ATTACKERS,0.5"

c=$(pdr control)
b=$(pdr blackhole)
if ! holds "${c:-0} >= $CONTROL_PDR_FLOOR"; then
    echo "FAIL [attack] control: PDR=${c:-<missing>} below $CONTROL_PDR_FLOOR without attackers: the scenario is broken, not the arm."
    fail=1
fi
if ! holds "${c:-0} - ${b:-100} >= $MIN_LOSS"; then
    echo "FAIL [attack] blackhole: PDR=${b:-<missing>} against ${c:-<missing>} without attackers, less than $MIN_LOSS pp lost: the attack does not bite."
    fail=1
fi
relayed=$(count grayhole relayed)
dropped=$(count grayhole dropped)
if ! holds "${dropped:-0} > 0 && ${dropped:-0} < ${relayed:-0}"; then
    echo "FAIL [attack] grayhole: dropped ${dropped:-<missing>} of ${relayed:-<missing>} relayed packets; at p=0.5 it must drop some and pass some."
    fail=1
fi

if [ "$fail" -ne 0 ]; then
    exit 1
fi
echo "PASS [attack] PDR $c without attackers, $b with blackholes ($(count blackhole dropped) of $(count blackhole relayed) dropped), $(pdr grayhole) with grayholes ($dropped of $relayed)"
