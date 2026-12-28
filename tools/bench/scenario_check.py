#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
# Copyright (C) 2026 Daniel Henrique Joppi
"""Scenario validation (#134): pre-flight config checks + result plausibility.

Two failure classes this script catches before they cost a dispatch cycle
(#121 budget) or a corrupted conclusion:
- a degenerate scenario config (partitioned field, overloaded channel,
  accidental single-hop, too-short sim) dispatched as if meaningful;
- an implausible or anchor-violating result trusted, compared, or quoted.

The generic rules are swarm-routing/sim-tools' ns3_tool.scenario_check, at the
release ns3-tools.lock names (#1016). This script adds AntHocNet's part: which
arm is which, the floors of ns3/tools/anchors.yml, and the rules that belong to
one protocol or to isl-grid's arm list. Both report into one verdict.

Usage:
    scenario_check.py preflight [--nodes 50] [--areaX 1500] ...
        # defaults = the paper base scenario; override what your dispatch
        # overrides. Exit 1 on any FAIL-level degeneracy.
    scenario_check.py preflight --harness isl-grid [--rows 6] [--cols 6] ...
        # #444: a satellite (isl-grid) cell instead of the MANET field.
    scenario_check.py results FILE [FILE ...] [--anchor single-hop|broch-low-mobility]
        # FILE = a saved ##BENCH## cell / results-table text, a classified
        # campaign CSV, or isl-grid / leo-walker output. --anchor also enforces
        # that floor of ns3/tools/anchors.yml on the AODV rows (#59). Exit 1 on
        # any FAIL.

`preflight --help` and `results --help` list every option.
"""
import contextlib
import io
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import ns3_tools

generic = ns3_tools.module("scenario_check")
report = generic.report

ANCHORS_YML = os.path.normpath(
    os.path.join(HERE, "..", "..", "ns3", "tools", "anchors.yml"))
# The names --anchor took before #1016, still accepted: the shared checker
# names a floor by its anchors.yml key without the _pdr_min.
ANCHOR_ALIAS = {"broch-low-mobility": "broch-low-mobility-aodv",
                "grid-tworay": "grid-tworay-aodv",
                "grid-nakagami": "grid-nakagami-aodv",
                "mesh-hwmp-shortest": "mesh-hwmp",
                "vanet-gpcr-vs-gpsr": "vanet-gpcr",
                "fanet-gpsr3d-recovery": "fanet-gpsr3d"}

# What the shared checker must know about AntHocNet's arms.
ROLES = {"oracle_arm": "oracle"}
RESULT_ROLES = {
    "anchors": ANCHORS_YML, "anchor_arms": "aodv",
    "single_path": "aodv,olsr,dsdv", "multipath": "anthocnet",
    # #805: the adaptive arms (RoutingBase) hold data for up to their
    # MaxQueueTime, 30 s (ns-3 AODV's default), so their ceiling is that plus
    # the 5 s headroom every arm gets. `termite` and `termite-ahn` stay for
    # saved output of the Termite arm removed in #1387 (the v2.5.0 and v2.6.0
    # cells; runs pinned after its rename).
    "hold_ceiling": tuple(f"{arm}=35000" for arm in (
        "ara", "termite", "termite-ahn", "qrouting", "beeadhoc")),
}

# #362: the canonical arm order the dispatch records are pinned to. isl-grid
# results historically depended on --protocols order (pointer-keyed socket
# maps); the #352 stream pinning removed the mechanism, but the order stays
# pinned so no cross-cell comparison ever has order as a variable. dsdv is
# deliberately not in it: on any multi-ISL grid the harness rejects it (#420).
SAT_CANONICAL_ORDER = ("anthocnet", "aodv", "olsr", "oracle")
SAT_PROTOS = ("anthocnet", "aodv", "olsr", "dsdv", "oracle")

