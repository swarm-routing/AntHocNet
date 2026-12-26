#!/usr/bin/env bash
# SPDX-License-Identifier: MIT OR GPL-2.0-only
# Copyright (C) 2026 Daniel Henrique Joppi
# Allowlist consistency gate (#435): assert that every hand-maintained
# module / protocol-arm allowlist in the tree agrees with a
# ground truth DERIVED from the tree, so the next module/arm/marker addition
# fails this cheap per-PR check instead of the next campaign or release.
#
# Usage: check-allowlists.sh        (no arguments; pure text, no ns-3 build)
#
# Why this exists. Adding oracle (#419), gpsr (#412) and aomdv (#414) meant
# editing TEN independently hand-maintained lists; FOUR were missed, each
# failing silently or misleadingly (#421, #423, #435):
#   - ci-ns3.yml's two mods= lines             -> compile error on all 5 versions
#   - paper-benchmark.yml's ##BENCH## awk  -> arm silently absent from the
#     published compact block (that workflow is gone since v2.5.0, #746)
#   - check-determinism.sh's filter_rows() -> arm dropped from BOTH sides of
#     the diff, gate said PASS having compared nothing
#   - docker/Dockerfile.ns3 --enable-modules -> every v1.5.0 ns-3 release
#     image failed to publish (the recipe is retired since #866: release and
#     campaign images are built by `make install-ns3` + ns3-build-contrib,
#     which build every installed module, so there is no list to keep)
# Every one of those sites carries a "keep this in step" comment; a comment
# is a request for vigilance, this gate is the mechanism (#435).
#
# Ground truths (derived, never listed here):
#   modules  = LIBNAME entries of the vendored module CMakeLists under ns3/
# The protocol arms need no list since ADR-0027 (#768): they register with
# routing-bench, and every gate reads them from routing-compare --PrintHelp.
#
# Failure-to-find is failure: if a checked file or the pattern locating a
# list inside it disappears (a refactor moved the list), this gate FAILS
# loudly instead of passing by matching nothing — same rule as
# check-sat-arms.sh's --PrintHelp derivation (#422).
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
cd "$ROOT"

fail=0

# A checked site that cannot be found is a broken gate, not a clean pass.
need_file() {
    if [ ! -f "$1" ]; then
        echo "FAIL [allowlists]: checked file '$1' not found — a site this gate covers moved."
        echo "  Update tools/checks/check-allowlists.sh to follow it; the gate must fail rather"
        echo "  than silently check nothing (#435)."
        fail=1
        return 1
    fi
}

count_lines() { printf '%s' "$1" | grep -c . || true; }

# --- ground truth 1: vendored module names --------------------------------
# Each vendored module (anthocnet at ns3/, plus the contrib baselines/controls
# under ns3/<dir>/, plus the pinned routing-bench) declares itself via `build_lib(LIBNAME <name> ...)`.
# routing-bench comes from the ns3-tools release ns3-tools.lock pins (ns3-tools#29).
bench_cmake="$(python3 tools/ns3_tools.py path routing-bench)/CMakeLists.txt"
need_file "$bench_cmake" || exit 1
modules=$({ cat ns3/anthocnet/CMakeLists.txt ns3/baselines/*/CMakeLists.txt "$bench_cmake" 2>/dev/null || true; } \
    | sed -n 's/^[[:space:]]*LIBNAME[[:space:]]*\([a-z0-9-]*\).*/\1/p' | sort -u)
if ! printf '%s\n' "$modules" | grep -qx 'anthocnet'; then
    echo "FAIL [allowlists]: could not derive the vendored module set from"
    echo "  ns3/anthocnet/CMakeLists.txt + ns3/baselines/*/CMakeLists.txt (no 'LIBNAME anthocnet' found)."
    echo "  If build_lib moved, update the derivation here — do not hardcode a list (#435)."
    exit 1
fi

# Stock ns-3 modules the compare harness links beyond the vendored ones and
# their dependencies: mesh, for the hwmp arm (#708). ns-3 skips an example
# whose module is not enabled, so a list without it loses the whole harness.
# Required in every module-build list.
required="$modules
mesh"

echo "[allowlists] modules: $(printf '%s\n' "$modules" | tr '\n' ' ')"

# --- check class 1: module allowlists -------------------------------------
# $1 file, $2 line regex, $3 expected match count, $4 human label.
# Every derived module must appear as a ;-token in every matched list.
check_module_list() {
    local file=$1 regex=$2 expect=$3 label=$4 lines n i list m
    need_file "$file" || return 0
    lines=$(grep -E -e "$regex" "$file" || true)
    n=$(count_lines "$lines")
    if [ "$n" -ne "$expect" ]; then
        echo "FAIL [allowlists]: $label — expected $expect line(s) matching \"$regex\" in $file, found $n."
        echo "  If the list moved, update check-allowlists.sh; the gate must never pass by matching nothing (#435)."
        fail=1
        return 0
    fi
    i=0
    while IFS= read -r line; do
        i=$((i + 1))
        list=$(printf '%s\n' "$line" | sed "s/.*'\([^']*\)'.*/\1/")
        for m in $required; do
            case ";$list;" in
                *";$m;"*) ;;
                *)
                    echo "FAIL [allowlists]: module '$m' missing from $label ($file, match $i of $expect):"
                    echo "    $list"
                    fail=1
                    ;;
            esac
        done
    done <<EOF
$lines
EOF
}

