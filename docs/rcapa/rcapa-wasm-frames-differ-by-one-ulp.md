# AHN-001: the browser build puts different pheromone bytes on the air than the native one (libm pow/exp, 1 ULP)

## Summary

| | |
|---|---|
| ID | AHN-001 |
| RCAPA ticket | [swarm-routing/AntHocNet#1294](https://github.com/swarm-routing/AntHocNet/issues/1294): `[rcapa] AHN-001 core: libm pow/exp make the browser build differ from native by 1 ULP (golden rule 9)` |
| Status | fixed in v2.10.0 |
| Releases | fails: v2.9.0 (GitHub release, Zenodo DOI, `anthocnet-core` vcpkg port 2.9.0), the only pre-fix release with a recorded frame-gated run; every release from v0.1.0 to v2.8.0 (port 2.8.0 included) carries the same libm call sites but has no recorded parity run; last good: none known, the defect is latent since the first `core/` release; introduced by commits `6406f8ae` and `b7bfdd1c` (v0.1.0), widened by `1ae077c0` (v2.3.0) |
| Found | 2026-11-29, in [swarm-routing/swarm-routing.github.io#400](https://github.com/swarm-routing/swarm-routing.github.io/issues/400) (the site's simulator split) |
| Last checked | 2026-12-02 (frame-gated parity re-run on v2.9.0, v2.10.0 and `main` 683c56b, see Reproduction) |
| Impact | the learn site's browser build (golden rule 9): its frames differ from the native build's in the last bit of pheromone doubles; decisions have not diverged on any gated seed, so no published number and no ns-3 result moves. Any consumer comparing a WebAssembly build of `core/` with a native one byte for byte |
| Fixed in | [swarm-routing/AntHocNet#1298](https://github.com/swarm-routing/AntHocNet/pull/1298) (the switch), [swarm-routing/AntHocNet#1303](https://github.com/swarm-routing/AntHocNet/pull/1303) (default on), release v2.10.0 (version DOI [10.5281/zenodo.24731885](https://doi.org/10.5281/zenodo.24731885), read from Zenodo record 24731885), `anthocnet-core` port 2.10.0 ([swarm-routing/vcpkg-registry#121](https://github.com/swarm-routing/vcpkg-registry/pull/121)) |

`core/` computed every `pow` and `exp` behind a routing decision with the C
library. glibc and Emscripten's libm round some of those results to different
last bits, so the same seed, run natively and as WebAssembly, held pheromone
values 1 ULP apart and sent hello ants whose bytes differ. Since v2.10.0 every
such call goes through swarm-core's deterministic `det::pow` / `det::exp`
(`Config::deterministicMath`, default on), and the two builds send the same
bytes.

## Problem and detection

The learn site runs `core/` compiled to WebAssembly (ADR-0021), and golden
rule 9 asks that the browser build stay byte-identical to the native one. The
parity check (`web/test/parity.sh`) compared **decision traces** only: every
transmission, reception, route change, queue and drop with its simulated time.
The site's simulator split (its ADR-0002 item 3) added a second comparison,
`--frames`, which prints each frame's length and a hash of its bytes. On
AntHocNet v2.9.0 (`fa61343`) that comparison failed: the native and WASM
builds sent hello ants carrying different pheromone doubles, first at
t=20.380085412 s on seed 1, while the decision traces stayed byte-identical.
The site recorded the evidence, a standalone reproducer and the libm call
sites in
[swarm-routing/swarm-routing.github.io#400](https://github.com/swarm-routing/swarm-routing.github.io/issues/400)
(the requirement only: nothing from the GPL site is copied into the
dual-licensed `core/`), and kept the frame comparison report-only until the
pinned core stopped calling libm. AntHocNet opened this RCAPA for it
(swarm-routing/AntHocNet#1294).

A 1-ULP difference in a pheromone value does not change a decision until it
moves a stochastic next-hop draw across a boundary. With `beta = 20`
(`ph^beta` in `pheromone_table.cpp:122` at `fa61343`) the selection weight
amplifies relative differences twenty-fold, so a flip was a matter of time and
seed, not of whether.

## Reproduction

The consumer's own check, with frame bytes gating, on a worktree of each
release:

```bash
git worktree add --detach ../wt-v2.9.0  v2.9.0     # fa613439629132895cb14b9b6476cea3e1741d73
git worktree add --detach ../wt-v2.10.0 v2.10.0    # af52d52e76411cbfef413676b238a17967453848
tools/checks/fetch-site-web.sh d424f66d9776d87588171929fac3bd2737b6210c   # the site adapter: web/ and sim/
cp -r web sim ../wt-v2.9.0/ && cp -r web sim ../wt-v2.10.0/
source "$EMSDK/emsdk_env.sh"                       # emsdk 4.0.10, the .github/actions/setup-emsdk pin
(cd ../wt-v2.9.0  && FRAMES_GATE=1 web/test/parity.sh 120 "1 2 7 42")
(cd ../wt-v2.10.0 && FRAMES_GATE=1 web/test/parity.sh 120 "1 2 7 42")
```

- Release / commit: v2.9.0 `fa613439629132895cb14b9b6476cea3e1741d73`
  (swarm-core v2.0.0) against v2.10.0
  `af52d52e76411cbfef413676b238a17967453848` (swarm-core v2.2.0); site adapter
  swarm-routing.github.io `d424f66d9776d87588171929fac3bd2737b6210c`;
  emsdk 4.0.10, Node 22, Ubuntu glibc 2.39. No image is involved.
- Seed / run: seeds 1, 2, 7, 42; 120 s of every built-in scenario.
- Expected: decision traces and frame bytes identical in both builds. Every
  release before v2.10.0 carries the libm call sites (Root cause, why 3), and
  v0.1.0 to v2.8.0 have no recorded parity run, so the fix release v2.10.0 is
  the passing side.
- Actual, v2.9.0 (exit 1):

  ```
  ok: seed 1 — 667078 trace lines byte-identical
  FAIL: seed 1 — 655 frame line(s) carry different bytes in the two builds; first: < 20.380085412 1 6 -1 len=89 hash=9eeeee59 20.3808774
  ok: seed 2 — 682813 trace lines byte-identical
  FAIL: seed 2 — 650 frame line(s) carry different bytes in the two builds; first: < 73.179412001 1 3 -1 len=77 hash=22c88b63 73.179832
  ok: seed 7 — 651705 trace lines byte-identical
  ok: seed 7 — every frame's bytes are the same in both builds
  ok: seed 42 — 711421 trace lines byte-identical
  FAIL: seed 42 — 275 frame line(s) carry different bytes in the two builds; first: < 0.961403362 1 25 -1 len=53 hash=39cc88a8 0.961727362
  parity: FAIL
  ```

- Actual, v2.10.0 (exit 0): every seed `trace lines byte-identical` and
  `every frame's bytes are the same in both builds`; the same on `main`
  `683c56b`, and in CI on the v2.10.0 commit
  ([job 141876615893](https://github.com/swarm-routing/AntHocNet/actions/runs/46427006935/job/141876615893):
  `parity: PASS`, every frame equal).

The mechanism alone, without AntHocNet: the evaporation factor's call,
`std::pow(0.7, k * 1e-4)` for `k = 1..200000`, built with `g++ -O2` and with
`em++ -O2` (both `-ffp-contract=off`), gives 138 results whose bits differ,
each by exactly 1 ULP; the first is `k = 367`, glibc `3fef95773b49fe8f`
against Emscripten `3fef95773b49fe8e`.

## Root cause: five whys

1. **Why do the two builds send different frame bytes?** Hello ants carry
   pheromone doubles, and the two builds hold those values 1 ULP apart: the
   decision traces are identical while the frame hashes differ (Reproduction,
   v2.9.0; logged on
   [swarm-routing/AntHocNet#1294](https://github.com/swarm-routing/AntHocNet/issues/1294#issuecomment-7342023723)).
2. **Why do the pheromone values differ?** They pass through libm calls whose
   last bit differs between glibc and Emscripten's libm: the evaporation
   factor `std::pow(config_.alpha, dtSeconds / config_.evaporationInterval)`
   (`core/src/pheromone_engine.cpp:41` at `fa61343`) and its per-mechanism form
   (`:47`), the selection weight `std::pow(..., beta)`
   (`core/src/pheromone_table.cpp:122`), `ClassicMetric`'s inverse
   `std::pow(..., -1.0)` (`core/include/anthocnet/core/link_metric.h:46`), the
   quiet back-off `std::pow(config_.quietBackoffFactor, q.stable)` and the
   churn EWMA `std::exp(-dt / config_.adaptiveEvapTau)`
   (`core/src/ant_router_logic.cpp:503`, `:517`). C and C++ do not require
   `pow` or `exp` to be correctly rounded, and the two libraries use different
   algorithms: 138 of 200000 evaporation factors differ by 1 ULP in the
   standalone check above.
3. **Why did `core/` call libm on a decision path?** It always has: the first
   `std::pow(` is in `6406f8ae` (Phase 1 `core/`), the evaporation factor, the
   `ph^beta` weight and the classic metric come from `b7bfdd1c`
   (swarm-routing/AntHocNet#11), first tagged v0.1.0; the back-off, the EWMA and
   the per-mechanism evaporation from `1ae077c0`
   (swarm-routing/AntHocNet#684), first tagged v2.3.0 (`git tag --contains`,
   logged on
   [swarm-routing/AntHocNet#1294](https://github.com/swarm-routing/AntHocNet/issues/1294#issuecomment-7342009010)).
   So no pre-fix release is known good: every release before v2.10.0
   carries the calls; v2.9.0 is the only one of them with a recorded
   frame-gated run, and v0.1.0 to v2.8.0 have none. This is a latent
   defect that a stricter consumer check exposed, not a change between two
   releases.
4. **Why was no deterministic replacement used?** Golden rule 9 as it read at
   v2.9.0 kept determinism rules for the browser adapter only: libm *trig*
   replaced by `detSin`/`detCos`, `-ffp-contract=off` (`AGENTS.md:182-186` at
   `fa61343`); nothing covered `pow`/`exp` in `core/`. And no shared
   deterministic `pow`/`exp` existed to call: swarm-core added `det::pow` /
   `det::exp` (`swarm-det-math.h`, SWC-001,
   [swarm-routing/swarm-core#113](https://github.com/swarm-routing/swarm-core/issues/113))
   in v2.2.0, while v2.9.0 built on swarm-core v2.0.0 (`swarm-core.lock` at
   `fa61343`).
5. **Why did our checks let it into a release?** The parity gate compared
   decisions, not bytes: `ci-web.yml:46` at `fa61343` runs
   `web/test/parity.sh 120 "1 2 7 42"`, whose gating comparison is the
   decision trace; the frame comparison, when the site added it, prints
   `KNOWN (swarm-routing.github.io#400)` and passes unless `FRAMES_GATE=1`
   (`site/anthocnet/test/parity.sh:59-77` at swarm-routing.github.io
   `d424f66`). Within 120 s on four seeds no 1-ULP difference flipped a draw,
   so the gate stayed green. No core test compared libm results against a
   reference either: `core/tests/` ran natively only.

## Diagrams

### Failing call chain

```mermaid
sequenceDiagram
    participant T as timer tick
    participant E as PheromoneEngine
    participant L as libm pow
    participant P as PheromoneTable
    participant H as hello ant codec
    T->>E: evaporate(dt)
    E->>L: pow(alpha, dt / interval)
    L-->>E: factor (glibc and Emscripten differ by 1 ULP)
    E->>P: scale every regular entry by factor
    P->>H: pheromone doubles copied into the hello ant
    H-->>T: frame bytes differ between the native and WASM builds
    Note over P: pow(ph, beta = 20) in next-hop selection can then flip a draw
```

### Components involved

```mermaid
classDiagram
    class PheromoneEngine {
        evaporation factor
    }
    class PheromoneTable {
        selection weight ph to the beta
    }
    class ClassicMetric {
        Eq.2 inverse
    }
    class AntRouterLogic {
        quiet back-off
        churn EWMA
    }
    class Libm {
        glibc native
        Emscripten WASM
    }
    class SwarmCoreDet {
        det pow
        det exp
    }
    PheromoneEngine --> Libm : before v2.10.0
    PheromoneTable --> Libm : before v2.10.0
    ClassicMetric --> Libm : before v2.10.0
    AntRouterLogic --> Libm : before v2.10.0
    PheromoneEngine --> SwarmCoreDet : deterministicMath
    PheromoneTable --> SwarmCoreDet : deterministicMath
    ClassicMetric --> SwarmCoreDet : deterministicMath
    AntRouterLogic --> SwarmCoreDet : deterministicMath
```

## Corrective actions

| Action | Where | Status |
|--------|-------|--------|
| `Config::deterministicMath` (ns-3 attribute `DeterministicMath`), default off: every routing `pow`/`exp` through swarm-core v2.2.0's `det::pow`/`det::exp`; default path byte-identical (golden rule 8) | [swarm-routing/AntHocNet#1298](https://github.com/swarm-routing/AntHocNet/pull/1298) | done |
| Paired A/B in every family (8 families × 20 seeds, generation `detmath-ab-28a7bd4`): paired noise everywhere | [swarm-routing/AntHocNet#1301](https://github.com/swarm-routing/AntHocNet/pull/1301), [swarm-routing/AntHocNet#1302](https://github.com/swarm-routing/AntHocNet/pull/1302) | done |
| Default on, by the [maintainer's decision](https://github.com/swarm-routing/AntHocNet/issues/1294#issuecomment-7267172401) | [swarm-routing/AntHocNet#1303](https://github.com/swarm-routing/AntHocNet/pull/1303) | done |
| Release v2.10.0 carries it: tag `v2.10.0` → `af52d52e76411cbfef413676b238a17967453848`, version DOI [10.5281/zenodo.24731885](https://doi.org/10.5281/zenodo.24731885) (concept DOI 10.5281/zenodo.20981979), read from Zenodo record 24731885 | [swarm-routing/AntHocNet#1305](https://github.com/swarm-routing/AntHocNet/issues/1305), [swarm-routing/AntHocNet#1307](https://github.com/swarm-routing/AntHocNet/pull/1307) | done |
| `anthocnet-core` port 2.10.0 in the registry (baseline commit `10000f192677d7336e4cb80c3396ecfa31168a53`) | [swarm-routing/vcpkg-registry#121](https://github.com/swarm-routing/vcpkg-registry/pull/121) | done |
| The consumer pins v2.10.0 (`protocols.lock`, site commit `17bf4fd`) and its parity, frame-gated, is green on it (Reproduction) | [swarm-routing/swarm-routing.github.io#462](https://github.com/swarm-routing/swarm-routing.github.io/pull/462) | done |

## Preventive actions

| Action | Where | Status |
|--------|-------|--------|
| `core/tests/test_deterministic_math.cpp`: each site bit-exact against `std::` when off and against `det::` when on | [swarm-routing/AntHocNet#1298](https://github.com/swarm-routing/AntHocNet/pull/1298) | done |
| AntHocNet's own parity job gates on frame bytes (`FRAMES_GATE=1` in `ci-web.yml`), so a frame whose bytes differ between the builds in its sampled runs (four seeds, 120 s of every built-in scenario) fails the PR; a call whose difference those runs do not hit can still pass, as seed 7 did on v2.9.0 | this RCAPA's pull request, [swarm-routing/AntHocNet#1294](https://github.com/swarm-routing/AntHocNet/issues/1294) | done |
| The site's AntHocNet parity step gates on frame bytes too, as it does for BeeAdHoc | swarm-routing/swarm-routing.github.io, `pages.yml` (the site's to change; asked through the coordinator) | open |

## Timeline

| Date | Event |
|------|-------|
| 2026-06-25 | `6406f8ae`: Phase 1 `core/` with the first `std::pow` |
| 2026-06-26 | `b7bfdd1c` (swarm-routing/AntHocNet#11): evaporation factor, `ph^beta`, classic metric through libm; first tagged v0.1.0 |
| 2026-10-16 | `1ae077c0` (swarm-routing/AntHocNet#684): quiet back-off `pow`, churn EWMA `exp`; first tagged v2.3.0 |
| 2026-11-29 | The site's frame comparison finds the 1-ULP bytes at v2.9.0 (swarm-routing/swarm-routing.github.io#400); RCAPA ticket opened (swarm-routing/AntHocNet#1294); maintainer decides on swarm-core's `det::pow`/`det::exp` behind a default-off switch |
| 2026-11-29 | swarm-routing/AntHocNet#1298 merges the switch, default off |
| 2026-11-30 | A/B in every family reads paired noise (swarm-routing/AntHocNet#1302); maintainer turns it on (swarm-routing/AntHocNet#1303) |
| 2026-11-30 | v2.10.0 released (DOI 10.5281/zenodo.24731885); `anthocnet-core` 2.10.0 in the registry (swarm-routing/vcpkg-registry#121); the site pins v2.10.0 (swarm-routing/swarm-routing.github.io#462) |
| 2026-12-02 | Reproducer verified on v2.9.0 (fails) and v2.10.0 (passes); this record; AntHocNet's parity job gates on frame bytes |

## Links

- RCAPA ticket and its step log: [swarm-routing/AntHocNet#1294](https://github.com/swarm-routing/AntHocNet/issues/1294)
- Finding: [swarm-routing/swarm-routing.github.io#400](https://github.com/swarm-routing/swarm-routing.github.io/issues/400)
- swarm-core's deterministic math: [swarm-routing/swarm-core#113](https://github.com/swarm-routing/swarm-core/issues/113)
- Release: [v2.10.0](https://github.com/swarm-routing/AntHocNet/releases/tag/v2.10.0), [10.5281/zenodo.24731885](https://doi.org/10.5281/zenodo.24731885)
- The switch's documentation: [`docs/configuration.md`](../configuration.md) (`deterministicMath`)