# #386: the same ##DROPID## row read for the re-injection cross-checks — the
# fields check_reinj needs (macDrops/reinjected for the events identity and the
# inclusion-exclusion floor). Separate from DROPID_LINE so the #377 rule's
# match groups stay untouched.
DROPID_REINJ_FIELDS = re.compile(
    r"^\s*##DROPID##\s+(\d+)\s+([a-z][\w-]*)\s+.*\bmacDrops=(\d+)\b"
    r".*\breinjected=(\d+)\b.*\bunackedRx=(-?\d+)\b")

# #386: re-injection identity/fate, one row per (seed, anthocnet) on UDP cells.
#   ##REINJ## <seed> <proto> events=.. parsed=.. unparsedIcmp=..
#     unparsedOther=.. ofDelivered=.. pkts=.. pktsDelivBefore=..
#     pktsDelivAfterOnly=.. pktsNever=.. pktsDupDeliv=.. dupRx=.. postTx=..
#     postRx=.. l3DropRoute=.. l3DropTtl=.. l3DropOther=..
#     skips=.. skipsPkts=.. skipsDelivBefore=.. skipsDelivAfterOnly=..
#     skipsNever=..
# Absent for the baselines and on TCP cells (absence encoding, #382); a
# detector-off anthocnet arm emits it with all fields zero. The unparsed*
# fields classify re-injections the (flow, seq) identity could not name — the
# invariance probe's non-data (ICMP) finding, #386 comment 5233656930. Only
# the fields the rules read are matched; the l3Drop* tail is the cuttable
# stage and is not. The #402 skips* tail (capped-skip events, distinct skipped
# keys and their fate partition) is optional so pre-#402 rows still parse;
# rows without it simply skip the #402 rules.

REINJ_LINE = re.compile(
    r"^\s*##REINJ##\s+(\d+)\s+([a-z][\w-]*)\s+events=(\d+)\s+parsed=(\d+)"
    r"\s+unparsedIcmp=(\d+)\s+unparsedOther=(\d+)"
    r"\s+ofDelivered=(\d+)\s+pkts=(\d+)\s+pktsDelivBefore=(\d+)"
    r"\s+pktsDelivAfterOnly=(\d+)\s+pktsNever=(\d+)\s+pktsDupDeliv=(\d+)\b"
    r"(?:.*\bskips=(\d+)\s+skipsPkts=(\d+)\s+skipsDelivBefore=(\d+)"
    r"\s+skipsDelivAfterOnly=(\d+)\s+skipsNever=(\d+)\b)?")
# #386: the knob the coherence rule reads. Preflight cannot see extraArgs (it
# takes numeric scenario args only), so detector-off coherence is enforced
# results-side from the ##CONFIG## attr dump of effective attribute values.
CONFIG_MACDET_OFF = re.compile(
    r"^\s*##CONFIG##\s+attr\s+EnableMacFailureDetector=(?:false|0)\s*$",
    re.MULTILINE)
# #402: the re-injection cap knob, from the same ##CONFIG## attr dump. Absent
# (pre-#369 or pre-#386 logs) and =0 both mean uncapped, where the adapter's
# MacReinjectSkip trace structurally never fires — so skips > 0 there is an
# instrumentation regression, never a measurement.
CONFIG_REINJ_CAP = re.compile(
    r"^\s*##CONFIG##\s+attr\s+MaxReinjectPerPacket=(\d+)\s*$", re.MULTILINE)

