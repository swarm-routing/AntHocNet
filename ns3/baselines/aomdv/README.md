# AOMDV baseline module — provenance and license

Vendored multipath on-demand baseline for the [#296](https://github.com/swarm-routing/AntHocNet/issues/296)
oracle-phase comparison (epic item 2). This module is a **baseline for the
benchmark harness only** — it is not part of the AntHocNet protocol, carries no
AntHocNet measurement hooks, and follows the layout/build conventions of the
`anthocnet` contrib module next door.

## Construction (write-minimal port, per the #296 spike verdict)

The port is **stock ns-3.36 `src/aodv` rebased with the AOMDV delta** from the
CharithaS fork, exactly as the
[feasibility spike](https://github.com/swarm-routing/AntHocNet/issues/296#issuecomment-5245550798)
prescribed:

- **Base**: `src/aodv` at tag `ns-3.36` of
  https://github.com/nsnam/ns-3-dev-git (GPLv2, Copyright IITP RAS 2009).
- **AOMDV delta**: `src/aomdv` of
  https://github.com/CharithaS/Implementation-of-AOMDV-Routing-Protocol-in-ns-3
  at commit `54594e24daf7688bdcdb6a696bf821a08fd2d06a` (2017-06-17, the fork's
  HEAD; an ns-3.26 tree). The delta was computed as (stock ns-3.26 aodv → fork
  aomdv) after normalising the mechanical `aodv→aomdv` rename, then re-applied
  onto stock ns-3.36 aodv by three-way merge (~1,540 changed delta lines,
  concentrated in `routing-protocol` and `rtable` — matching the spike's
  measured ~1,250-line estimate).
- **Helper and id-cache test**: stock ns-3.36 `aodv-helper` /
  `aodv-id-cache-test-suite` mechanically renamed (the fork ships neither).
  `AomdvHelper::AssignStreams` and `aomdv::RoutingProtocol::AssignStreams` are
  inherited from the stock base, so the harness's #352 RNG stream pinning works
  on this arm like on stock aodv.

## License verdict

**GPLv2 throughout — compatible with ns-3 (GPLv2) and this vendoring.**
Evidence:

- The CharithaS repository is a full ns-3.26 tree carrying ns-3's root
  `LICENSE` (GNU GPL v2).
- Every `src/aomdv` source file carries the GPLv2 header of its stock aodv
  parent (Copyright 2009 IITP RAS; authors Buchatskaia/Boyko), with the model
  provenance lines: NS-2 AOMDV by the CMU/MONARCH group, tuned by Samir Das and
  Mahesh Marina (University of Cincinnati); AOMDV-UU by Erik Nordström
  (Uppsala University).
- The stock ns-3.36 aodv base is GPLv2 (same headers).

All original copyright headers are preserved in the vendored files.

## What was changed relative to the fork (and why)

- **`TxErrHeader` → `DroppedMpdu`**: the fork's ns-3.26 MAC-failure hook used
  the removed `TxErrHeader` trace; the rebase inherits stock ns-3.36's
  `DroppedMpdu` + `WifiMacQueueItem` path for free (the spike's known API fix).
- **Cross-version gates** for the CI matrix (ns-3.36/3.41/3.42/3.47/3.48),
  mirroring the anthocnet module's macros: `AOMDV_NS3_ROUTEINPUT_BYVALUE`
  (RouteInput callbacks by-value ≤3.36, const-ref 3.37+),
  `AOMDV_NS3_WIFI_QUEUE_ITEM` (`WifiMacQueueItem`→`WifiMpdu` rename in 3.37),
  `AOMDV_NS3_SCOPED_TEST_ENUMS` (scoped TestSuite/TestCase enums 3.42+).
- **3.36-base behaviours kept over fork regressions**: the fork (being
  3.26-based) predates several stock aodv fixes; the rebase keeps the 3.36 side
  wherever the fork's difference was not AOMDV semantics — notably the
  `(IsAlive() || IsPermanent())` ARP-entry check in `aomdv-neighbor.cc`, the
  socket bind order in `NotifyInterfaceUp`, and the AODV-port broadcast
  short-circuit in `RouteInput`.
- **Two trivial leak fixes** in `aomdv-id-cache.cc` (`new AOMDVRoute` +
  `push_back(*route)` → value `push_back`), behaviour-identical.
- **Nine fork defects fixed** (the fork is a 2017 course assignment,
  single squashed commit, no example or validation; these made it structurally
  unable to route — the value-semantics port lost ns-2's pointer-aliased
  routing table, the same defect class as CONTEXT.md §6 items 1–2):
  1. `RoutingTableEntry`'s constructor accepted `dst` but never stored it —
     `m_dst` stayed default-initialized, breaking the destination-keyed table
     and every path's `Ipv4Route` destination. Fixed with `m_dst (dst)` in the
     init list (`aomdv-rtable.cc`).
  2. Paths were inserted into **local copies** after `AddRoute`/`Update`/
     `LookupRoute` (which copy), so no table entry ever carried a path and
     `PathFind()` dereferenced `begin()` of an empty vector (UB). Fixed
     mechanically at each site — `PathInsert` before `AddRoute` for fresh
     entries, one `m_routingTable.Update (…)` after each mutated looked-up
     copy (`RecvRequest`/`RecvReply`) — every site carries a
     `// Vendoring fix (#296)` comment; no routing logic was changed.
  3. `UpdateRouteToNeighbor` read an uninitialized `bool validPath` when the
     neighbor entry had no matching path; now initialized to `false`.
  4. `PathInsert` returned `&path` — the address of the function-local copy,
     dead on return — so every caller that kept the pointer
     (`RecvRequest`/`RecvReply`) wrote through a dangling stack address. GCC
     proves it (`-Wreturn-local-addr`) and the matrix's ASan leg would report
     stack-use-after-return. Now returns `&m_pathList.back ()`, the element
     actually stored (`aomdv-rtable.cc`), which is what ns-2 AOMDV returned.
  5. `RecvReply`'s same-sequence-number branch wrote
     `if (forwardPath == toDst.PathLookupDisjoint (…))` where its own sibling
     in `RecvRequest` — and ns-2 AOMDV — assigns. `forwardPath` is still
     `NULL` at that point, so the branch was entered exactly when the lookup
     found *nothing* and then dereferenced `NULL` (GCC proves it:
     `-Wnonnull`), and did nothing at all when a disjoint path did exist.
     Restored to the assignment form.
  6. `SendRequest`'s fresh-entry branch never set the hop count. Stock aodv
     passes `/*hop=*/ ttl` to the `RoutingTableEntry` ctor; the fork's AOMDV
     ctor has no hop parameter, so `m_lastHopCount` kept its `INFINITY2`
     default, the expanding-ring search read that back as "already at
     NetDiameter", and `ScheduleRreqRetry` tripped stock's
     `NS_ABORT_MSG_UNLESS (rt.GetRreqCnt () > 0)` on the *first* route
     discovery. Now `SetLastHopCount (ttl)`, mirroring the existing-entry
     branch alongside it.
  7. Sockets were configured with `SetAttribute ("IpTtl", UintegerValue (1))`
     (an ns-3.26-era artefact) where stock ns-3.36 aodv calls
     `SetIpRecvTtl (true)` — 5 sites. With `IpTtl` set, `UdpSocketImpl` adds
     its *own* `SocketIpTtlTag` to a packet that `SendRequest` had already
     tagged, tripping "cannot add the same kind of tag twice". Restored to the
     3.36 base's call, per the "keep the 3.36 side where the fork's difference
     is not AOMDV semantics" rule above.
  8. `PathFind ()` dereferenced `begin ()` unconditionally, so on a pathless
     entry it returned `&*end ()` — UB, and in practice a null `Path*` that the
     ~30 `PathFind ()->` call sites dereferenced. ns-2 AOMDV's `path_find ()`
     returns `NULL` on an empty list; restored. The one site that legitimately
     meets a pathless entry — `RecvRequest`'s RREP-loop drop, which looks up a
     destination that may only have `SendRequest`'s pathless `IN_SEARCH`
     placeholder — is now guarded (no path means no next hop, so there is no
     loop to drop; stock aodv falls through there for the same reason).
  9. `RecvRequest`'s fresh-reverse-route branch built the route in a local
     `newEntry` and dropped it: `toOrigin`, which the rest of the function
     reads (`SendReply`, the node-disjoint `SetFirstHop`), stayed
     default-constructed and pathless. It now adopts the entry just stored and
     re-points `reversePath` into `toOrigin`'s own path list — `reversePath`
     pointed into `newEntry`, which dies at the end of that block. Same defect
     class as items 2 and 4.
  10. `RecvReply`'s forwarding gate queried the RREQ-id cache with the RREP's
     *destination* while both insert sites key it by the RREQ *origin*, so
     the lookup always missed at a relay and the `"Impossible! drop."` guard
     discarded **every forwarded RREP** — multi-hop replies never reached the
     originator. Now queried by `rrepHeader.GetOrigin ()` (#416).
  11. `RecvReply`'s existing-entry branch inserted the forward path with
     `nextHop = rrepHeader.GetOrigin ()` — the RREQ originator, i.e. the node
     *behind* us (or this node itself, at the originator) — where the
     new-entry branch (and the fork's own commented-out constructor call)
     correctly uses `sender`. The same origin-for-sender swap sat in the
     equal-seqno branch's `PathLookupDisjoint`/`PathNewDisjoint`/`PathInsert`
     triple; all keyed on `sender` now (#416).
  12. Stock aodv's RREP acceptance rule (i) — *update when the stored seqno is
     invalid* — was present only as a comment. Without it, `SendRequest`'s
     `IN_SEARCH` placeholder (`seqNo 0`, `validSeqNo false`) could never be
     converted by an RREP whose `dstSeqno` is also 0, and a pure-sink
     destination never increments its seqno — so **every multi-hop discovery
     toward a sink died** in the branch chain's final `return`. Restored as a
     disjunct on the newer-seqno branch, which now also stamps
     `SetValidSeqNo (true)` (#416).
  13. `RecvReply`'s new-forward-route branch had the item-9 defect on the
     forward side: the path went into `newEntry`/the table while the
     forwarding block read the stale pathless local `toDst` and dereferenced
     `toDst.PathFind ()` — a deterministic segfault at any RREP relay once
     item 10 let RREPs relay at all (the item-10 bug was *masking* this one).
     Adopts the stored entry, as item 9 does (#416).
  14. Three `PathFind ()` dereferences reachable with a pathless entry on
     ordinary traffic are now guarded (skip/drop instead of crash): the
     data-forwarding reverse-route lifetime refresh (lookup result was
     discarded outright), the node-disjoint `SetFirstHop` on the RREQ
     propagate path, and `SendReply`'s reverse-path sends. The remaining
     `PathFind ()->` sites are audited but unguarded — the full site-by-site
     verdict table lives in
     [#416](https://github.com/swarm-routing/AntHocNet/issues/416) (#416).
- **The route update rules restored** ([sim-tools#309](https://github.com/swarm-routing/sim-tools/issues/309)), read against Fig. 9 and
  section 3.2 of [Marina & Das 2006](https://doi.org/10.1002/wcm.432). Until this the arm stored one reverse path per discovery. Each item has
  a test in `test/aomdv-route-update-test-suite.cc` that fails without it.
  15. `RecvRequest` tested `GetValidSeqNo ()` around the sequence-number
     branches. Every reverse route is valid, so the multipath branch was never
     reached and no second reverse path was ever stored. It now branches on the
     sequence number alone; a request that forms no path is dropped.
  16. `SendReply` sent every reply over the first reverse path, whose relay
     forwards one reply per request. The destination now answers each copy
     over the neighbour it came from.
  17. The advertised hop count was set on a local copy only, in `RecvRequest`
     and `RecvReply`, and stayed infinite in the table. With item 15 alone, two
     neighbours could route to the originator over each other.
  18. `SendReplyByIntermediateNode` advertised the first path's hop count, not
     the advertised one.
  19. `RecvRequest` marked the originator's own entry invalid when the
     originator was the neighbour, so a destination replaced its direct path
     with the next copy's.
  20. An originator that heard its own request stored a route to itself.
  21. A one-hop path's last hop was the neighbour; it is this node (section
     3.1). Once hellos made the relays next to a destination know it, they all
     advertised the same last hop, and a source kept one path only.
  22. `ProcessHello` rewrote the neighbour entry's first path into a direct one.
     It now looks the direct path up. This is a guard with no test: every packet
     from a neighbour first runs `UpdateRouteToNeighbor`, which leaves the direct
     path in front, so no scene reaches the old rewrite.
- **Link breaks** ([sim-tools#310](https://github.com/swarm-routing/sim-tools/issues/310)), against section 3.2.3 of the same paper and
  RFC 3561. The tests are in the same file.
  23. A break or a route error removes the paths over that neighbour only. The
     route is invalidated, and reported, when no path is left; the fork did both
     at the first break. The routines that remove paths erased inside their own
     loops and did not keep the count.
  24. A relay that forwards a reply records the precursors, as stock `aodv` does.
     The fork dropped this, so no relay reported a break.
  25. Paths time out one by one. The fork added the current time twice, never
     removed an expired path, and extended copies of the paths in use.
  26. Invalidating a route raises its sequence number (RFC 3561, 6.11).
  27. A reply or a request with the number already known renews an inactive route
     (RFC 3561, 6.7). Without it a destination that sends nothing itself stayed
     lost until its entry was deleted.
  28. The request retry timer is cancelled when the reply arrives. Left running,
     it deleted a route lost shortly after, and its sequence number with it.
  29. A relay that forwards a reply extends the reverse route, as stock `aodv`
     does, and not its path alone.
  30. A route error that is full (255 destinations) refuses the next one, so the
     rest go into another. The fork asserted, as stock `aodv` does. No test sends
     such a series of errors; the limit itself has one.
  31. A relay that answers a request itself passes on the lifetime its path has
     left. ns-2's `aomdv` sends that value; the fork dropped it and sent the
     entry's, which can be longer than every path's.
  32. A destination raises its number to the one a request asks for (RFC 3561,
     6.1). The fork, like stock `aodv`, did so only when it was one behind.
     Further behind, its replies were refused by every node that knew the higher
     number. In the runs below this met 1 to 7 requests each.
  33. A relayed request carries one hop less than it came with. The fork sent
     every copy with the default TTL of 64, so the expanding ring search flooded
     the network at its first step.
  34. A relayed request leaves the entry of the neighbour it came from alone. The
     fork, like stock `aodv`, gave it the originator's sequence number, and
     route errors then spread that number.
  35. A node that is known over others keeps those paths when it comes into range,
     and the direct one joins them. The fork, like single-path `aodv`, replaced
     the entry at the first packet heard from that node.
  36. A hello follows the update rules of a reply. The fork took any number from
     it, also a lower one, and kept the paths of an older number under a newer
     one, which the loop-freedom argument (section 3.3.1) does not allow.
  37. A packet extends the path in use only, as in ns-2. Items 25 to 36 alone
     extended every path to its source, so traffic kept unused paths alive after
     their links had gone.
- **Several interfaces per node** ([#1457](https://github.com/swarm-routing/AntHocNet/issues/1457)). No published cell has them.
  38. When a route is found, a queued packet bound to another interface is
     dropped and the ones behind it still leave. The fork, like stock `aodv`,
     stopped at the first such packet and left the rest in the queue.
  - Limit, the same in stock `aodv`: a sender bound to an interface is served
     only while the path in use leaves by that interface. Otherwise it gets "no
     route to host", and no discovery starts as long as the route is valid. With
     several paths this can last longer than with one: after a break on that
     interface, a path left on another keeps the route valid.
- **Fork semantics kept as-is** (faithful port, not a rewrite): the RREP
  forwarding path does not carry/decrement the `SocketIpTtlTag` (the fork
  dropped stock's TTL bookkeeping there), node-disjoint path computation is the
  compiled-in policy (`AOMDV_NODE_DISJOINT_PATHS`; the link-disjoint variant is
  present but compiled out, as in the fork and AOMDV-UU), and the AOMDV bounds
  (`AOMDV_MAX_PATHS 3`, `AOMDV_PRIM_ALT_PATH_LENGTH_DIFF 1`) are the fork's.
- Wire format: RREQ grows a `firstHop` field (23→27 bytes), RREP grows
  `requestID` + `firstHop` (19→27 bytes) — as in the fork; AOMDV RREQ/RREP are
  therefore **not** interoperable with stock aodv's (they are different
  protocols on the same UDP port 654).

## AOMDV — fidelity sheet

Source: M. K. Marina, S. R. Das, *Ad hoc on-demand multipath distance vector
routing*, Wireless Communications and Mobile Computing 6(7), 2006,
[doi:10.1002/wcm.432](https://doi.org/10.1002/wcm.432). Section numbers are the
paper's. Where the paper is silent, the reference is the authors' line of code,
`aomdv` in ns-2.35. "Affects rows" says whether the difference changes measured
results; *unknown* means not measured.

| Paper | This arm | Affects rows | Status |
|---|---|---|---|
| Fig. 9, §3.2.1 route update: a newer number replaces all paths, the same number adds one if its hop count is below the advertised one | the same, for requests, replies and hellos (items 15 to 22 and 36) | - | as written |
| §3.2.1 the advertised hop count is the longest path's and stays fixed for a number | the same | - | as written |
| §3.1.2, Fig. 9 next hops and last hops of a node's paths all differ | the same | - | as written |
| §4.2 link-disjoint paths in the shown results; the node-disjoint version looked similar | node-disjoint (§3.3.2.1), as ns-2's default | unknown | **deviation**, one of the paper's two versions |
| §4.2 at most 3 paths, at most 1 hop longer than the shortest | the same | - | as written |
| §3.2.2 the destination answers every copy that gives a loop-free reverse path | the same (item 16) | - | as written |
| §3.2.3 a route error when the last path breaks | the same, to the recorded precursors, at most 10 per second; ns-2 broadcasts | unknown | rate and receivers: RFC 3561, as stock `aodv` |
| a lost route's sequence number goes up (RFC 3561, 6.11; ns-2 does the same) | the same (item 26). **Stock ns-3 `aodv` leaves it out**, so a part of this arm's lead over `aodv` can come from this and not from its paths. Without the step the local check below gives 91.1 % on two-ray and 78.7 % on Nakagami | yes, on Nakagami | as in RFC 3561; the comparison is uneven |
| §3.2.3 a packet on a failed link is sent over another path (salvaging) | **not implemented**: the packet is lost. In one 900 s run per channel, 143 (two-ray) and 611 (Nakagami) lost packets had another path at that moment, of some 15,600 sent, so directly at most 0.9 and 3.9 points of delivery | probably yes, against this arm | **deviation**: the paper's experiments used it; stock `aodv` has none |
| §4.1 link breaks seen by hellos and by the 802.11 layer | the same | - | as written |
| §3.2.3 "a moderate setting of timeout values" | stock ns-3 `aodv`: active route 3 s, own route 11.2 s, 2 lost hellos; ns-2: 10 s, 10 s, 3 | yes | **not given**: the values of the arm it is compared with |
| §4.1 expanding ring search switched off for both protocols | on, as in stock `aodv`: TTL 1, 3, 5, 7, then the whole network | yes | **deviation**, the same for both arms |
| §3.2.4 a path is used until it fails, then the next in the order they were made | the same | - | as written |

Differences from ns-2 where the paper says nothing, all as in stock `aodv` or
RFC 3561. The counts are from one 900 s run each, two-ray / Nakagami:

- a route error with an older number still removes the path (1 / 1 times), and a
  relay without a route reports the number 0 (28 / 108 of some 12,000);
- packets that wait for a route leave when a reply arrives, not when a request
  from that node does (144 / 50 of some 450,000 requests);
- a node that had no route entry, or only a lost one, gets an entry without a
  number at the first packet heard from it (some 150,000 / 180,000 times);
- a relay drops a request that comes from its own next hop to the destination
  (3,000 / 1,900). Without that check the local result is the same within its
  spread: 91.5 % and 83.8 %;
- a node's own number does not change when it loses a neighbour. That happens
  some 156,000 / 185,000 times, as often as in stock `aodv` (160,000 / 186,000),
  because two missed hellos end a link. ns-2 waits for more, see the timeouts.

Like AODV, the arm authenticates nothing. A node that lies can replace the paths
to another node with a false hello, raise the number of the next route search with
a route error (RFC 3561, 6.11), or raise a destination's own number with a request
(6.1). Every node in our runs is honest, so no row is affected; it matters before
the arm joins an attack scenario
([#1459](https://github.com/swarm-routing/AntHocNet/issues/1459)).

Anchor (§4.1, §4.3.1): 100 nodes, 1000 m x 1000 m, 802.11 at 2 Mb/s, 250 m,
random waypoint without pause, mean speed 1 to 10 m/s, 50 CBR connections of one
512-byte packet per second, 1000 s with 250 s warm-up, 5 runs. Headline trend
against AODV: up to 40 % fewer lost packets, about 40 % fewer route discoveries,
less than half the delay, at least 30 % less routing overhead. **This arm has not
been run against that anchor**; the gates are in
[`docs/comparison-harness.md`](../../../docs/comparison-harness.md).

## Runtime status — multi-hop routing works; performance not yet at AODV parity

**The multi-hop root cause is found and fixed (items 10–13), and the wifi
smoke has been re-run: the arm now routes multi-hop.** Scheduling it into a
measured campaign is now a quality question (the Marina & Das acceptance
below), no longer a correctness gate.

Wifi smoke after items 10–14 (ns-3.48, `anthocnet-compare`, 25 nodes / 300 m /
4 flows / 40 s / 5 m·s⁻¹, optimized profile, 3 seeds): **PDR 18.6 %**
(was 0.0 %), `hopsMean=2.10`, `hopsMax=5.7` — genuine multi-hop delivery.
Against stock `aodv` on the identical seeds: 34.3 % PDR, so the arm works but
does not yet compete — route drops are still 65.7 % (aodv: 0.3 %), delay
384.6 ms vs 83.3 ms, NRL 17.1 vs 4.3, and per-seed PDR variance is large
(σ≈14) at 3 seeds. Plausible contributors are the still-inert machinery
listed below; whether the gap closes is for a campaign to measure, not this
smoke.

History: the arm used to deliver **PDR 0.0 % with 86 % route drops**
(ns-3.48, `anthocnet-compare`, 25 nodes / 300 m / 4 flows / 40 s / 5 m·s⁻¹)
against 16 % PDR for stock `aodv`, with only one-hop discovery working. The
[#416 audit](https://github.com/swarm-routing/AntHocNet/issues/416) traced that
to three separable RREP-handling defects (items 10–12) plus a crash the first
of them was masking (item 13), and demonstrated recovery on an N-node
point-to-point chain oracle against ns-3-dev master: stock fork = 1-hop
delivers / 2-hop **livelocks the simulator** (queue-overflow → ICMP-no-route →
loopback re-entry cycle, simulated clock pinned); with items 10–13 = byte
parity with stock `aodv` (9728 B) at every chain length tested (2–6 nodes,
1–5 hops), including a bidirectional-flow variant that previously segfaulted.
The full fix-by-fix ladder and per-site audit table are in #416.

Still open:

- **No campaign has measured the arm since items 15 to 37.** A local check
  (4 seeds, AOMDV or AODV alone, ns-3.49; exploratory, not a published number):

  | cell | arm | PDR % | NRL | `delay99` s |
  |---|---|---|---|---|
  | grid-rwp-tworay | before item 15 | 70.9 | 15.6 | 3.01 |
  | | items 15 to 22 | 69.5 | 36.9 | 8.07 |
  | | items 15 to 37 | 91.4 | 16.8 | 0.22 |
  | | stock `aodv` | 88.1 | 34.2 | 0.58 |
  | grid-rwp-nakagami | before item 15 | 65.7 | 24.0 | 4.01 |
  | | items 15 to 22 | 64.1 | 37.0 | 6.54 |
  | | items 15 to 37 | 83.5 | 16.8 | 0.55 |
  | | stock `aodv` | 74.1 | 40.5 | 0.74 |

- The audited-but-unguarded `PathFind ()->` sites (verdict table in #416):
  most need an interface-down/address-removal event, which no current
  scenario scripts for aomdv, but they are one topology change away.
- Known-inert machinery, documented in #416: the RREP-ACK timer is armed but
  never scheduled (unidirectional-link blacklisting does nothing).
- A packet that the MAC gave up on is lost, not sent over another path (see the
  fidelity sheet).

- No benchmark numbers — measurement is phase 3 of the
  [v1.5.0 campaign](../../../docs/benchmarks/v1.5.0-campaign.md); acceptance is
  directional agreement with Marina & Das 2001 (fewer route discoveries, lower
  delay under mobility vs AODV), to be checked when the campaign measures it.
- No attributes, traces or hooks beyond what the vendored delta needs; the
  harness measures this arm exactly as it measures the stock baselines.
- Tests: `./test.py -s aomdv-route-update` and `-s aomdv-routing-id-cache`,
  both run by CI.
