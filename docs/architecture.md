# Architecture

AntHocNet is implemented as one simulator-agnostic algorithm core with thin
adapters around it: one for ns-3, one for the browser. The core never includes a
simulator header; the adapters never reimplement routing logic. (An NS-2
adapter shipped through v1.9.0 and was removed in v2.0.0 —
[ADR-0023](adr/0023-one-core-one-simulator-adapter.md).)

```
   swarm-core core/ (swarm-routing/swarm-core, MIT OR GPL-2.0-only)
   ports, RouteDecision, VisitedPath/Hop, DedupHistory, WireWriter/Reader,
   PheromoneTable, ILinkMetric, EnergyMetric   (release in swarm-core.lock)
                                 ^
                                 | builds on (ADR-0029)
                +----------------+--------------------------+
                |                  core/                    |
                |  (simulator-agnostic C++23, no sim deps)  |
                |                                           |
                |  PheromoneTable view  AntMessage + codec  |
                |  PheromoneEngine      AntRouterLogic      |
                |  GenerationTracker     -> RouteDecision    |
                |  ClassicMetric, SinrMetric, IKinematics   |
                +----------------+--------------------------+
                                 |
              implements ports   |   returns RouteDecisions
                                 |
        +------------------------+------------------------+
        |                                                 |
+-------v-----------+                           +---------v---------+
|       ns3/        |                           |       web/        |
| RoutingProtocol : |                           | ahn_web::Node     |
| SwarmRoutingBase  |                           | (IClock, IRng)    |
| AntHeader:ns3::Hdr |                          | event-queue World |
| links contrib/    |                           | -> WebAssembly    |
|  swarm-core       |                           | + learn site      |
+-------------------+                           +-------------------+
```