check_module_list .github/workflows/ci-ns3.yml \
    "^[[:space:]]*mods='" 2 "ci-ns3.yml mods= (ns3-build + ns3-asan)"
check_module_list .github/workflows/benchmark-cell.yml \
    "--enable-modules='" 1 "benchmark-cell.yml --enable-modules"
# The devcontainer mirrors ci-ns3.yml's ns3-build recipe (#334) — an eleventh
# hand-maintained copy, found while writing this gate (#435).
check_module_list .devcontainer/post-create.sh \
    "^[[:space:]]*mods='" 1 "post-create.sh mods= (devcontainer)"

# --- check class 2: (retired) protocol-arm awk alternations -----------------
# check-determinism.sh reads its arm filter from the harness's --PrintHelp
# (#768), so no hand-kept alternation is left to check.

# --- check class 2b: the harnesses' own --protocols help lists ------------
# Two gates enumerate their arm coverage from a harness's --PrintHelp
# "Comma-separated list (a,b,c)" literal — check-sat-arms.sh (#422, isl-grid)
# and check-arm-delivery.sh (#429, anthocnet-compare) — precisely so their
# coverage is not another hand-kept list. That makes the help literal itself
# the allowlist: an arm dispatched but not advertised there is silently never
# smoke-run. Found live while building this gate: aomdv was compiled into
# anthocnet-compare and dispatched, but absent from its help list (fixed in
# this PR). The reverse direction (advertised but not dispatched) would send
# those gates running an arm that does not exist.
# $1 harness file, $2 space-separated deliberate omissions: arms dispatched
# but intentionally unadvertised (must stay BOTH dispatched and unadvertised,
# or the exception itself is stale and fails).
check_help_list() {
    local file=$1 except=${2:-} lists n helplist dispatched a
    need_file "$file" || return 0
    lists=$(grep -oE 'Comma-separated list \([a-z0-9,]+\)' "$file" || true)
    n=$(count_lines "$lists")
    if [ "$n" -ne 1 ]; then
        echo "FAIL [allowlists]: expected exactly 1 'Comma-separated list (a,b,c)' help literal in $file, found $n."
        echo "  check-sat-arms.sh/check-arm-delivery.sh derive their arm coverage from it;"
        echo "  if the help text changed shape, update check-allowlists.sh and them (#435)."
        fail=1
        return 0
    fi
    helplist=$(printf '%s\n' "$lists" | sed 's/.*(\(.*\))/\1/')
    dispatched=$(grep -oE 'proto == "[a-z0-9]+"' "$file" | sed 's/.*"\(.*\)"/\1/' | sort -u)
    if [ -z "$dispatched" ]; then
        echo "FAIL [allowlists]: could not derive the dispatched-arm set from $file"
        echo "  (no 'proto == \"...\"' found). Update the derivation here (#435)."
        fail=1
        return 0
    fi
    for a in $dispatched; do
        case " $except " in *" $a "*) continue ;; esac
        case ",$helplist," in
            *",$a,"*) ;;
            *)
                echo "FAIL [allowlists]: arm '$a' is dispatched by $file but missing from its"
                echo "  --protocols help list ($helplist) — the enumeration gates (#422/#429)"
                echo "  read that list, so the arm would silently never be smoke-run (#435)."
                fail=1
                ;;
        esac
    done
    for a in $(printf '%s' "$helplist" | tr ',' ' '); do
        if ! printf '%s\n' "$dispatched" | grep -qx "$a"; then
            echo "FAIL [allowlists]: arm '$a' is advertised in $file's --protocols help list"
            echo "  but not dispatched — the enumeration gates (#422/#429) would run an arm"
            echo "  that does not exist (#435)."
            fail=1
        fi
    done
    for a in $except; do
        case ",$helplist," in
            *",$a,"*)
                echo "FAIL [allowlists]: '$a' is listed as a deliberate omission for $file but IS"
                echo "  advertised — remove the stale exception from check-allowlists.sh (#435)."
                fail=1
                ;;
        esac
        if ! printf '%s\n' "$dispatched" | grep -qx "$a"; then
            echo "FAIL [allowlists]: '$a' is listed as a deliberate omission for $file but is not"
            echo "  dispatched there at all — remove the stale exception (#435)."
            fail=1
        fi
    done
}