def check_reinj(path):
    """#386: the re-injection identity/fate books must be internally coherent.

    ##REINJ## is the direct counter behind the #386 inclusion-exclusion floor
    (>=59% of re-injections are of already-delivered packets). Its trace fires
    at the SAME adapter site that increments MacReinjectedPackets(), so
    `events` and ##DROPID##'s `reinjected` are two readings of one increment —
    a mismatch is an instrumentation bug, never a protocol behaviour. The
    parse books must close the same way: parsed + unparsedIcmp + unparsedOther
    == events. A non-zero unparsed count itself is a FINDING, not an error —
    the invariance probe measured 2 events at seed 2 the SeqTs identity could
    not name (#386 comment 5233656930): the detector re-injects any non-ant IP
    payload, ICMP included — so it WARNs with the counts rather than FAILing.

    Controls (the #229/#230 rule, a-priori values):
      - baselines emit NO row at all (absence encoding, #382) — a row with a
        non-anthocnet protocol is a harness regression, FAIL;
      - an EnableMacFailureDetector=false arm emits the row with events=0 (a
        measured zero; the ##CONFIG## attr dump carries the effective knob
        value, so the coherence is checkable results-side — preflight cannot
        see extraArgs), FAIL otherwise.

    The floor comparison is WARN, not FAIL: ofDelivered counts sink deliveries
    strictly before re-injection time, while the ##DROPID## floor is built from
    next-hop arrivals (unackedRx), so the two sit on slightly different events
    and a small shortfall can be timing, not books. A large one means the
    direct counter and the bound disagree and #386's premise needs re-checking.

    Two further identities were promoted to FAILs after reading 2, per the
    amended pre-registration (#386 comment 5233754808): ofDelivered >=
    pktsDelivBefore (a key delivered before its first re-injection contributes
    at least one delivered-at-fire-time event) and pktsDupDeliv <=
    pktsDelivBefore + pktsDelivAfterOnly (a duplicate-delivered key is a
    delivered key). Both hold by construction of the (flow, seq) keying, so a
    violation means the keying itself is unsound.

    #402 capped-skip books (the skips* tail; absent on pre-#402 rows, which
    skip these rules). Under a MaxReinjectPerPacket cap a packet can
    accumulate re-injections — inflating the per-hop books — and THEN hit the
    cap, so its final MAC drop is terminal; the uncapped #388 attribution
    never saw "was re-injected" and "ended terminal" on the same packet and
    double-counted every capped-terminal drop of a delivered packet (+8.50 pp
    residue on the cap=1 probe cell, vs +3.32 uncapped). The harness now
    subtracts delivered-key skip events from the terminal-MAC numerator, so
    the drop-cause identity closes inside the existing tolerance on capped
    arms — which is why the identity rule itself needs no cap-aware special
    case. Checked here:
      - skips > 0 on an arm whose ##CONFIG## has MaxReinjectPerPacket=0 (or
        absent) is FAIL: the adapter's MacReinjectSkip trace fires only
        inside the cap != 0 branch, so an uncapped skip count is an
        instrumentation regression, never a measurement;
      - skipsDelivBefore + skipsDelivAfterOnly + skipsNever must equal
        skipsPkts (the partition is exact, same rule as the pkts partition),
        FAIL otherwise.
    """
    with open(path) as fh:
        text = fh.read()
    if "##REINJ##" not in text:
        return
    base = os.path.basename(path)
    detector_off = bool(CONFIG_MACDET_OFF.search(text))
    cap_m = CONFIG_REINJ_CAP.search(text)
    reinj_cap = int(cap_m.group(1)) if cap_m else 0
    # seed -> (macDrops, reinjected, unackedRx) from the anthocnet ##DROPID##
    # rows, for the cross-book identity and the floor.
    dropid = {}
    for line in text.splitlines():
        dm = DROPID_REINJ_FIELDS.match(line)
        if dm and dm.group(2) == "anthocnet":
            dropid[dm.group(1)] = (int(dm.group(3)), int(dm.group(4)),
                                   int(dm.group(5)))
    for line in text.splitlines():
        m = REINJ_LINE.match(line)
        if not m:
            continue
        seed, proto = m.group(1), m.group(2)
        events, parsed = int(m.group(3)), int(m.group(4))
        unp_icmp, unp_other = int(m.group(5)), int(m.group(6))
        of_deliv, pkts = int(m.group(7)), int(m.group(8))
        before, after_only, never = (int(m.group(9)), int(m.group(10)),
                                     int(m.group(11)))
        dup_deliv = int(m.group(12))
        # #402 skips* tail — None on pre-#402 rows (optional group).
        skips = int(m.group(13)) if m.group(13) is not None else None
        tag = f"{base}/{proto}"
        if proto != "anthocnet":
            report("FAIL", f"{tag}: ##REINJ## row for a protocol with no "
                           f"detector at seed {seed} — the baselines must stay "
                           "absent, not zero (#386 control); the harness "
                           "emission gate has regressed")
            continue
        if seed in dropid and events != dropid[seed][1]:
            report("FAIL", f"{tag}: events={events} != reinjected="
                           f"{dropid[seed][1]} at seed {seed} — one increment "
                           "site, two readings; the ##REINJ## trace or the "
                           "adapter counter is broken (#386)")
        if parsed + unp_icmp + unp_other != events:
            report("FAIL", f"{tag}: parsed={parsed} + unparsedIcmp={unp_icmp} "
                           f"+ unparsedOther={unp_other} != events={events} at "
                           f"seed {seed} — every re-injection is either named "
                           "by the (flow, seq) identity or classified "
                           "unparsed; a gap means the books are partial "
                           "(#386)")
        elif unp_icmp + unp_other > 0:
            report("WARN", f"{tag}: {unp_icmp + unp_other} non-data "
                           f"re-injection(s) at seed {seed} "
                           f"(unparsedIcmp={unp_icmp}, "
                           f"unparsedOther={unp_other}) — the detector's "
                           "books include re-injected traffic the SeqTs "
                           "identity cannot name (ICMP etc., #386 comment "
                           "5233656930). A finding about what NotifyTxError "
                           "re-injects, not an error; the fate buckets cover "
                           "only the parsed events")
        if of_deliv > events or before + after_only + never != pkts:
            report("FAIL", f"{tag}: fate buckets incoherent at seed {seed} "
                           f"(ofDelivered={of_deliv}/events={events}, "
                           f"{before}+{after_only}+{never} != pkts={pkts}) — "
                           "the partition must be exact (#386)")
        # #386 reading-2 promotions (comment 5233754808): two identities the
        # event and packet views must satisfy by construction; a violation is
        # unsound keying, not noise.
        if of_deliv < before:
            report("FAIL", f"{tag}: ofDelivered={of_deliv} < "
                           f"pktsDelivBefore={before} at seed {seed} — every "
                           "already-delivered key contributes at least one "
                           "delivered-at-fire-time event; the (flow,seq) "
                           "keying is unsound (#386)")
        if dup_deliv > before + after_only:
            report("FAIL", f"{tag}: pktsDupDeliv={dup_deliv} > "
                           f"pktsDelivBefore={before} + "
                           f"pktsDelivAfterOnly={after_only} at seed {seed} — "
                           "a duplicate-delivered key must be a delivered key "
                           "(#386)")
        if detector_off and events > 0:
            report("FAIL", f"{tag}: events={events} at seed {seed} with "
                           "EnableMacFailureDetector=false in ##CONFIG## — "
                           "the detector-off control must read 0; either the "
                           "gate or the config dump is wrong (#386)")
        # #402 capped-skip rules (see docstring); rows without the skips*
        # tail are pre-#402 and skip both.
        if skips is not None:
            skips_pkts = int(m.group(14))
            s_before, s_after, s_never = (int(m.group(15)), int(m.group(16)),
                                          int(m.group(17)))
            if skips > 0 and reinj_cap == 0:
                report("FAIL", f"{tag}: skips={skips} at seed {seed} on an "
                               "uncapped arm (MaxReinjectPerPacket=0 or "
                               "absent in ##CONFIG##) — the MacReinjectSkip "
                               "trace fires only under a non-zero cap, so an "
                               "uncapped skip count is an instrumentation "
                               "regression (#402)")
            if s_before + s_after + s_never != skips_pkts:
                report("FAIL", f"{tag}: skip fate buckets incoherent at seed "
                               f"{seed} ({s_before}+{s_after}+{s_never} != "
                               f"skipsPkts={skips_pkts}) — the partition must "
                               "be exact (#402)")
        if seed in dropid:
            mac_drops, reinjected, unacked = dropid[seed]
            floor = reinjected + unacked - mac_drops
            if floor > 0 and of_deliv < floor:
                report("WARN", f"{tag}: ofDelivered={of_deliv} below the "
                               f"inclusion-exclusion floor {floor} "
                               f"(reinjected={reinjected}+unackedRx={unacked}"
                               f"-macDrops={mac_drops}) at seed {seed} — the "
                               "direct counter sits under the bound it was "
                               "built to confirm. A small shortfall can be "
                               "sink-vs-next-hop timing; a large one says the "
                               "#386 books disagree (#386)")