The shared primitives, the ports and the ns-3 glue (sockets, the pending
queue, MAC-failure and multi-interface plumbing, the router observer) are
swarm-core's; what stays here is AntHocNet's protocol logic
([ADR-0029](adr/0029-anthocnet-builds-on-swarm-core.md), #1019).

The second adapter, **`web/`** ([ADR-0021](adr/0021-the-browser-is-an-adapter.md)),
runs the same core compiled to WebAssembly for the learn site: it implements
the ports over a small discrete-event teaching radio and carries out the
RouteDecisions exactly as the ns-3 adapter does. A CI gate holds its native and
WASM builds to byte-identical decision traces.

## The core

### Types and how they relate

`AntRouterLogic` is the only stateful entry point; everything else is either a
value type it moves around, a collaborator it owns, or a port it is handed.

```mermaid
classDiagram
    class AntRouterLogic {
        -NodeAddress address
        -uint32 seqCounter
        +onReceiveAnt(msg, prevHop) RouteDecision[]
        +onDataPacket(dest, prevHop) RouteDecision[]
        +onMaintenanceTick() RouteDecision[]
        +reportNeighborLoss(n) RouteDecision[]
        +reportTxFailure(next, dest) RouteDecision[]
    }

    class PheromoneTable {
        -map regularByNeighbourDest
        -map virtualByNeighbourDest
        -set neighbours
        +bestRegular(dest) double
        +selectNextHop(dest, beta) NodeAddress
        +setPheromoneRegular(dest, n, v)
        +removePheromoneRegular(dest, n)
    }

    class PheromoneEngine {
        +updateRegular(table, dest, obs)
        +updateVirtual(table, hello)
        +evaporateAll(table, dt)
        +cleanNeighbor(table, n)
    }

    class AntHistoryTracker {
        -deque insertionOrder
        +seen(src, seq) bool
        +remember(src, seq)
        +clear()
    }

    class GenerationTracker {
        +accept(src, seq, hops, time, firstHop) bool
        +allowBroadcast(src, seq, max) bool
        +clear()
    }

    class AntMessage {
        +AntType type
        +AntDirection direction
        +NodeAddress src
        +NodeAddress dst
        +uint32 seqNum
        +double timeStart
        +double lifeAnt
        +int broadcastBudget
        +VisitedPath visited
        +VisitedPath history
        +HelloDest[] helloDests
        +isForward() bool
    }

    class VisitedPath { +AntHop[] hops }
    class AntHop { +NodeAddress node
                   +double time }
    class HelloDest { +NodeAddress node
                      +double pheromone }

    class AntMessageCodec {
        +encode(msg) bytes
        +decode(bytes) AntMessage
    }

    class RouteDecision {
        +RouteAction action
        +NodeAddress nextHop
        +AntMessage message
    }

    class ILinkMetric {
        <<interface>>
        +pheromoneFor(observation) double
    }
    class ClassicMetric { +pheromoneFor(observation) double }

    class IClock { <<interface>> +now() double }
    class IRng { <<interface>> +uniform() double }
    class ITimerScheduler { <<interface>> +schedule(delay, cb) }
    class INeighborProvider { <<interface>> +neighbours() list }

    AntRouterLogic *-- PheromoneTable
    AntRouterLogic *-- PheromoneEngine
    AntRouterLogic *-- AntHistoryTracker
    AntRouterLogic *-- GenerationTracker
    AntRouterLogic ..> RouteDecision : returns
    AntRouterLogic ..> AntMessage : consumes / builds
    AntRouterLogic o-- IClock
    AntRouterLogic o-- IRng
    AntRouterLogic o-- ITimerScheduler
    AntRouterLogic o-- INeighborProvider
    AntRouterLogic o-- ILinkMetric

    PheromoneEngine ..> PheromoneTable : mutates
    ILinkMetric <|.. ClassicMetric
    AntMessage *-- VisitedPath
    AntMessage *-- HelloDest
    VisitedPath *-- AntHop
    AntMessageCodec ..> AntMessage : encodes / decodes
    RouteDecision *-- AntMessage
```

Three relationships carry the architecture:

- **Composition (`*--`) is owned state**; the tables and trackers live and die
  with the router logic and are never shared between nodes.
- **Aggregation (`o--`) is injected** — every port and the link metric are
  handed in. This is the entire reason the core compiles without a simulator:
  there is no path from `AntRouterLogic` to a clock, a random number, or a
  timer except through an interface someone else implements.
- **`ILinkMetric` is the one open seam.** `ClassicMetric` (the paper's Eq. 2) is
  the default; energy-aware and fuzzy-composite metrics
  ([#145](https://github.com/swarm-routing/AntHocNet/issues/145),
  [#146](https://github.com/swarm-routing/AntHocNet/issues/146)) plug in here
  without the core learning about any of them. The planned trust weight is not
  one of them: it applies at next-hop selection
  ([ADR-0030](adr/0030-the-security-profile-trust-seam-authenticated-ants-replay-window.md)). Metrics are
  stateless and const, so one process-lifetime instance is shared by every node.

### Value types

- **`AntMessage`** — a plain, copyable description of an ant: type, direction,
  src/dst, `seqNum` (32-bit), timing, `broadcastBudget`, the visited/history
  stacks, hello adverts, and a hello's optional kinematics (ADR-0025). The back-ant deposit state (prevHop/hops/pathTime/
  pheromone) is transient — recomputed from `history`, not carried (ADR-0009).
  This replaces the original header-resident `AntTimeEntry**` malloc'd arrays.
- **`VisitedPath`** — `std::vector<AntHop>`; `AntHop` is `{node, time}`.
- **`AntMessageCodec`** — canonical little-endian wire format, reused by both
  adapters and round-trip tested.

### Stateful components

- **`PheromoneTable`** — regular/virtual pheromone per `(neighbor, destination)`,
  stored as one row per destination in neighbour order (#918), the neighbour
  set, and per-table destination sets. Selection, `best*` and evaporation walk
  a row; a row is dropped with its last entry. Stochastic next-hop selection
  takes its randomness from an injected `IRng`.
- **`PheromoneEngine`** — the evaporation/reinforcement math
  (`evaporate`, `reinforce`, `updateRegular`, `updateVirtual`, `cleanNeighbor`).
- **`AntHistoryTracker`** — `(src, seqNum)` duplicate detection, FIFO-capped.
- **`AntRouterLogic`** — owns the above plus the node address and sequence
  counter. It is pure: `onReceiveAnt()` / `onDataPacket()` return
  `RouteDecision`s; they never touch a simulator. `reset()` forgets all it
  learned and keeps the sequence counter and the run's counters; asked for by
  an observer in the middle of a call, it waits until that call returns.

### Pluggable link metrics

- **`ILinkMetric`** — the strategy that turns a backward ant's `LinkObservation`
  into a pheromone value. `ClassicMetric` is the canonical Eq.2 formula and the
  default; a metric is pure (const, observation-only), so it never reaches for
  the simulator, clock, or RNG.
- **`metrics::find` / `metrics::get`** (`link_metric_registry.h`) — the shared
  name → instance mapping both adapters resolve through, so `"classic"` means
  the same thing on every adapter. Lookup returns a **non-owning** pointer to a
  process-lifetime instance (metrics are stateless, so one instance is shared by
  every node, and `AntRouterLogic`'s raw `const ILinkMetric*` can never dangle).
  An unknown name is an error — `find` returns `nullptr`, `get` throws — never a
  silent fall back to classic. With no selection at all nothing consults the
  registry and `AntRouterLogic` uses `ClassicMetric` as before.

### Ports

The adapters implement these so the core stays I/O-free:

| Port | NS-3 |
|------|------|
| `IClock` | `Simulator::Now()` |
| `IRng` | `UniformRandomVariable` |
| `INeighborProvider` | pheromone-table view |
| `ITimerScheduler` | `Simulator::Schedule` |

The browser adapter implements `IClock` (the World's event-queue time) and
`IRng` (a per-node SplitMix64 stream) on `ahn_web::Node`; its timers run on the
World's own event queue.

## Decision flow

Two entry points, both pure, both returning `RouteDecision`s the adapter
executes.

```mermaid
flowchart TB
    IN(["incoming ant<br/><b>onReceiveAnt(msg, prevHop)</b>"]) --> DEDUP{"duplicate?"}

    DEDUP -->|"reactive fwd ant +<br/>enableMultipath (default on)"| BAND{"within the acceptance band?<br/>a1 = 0.9, or a2 = 2.0 for a new<br/>first hop — on BOTH hops and<br/>travel time ([1] §3.1, #96/#177)"}
    DEDUP -->|"all other ants,<br/>or gate off"| STRICT{"strict (src,seq)<br/>dedup"}

    BAND -->|no| DROP1["Drop"]
    STRICT -->|"seen"| DROP1
    BAND -->|"yes — admit, so several<br/>good paths get laid down"| LEARN
    STRICT -->|"fresh"| LEARN["learn prevHop as neighbour"]

    LEARN --> KIND{"ant type / direction"}

    KIND -->|hello| HELLO["update <b>virtual</b> table<br/>consume (never re-forwarded)"]
    KIND -->|linkfail| LFN["apply to regular table,<br/>propagate unless our best survives"]

    KIND -->|"forward ant"| FWD["stamp self"]
    FWD --> ISDST{"dst == self?"}
    ISDST -->|yes| SPAWN["spawn <b>back ant</b><br/>(direction = Down)"] --> UNI1["Unicast"]
    ISDST -->|no| NEXT{"next hop known?"}
    NEXT -->|yes| UNI2["Unicast"]
    NEXT -->|no| BC["Broadcast<br/>(bounded per type)"]

    KIND -->|"back ant"| REIN["<b>reinforce</b> the travelled link<br/>— the only pheromone write"]
    REIN --> BDST{"dst == self?"}
    BDST -->|yes| DELIV["Deliver<br/>(flush the pending queue)"]
    BDST -->|no| UNI3["Unicast — advance one hop"]

    DATA(["local data<br/><b>onDataPacket(dst)</b>"]) --> ROUTE{"route known?"}
    ROUTE -->|yes| UNI4["Unicast"]
    ROUTE -->|no| QUEUE["Queue<br/>+ reactive forward ant (Broadcast)<br/>≤1 per dest per reactiveRetryInterval (1 s)"]

    style REIN fill:#fff3d4,stroke:#c48f00,stroke-width:2px
    style HELLO fill:#eef,stroke:#5b4fc4
    style DELIV fill:#e2f0ed,stroke:#0f7f70
    style IN fill:#e2f0ed,stroke:#0f7f70,stroke-width:2px
    style DATA fill:#e2f0ed,stroke:#0f7f70,stroke-width:2px
```

`RouteDecision { action, nextHop, message }` with
`action ∈ {Unicast, Broadcast, Queue, Deliver, Drop, None}`. The adapter maps
each action onto its simulator (schedule a send, enqueue, deliver to the local
transport, or drop).

## Adapter responsibilities

The adapters do only what is intrinsically simulator-specific:

- convert packet headers ⇄ `AntMessage`;
- carry out `RouteDecision`s (send/queue/deliver/drop);
- own the periodic timers (hello, proactive, maintenance);
- hold the pending-packet queue;
- stop and forget when the node goes down, and begin again when it starts.

The last point is swarm-core's node lifecycle
([#974](https://github.com/swarm-routing/AntHocNet/issues/974)): schedule it with
swarm-adapter-ns3's `SwarmLifecycleHelper` (`Shutdown`, `Crash`, `Start`), which
also takes the interfaces and the Wi-Fi radios down and up. No scenario uses it
unless it asks for it. AntHocNet sends nothing in either way down
([fidelity.md](fidelity.md), "Known deviations", item 11).

A trace sink should not take the node down and start it again from inside its
own call; schedule the restart as an event of its own (`Simulator::ScheduleNow`
will do). The node survives it, but the sink runs in the middle of the
protocol's work, which only then finishes: the tables are cleared once it has,
so what the new life learned or queued meanwhile can be lost with the old.

The comparison harness is not part of the adapter: it measures the adapter
beside other protocols. Since v2.6.0 it is its own ns-3 module,
`routing-bench` (`routing-compare`, alias `anthocnet-compare`), since v2.7.0
maintained in [swarm-routing/sim-tools](https://github.com/swarm-routing/sim-tools)
at the release `ns3-tools.lock` pins, and AntHocNet
reaches it as one arm among others, through `helper/anthocnet-bench-arms.cc`
([ADR-0027](adr/0027-the-comparison-harness-is-protocol-agnostic.md)). How to
run it and add a protocol is in [comparison-harness.md](comparison-harness.md).