# routing-compare builds its help list from the registry at run time (#768);
# check-arm-delivery.sh reads it from --PrintHelp, so only isl-grid's
# hand-kept literal is checked here.
# isl-grid deliberately does NOT advertise dsdv: stock DSDV is
# single-interface-only and the harness rejects it up front on any grid where
# a satellite holds more than one ISL (#420) — the help text says so in prose
# instead. It stays dispatched (the 1x2 single-ISL anchors use it), so it is
# an exception here, not a miss.
check_help_list ns3/anthocnet/examples/isl-grid.cc "dsdv"

# --- check class 3 (retired in v2.5.0, #746) -----------------------------
# Class 3 checked paper-benchmark.yml's compact block, which re-emitted every
# ##MARKER## into the log tail. Campaigns now run on benchmark-cell.yml, which
# uploads the harness's whole results file as the artifact that collect reads,
# so no marker can be lost to a tail; the workflow and the check went together.

# --- check class 4: what the ns-3 jobs never read (#887) -------------------
# ci.yml skips ci-ns3.yml on a PR whose files all match its NS3_FREE pattern
# (or are docs). A file matched there that ci-ns3.yml, or a script it runs,
# names would change without its gate: fail on it. Comment lines do not count.
free=$(sed -n "s/^ *NS3_FREE: '\(.*\)'$/\1/p" .github/workflows/ci.yml)
if [ -z "$free" ]; then
    echo "FAIL [allowlists]: no NS3_FREE pattern in .github/workflows/ci.yml (#887)."
    fail=1
else
    # Everything the ns-3 jobs can run: the workflow, its install action and
    # every script the pattern does not claim they skip.
    readers=$(printf '%s\n' .github/workflows/ci-ns3.yml .github/actions/ns3-install/action.yml ns3/Makefile
              git ls-files 'tools/*.sh' 'tools/*.py' | grep -vE "$free")
    # shellcheck disable=SC2086  # one word per file; no tracked script has a space
    text=$(grep -hvE '^[[:space:]]*#' $readers)
    while IFS= read -r f; do
        case "$f" in .github/actions/*) name=$(dirname "$f") ;; *) name=${f##*/} ;; esac
        if grep -qF -- "$name" <<<"$text"; then
            echo "FAIL [allowlists]: ci.yml's NS3_FREE says the ns-3 jobs never read $f, but"
            echo "  one of their scripts names '$name': take it out of the pattern (#887)."
            fail=1
        fi
    done < <(git ls-files tools .github/actions requirements | grep -vE '\.md$' | grep -E "$free")
fi

if [ "$fail" -ne 0 ]; then
    echo "FAIL [allowlists]: at least one hand-maintained allowlist disagrees with the tree (#435)."
    exit 1
fi
echo "PASS [allowlists] every module/arm allowlist matches the tree-derived ground truth"