OPSPF_LINE = re.compile(r"^# opspf opspf seed=(\d+) floods=(\d+) lsaTx=(\d+)")

def check_opspf(path):
    """#707: the opspf arm's only control traffic is its LSA floods, and it
    floods exactly the unpredicted changes. Both FAIL, a priori:

    - a leo-walker cell with no unpredicted failure (islDown=0, massFailAt=0)
      whose opspf run flooded anything learned a predicted change the wrong
      way (and is no longer the oracle-equivalent arm the smoke asserts);
    - a cell with the failure overlay or a mass failure whose opspf run
      flooded nothing never learned the failures at all.
    """
    with open(path) as fh:
        text = fh.read()
    cfg = re.search(r"^##CONFIG## harness=leo-walker\b.*$", text, re.MULTILINE)
    if not cfg:
        return
    kv = dict(re.findall(r"(\w+)=(\S+)", cfg.group(0)))
    unpredicted = float(kv.get("islDown", 0)) > 0 or float(kv.get("massFailAt", 0)) > 0
    base = os.path.basename(path)
    for line in text.splitlines():
        m = OPSPF_LINE.match(line)
        if not m:
            continue
        seed, floods = m.group(1), int(m.group(2))
        if unpredicted and floods == 0:
            report("FAIL", f"{base}/opspf: seed {seed} flooded no LSA, but the cell has "
                           "unpredicted failures (islDown or massFailAt): the arm never "
                           "learned them (#707)")
        elif not unpredicted and floods > 0:
            report("FAIL", f"{base}/opspf: seed {seed} flooded {floods} LSAs in a cell "
                           "with no unpredicted failure: predicted changes must not be "
                           "flooded (#707)")


