# Roadmap

The plan in one page: which release each piece of work serves, and what each
release must show to ship. The live plan is this page plus the `release:`
labels below; issue state is always truer than a checked-in diagram. The
org-wide view (the release train across repositories) is the
[org ROADMAP](https://github.com/swarm-routing/.github/blob/main/ROADMAP.md).

The ladder was adopted by the maintainer on 2026-11-11 ("adopt the release
ladder and replace the phase-targets rule"). It follows
[AntHocNet's roadmap](https://github.com/swarm-routing/AntHocNet/blob/main/docs/roadmap.md):
themed minor releases `vX.Y.0`, an exit-criteria table per release, a "what
blocks what" graph, an infrastructure track that rides along, and deliberate
non-goals.

## How this plan is tracked

Each issue a release gates carries a **`release:` label**, so every column of
this plan is a live query rather than a diagram that drifts:

| Release | Board |
|---|---|
| v0.1.0 | [`release:v0.1.0`](https://github.com/swarm-routing/ns3-swarm-core/issues?q=is%3Aopen+label%3A%22release%3Av0.1.0%22) |
| v0.2.0 | [`release:v0.2.0`](https://github.com/swarm-routing/ns3-swarm-core/issues?q=is%3Aopen+label%3A%22release%3Av0.2.0%22) |
| v0.3.0 | [`release:v0.3.0`](https://github.com/swarm-routing/ns3-swarm-core/issues?q=is%3Aopen+label%3A%22release%3Av0.3.0%22) |
| v0.4.0 | [`release:v0.4.0`](https://github.com/swarm-routing/ns3-swarm-core/issues?q=is%3Aopen+label%3A%22release%3Av0.4.0%22) |
| v1.0.0 | [`release:v1.0.0`](https://github.com/swarm-routing/ns3-swarm-core/issues?q=is%3Aopen+label%3A%22release%3Av1.0.0%22) |
| v2.0.0 | [`release:v2.0.0`](https://github.com/swarm-routing/swarm-adapter-ns3/issues?q=is%3Aopen+label%3A%22release%3Av2.0.0%22) |
| v2.1.0 | [`release:v2.1.0`](https://github.com/swarm-routing/swarm-adapter-ns3/issues?q=is%3Aopen+label%3A%22release%3Av2.1.0%22) |
| v2.2.0 | [`release:v2.2.0`](https://github.com/swarm-routing/swarm-adapter-ns3/issues?q=is%3Aopen+label%3A%22release%3Av2.2.0%22) |
| v3.0.0 (planned) | epic swarm-routing/swarm-core#62 (moved from [#82](https://github.com/swarm-routing/swarm-adapter-ns3/issues/82)) and its sub-issues (no `release:v3.0.0` label in the org taxonomy yet) |
| all epics | [`epic`](https://github.com/swarm-routing/ns3-swarm-core/issues?q=is%3Aopen+label%3Aepic) |

The labels are applied right after the `release:` labels land in the org
taxonomy, so a board can be empty or incomplete until then: read this page's
exit-criteria table for the gates in the meantime. The `release:v0.1.0` and
`release:v0.2.0` boards are empty: both have shipped and no open issue carries
their labels.

Only issues the ladder actually gates are labelled, one release label per
issue. Everything else is unscheduled work that lands whenever it lands.
Majors are reserved for breaking changes; 1.0.0 is the stability promise.

## Release ladder

```mermaid
flowchart LR
    V01["<b>v0.1.0</b><br/>the shared<br/>module<br/>shipped 2026-11-11"]
    V02["<b>v0.2.0</b><br/>adapter<br/>complete<br/>shipped 2026-11-13"]
    V03["<b>v0.3.0</b><br/>metrics and<br/>testbench<br/>shipped 2026-11-14"]
    V04["<b>v0.4.0</b><br/>AntHocNet port<br/>primitives, C++23<br/>shipped 2026-11-15"]
    V10["<b>v1.0.0</b><br/>API frozen<br/>shipped 2026-11-16"]
    V20["<b>v2.0.0</b><br/>on swarm-core's<br/>release, core/ out<br/>shipped 2026-11-24"]
    V21["<b>v2.1.0</b><br/>the vcpkg<br/>port"]
    V22["<b>v2.2.0</b><br/>ns-3 providers<br/>for the new ports"]
    V30["<b>v3.0.0</b> (planned)<br/>the host<br/>contract"]

    V01 --> V02 --> V03 --> V04 --> V10 --> V20 --> V21 --> V22 --> V30

    style V01 fill:#e2f0ed,stroke:#0f7f70,stroke-width:2px
    style V02 fill:#e2f0ed,stroke:#0f7f70,stroke-width:2px
    style V03 fill:#e2f0ed,stroke:#0f7f70,stroke-width:2px
    style V04 fill:#e2f0ed,stroke:#0f7f70,stroke-width:2px
    style V10 fill:#e2f0ed,stroke:#0f7f70,stroke-width:2px
    style V20 fill:#e2f0ed,stroke:#0f7f70,stroke-width:2px
    style V21 fill:#fdf0dc,stroke:#b7791f,stroke-width:2px
    style V22 fill:#fdf0dc,stroke:#b7791f,stroke-width:2px
    style V30 fill:#fdf0dc,stroke:#b7791f,stroke-width:2px
```

Teal releases have shipped; amber releases are planned and not yet shipped.
**v0.1.0 shipped on 2026-11-11**
([release](https://github.com/swarm-routing/ns3-swarm-core/releases/tag/v0.1.0),
Zenodo version DOI
[10.5281/zenodo.24138629](https://doi.org/10.5281/zenodo.24138629)).
**v0.2.0 shipped on 2026-11-13**
([release](https://github.com/swarm-routing/ns3-swarm-core/releases/tag/v0.2.0),
Zenodo version DOI
[10.5281/zenodo.24184704](https://doi.org/10.5281/zenodo.24184704)).
**v0.3.0 shipped on 2026-11-14**
([release](https://github.com/swarm-routing/ns3-swarm-core/releases/tag/v0.3.0),
Zenodo version DOI
[10.5281/zenodo.24221311](https://doi.org/10.5281/zenodo.24221311)).
**v0.4.0 shipped on 2026-11-15**
([release](https://github.com/swarm-routing/ns3-swarm-core/releases/tag/v0.4.0),
Zenodo version DOI
[10.5281/zenodo.24238876](https://doi.org/10.5281/zenodo.24238876)).
**v1.0.0 shipped on 2026-11-16**, the API frozen
([release](https://github.com/swarm-routing/ns3-swarm-core/releases/tag/v1.0.0),
Zenodo version DOI
[10.5281/zenodo.24268942](https://doi.org/10.5281/zenodo.24268942)).
**v2.0.0 shipped on 2026-11-24**, the module on swarm-core's own release
([release](https://github.com/swarm-routing/swarm-adapter-ns3/releases/tag/v2.0.0),
Zenodo version DOI
[10.5281/zenodo.24486580](https://doi.org/10.5281/zenodo.24486580)).

## What blocks what

Solid arrows are hard dependencies; dashed are "informs / is consumed by".
Cross-repository issues are written `swarm-routing/<repo>#N`.

```mermaid
flowchart TB
    subgraph SC["ns3-swarm-core"]
        MET["#2 #3 #4 metric seams<br/>#15 testbench"]
        I14["#14 AntHocNet consumes<br/>swarm-core"]
    end

    ARA["ARA v0.2.0"]
    BEE["BeeAdHoc v0.2.0"]
    TER["Termite v0.2.0"]
    HOP["HOPNET v0.2.0"]
    AHN["AntHocNet v2.7.0"]

    V01["swarm-core v0.1.0<br/>shipped"] --> V02["swarm-core v0.2.0<br/>shipped"]
    V02 --> V03["swarm-core v0.3.0"]
    MET --> V03
    V03 --> V10["swarm-core v1.0.0"]
    ARA & BEE -.->|"releases on it, no API change;<br/>gates passed or a written verdict"| V10
    I14 -.->|"decided before 1.0"| V10
    V02 -.->|"additive, byte-identical;<br/>consumer check at the tag<br/>not recorded (see below)"| ARA & BEE
    V02 -.->|"held packets and the previous hop (#40):<br/>Termite discovery"| TER
    V01 -.-> TER & HOP
    V01 -.-> AHN

    style V01 fill:#e2f0ed,stroke:#0f7f70,stroke-width:2px
    style V02 fill:#e2f0ed,stroke:#0f7f70,stroke-width:2px
    style V10 fill:#e8e6f8,stroke:#5b4fc4,stroke-width:2px
```

Teal boxes have shipped: v0.1.0 and v0.2.0 (whose four issues, #40, #33, #43
and #46, are closed).

The sequencing rule worth memorising: every protocol links `main`, so a
swarm-core release is only as good as its consumers' CI. v0.2.0 (tag
`v0.2.0` at `2fb52d2`, 2026-11-13) was additive; no consumer run was recorded
at `2fb52d2` itself. The nearest record: ARA's and BeeAdHoc's `ns-3` workflow
on their `main`, which builds swarm-core `main`, passed at 07:40 and 07:02 UTC
that day
([ARA run 43387381816](https://github.com/swarm-routing/ARA/actions/runs/43387381816),
[BeeAdHoc run 43382837899](https://github.com/swarm-routing/BeeAdHoc/actions/runs/43382837899)),
on swarm-core `71ab416`, whose changes since the tag (#104, #105, #106, #109)
touch build files, workflows, docs and one test (the consumer project
`core/test/consumer/`), no library source under `core/` or `model/`.
1.0.0 needs two gated protocol releases built on it unchanged.

### The release train

swarm-core sits in the org's release train (waves A to E), adopted by the
maintainer on 2026-11-11. The org ROADMAP is being updated to carry it (it
replaces the phase-targets table); until that lands, this section is the
record of swarm-core's part:

- **A (now):** ns3-swarm-core v0.1.0 (shipped 2026-11-11), ns3-tools v0.1.0
  (shipped 2026-11-11), AntHocNet v2.7.0.
- **B:** ns3-swarm-core v0.2.0 (shipped 2026-11-13) with ns3-tools v0.2.0,
  then ARA v0.2.0 and BeeAdHoc v0.2.0 (the first gated protocol releases).
- **C, D:** Termite v0.2.0, then HOPNET v0.2.0, on swarm-core v0.2.0.
- **E:** 1.0.0s, swarm-core first (two gated protocols on it unchanged), then
  ns3-tools, then each protocol after its v0.3.0 review. This needs a
  `reusable-release.yml` `increment` input (MAJOR), a new ticket in
  swarm-routing/.github.

## What each release must show to ship

| Release | Exit criteria |
|---|---|
| **v0.1.0** "the shared module" (shipped 2026-11-11) | The module released through the org `reusable-release.yml`: `make dist` builds and checks the module tarball ([#38](https://github.com/swarm-routing/ns3-swarm-core/issues/38)). Epic [#6](https://github.com/swarm-routing/ns3-swarm-core/issues/6)'s third criterion is met (ARA and BeeAdHoc `ns3/` green against `main`, swarm-routing/ARA#40, swarm-routing/BeeAdHoc#48). |
| **v0.2.0** "adapter complete" (shipped 2026-11-13) | `SwarmRoutingBase` carries what the first gated protocols need: hold a packet with its protocol header and send one back to the previous hop ([#40](https://github.com/swarm-routing/ns3-swarm-core/issues/40), P1; ARA backtracking, Termite discovery); an optional entry lifetime on `DedupHistory` ([#33](https://github.com/swarm-routing/ns3-swarm-core/issues/33)); node shutdown, crash and restart with a helper that scripts failures identically for every arm ([#43](https://github.com/swarm-routing/ns3-swarm-core/issues/43)); the deferred queue and wire path without O(n²) rebuilds or per-packet allocation ([#46](https://github.com/swarm-routing/ns3-swarm-core/issues/46)). **Exit:** every change is additive, default output is byte-identical (same seed, same bytes), and every consumer (ARA, BeeAdHoc, the toy protocol in `test/`) is green. Released as tag `v0.2.0` (`2fb52d2`, 2026-11-13); the consumer check at that commit was not recorded, the nearest green consumer runs are named under "What blocks what". |
| **v0.3.0** "metrics and testbench" (shipped 2026-11-14) | The metric seams and the testbench: energy-aware `ILinkMetric` ([#2](https://github.com/swarm-routing/ns3-swarm-core/issues/2)), fuzzy composite `ILinkMetric` ([#3](https://github.com/swarm-routing/ns3-swarm-core/issues/3)), ISL neighbour discovery without hello ([#4](https://github.com/swarm-routing/ns3-swarm-core/issues/4)), and a shared discrete-event testbench for protocol cores ([#15](https://github.com/swarm-routing/ns3-swarm-core/issues/15)). |
| **v0.4.0** "AntHocNet port primitives, C++23" (shipped 2026-11-15) | What AntHocNet's port onto swarm-core ([#14](https://github.com/swarm-routing/ns3-swarm-core/issues/14), swarm-routing/AntHocNet#1019) needs from the shared code, and `core/` at the C++ standard of the ns-3 release swarm-core supports: pheromone evaporation with entry ages and a floor ([#124](https://github.com/swarm-routing/ns3-swarm-core/issues/124)), visited-path back-times and iteration ([#125](https://github.com/swarm-routing/ns3-swarm-core/issues/125)), hold classes in the deferred queue ([#126](https://github.com/swarm-routing/ns3-swarm-core/issues/126)), a peer map for multi-interface next hops ([#127](https://github.com/swarm-routing/ns3-swarm-core/issues/127)), one `OnTxFailure` hook per Wi-Fi retry-limit drop ([#128](https://github.com/swarm-routing/ns3-swarm-core/issues/128)), `core/` at C++23 ([#141](https://github.com/swarm-routing/ns3-swarm-core/issues/141)), and `core/` installed as a CMake package (#137, part of [#133](https://github.com/swarm-routing/ns3-swarm-core/issues/133)). **Exit:** every change is additive (`kSwarmCoreApiVersion` stays 2), default output is byte-identical against v0.3.0 (`swarm-core-seed`, the ARA and BeeAdHoc examples), each new primitive matches AntHocNet's behaviour bit for bit in its test, and the four protocol repositories' core tests pass against it; their `swarm-core.lock` moves to it after the release, which meets #124 and #125's last box. Requested by the maintainer on 2026-11-15. |
| **v1.0.0** "API frozen" (shipped 2026-11-16) | `kSwarmCoreApiVersion` frozen with a written deprecation policy (#83; drafted in [`api-policy.md`](api-policy.md)); ARA and BeeAdHoc each release a version built on swarm-core with no API change; each has passed its comparator gates or published a written verdict ([#122](https://github.com/swarm-routing/ns3-swarm-core/issues/122), maintainer decision 2026-11-14); AntHocNet's `core/` and ns-3 adapter running on it ([#14](https://github.com/swarm-routing/ns3-swarm-core/issues/14): every protocol builds on swarm-core, maintainer decision 2026-11-12). The host contract for other simulators and real computers is **v3.0.0** ([#82](https://github.com/swarm-routing/ns3-swarm-core/issues/82); swarm-routing/.github#253; planned as v2.0.0 until v2.0.0 shipped as the swarm-core migration, moved by maintainer decision 2026-11-24, swarm-routing/swarm-core#11). Every piece has two or more protocol users, or is experimental, outside the 1.0 promise, its second user decided after 1.0.0 (`FuzzyMetric`, `IslLinkMonitor`: [`api-policy.md`](api-policy.md) "Experimental", [#160](https://github.com/swarm-routing/ns3-swarm-core/issues/160), maintainer decision 2026-11-15); no v0.5.0: 1.0.0 is cut once the last additions AntHocNet's port needs are in ([#168](https://github.com/swarm-routing/ns3-swarm-core/pull/168)) and BeeAdHoc v0.2.0 is released; AntHocNet's S10b–d then finish on 1.0.0, which meets its criterion by building against the frozen version (maintainer decision 2026-11-15). The API is recorded in [`api-surface.txt`](api-surface.txt) and guarded by the required `api-surface` check. State when the freeze merged (2026-11-16): ARA v0.2.0 released 2026-11-13 and BeeAdHoc v0.2.0 released 2026-11-16, both on swarm-core with no API change, each with its gates passed or a written verdict (swarm-routing/BeeAdHoc#41, swarm-routing/BeeAdHoc#47); [#168](https://github.com/swarm-routing/ns3-swarm-core/pull/168) merged 2026-11-15; AntHocNet's S10b–d land after the release (swarm-routing/AntHocNet#1019), and ARA and BeeAdHoc each cut a v0.2.1 patch built on v1.0.0 (maintainer decision 2026-11-16). |
| **v2.0.0** "on swarm-core's release" (shipped 2026-11-24, on the maintainer's word, decision 3 of 2026-11-22, epic [#228](https://github.com/swarm-routing/swarm-adapter-ns3/issues/228)) | The ns-3 module builds on the swarm-routing/swarm-core release `swarm-core.lock` names, `swarm::core` a `PUBLIC` dependency, and `core/` removed here ([#231](https://github.com/swarm-routing/swarm-adapter-ns3/issues/231); swarm-core's first release, swarm-routing/swarm-core#3). **Exit:** `ns3-build-contrib --strict-warnings --test swarm-core=...` green on debug and sanitized with `core/` from swarm-core's release; the determinism gate unchanged (`swarm-core-seed` byte-identical to v1.0.0's); ARA, BeeAdHoc, Termite, HOPNET and AntHocNet ns-3 builds green against it (their canary runs linked), each having dropped its `contrib/swarm-core/core` path; `kSwarmCoreApiVersion` decided at the release ([`api-policy.md`](api-policy.md)). The module name stays `swarm-core` (golden rule 4). **Met:** [#231](https://github.com/swarm-routing/swarm-adapter-ns3/issues/231) closed 2026-11-24 with the evidence (#258, #260; ARA, BeeAdHoc, Termite and HOPNET's canary runs linked there; AntHocNet has no canary leg by design, swarm-routing/.github#411: it was built and tested locally in `ns3-dev:3.48` against `main` and v1.0.0, and the `consumers` job, #262, covers it); `kSwarmCoreApiVersion` stays 2, as no name or signature changed (maintainer decision 2026-11-23). |
| **v2.1.0** "the vcpkg port" (maintainer decision 2026-11-25, swarm-routing/.github#881) | The module builds on the installed `swarm-core` CMake package (`-DSWARM_CORE_FROM_PACKAGE=ON`, off by default; [#283](https://github.com/swarm-routing/swarm-adapter-ns3/pull/283), issue [#282](https://github.com/swarm-routing/swarm-adapter-ns3/issues/282)), so swarm-routing/vcpkg-registry's `swarm-adapter-ns3` port can build it on the `ns3` and `swarm-core` ports, and `release.yml` sets `vcpkg-ports: swarm-adapter-ns3`. **Exit:** the default build unchanged (CI green on debug and sanitized, the determinism gate as v2.0.0's); `kSwarmCoreApiVersion` stays 2 (no API change); after the release, the port bump PR it opens in swarm-routing/vcpkg-registry installs the port on x64-linux and its consumer links `ns3::swarm-core`. |
| **v2.1.1** "a crash takes the radio down" (patch; maintainer decision 2026-11-25) | `fix(helper)`: a crash switches the node's wi-fi radio off, so stock arms see the same failure as the protocol ([#292](https://github.com/swarm-routing/swarm-adapter-ns3/pull/292); closes [#288](https://github.com/swarm-routing/swarm-adapter-ns3/issues/288)). **Exit:** #292 merged, `ci` and `api-surface` green on `main`; no API change (`kSwarmCoreApiVersion` stays 2, `api-surface.txt` unchanged), `swarm-core.lock` stays v2.0.0. |
| **v2.2.0** "ns-3 providers for swarm-core's new ports" (minor; maintainer decision 2026-11-26) | `feat(adapter)`: `SwarmEnergyProvider` (`IEnergyProvider` over `IEnergy`) and the experimental `MobilityLocationProvider` with `SwarmRoutingBase::Location()` ([#293](https://github.com/swarm-routing/swarm-adapter-ns3/pull/293), part of [#232](https://github.com/swarm-routing/swarm-adapter-ns3/issues/232)); unblocks swarm-routing/BeeAdHoc#277. A **minor, not the major** Commitizen computes from [#310](https://github.com/swarm-routing/swarm-adapter-ns3/pull/310)'s `!` (`refactor(api)!: mark the location provider experimental`): the items #310 marks came in #293, after v2.1.1, so no released version contained them and marking them breaks no consumer ([`api-policy.md`](api-policy.md) "Experimental"); `release.yml` is dispatched with `increment: MINOR`. **Exit:** #293 and #310 merged, `ci` and `api-surface` green on `main`; `kSwarmCoreApiVersion` stays 2; no open `release:v2.2.0` issue. |
| **v2.2.1** "on swarm-core v2.1.1" (patch; maintainer decision 2026-11-29) | `chore(core)`: `swarm-core.lock` names swarm-core v2.1.1 ([#325](https://github.com/swarm-routing/swarm-adapter-ns3/pull/325)), plus the chore and docs commits since v2.2.0 (the ns-3 app store icon, org template refreshes); no `feat` or `fix`, so the release notes are written by hand on the bump PR ([#326](https://github.com/swarm-routing/swarm-adapter-ns3/issues/326)). **Exit:** the lock names v2.1.1 and `release_lock.py verify` passes (`core` check), `ci` green on `main`; no API change (`kSwarmCoreApiVersion` stays 2, `api-surface.txt` unchanged). |
| **v2.2.2** "on swarm-core v2.2.0" (patch; maintainer decision 2026-11-29) | `chore(core)`: `swarm-core.lock` names swarm-core v2.2.0 ([#330](https://github.com/swarm-routing/swarm-adapter-ns3/pull/330)), which adds a deterministic pow/exp (`swarm-det-math.h`, re-exported as `ns3/swarm-det-math.h`); the protocols with ns-3 modules (ARA, BeeAdHoc, HOPNET, Termite) move to swarm-core v2.2.0 only once this release ships it (swarm-routing/.github#691), and adopt the pow/exp later behind default-off switches. No `feat` or `fix`, so the release notes are written by hand on the bump PR ([#331](https://github.com/swarm-routing/swarm-adapter-ns3/issues/331)). **Exit:** the lock names swarm-core v2.2.0 and `release_lock.py verify` passes (`core` check), `ci` green on `main`; no API change (`kSwarmCoreApiVersion` stays 2; `api-surface.txt` as recorded: the new header is in `swarm::core`, which the record leaves to swarm-core's own). |
| **v3.0.0** "the host contract" (**planned**; maintainer decision 2026-11-24, swarm-routing/swarm-core#11) | One contract every protocol core is driven through on any host, ns-3 or not: a node-driver contract ([#71](https://github.com/swarm-routing/swarm-adapter-ns3/issues/71)), `NodeAddress` as an opaque node id ([#72](https://github.com/swarm-routing/swarm-adapter-ns3/issues/72), [ADR-0002](adr/0002-node-address-is-an-opaque-node-id.md)), link signals as one port with fallbacks ([#73](https://github.com/swarm-routing/swarm-adapter-ns3/issues/73)), with data forwarded in user space off ns-3 ([ADR-0003](adr/0003-forward-data-in-user-space-off-ns3.md)); epic [#82](https://github.com/swarm-routing/swarm-adapter-ns3/issues/82). A major in step with swarm-routing/swarm-core v3.0.0, which carries the ports; the issues moved there on 2026-11-24 (swarm-routing/swarm-core#11): #71, #72, #73 and #82 are swarm-routing/swarm-core#59, #60, #61 and #62. Open question: whether an IPv6 adapter on ns-3 belongs to it ([#191](https://github.com/swarm-routing/swarm-adapter-ns3/issues/191)). |

Issue state, read from the tracker on 2026-11-24: #38 is closed (v0.1.0);
#40, #33, #43 and #46 (v0.2.0), #2, #3, #4 and #15 (v0.3.0), #14 and #83
(v1.0.0) and #231 (v2.0.0) are closed as completed, and every release up to
v2.0.0 has shipped. Epic #6 is closed as completed; epic #82 (v3.0.0) and its
sub-issues #71, #72 and #73 are open.

No 1.x minor was cut. The 1.x line was to be additive only
(`kSwarmCoreApiVersion` 2, [`api-policy.md`](api-policy.md)), with #14
(AntHocNet on swarm-core, swarm-routing/AntHocNet#1019) as its first item, by
the maintainer's decision of 2026-11-16 (swarm-routing/.github#520). #14
closed on 2026-11-17 against v1.0.0, and the next release was v2.0.0.

Open and not on the ladder (no `release:` label, so no release waits for
them):

- [#96](https://github.com/swarm-routing/ns3-swarm-core/issues/96):
  `SwarmRoutingBase::RouteInput` reads a UDP header from every IPv4 fragment.
  Unscheduled: a fix lands when it lands, in whichever release is next.
- [#71](https://github.com/swarm-routing/ns3-swarm-core/issues/71) (a
  node-driver contract), [#72](https://github.com/swarm-routing/ns3-swarm-core/issues/72)
  (`NodeAddress` as an opaque node id) and
  [#73](https://github.com/swarm-routing/ns3-swarm-core/issues/73) (link
  signals as one port with fallbacks): sub-issues of epic
  [#82](https://github.com/swarm-routing/ns3-swarm-core/issues/82), the host
  contract, which is v3.0.0 (the v3.0.0 row above). All four were closed
  here on 2026-11-24 and continue as swarm-routing/swarm-core#59, #60, #61
  and #62 (swarm-routing/swarm-core#11).

## Infrastructure track

CI, packaging and tooling work rides along with the ladder under the same
`release:` labels where it has a natural home. It never changes behaviour, so
it never gates a release's exit criteria. The one item that gated a release,
[#38](https://github.com/swarm-routing/ns3-swarm-core/issues/38) (v0.1.0), is
closed and that release has shipped. ns-3
version drift is not tracked here: CI follows the release ns-3 supports with no
edit (org CONTRIBUTING invariant 7).

## After 1.0

The org plans themed lines after the 1.0.0 releases. They are recorded in the
[org ROADMAP](https://github.com/swarm-routing/.github/blob/main/ROADMAP.md), the
first three in `swarm-routing/ns3-tools`' own
[roadmap](https://github.com/swarm-routing/ns3-tools/blob/main/docs/roadmap.md#after-10):

- **1.1 comparators**: secure, learned and DTN arms, and AOMDV/GPSR promoted from AntHocNet ([ns3-tools#15](https://github.com/swarm-routing/ns3-tools/issues/15), [ns3-tools#34](https://github.com/swarm-routing/ns3-tools/issues/34));
- **1.2 network families**: the substrates new network types need ([ns3-tools#43](https://github.com/swarm-routing/ns3-tools/issues/43));
- **2.0 security**: adversary nodes ([ns3-tools#37](https://github.com/swarm-routing/ns3-tools/issues/37)) and the secure swarm variants ([ARA#9](https://github.com/swarm-routing/ARA/issues/9), [ARA#10](https://github.com/swarm-routing/ARA/issues/10), [BeeAdHoc#9](https://github.com/swarm-routing/BeeAdHoc/issues/9));
- **later**: more swarm protocols ([.github#54](https://github.com/swarm-routing/.github/issues/54)) and other simulators ([.github#48](https://github.com/swarm-routing/.github/issues/48), deferred).

**None of them gates any release of this repository before 1.0**, and none has
an issue here today: the arms and substrates live in `swarm-routing/ns3-tools`
and in each protocol repository. A primitive one of
them needs moves here only when a second protocol needs it too (rule 11), as an
additive minor release.

## Deliberate non-goals

- **No protocol logic.** swarm-core holds what two or more protocols share
  (AGENTS.md rule 11). A protocol's decision rules live in its own repository.
- **No 1.0 before two gated protocols run on it.** The API is frozen by
  evidence from ARA and BeeAdHoc, not by design alone.
- **No breaking change before 1.0 without the downstream fixes.** A breaking
  API change lands with the consumers' fixes or an issue in each (AGENTS.md
  rule 12).

## See also

- [Org ROADMAP](https://github.com/swarm-routing/.github/blob/main/ROADMAP.md): the release train across repositories.
- [CONTRIBUTING](https://github.com/swarm-routing/.github/blob/main/CONTRIBUTING.md): invariants, issue and label taxonomy.
- [AntHocNet's roadmap](https://github.com/swarm-routing/AntHocNet/blob/main/docs/roadmap.md): the shape this page follows.
- [Epic #6](https://github.com/swarm-routing/ns3-swarm-core/issues/6): the shared module.

## Shipped releases

Every published release with its Zenodo version DOI, read from Zenodo by swarm-routing/.github `tools/zenodo/zenodo.py shipped` (org-bot's `release-aftercare` task); never edit the block by hand.

<!-- releases:shipped:begin (zenodo.py shipped --write; never edit by hand) -->
- **v2.2.1** shipped 2026-11-29 ([release](https://github.com/swarm-routing/swarm-adapter-ns3/releases/tag/v2.2.1), Zenodo version DOI [10.5281/zenodo.24648435](https://doi.org/10.5281/zenodo.24648435))
- **v2.2.0** shipped 2026-11-26 ([release](https://github.com/swarm-routing/swarm-adapter-ns3/releases/tag/v2.2.0), Zenodo version DOI [10.5281/zenodo.24564538](https://doi.org/10.5281/zenodo.24564538))
- **v2.1.1** shipped 2026-11-25 ([release](https://github.com/swarm-routing/swarm-adapter-ns3/releases/tag/v2.1.1), Zenodo version DOI [10.5281/zenodo.24538201](https://doi.org/10.5281/zenodo.24538201))
- **v2.1.0** shipped 2026-11-25 ([release](https://github.com/swarm-routing/swarm-adapter-ns3/releases/tag/v2.1.0), Zenodo version DOI [10.5281/zenodo.24520307](https://doi.org/10.5281/zenodo.24520307))
- **v2.0.0** shipped 2026-11-24 ([release](https://github.com/swarm-routing/swarm-adapter-ns3/releases/tag/v2.0.0), Zenodo version DOI [10.5281/zenodo.24486580](https://doi.org/10.5281/zenodo.24486580))
- **v1.0.0** shipped 2026-11-16 ([release](https://github.com/swarm-routing/swarm-adapter-ns3/releases/tag/v1.0.0), Zenodo version DOI [10.5281/zenodo.24268942](https://doi.org/10.5281/zenodo.24268942))
- **v0.4.0** shipped 2026-11-15 ([release](https://github.com/swarm-routing/swarm-adapter-ns3/releases/tag/v0.4.0), Zenodo version DOI [10.5281/zenodo.24238876](https://doi.org/10.5281/zenodo.24238876))
- **v0.3.0** shipped 2026-11-14 ([release](https://github.com/swarm-routing/swarm-adapter-ns3/releases/tag/v0.3.0), Zenodo version DOI [10.5281/zenodo.24221311](https://doi.org/10.5281/zenodo.24221311))
- **v0.2.0** shipped 2026-11-13 ([release](https://github.com/swarm-routing/swarm-adapter-ns3/releases/tag/v0.2.0), Zenodo version DOI [10.5281/zenodo.24184704](https://doi.org/10.5281/zenodo.24184704))
- **v0.1.0** shipped 2026-11-11 ([release](https://github.com/swarm-routing/swarm-adapter-ns3/releases/tag/v0.1.0), Zenodo version DOI [10.5281/zenodo.24138629](https://doi.org/10.5281/zenodo.24138629))
<!-- releases:shipped:end -->
