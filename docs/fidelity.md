# Paper fidelity — AntHocNet v1.0

How this implementation maps to the canonical paper, what is reproduced, and
where it deviates — honestly. The reference is **[1]** = Di Caro, Ducatelle &
Gambardella, *AntHocNet: an Ant-Based Hybrid Routing Algorithm for Mobile Ad Hoc
Networks*, PPSN VIII, LNCS 3242, 2004, <https://doi.org/10.1007/978-3-540-30217-9_47>
(`DDG04` in [`references.bib`](references.bib); digest:
[`publications/papers/2004-ppsn-anthocnet.md`](publications/papers/2004-ppsn-anthocnet.md)).
The living compliance ledger is [issue #91](https://github.com/swarm-routing/AntHocNet/issues/91).

> **What v1.0 claims.** A faithful, simulator-agnostic implementation of the
> AntHocNet algorithm with NS-2 and NS-3 adapters, whose **mechanisms are based
> on [1]**, with the deviations listed under *Known deviations* (evaporation on
> by default, a timer instead of [1]'s per-n-packets proactive clocking, among
> others), and whose **delivery-ratio advantage over AODV reproduced** the paper
> in the configuration measured before the #169 and #88 corrections (pending a
> current run; see *Correction pending re-measurement*).
> Several **parameters do not come from [1]**: the acceptance factors 0.9 / 2,
> β = 20 and virtual-pheromone diffusion come from the later journal versions
> (ETT, IJCIA) or the 2007 thesis (review: [#1284](https://github.com/swarm-routing/AntHocNet/issues/1284)).
> The overhead comparison is checked against the thesis, because [1] reports no
> overhead metric (§4.2, Fig. 1 caption). It does **not** claim
> bit-for-bit reproduction of the paper's Qualnet numbers, nor that every
> headline metric is reproduced on every ns-3 channel model — see *Known
> deviations* below.

Beyond [1], two later sources are cited by locator below: **ETT** is the
IDSIA-27-04-2004 preprint of `DDG05` (<https://doi.org/10.1002/ett.1062>;
locators are the preprint's), and **IJCIA** is Ducatelle, Di Caro &
Gambardella, *Using ant agents to combine reactive and proactive strategies for
routing in mobile ad-hoc networks*, IJCIA 5(2), 2005, pp. 169–184
(`DDG05b`, <https://doi.org/10.1142/s1469026805001556>).

## Sources

Every work this repository relies on, with its role, is an entry of
[`references.bib`](references.bib); the table below is generated from it
(`fidelity.py bib sources`, swarm-routing/.github), so edit the bib, never the
table. **[1]** above is `DDG04`; the thesis is `ducatelle2007`.

<!-- fidelity:sources:begin -->
| Key | Citation | Link |
|---|---|---|
| antnet | Di Caro & Dorigo, *AntNet: Distributed Stigmergetic Control for Communications Networks*, Journal of Artificial Intelligence Research 9, 1998, pp. 317–365 | <https://doi.org/10.1613/jair.530> |
| aodv | Perkins & Royer, *Ad-hoc on-demand distance vector routing*, Proceedings WMCSA'99. Second IEEE Workshop on Mobile Computing Systems and Applications, 1999, pp. 90–100 | <https://doi.org/10.1109/mcsa.1999.749281> |
| aomdv | Marina & Das, *On-demand multipath distance vector routing in ad hoc networks*, Proceedings Ninth International Conference on Network Protocols. ICNP 2001, 2001, pp. 14–23 | <https://doi.org/10.1109/icnp.2001.992756> |
| DDG04 | Di Caro, Ducatelle & Gambardella, *AntHocNet: An Ant-Based Hybrid Routing Algorithm for Mobile Ad Hoc Networks*, Parallel Problem Solving from Nature - PPSN VIII, 2004, pp. 461–470 | <https://doi.org/10.1007/978-3-540-30217-9_47> |
| DDG05 | Di Caro, Ducatelle & Gambardella, *AntHocNet: an adaptive nature‐inspired algorithm for routing in mobile ad hoc networks*, European Transactions on Telecommunications 16(5), 2005, pp. 443–455 | <https://doi.org/10.1002/ett.1062> |
| DDG05b | DUCATELLE, DI CARO & GAMBARDELLA, *USING ANT AGENTS TO COMBINE REACTIVE AND PROACTIVE STRATEGIES FOR ROUTING IN MOBILE AD-HOC NETWORKS*, International Journal of Computational Intelligence and Applications 05(02), 2005, pp. 169–184 | <https://doi.org/10.1142/s1469026805001556> |
| dsdv | Perkins & Bhagwat, *Highly dynamic Destination-Sequenced Distance-Vector routing (DSDV) for mobile computers*, Proceedings of the conference on Communications architectures, protocols and applications - SIGCOMM '94, 1994, pp. 234–244 | <https://doi.org/10.1145/190314.190336> |
| ducatelle2007 | Ducatelle, *Adaptive routing in ad hoc wireless multi-hop networks*, PhD thesis, Università della Svizzera italiana, 2007 | <https://sonar.ch/global/documents/318075> |
| G02 | Gunes, Sorges & Bouazizi, *ARA-the ant-colony based routing algorithm for MANETs*, Proceedings. International Conference on Parallel Processing Workshop, 2002, pp. 79–85 | <https://doi.org/10.1109/icppw.2002.1039715> |
| gpcr | Lochert et al., *Geographic routing in city scenarios*, ACM SIGMOBILE Mobile Computing and Communications Review 9(1), 2005, pp. 69–72 | <https://doi.org/10.1145/1055959.1055970> |
| gpsr | Karp & Kung, *GPSR: greedy perimeter stateless routing for wireless networks*, Proceedings of the 6th annual international conference on Mobile computing and networking, 2000, pp. 243–254 | <https://doi.org/10.1145/345910.345953> |
| MFC24 | Mohan et al., *A Multifaceted Look at Starlink Performance*, Proceedings of the ACM Web Conference 2024, 2024, pp. 2723–2734 | <https://doi.org/10.1145/3589334.3645328> |
| ns3tools | Joppi, *swarm-routing/ns3-tools: v0.1.0*, Zenodo, 2026 | <https://doi.org/10.5281/zenodo.24136068> |
| olsr | *Optimized Link State Routing Protocol (OLSR)*, Technical report, RFC Editor, 2003 | <https://doi.org/10.17487/rfc3626> |
| PG460 | Farooq & Wedde, *BeeAdHoc: an efficient, secure and scalable routing framework for mobile adhoc networks*, Technical report, Technische Universität Dortmund, 2006 | <https://doi.org/10.17877/de290r-14312> |
| qrouting | Boyan & Littman, *Packet Routing in Dynamically Changing Networks: A Reinforcement Learning Approach*, Advances in Neural Information Processing Systems, 1993 | <https://papers.nips.cc/paper_files/paper/1993/hash/4ea06fbc83cdd0a06020c35d50e1e89a-Abstract.html> |
| R05 | Roth, *Termite: A Swarm Intelligent Routing Algorithm For Mobile Wireless Ad-Hoc Networks*, PhD thesis, Cornell University, 2005 | <https://hdl.handle.net/1813/240> |
| RH10 | Riley & Henderson, *The ns-3 Network Simulator*, Modeling and Tools for Network Simulation, 2010, pp. 15–34 | <https://doi.org/10.1007/978-3-642-12331-3_2> |
| RW03 | Roth & Wicker, *Termite: ad-hoc networking with stigmergy*, GLOBECOM '03. IEEE Global Telecommunications Conference (IEEE Cat. No.03CH37489), 2003, pp. 2937–2941 | <https://doi.org/10.1109/glocom.2003.1258772> |
| S97 | Schoonderwoerd et al., *Ant-Based Load Balancing in Telecommunications Networks*, Adaptive Behavior 5(2), 1997, pp. 169–207 | <https://doi.org/10.1177/105971239700500203> |
| TPS23 | Tanveer et al., *Making Sense of Constellations: Methodologies for Understanding Starlink's Scheduling Algorithms*, Companion of the 19th International Conference on emerging Networking EXperiments and Technologies, 2023, pp. 37–43 | <https://doi.org/10.1145/3624354.3630586> |
| W05 | Wedde et al., *BeeAdHoc: an energy efficient routing algorithm for mobile ad hoc networks inspired by bee behavior*, Proceedings of the 7th annual conference on Genetic and evolutionary computation, 2005, pp. 153–160 | <https://doi.org/10.1145/1068009.1068034> |
| ZP24 | Zhao & Pan, *LENS: A LEO Satellite Network Measurement Dataset*, Proceedings of the 15th ACM Multimedia Systems Conference, 2024, pp. 278–284 | <https://doi.org/10.1145/3625468.3652170> |
<!-- fidelity:sources:end -->

## Mechanisms (feature ↔ paper § ↔ evidence)

| Mechanism | [1] § | Implementation | Status |
|---|---|---|---|
| Reactive path setup (forward/backward ants) | 3.1 | `core/ant_router_logic` | ✅ core-tested |
| **Multipath** setup (hops+time acceptance filter; [1] states 1.5×) | 3.1 | `GenerationTracker`, `enableMultipath` (#96/#97) | ✅ default on — factors are the thesis's `a1 = 0.9` / `a2 = 2.0` since #177 |
| MAC-queue-aware per-hop cost `(Q+1)·T̂_mac` (A2) | 3.1 | `enableMacMetric` (#67/#70) | ✅ formula matches; default off (gated) |
| SINR link metric (thesis eq. 4.11: 1 above SINR_c = 17 dB, else c_const = 3; each node's own estimate of the link a backward ant came over, §4.2.2) | thesis 4.2.6 | `LinkMetric=sinr` (#181, [ADR-0024](adr/0024-per-neighbour-link-quality-port.md)) | ✅ formula and constants match; selectable — SINR is the thesis's **default** metric in its chs. 5–6; ours stays `classic` after the v2.2.0 A/B ([results](benchmarks/v2.2.0-campaign.md#results): −1.6 pp PDR on urban VANET, a small gain on clean Wi-Fi channels) |
| Pheromone deposit `τ=((T̂+h·T_hop)/2)⁻¹`, running avg γ | 3.1 | `pheromone_engine` | ✅ |
| Stochastic data routing, pheromone² | 3.2 | `betaData=20` (#179) | ⚠️ **deliberate deviation** — follows the thesis's β₃ = 20 instead of [1]'s squared rule; measured, see below |
| Proactive ants, unsquared pheromone, broadcast≤2 | 3.3 | `betaAnts=20`, `proactiveMaxBroadcasts=2` (#45/#179) | ⚠️ **deliberate deviation** on the exponent (thesis β₁=β₂=20); broadcast≤2 ✅ |
| Pheromone diffusion via hello ants | IJCIA §3.2 eq. (7); thesis §4.2.3 eq. (4.4) | `enableDiffusion` (ADR-0007) | ✅ — **not a [1] mechanism**: in [1] hellos only create neighbour entries and diffusion is future work (#1284) |
| Reactive ant floods when it has no pheromone | 3.1 | default behaviour; `enableDirectedReactive` steers instead (ADR-0016) | ✅ faithful by default — the deviation is **off** |
| Hello beacons (1 s, 2 missed → remove) | 3.3 fn.1 | `helloInterval`, `allowedHelloLoss` | ✅ |
| Link-failure detection + notification | 3.4 | detectors A/D (#19/#44/#54) | ✅ |
| Bounded local repair (≤2 broadcasts, wait 5×) | 3.4 | `repairMaxBroadcasts`, `repairWaitFactor` | ✅ |
| Notification only after a failed repair, for the destination under repair | 3.4 | `deferRepairNote` (#1465), default off | ❗ deviation: by default the note goes out with the repair ant |

Every pinned-down parameter and its match/deviation status is tabulated in the
[paper digest §3](publications/papers/2004-ppsn-anthocnet.md); the corresponding
`Config` defaults, the provenance category of each (`[1] §x` / thesis / repo
choice / **unknown**) and how to calibrate one are in
[`configuration.md`](configuration.md).

## Headline results vs AODV (paper regime: 50 nodes, 1500×300 m, 300 m radio range, RWP 20 m/s, 20 CBR flows)

The thesis's field uses a 250 m range instead (§5.1.3; `--scenario=thesis`).

| Source claim | Reproduced? | Evidence (this repo, ns-3, 5 seeds) |
|---|---|---|
| **PDR ≥ AODV**, gap grows with difficulty ([1] §4.2) | ✅ | 92.1 vs 81.4 (disk); 92.9 vs 83.4 (two-ray). #22 (mobility), taxonomy |
| **Overhead below AODV** — *not a [1] claim* ([1] has no overhead metric). Thesis §5.2.1 (RWP max-speed sweep on the §5.1.3 base scenario; ratios defined in §5.1.5): lower control overhead than AODV in control packets per delivered data packet, slightly higher in control bytes per delivered data byte | ✅ on packets (NRL counts control packets per delivered data packet) | 45 vs 61 (disk); 44 vs 75 (two-ray) |
| **Delay tail** ([1] §4.2): in the base scenario AntHocNet's *mean* delay is higher and AODV's 95th percentile "usually lower"; the tail advantage appears only in the longer, more mobile or larger scenarios. Jitter is discussed qualitatively only | 🟡 partial | **two-ray (paper PHY): mean-delay parity** with AODV (52.8 vs 52.6 ms), jitter within 11 %, after the #21 reconv hold cap (#104). **Disk model**: tail narrowed (delay99 −37 %, jitter −26 % via `ReconvHoldCap`, measured at the then-default 1 s; 200 ms since [#371](https://github.com/swarm-routing/AntHocNet/issues/371)) but still above AODV |

## Correction pending re-measurement (#169, 2026-07-25)

**Every benchmark number in this document was produced with
`reactiveMaxBroadcasts = 2`**, which — because a reactive forward ant
broadcasts at every node lacking pheromone for the destination — was a *hop
limit on route discovery*: destinations more than ~5 hops away were never
found at all. Neither primary source bounds the reactive flood by a broadcast
count: [1] §3.1 admits later copies only within a 1.5× acceptance band,
and thesis §4.2.2 forwards the first copy only. Neither states a
maximum path length (ETT §3.1 mentions a diameter-related hop limit with no
value), so `maxPathLength` is this repo's backstop, not a sourced bound. The
2-broadcast rule belongs to *proactive* ants ([1] §3.3). The default is now
unbounded.

This most likely explains the sparse/long-path results that were previously
read as protocol character — in particular the static-network inversion
(delivery 59.9 % vs AODV 98.9 % at `pause=900`, while AntHocNet *led* under
constant motion) and the decay of its advantage as the field is stretched.
Until the sweeps are re-run, treat every result below — including the headline
PDR/NRL figures — as **pending re-measurement**, and do not cite the
sparse-static weakness as a property of the algorithm.

**Confirmed, and it exposed a second defect.** The first taxonomy run after the
fix bears the diagnosis out: `sparse-static` rose 83.8 → **93.0 %**, overtaking
AODV (81.9 %), and the inversion is gone. But `large-scale` fell 75.8 → 21.7 %
and `heavy-load` 85.0 → 51.4 %, with NRL rising 99.9 → 3071. Cause
([#173](https://github.com/swarm-routing/AntHocNet/issues/173)): with
`enableMultipath` on, a reactive forward ant is admitted by the acceptance band
*instead of* `(src,seq)` duplicate suppression, so removing the broadcast budget
left the reactive flood unbounded in dense graphs. `reactiveMaxBroadcasts`
became a **per-(node, generation)** broadcast count (default 2 at the time)
rather than a per-path budget — bounding the flood without reintroducing the
#169 hop limit. Numbers measured between those two fixes carry the flood and
are not representative either. ([#177](https://github.com/swarm-routing/AntHocNet/issues/177)
later retired the count — default now `-1`, unbounded — because, measured on
this harness, the thesis's `a1 = 0.9` acceptance band bounded the flood on its
own; see [`configuration.md`](configuration.md) §4. That is this repo's
measurement, not a thesis claim: thesis §4.3.4 states only the intent
of the band, and reports high overhead with that design.)

## Where we ship [1]'s algorithm and the 2007 thesis superseded it

The thesis is this repo's **designated primary source for parameters that [1]
leaves unspecified** (#58/#70). On three mechanisms the two sources disagree
because the thesis's authors *changed the algorithm*, and in all three we ship
the [1] version. That is defensible — [1] is a real published algorithm and the
one this document's claims are written against — but it had not been stated
anywhere, so a reader checking us against the thesis would read three
deliberate choices as three defects. Recorded here (audit:
[#182](https://github.com/swarm-routing/AntHocNet/issues/182)):

1. **Multipath reactive route setup.** [1] §3.1 admits later same-generation
   ants within a 1.5× band (`enableMultipath`, `antAcceptanceFactor`). The
   thesis parameterises the same band differently (`a1 = 0.9`, plus `a2 = 2`
   for first-hop-disjoint ants) and then records dropping the design: reactive
   setup is restricted to a single route, with multiple routes obtained through
   *proactive* maintenance instead.
   [#177](https://github.com/swarm-routing/AntHocNet/issues/177) measured the
   options and adopted the thesis's **factors** (`a1 = 0.9`, `a2 = 2.0`) while
   keeping [1]'s multipath **mechanism** — so this item is now a hybrid, not a
   pure [1] choice; [#178](https://github.com/swarm-routing/AntHocNet/issues/178)
   records the citation trap.
2. **Proactive broadcast probability** (`proactiveBroadcastProb = 0.1`). Our
   exact value appears in the thesis, but in §4.3.4, *"Older versions of
   AntHocNet"*. In the shipped thesis algorithm proactive forward ants are
   "never broadcast" — on reaching a node with no routing information for the
   destination they are simply discarded.
3. **Proactive broadcast budget** (`proactiveMaxBroadcasts = 2`). Same section,
   same status: the thesis states the budget as `nb = 2` for the older
   algorithm only. With no proactive broadcasting in the current version, there
   is nothing for the budget to bound there.

So the accurate claim is "faithful to [1]", not "as close to the 2007 thesis as
possible". Provenance for each parameter is in
[`configuration.md`](configuration.md) §3.1, where these rows are marked
`thesis §4.3.4 (superseded version)` rather than a bare `thesis`.

### The exception: the β exponents now follow the thesis (#179)

The three items above are places where the two sources disagree and **we keep
[1]**. The routing exponents are the one place we deliberately went the other
way, so the "faithful to [1]" claim needs this carve-out.

The sources disagree on a *ratio*, not just a value:

| | data exponent | ant exponent | relationship |
|---|---|---|---|
| **[1] PPSN 2004** | pheromone **squared**, exponent 2 (§3.2, "to be more greedy with respect to the better paths") | **unsquared**, exponent 1 (§3.3, "not squared, so that they sample the paths more evenly") | asymmetric, 2 : 1 — ants explore wider than data |
| **ETT preprint** | β₂ = **2** | β₁ = **1** | the same 2 : 1, written as numbers |
| **2007 thesis** | β₃ = **20** (eq 4.6, "we normally keep β₃ on 20") | β₁ = **20** (eq 4.1), β₂ = **20** (eq 4.5) | symmetric, 1 : 1 |

"Squared" and "unsquared" *are* values — exponents 2 and 1, which the ETT
preprint writes out as β₂ = 2 and β₁ = 1. So β = 20 **replaces values the
earlier sources state**; it does not fill a gap. That differs from `hopTimeSec`
(#88), where [1] defines the constant but states no number.

What we give up by adopting 20/20 is [1]'s *reason* for the asymmetry: ants no
longer sample more evenly than data, because they use the identical exponent.
The thesis does not lose exploration, it relocates it — proactive ants there
route on `max(regular, virtual)` pheromone (eq 4.5), so exploration comes from
the virtual pheromone rather than from a flatter distribution. They are "never
broadcast" (§4.2.3; §4.3.4): the 0.1 broadcast probability
belongs to the older version (item 2 above).

Unlike the three items above, this one is **measured, not just sourced**. A
20-seed × 900 s paired A/B across all six discrete scenarios
([#179](https://github.com/swarm-routing/AntHocNet/issues/179)) moved five of six
to `PAIRED-IMPROVED` with none regressing: PDR +0.50 to +3.23 pp and routing
load −9.7 % to −16.7 % where significant, with the baselines byte-identical
across arms. It also narrowed the [#21](https://github.com/swarm-routing/AntHocNet/issues/21)
delay-tail deficit against AODV on five of six scenarios (`heavy-load`
+125.4 % → +82.4 %) without closing it. The one adverse signal is `dense-small`'s
tail at +9.55 ms, where the bootstrap CI and the Wilcoxon test disagree.

`betaAnts` conflates the thesis's β₁ and β₂. They coincide at 20, so nothing is
lost today — but the thesis sweeps β₂ separately in chapter 5, so the field must
be split before anyone deviates per ant type.

## Known deviations (honest list)

1. **Delay tail on the ns-3 disk model (#21).** On the contention-dominated
   range/disk propagation model AntHocNet's delay99/jitter run above AODV even
   after the multipath (#96), backward-ant flush (#101) and reconv hold-cap
   (#104) work. On **two-ray** — the paper's actual PHY — the gap closes to
   parity on mean delay. The residual is a **channel-model artefact**
   (CONTEXT.md §8), not an algorithmic gap. Mitigated by `ReconvHoldCap`
   (measured at the then-default `1.0 s`; the shipped default is `200 ms`
   since the [#371](https://github.com/swarm-routing/AntHocNet/issues/371)
   flip for the v1.5.0 re-baseline). **Note (2026-07-25):** the `T_hop` co-lever named in item 2 has
   now been corrected to the thesis value; the benchmark impact on this tail is
   pending a re-run (#88).
2. **`T_hop` — resolved from the primary source (#88, 2026-07-25).** [1] defines
   the constant but states no number. [IJCIA](https://doi.org/10.1142/s1469026805001556)
   eq. (5) states 0.003 s in [1]'s deposit formula itself, "for the
   2 Mbps experiments". The **2007 Ducatelle thesis** keeps 0.003 s in its
   delay+hops link metric (eq. 4.10); its repair timer uses a different
   t_hop = 50 ms (eq. 4.7), which is the likely origin of the repo's
   earlier value. The repo's provisional **50 ms was 16.7× too large** for the
   deposit and is now corrected to **3 ms**. Because `T_hop` weights hop count
   against measured delay in every pheromone deposit, this changes all routing
   goodness values — **every benchmark number in this document predates the fix
   and must be re-measured** before being cited as current. A prior sweep
   suggested a few-ms value cuts delay/jitter ~12 %, so the #21 delay tail may
   improve.
3. **Evaporation** (`enableEvaporation`, default on; ADR-0012) — a time-decay
   safety net **not present in [1]** (whose reinforcement is a pure running
   average). Config-gated so the paper-faithful ablation is available.
4. **Proactive ant clocking** — [1] emits one proactive ant per *n* data
   packets; the repo clocks it on a **timer** (`proactiveInterval`). #26 item 04.
   Note the *mechanism* is not a deviation against the **thesis**, which uses a
   plain periodic timer as we do; what differs there is only the interval: the
   thesis's default period is **1 s** (best results at 1–2 s), and the repo's
   10 s appears in no source.
   **The #248 sweep measured it** (7 points, paper field, 900 s, paired seeds):
   the thesis's §5.3.3 "2 s almost always best" *inverts* on our field — the
   curve is strictly monotone toward less proactive, with
   `EnableProactive=false` the measured MANET optimum (97.2 PDR / 31.73 NRL vs
   94.9/40.51 at the 10 s default; 2 s costs −15.8 pp PDR and ×5.3 NRL). The
   10 s default is retained cross-regime — the satellite track (#192) is the
   configuration that needs proactive sampling; MANET benchmark guidance is
   proactive off.
4b. **The thesis's proactive emission gate is implemented per-link and
   shipped OFF** (`proactiveVirtualMargin`, default `0`; the thesis states
   `0.10` best-vs-best). Two deviations *by measurement*, not by omission:
   the **value** and the **shape**. At the thesis value the literal scalar
   gate suppressed essentially all proactive maintenance (pass rate 0–3.8 %;
   PR #188 measured the damage as **NRL +36-68 %**, **PDR −5 to −6.4 pp**) —
   originally because two table-hygiene defects depressed virtual pheromone
   (#262 aging clock, #279 advert magnitude, both since fixed), but the
   post-fix uniformity probe (`exp_uniformity_probe`, PR #278) showed the
   scalar form is *structurally* broken regardless: best-vs-best compares
   estimators of different paths, and its ratio has a hard ceiling
   τ(h−1)/τ(h) ≈ h/(h−1) (measured byte-exact), so any fixed margin silently
   disables the gate beyond 1 + 1/m hops. **ADR-0018** re-derives the
   comparison per-link — v vs r on the *same* neighbour, an unsampled-link
   hint passing trivially — which cancels the systematic and makes the margin
   hop-independent (probe: per-link ratio centred 0.97–1.06). The mechanism
   is the thesis's; the shape is a measured correction; the default stays 0
   pending the satellite-regime A/B on **#180**.
   `core/tests/exp_gate_cascade.cpp` reproduces the historical failure.
5. **Multipath link-failure suppression** — with multipath on, a link break that
   leaves a usable alternate next-hop is absorbed rather than always notified
   (paper §3.4 always notifies). Benchmark-justified (#96): notification floods
   cost PDR on the ns-3 channel.
6. **Directed reactive discovery** (`enableDirectedReactive`, default **off**;
   ADR-0016) — a mechanism in **neither source**: a reactive forward ant may be
   unicast along the diffused virtual gradient instead of broadcast. Listed here
   for completeness rather than as an active deviation — with the default off the
   shipped protocol matches [1] §3.1 exactly, and the gate exists to make the
   *deviation* runnable (the inverse of item 3, where the gate makes the
   *fidelity* runnable). #244 measures it; #245 tracks the open hazard that a
   stale gradient can strand the single steered ant where a flood would not have
   been.
7. **Cross-simulator parity was never guaranteed** — while the NS-2 adapter
   shipped (through v1.9.0), NS-2 and NS-3 had different MAC/PHY and the NS-2
   adapter had no pending-queue hold cap. Cross-sim comparison was behaviour
   re-validation, not a bit-for-bit port. Every number on `main` is ns-3.
8. **Hello advert selection is best-first, not random** (#186). The thesis caps
   a hello at k destinations — k = 10, which we match (`maxHelloAdverts`) — and
   *"if more than k destinations are available, k of them are picked out
   randomly"*. We fill the slots deterministically instead: destinations with
   an active data session first, then the rest by best regular pheromone
   (#26 item 6.5, where "never a coin flip" was a deliberate choice but went
   unrecorded here). The behavioural difference only appears when a node knows
   more than k usable destinations: random selection spreads advertisement over
   the whole known set across successive hellos, while best-first keeps
   re-advertising the same top k and may never mention the rest, so less-used
   destinations may get no virtual pheromone at all. **Unmeasured.** Changing it would go through `IRng`
   (golden rule 3) and needs an A/B; the knob that makes the thesis's own k
   sweep runnable is now exposed (ns-3 `MaxHelloAdverts`).
9. **The thesis's hop-count moving average is implemented but shipped OFF**
   (`hopCountAlpha`, default `0`; the thesis states α = 0.7, eq. 4.2; #185).
   Before #185 it did not exist: each backward ant's instantaneous hop count
   went straight into the metric, so the hop term reacted fully to every ant
   while the thesis smooths it. The default stays `0` — byte-identical to the
   pre-#185 protocol. **Measured and left off (2026-09-24):** the A/B the issue
   required (10 paired seeds, paper field, disk and two-ray, AODV
   byte-identical across arms) reads **PAIRED-NOISE on both channels**. dPDR
   was +0.41 [−0.52, +1.34] pp on disk and +0.50 [−0.25, +1.25] on two-ray;
   delay99 and NRL were also flat; 7/10 and 8/10 seeds were byte-identical
   between arms. The smoothing touches only the `h·T_hop` term, which at
   `T_hop = 3 ms` is small next to the measured path time, so it rarely
   changes a routing decision here. Runs and the full readout are on
   [#185](https://github.com/swarm-routing/AntHocNet/issues/185#issuecomment-5823817986).
   Unrelated to `Config::alpha`, which is an evaporation
   factor the thesis does not have; the naming collision is now called out on
   both fields.
10. **`pow`/`exp` come from swarm-core's deterministic math, not the libm**
   (`DeterministicMath`, default on; RCAPA AHN-001,
   [#1294](https://github.com/swarm-routing/AntHocNet/issues/1294)). No paper
   specifies the rounding of the evaporation factor, the Eq.1 weight `ph^β`,
   the quiet-mode back-off, the churn EWMA or the Eq.2 inverse; the repo
   computes them with `swarm::core::det::pow` / `det::exp` so a native and a
   WebAssembly build of one seed take the same decisions. The math is the
   paper's; only the last-bit rounding differs from glibc. The default moved
   after a paired A/B in every family (generation `detmath-ab-28a7bd4`, 8
   families × 20 seeds) read noise, the one difference a 2-transmission change
   at static-mesh seed 17
   ([decision](https://github.com/swarm-routing/AntHocNet/issues/1294#issuecomment-7267172401)).
11. **A node that is switched off and on again**
   ([#974](https://github.com/swarm-routing/AntHocNet/issues/974)). [1] covers a
   neighbour that appears (its first hello adds it) and one that is lost (a
   failed unicast or two missed hellos, §3.3 and §3.4). The digests in
   `docs/publications/` have nothing on a node's own shutdown or restart, so
   this is a `repo choice`: a node that shuts down sends no message, its
   neighbours treat it as a lost link, and it comes back with empty tables. Its
   sequence counter goes on, because the other nodes still hold its old (source,
   sequence) pairs and would drop its new ants as duplicates if it began again
   at 0. Only a scenario that schedules the lifecycle meets this.

## Verification status

- **Algorithm mechanisms**: ✅ covered by `core/tests` (unit + randomized
  property/invariant sweeps), ns-3 e2e delivery smokes in CI (and NS-2 through
  v1.9.0), and the native-vs-WASM decision-trace parity gate.
- **Parameters vs [1] (2004 paper)**: ✅ checked — see the digest table. Several
  shipped parameters come from later sources rather than [1] (acceptance
  factors, β, diffusion); the 2026-11 review of every row against the held
  papers is [#1284](https://github.com/swarm-routing/AntHocNet/issues/1284).
- **Parameters vs 2007 thesis**: 🟡 partial — thesis obtained 2026-07-25.
  `T_hop` ✅ adopted (3 ms). Jitter estimator ✅ *defined* in the thesis
  (eq. 5.1, `Σ|(tᵢ−tᵢ₋₁)−(tᵢ₋₁−tᵢ₋₂)|`) but **not yet reconciled** with our
  FlowMonitor `jitterSum` metric (#89). Full field table ✅ read from §5.1.3 and
  adopted into `--scenario=thesis` (#58) — five constants corrected
  (2400×800 m, 10 m/s, 2048 bps, 250 m range, 20 repetitions); the thesis's
  two-ray propagation still has to be asked for with `--propagation=tworay`.
- **Numbers on the paper's own 900 s / large-scale field**: ⏳ `--scenario=thesis`
  preset exists; the multi-hour run is future work.

v1.0 is the milestone where the mechanisms are based on [1] (with the
deviations listed above), the delivery claim reproduced and the overhead comparison holds on control packets; the thesis parameter
cross-check and the full disk-model delay-tail closure are the roadmap beyond it
(#91).