def with_roles(a, roles):
    """The arguments `a`, with AntHocNet's arm roles where it names none."""
    for name, value in roles.items():
        if getattr(a, name, None) is None:
            setattr(a, name, value)
    return a


def sat_max_degree(a):
    """The most ISLs a satellite of the isl-grid cell has. Quiet: the shared
    preflight reports what is wrong with the grid or with --removeLinks."""
    kept = list(generic.issues)
    torus = str(a.torus).lower() not in ("false", "0")
    links = generic.sat_grid_links(a.rows, a.cols, torus)
    with contextlib.redirect_stdout(io.StringIO()):
        cut = set(generic.sat_removals(a.removeLinks, a.rows, a.cols, links))
    generic.issues[:] = kept
    ends = [end for lk in links if (min(lk), max(lk)) not in cut for end in lk]
    return max((ends.count(i) for i in set(ends)), default=0)


def check_sat_arms(a):
    """The arms isl-grid can run, and their pinned order."""
    protocols, rows, cols = a.protocols, a.rows, a.cols
    kind = "torus" if str(a.torus).lower() not in ("false", "0") else "open"
    arms = generic.csv_arms(protocols)
    for arm in arms:
        if arm not in SAT_PROTOS:
            report("FAIL", f"unknown protocol '{arm}': isl-grid installs no "
                           "routing helper for it, so the arm runs on the "
                           "bare stack with empty tables and reads dead — "
                           "NOT a harness abort, which is why it must be "
                           "caught here")
    degree = sat_max_degree(a)
    if "dsdv" in arms and degree > 1:
        report("FAIL", "dsdv cannot run on this ISL topology: ns-3's DSDV "
                       "assumes one non-loopback interface per node, and "
                       f"this {rows}x{cols} {kind} grid gives a satellite up "
                       f"to {degree} ISLs, each on its own /30 — next hops "
                       "learned on the other interfaces are unresolvable and "
                       "DSDV forwards on a null output device (#420, harness "
                       "abort). Drop dsdv from --protocols; the 1x2 "
                       "single-ISL anchor is the one grid where it is valid")
    canon = [x for x in arms if x in SAT_CANONICAL_ORDER]
    if canon != sorted(canon, key=SAT_CANONICAL_ORDER.index):
        report("WARN", f"--protocols order '{protocols}' deviates from the "
                       "canonical anthocnet,aodv,olsr,oracle (#362) — "
                       "dispatch records stay comparable only while the "
                       "order stays pinned")
    print("  note: canonical --protocols order is anthocnet,aodv,olsr,oracle "
          "(#362); dsdv is excluded by necessity on any multi-ISL grid (#420)")


def check_manet_arms(a):
    """What one arm refuses or needs of a MANET cell."""
    arms = generic.csv_arms(a.protocols)
    standard = getattr(a, "standard", "80211b") or "80211b"
    mobility = getattr(a, "mobility", "rwp") or "rwp"
    area_z = getattr(a, "areaZ", 0.0) or 0.0
    if "hwmp" in arms and standard != "80211a":
        report("FAIL", "--protocols includes hwmp on 802.11b: stock ns-3 "
                       "802.11s tunes its mesh interfaces to 5 GHz channel "
                       "100, so the harness refuses it. Run the cell with "
                       "--standard 80211a --rateManager constant6 (#708)")
    if "gpcr" in arms and mobility != "manhattan":
        report("WARN", "gpcr off a street grid (#709): its junction test "
                       "reads street geometry from the neighbours' positions, "
                       "so on an open field it marks most nodes coordinators "
                       "and reduces to greedy GPSR. It is the VANET family's "
                       "comparator; run it with --mobility manhattan")
    if "hwmp" in arms:
        report("WARN", "hwmp routes at layer 2 (#708): its NRL counts the "
                       "802.11s path-selection frames, peering and beacons "
                       "are reported apart under --diag, and losses inside "
                       "the mesh that no trace sees land in drop_chan "
                       "(docs/benchmarks/metrics.md)")
    if area_z > 0:
        for geo in ("gpsr", "gpcr"):
            if geo in a.protocols.split(","):
                report("FAIL", f"--protocols includes {geo} with --areaZ="
                               f"{area_z:g}: the vendored GPSR (and its GPCR "
                               "mode, #709) is planar (2-D headers and "
                               "planarization) and the harness refuses it; "
                               "the 3-D geographic arm is gpsr3d (#480, #710)")


def print_anchors(a):
    """The --anchor names that fit a field the Broch floor does not."""
    mobility = getattr(a, "mobility", "rwp") or "rwp"
    if (getattr(a, "areaZ", 0.0) or 0.0) > 0:
        names = "fanet-single-hop-3d / fanet-vertical-3d (docs/benchmarks/scenarios/fanet.md)"
    elif mobility == "manhattan":
        names = "vanet-single-hop / vanet-building (docs/benchmarks/scenarios/vanet.md)"
    elif mobility != "rwp":
        names = "grid-tworay / grid-nakagami"
    else:
        return
    print(f"  anchors for this field: --anchor {names}")


def cmd_preflight(a):
    with_roles(a, ROLES)
    harness = getattr(a, "harness", "compare")
    if harness == "isl-grid":
        with_roles(a, {"protocols": "anthocnet"})  # isl-grid's own default
        check_sat_arms(a)
    elif harness == "compare":
        with_roles(a, {"protocols": "anthocnet,aodv,olsr,dsdv"})
        check_manet_arms(a)
        print_anchors(a)
    generic.cmd_preflight(a)


def cmd_results(a):
    with_roles(a, {**ROLES, **RESULT_ROLES})
    a.anchor = ANCHOR_ALIAS.get(a.anchor, a.anchor)
    for path in a.files:
        check_reinj(path)
        check_opspf(path)
    generic.cmd_results(a)


def main():
    ap, _ = generic.build_parser()
    a = ap.parse_args()
    if a.cmd == "preflight" and (a.family or a.cell):
        ap.error("--family and --cell: run tools/ns3_tools.py run scenario_check")
    (cmd_preflight if a.cmd == "preflight" else cmd_results)(a)


if __name__ == "__main__":
    main()
