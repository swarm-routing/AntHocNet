// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Daniel Henrique Joppi

/*
 * AntHocNet routing protocol for NS-3.
 *
 * An Ipv4RoutingProtocol on swarm-core's SwarmRoutingBase (S10 of #1019,
 * swarm-routing/ns3-swarm-core#14) that delegates all routing decisions to the
 * shared core::AntRouterLogic. The base owns the control sockets (one UDP
 * socket per interface and one on its subnet broadcast, on ANT_PORT; unicast
 * ants leave by a socket of this adapter, at the default TTL, #1080), the
 * core's clock and randomness ports, and the router observer's trace sources;
 * data packets are routed/queued via RouteOutput / RouteInput, which this
 * adapter still overrides (the pending queue, the MAC hooks and the
 * multi-interface peer routes move onto the base in the later S10 slices).
 */
#ifndef ANTHOCNET_ROUTING_PROTOCOL_H
#define ANTHOCNET_ROUTING_PROTOCOL_H

#include "ns3/swarm-routing-base.h"
#include "ns3/ipv4-interface-address.h"
#include "ns3/ipv4-l3-protocol.h"
#include "ns3/socket.h"
#include "ns3/timer.h"
#include "ns3/random-variable-stream.h"
#include "ns3/traced-callback.h"
#include "ns3/mac48-address.h"
#include "ns3/queue.h"
#include "ns3/wifi-mac.h"
#include "ns3/wifi-mpdu.h"

#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "anthocnet/core/ant_router_logic.h"
#include "anthocnet/core/config.h"
#include "anthocnet-rqueue.h"

namespace ns3 {
namespace anthocnet {

// The protocol is also a core IRouterObserver (item 15): it forwards the core's
// ant/route events to ns-3 trace sources so users can Config::Connect and so the
// comparison harness can read ant-level diagnostics. The interface is all
// no-op-default virtuals, so this adds no state to the core. swarm-core's
// events (control, routes, data decisions, state size) go on to the base's
// Observer(), which fires its trace sources and keeps GetRouterStats (#917);
// the ant-level Tx and Rx stay this adapter's.
class RoutingProtocol : public SwarmRoutingBase,
                        public ::anthocnet::core::IRouterObserver,
                        public ::anthocnet::core::ILinkState,
                        public ::anthocnet::core::ILinkQuality,
                        public ::anthocnet::core::IEnergy,
                        public ::anthocnet::core::IKinematics {
public:
    static TypeId GetTypeId();
    static const uint16_t ANT_PORT;  ///< UDP port for ant control traffic.

    RoutingProtocol();
    ~RoutingProtocol() override;

    // Trace-source callback signatures (introspection names used in GetTypeId).
    typedef void (*AntTxCallback)(uint8_t type, uint8_t direction, bool broadcast);
    typedef void (*AntRxCallback)(uint8_t type, uint8_t direction);
    // #386: a MAC retry-limit-dropped data packet was re-injected into the
    // pending queue (#46). `header` is the packet's Ipv4 header as captured off
    // the failed MPDU; `packet` is the queued form (UDP header + payload, no IP
    // header — RouteInput's convention). Fired once per re-injection, at the
    // same site that increments MacReinjectedPackets(), so a listener's event
    // count and that counter agree by construction.
    typedef void (*MacReinjectCallback)(const Ipv4Header& header, Ptr<const Packet> packet);
    // ControlTx, ControlRx, RouteChanged, DataDecision and StateSize are
    // SwarmRoutingBase's trace sources, with its signatures (Q3 of the plan on
    // swarm-routing/ns3-swarm-core#14, maintainer decision 2026-11-15):
    // RouteChanged is (Ipv4Address dest, Ipv4Address nextHop, bool added) and
    // DataDecision (Ipv4Address dest, swarm::core::RouteAction action).

    /// The name of a ControlTx/ControlRx kind ("REACTIVE_BANT"), or the kind
    /// in decimal when the table does not name it. The same table is
    /// registered with SwarmRoutingBase::SetKindNames, so the base's
    /// GetKindName(TypeId, kind) answers alike.
    static std::string GetKindName(uint8_t kind);
    using SwarmRoutingBase::GetKindName;

    // core::IRouterObserver
    void onAntSent(::anthocnet::core::AntType type, ::anthocnet::core::AntDirection dir,
                   bool broadcast) override;
    void onAntReceived(::anthocnet::core::AntType type,
                       ::anthocnet::core::AntDirection dir) override;
    void onRouteChanged(::anthocnet::core::NodeAddress dest, ::anthocnet::core::NodeAddress nb,
                        bool added) override;
    void onControlSent(uint8_t kind, bool broadcast, uint32_t bytes) override;
    void onControlReceived(uint8_t kind, uint32_t bytes) override;
    // Fed by the core (onDataPacket) and by this adapter for the decisions it
    // takes on its own (RouteOutput/RouteInput forwarding, local delivery,
    // queue flush and discard).
    void onDataDecision(::anthocnet::core::NodeAddress dest,
                        ::anthocnet::core::RouteAction action) override;
    void onStateSize(uint32_t entries, uint32_t bytes) override;

    // #216 diagnostic: read the current regular and virtual pheromone for
    // (dest, neighbour), both given as canonical Ipv4 addresses. Zeroes when
    // the routing logic is not yet constructed. Read-only — used by the
    // isl-grid corridor cell's "# pher" sampler to watch whether a gradient
    // toward the clean corridor ever forms at the probe source.
    void GetPheromoneDiag(Ipv4Address dest, Ipv4Address neighbor, double& regular,
                          double& virt) const;

    // core::ILinkState (item 10/A2): supply MAC congestion signals for the
    // congestion-aware per-hop metric. Only meaningful when EnableMacMetric is
    // set; the core queries these while stamping a forward ant, naming the
    // next hop the cost is for (#206). This wifi implementation is the
    // degenerate single-interface case — one radio, one MAC, one queue — so
    // the parameter is ignored and per-next-hop collapses to per-node.
    int macQueueLength(::anthocnet::core::NodeAddress nextHop) const override;
    ::anthocnet::core::Time macServiceTime(::anthocnet::core::NodeAddress nextHop) const override;

    // core::ILinkQuality (#181): the SINR (dB) of the last ant received from
    // `neighbor`, read from the wifi PHY's monitor trace and matched to the
    // ant by packet UID. Only wired when the selected LinkMetric asks for it
    // (the "sinr" metric); NaN when there is no sample.
    double sinrDbFrom(::anthocnet::core::NodeAddress neighbor) const override;
    /// Called by the PHY monitor hook for every received MPDU (#181).
    void NotifyPhyRxSinr(Ptr<const Packet> packet, double sinrDb);

    // core::IEnergy (#145): this node's residual energy fraction (0..1), from
    // a probe the scenario sets, because energy accounting is the scenario's
    // (anthocnet-compare integrates the PHY state trace, #256). NaN when no
    // probe is set: the energy metric then degrades to hop count.
    double residualEnergyFraction() const override;
    /// Set the probe residualEnergyFraction() reads (#145).
    void SetEnergyProbe(Callback<double> probe) { m_energyProbe = probe; }

    // core::IKinematics (#573, ADR-0025): this node's position and velocity
    // from its aggregated MobilityModel; false when it has none. Only read
    // when ShareKinematics is on.
    bool self(::anthocnet::core::Kinematics& out) const override;

    // Ipv4RoutingProtocol, over SwarmRoutingBase's
    /// #1421: how an ICMP error (destination unreachable, time exceeded) is
    /// routed. ns-3 asks RouteOutput for its route as for any packet.
    enum IcmpErrorRouting {
        ICMP_AS_DATA,          ///< as application data: a session, and a discovery without a route
        ICMP_IF_ROUTE_EXISTS,  ///< sent on a route that exists, else dropped; no session
        ICMP_NEVER             ///< never sent and never forwarded
    };
    /// Signature of the `StrayAnt` trace (#1420): the ant's type and
    /// direction, and the interface it arrived on.
    typedef void (*StrayAntCallback)(uint8_t type, uint8_t direction, uint32_t interface);
    /// Signature of the `IcmpError` trace: the error's destination, whether
    /// this node is a relay for it (false: it wants to send it), and whether
    /// the error got a route.
    typedef void (*IcmpErrorCallback)(Ipv4Address dst, bool relayed, bool routed);

    Ptr<Ipv4Route> RouteOutput(Ptr<Packet> p, const Ipv4Header& header, Ptr<NetDevice> oif,
                               Socket::SocketErrno& sockerr) override;
    bool RouteInput(Ptr<const Packet> p, const Ipv4Header& header, Ptr<const NetDevice> idev,
                    const UnicastForwardCallback& ucb, const MulticastForwardCallback& mcb,
                    const LocalDeliverCallback& lcb, const ErrorCallback& ecb) override;
    void NotifyInterfaceUp(uint32_t interface) override;
    void NotifyInterfaceDown(uint32_t interface) override;
    void NotifyAddAddress(uint32_t interface, Ipv4InterfaceAddress address) override;
    void NotifyRemoveAddress(uint32_t interface, Ipv4InterfaceAddress address) override;
    void SetIpv4(Ptr<Ipv4> ipv4) override;
    void PrintRoutingTable(Ptr<OutputStreamWrapper> stream,
                           Time::Unit unit = Time::S) const override;

    /// Seed the protocol's RNG (the base's Rng() port, the core's decision
    /// stream); returns the number of streams used.
    int64_t AssignStreams(int64_t stream) override;
    /// #496: seed the hello/proactive timer-jitter stream (separate from the
    /// core's decision stream, so jitter draws never shift the core's
    /// sequence); returns the number of streams used. AntHocNetHelper assigns
    /// these after every node's core stream, so the core streams keep their
    /// pre-#496 indices.
    int64_t AssignTimerStreams(int64_t stream);

    /// Issue #20 diagnostics: LinkFail origin/propagation split from the core
    /// (origins = antTx[linkfail] − propagations; budget drops = suppressed).
    uint64_t LinkfailPropagations() const { return m_logic ? m_logic->linkfailPropagations() : 0; }
    uint64_t LinkfailBudgetDrops() const { return m_logic ? m_logic->linkfailBudgetDrops() : 0; }
    uint64_t LinkfailOriginsSuppressed() const {
        return m_logic ? m_logic->linkfailOriginsSuppressed() : 0;
    }

    /// Directed reactive discovery diagnostics: reactive forward ants unicast
    /// along the diffusion gradient instead of broadcast (EnableDirectedReactive).
    /// Zero on an enabled run means the gradient never covered a destination the
    /// regular table was missing, i.e. the switch was inert for this scenario.
    uint64_t DirectedSteers() const { return m_logic ? m_logic->directedSteers() : 0; }

    /// Issue #133 observability: per-node pheromone-table size gauge from the
    /// core — current (neighbor, dest) entry counts, split regular vs virtual.
    /// Read by the comparison harness under --diag to watch table growth.
    uint64_t PtableEntriesRegular() const {
        return m_logic ? m_logic->table().numEntriesRegular() : 0;
    }
    uint64_t PtableEntriesVirtual() const {
        return m_logic ? m_logic->table().numEntriesVirtual() : 0;
    }

    /// #641 observability: the neighbour holding the most regular pheromone
    /// toward `dest` -- the learn site's strongest-route rule -- or 0.0.0.0
    /// when there is none. Read by the harnesses' --vizTrace; no routing
    /// decision uses it (data still samples next hops from pheromone^beta).
    Ipv4Address StrongestNextHop(Ipv4Address dest) const {
        if (!m_logic) return Ipv4Address();
        const auto& t = m_logic->table();
        const ::anthocnet::core::NodeAddress d = ToCore(dest);
        double best = 0.0;
        ::anthocnet::core::NodeAddress next = 0;
        for (::anthocnet::core::NodeAddress nb : t.neighbors()) {
            const double tau = t.getPheromoneRegular(d, nb);
            if (tau > best) {
                best = tau;
                next = nb;
            }
        }
        return next ? ToIpv4(next) : Ipv4Address();
    }

    /// Issue #21 hold-time attribution: per-reason (setup / reconvergence /
    /// repair) pending-queue hold-time stats accumulated over the run, read by
    /// the comparison harness under --diag to locate the delay tail's dominant
    /// hold path.
    HoldStats HoldTimeStats() const { return HoldStatsOf(GetDeferredQueue()->Stats()); }

    /// Issue #215 drop-cause breakdown, the AntHocNet-specific causes. The
    /// generic ones (channel, MAC, TTL, interface queue) are measured
    /// simulator-side by the comparison harness for every protocol; these three
    /// exist only here because only this protocol has a pending queue and a
    /// local-repair discard.
    ///
    /// Data packets released by a failed local repair ([1] §3.5, D6) — the
    /// *packet* count behind the core's DiscardPending events. This is expected
    /// protocol behaviour, not a fault: the paper trades these packets for a
    /// bounded delay tail.
    uint64_t RepairDiscardedPackets() const { return m_repairDiscardedPackets; }
    /// Expired local repairs (the core's event count; several packets may be
    /// released per event).
    uint64_t RepairDiscards() const { return m_logic ? m_logic->repairDiscards() : 0; }
    /// Data packets a MAC retry-limit drop put *back* into the pending queue
    /// (#46 re-injection). Such a packet is not lost yet — its terminal fate is
    /// counted wherever it finally ends up — so the harness subtracts these from
    /// the raw MAC-failure tally to avoid double-counting them (#215).
    uint64_t MacReinjectedPackets() const { return m_macReinjectedPackets; }

protected:
    void DoInitialize() override;
    void DoDispose() override;

    // SwarmRoutingBase hooks. RouteOutput and RouteInput above are this
    // adapter's own (the core's decision vector and the pending queue), so
    // the base calls SelectNextHop and StartDiscovery only from its own
    // routing paths; DeferredRouteOutput uses StartDiscovery as well.
    uint16_t ControlPort() const override { return ANT_PORT; }
    Ipv4Address SelectNextHop(Ipv4Address dst, Ipv4Address src, Ipv4Address prev,
                              Ptr<const Packet> p) override;
    void StartDiscovery(Ipv4Address dst) override;
    uint8_t HoldClassFor(Ipv4Address dst) override;
    /// ADR-0008 detector D (S10c of #1019): a unicast frame the MAC gave up on
    /// at its retry limit, from the node's WifiLinkMonitor. Drives the shared
    /// core reportTxFailure path (prune + bounded repair ant) and re-injects a
    /// failed data packet into the pending queue (#46).
    void OnTxFailure(Ipv4Address neighbor, Mac48Address mac, Ptr<const Packet> p,
                     const Ipv4Header* header, bool control) override;
    void RecvControl(Ptr<Packet> p, Ipv4Address from, Ipv4Address receiver) override;
    /// #1420: an ant for this node that arrived over another link than the one
    /// its destination address belongs to, relayed there at the IP layer.
    /// It is reported and dropped: the node that relayed it is unknown, and
    /// giving it to the core gained nothing (measured on #1420).
    void RecvStrayAnt(Ptr<Socket> socket);

public:
    // Address mapping between core (int32 NodeAddress == the IP, opaque) and
    // ns-3 (ADR-0011). Broadcast is a RouteAction, never an identity, so the
    // all-ones address must never reach the core as a peer; guard it so it
    // cannot alias kInvalidAddress (-1 == 0xFFFFFFFF). MSB-set unicast IPs map
    // to negative ints and round-trip fine — only the all-ones value collides.
    // Public so the test suite can assert the round-trip / sentinel guard.
    static ::anthocnet::core::NodeAddress ToCore(Ipv4Address a) {
        const uint32_t raw = a.Get();
        if (raw == 0xFFFFFFFFu) return 0;  // limited broadcast: not an identity
        return static_cast<::anthocnet::core::NodeAddress>(raw);
    }
    static Ipv4Address ToIpv4(::anthocnet::core::NodeAddress a) {
        return Ipv4Address(static_cast<uint32_t>(a));
    }

private:
    // SwarmRoutingBase's lifecycle hooks (#974): Shutdown, Crash and Start.
    void DoNodeShutdown() override;
    void DoNodeCrash() override;
    void DoNodeStart() override;
    /// Stops the timers and drops everything this node learned or measured, in
    /// the core and here. The run's counters stay.
    void Forget();
    /// Starts the periodic timers, once (the first interface up, or a restart).
    void StartTimers();
    Ptr<Ipv4Route> LoopbackRoute(const Ipv4Header& header, Ptr<NetDevice> oif) const;

    // ant I/O
    void SendAnt(const ::anthocnet::core::AntMessage& msg, Ipv4Address dest);
    /// `packet` as a broadcast on each interface, in device order; without the
    /// point-to-point ones if asked (#204).
    void BroadcastAnt(Ptr<const Packet> packet, bool skipP2p);
    void ExecuteDecisions(const std::vector<::anthocnet::core::RouteDecision>& decisions,
                          ::anthocnet::core::NodeAddress flushDest);

    // data path
    void DeferredRouteOutput(Ptr<const Packet> p, const Ipv4Header& header,
                             UnicastForwardCallback ucb, ErrorCallback ecb);
    /// Forward the packets held for `coreDest`. `newestReported`: the core has
    /// already reported the newest one's Unicast to the observer.
    void FlushQueue(::anthocnet::core::NodeAddress coreDest, bool newestReported = false);
    /// Repair wait expired ([1] §3.5, D6): drop the packets queued for
    /// `coreDest`, firing their error callbacks.
    void DiscardQueue(::anthocnet::core::NodeAddress coreDest);

    // timers
    void HelloTimerExpire();
    /// #204: refreshes the peers heard on every point-to-point interface that is up.
    void RefreshP2pPeers();
    void ProactiveTimerExpire();
    /// Issue #21: re-flood a reactive forward ant for every destination with
    /// data still waiting in the pending queue but no route. onDataPacket only
    /// retries when a data packet arrives (~1 pkt/s at paper CBR), so a lost
    /// first re-discovery attempt otherwise waits a full second; this timer
    /// retries at a sub-second cadence, shortening the reconvergence hold that
    /// dominates the delay/jitter tail.
    void ReactiveRetryTimerExpire();

    /// Issue #68: successful-transmission hook — samples the measured
    /// per-packet MAC service time for the A2 congestion metric.
    void NotifyAckedMpdu(Ptr<const WifiMpdu> mpdu);
    // Resolve a failed next-hop MAC to a core address via the ARP caches.
    bool MapMacToCore(const Mac48Address& mac, ::anthocnet::core::NodeAddress& out) const;

    /// Issue #203: resolve a core next-hop name to the concrete way of reaching
    /// it — the gateway address to send to, the device to send it out of, and
    /// that device's interface index.
    ///
    /// Necessary because the core names a node by ONE address (the first
    /// interface's, fixed when the logic is constructed in NotifyInterfaceUp)
    /// while a multi-interface node is reachable on a different subnet per
    /// link. On single-interface topologies the two coincide and this resolves
    /// to exactly the pre-#203 values.
    ///
    /// Never fails: an unresolvable hop falls back to the first interface, the
    /// old behaviour, rather than dropping the packet. The rule and the peer
    /// map are SwarmRoutingBase's (ResolveNextHop, SetPeerRoute; S10d of #1019).
    void ResolveNextHop(::anthocnet::core::NodeAddress next, Ipv4Address& gateway,
                        Ptr<NetDevice>& dev, uint32_t& iface) const;

    // state
    Ptr<Ipv4> m_ipv4;
    /// The interfaces the base holds control sockets on (one bound to the
    /// unicast address, one to the subnet broadcast; S10 of #1019), and
    /// their addresses, keyed by the index of the interface's device.
    ///
    /// Issue #362: in device order, NOT in the order the interfaces came up
    /// or by a heap address. With more than one interface (the ISL mesh) the
    /// broadcast fan-out order and the "first interface" fallbacks otherwise
    /// depended on the run's history. SendAnt sends on each interface in
    /// this order through the base's sockets.
    struct ControlIface {
        uint32_t interface = 0;  ///< the IPv4 interface index
        Ipv4InterfaceAddress address;
        /// #1080: the socket a unicast ant leaves by, at ns-3's default TTL.
        /// The base's control sockets send with TTL 1 (one hop), but a unicast
        /// ant goes where RouteOutput routes it, and RouteOutput routes it by
        /// the pheromone table: to a next hop that is no longer a neighbour it
        /// goes through a gateway, which relays it at the IP layer, as AntHocNet
        /// has always done. Bound to the wildcard address on ANT_PORT and the
        /// device, so it sends from ANT_PORT as before. The base's sockets, bound
        /// to the interface's addresses, are the more specific match, so all it
        /// receives is an ant for another interface's address (#1420,
        /// RecvStrayAnt).
        Ptr<Socket> unicast;
    };
    std::map<uint32_t, ControlIface> m_ifaces;

    /// Issue #260: every core name a neighbour was heard under, per interface —
    /// both the link-local sender (what learnNeighbor records as prevHop) and
    /// the canonical `msg.src` a hello carries. Consulted only by the non-wifi
    /// interface-down fast path in NotifyInterfaceDown so an ISL break can
    /// attribute which next hop(s) it severed; an interface that never heard a
    /// hello has no entry, and that path is then a no-op.
    std::map<uint32_t, std::set<::anthocnet::core::NodeAddress>> m_ifaceNeighbors;

    ::anthocnet::core::Config m_config;
    std::unique_ptr<::anthocnet::core::AntRouterLogic> m_logic;
    bool m_started;
    /// How often this node went down (#974). A trace sink may take the node down
    /// and up again inside one event, after which IsDown() says nothing: code
    /// that calls out compares this with the value it began with, and stops if
    /// it moved, because what it holds is the old life's.
    uint64_t m_downs = 0;
    uint64_t m_startEvent = 0;    ///< the simulator event of the last Start (0: none)
    uint64_t m_downsAtDefer = 0;  ///< m_downs when DeferredRouteOutput called Defer

    Timer m_helloTimer;
    Timer m_proactiveTimer;
    /// #496: relative per-period jitter on the hello and proactive timers
    /// (0 = the pre-#496 fixed, phase-locked timers).
    double m_timerJitter = 0.05;
    Ptr<UniformRandomVariable> m_timerRng = CreateObject<UniformRandomVariable>();
    /// Delay to the next firing of a periodic timer with period `base`: the
    /// first firing is a uniform phase in [0, base), later ones base scaled by
    /// U[1 - TimerJitter, 1 + TimerJitter]. Returns `base` unchanged (and draws
    /// nothing) when TimerJitter is 0.
    Time TimerDelay(Time base, bool first);
    Timer m_reactiveRetryTimer;  ///< issue #21: re-flood discovery for held data

    // attribute-backed parameters
    Time m_helloInterval;
    Time m_proactiveInterval;
    double m_alpha;
    double m_betaAnts;
    double m_betaData;
    double m_gamma;
    double m_hopCountAlpha;  ///< #185: thesis alpha, eq. 4.2 (default 0 = off)
    bool m_enableProactive;
    bool m_enableDiffusion;
    bool m_enableReactive;             ///< reactive forward-ant gate (ablation)
    bool m_enableRepair;               ///< local-repair ant gate (ablation)
    bool m_enableLinkFail;             ///< link-failure notification gate (ablation)
    bool m_deferRepairNote;            ///< link-failure note only after a failed repair (#1465)
    bool m_enableDirectedReactive;     ///< steer reactive ants by the virtual table
    bool m_shareKinematics;            ///< hellos carry position/velocity (ADR-0025)
    bool m_enableLinkLifetime;         ///< discount soon-to-break next hops (#574)
    double m_linkLifetimeRange;        ///< range (m) the LET prediction assumes
    double m_linkLifetimeHorizon;      ///< LET (s) at or above which no discount applies
    double m_linkLifetimeFloor;        ///< smallest weight a predicted-short link keeps
    bool m_enableRetryBudget;          ///< limit held-data retries in the core (#760)
    double m_retryInitialInterval;     ///< the retry budget's first wait (s)
    bool m_enableQuietMode;            ///< back proactive ants off on stable routes (#571)
    double m_quietTolerance;           ///< relative pheromone change still "stable"
    double m_quietBackoffFactor;       ///< geometric back-off growth, in rounds
    uint32_t m_quietMaxBackoff;        ///< back-off cap, in proactive rounds
    bool m_enableAdaptiveEvaporation;  ///< #572
    double m_adaptiveEvapRefChurn;     ///< #572
    double m_adaptiveEvapMin;          ///< #572
    double m_adaptiveEvapMax;          ///< #572
    double m_adaptiveEvapTau;          ///< #572
    bool m_deterministicMath;          ///< %det::pow / %det::exp (AHN-001, #1294)
    Callback<double> m_energyProbe;    ///< residual energy fraction source (#145)
    double m_proactiveBroadcastProb;
    double m_proactiveVirtualMargin;
    uint32_t m_maxHelloAdverts;  ///< #186: diffusion advert cap k (thesis: 10)
    double m_sessionTtl;
    uint32_t m_txFailureThreshold;
    /// #204: on point-to-point interfaces, send a hello only every this many
    /// hello ticks (1 = every tick, the default and the old behaviour); on
    /// the ticks in between, an up interface vouches for its peers.
    uint32_t m_p2pHelloEvery = 1;
    IcmpErrorRouting m_icmpErrorRouting = ICMP_AS_DATA;  // #1421
    uint64_t m_helloTicks = 0;                           ///< hello ticks so far (#204)
    bool m_enableMacFailureDetector;
    uint32_t m_maxReinjectPerPacket;  ///< #386 remedy: path-global re-injection cap (0 = unlimited)
    double m_repairWaitFactor;
    double m_repairTimeout;
    double m_hopTime;                    ///< T_hop unloaded-hop reference (s), #88
    bool m_enableMultipath;              ///< multipath reactive setup gate, #96
    double m_antAcceptanceFactor;        ///< multipath acceptance factor a1, #96/#177
    double m_antAcceptanceFactorNewHop;  ///< disjoint-first-hop factor a2, #177
    double m_linkfailNotifyInterval;     ///< issue #20 origin cooldown (s), 0 = off
    Time m_queueTimeout;                 ///< issue #21 pending-queue hold before drop
    Time m_reconvHoldCap;                ///< issue #21 L2: cap on reconv holds (0 = off)
    Time m_repairHoldCap;                ///< issue #21 L2: cap on repair holds (0 = off)
    Time m_reactiveRetryInterval;        ///< issue #21 timer-driven re-discovery cadence (0 = off)
    // Issue #68: measured per-packet MAC service time (EWMA of inter-ack
    // spacing while the MAC queue stays backlogged — pure service time, no
    // queue wait, so (Q+1)*T̂_mac does not double-count congestion).
    double m_macServiceAlpha;          ///< EWMA smoothing (old-value weight)
    double m_macServiceEwmaSec = 0.0;  ///< 0 = no sample yet (core falls back)
    Time m_lastAckTime;                ///< previous AckedMpdu timestamp
    bool m_backlogAtLastAck = false;   ///< queue was non-empty at previous ack
    bool m_enableMacMetric;            ///< item 10/A2 congestion-aware per-hop metric
    std::string m_linkMetric;          ///< #144: core metric registry name ("classic", "sinr")
    double m_sinrCriticalDb;           ///< #181: SINR_c (dB)
    double m_sinrPenaltyCost;          ///< #181: c_const
    /// #181: SINR of recently received MPDUs by packet UID (bounded FIFO), and
    /// the latest SINR per neighbour, set when an ant from it is received.
    std::deque<std::pair<uint64_t, double>> m_rxSinrByUid;
    /// #918: the same window indexed by UID: the newest sample's SINR and how
    /// many samples of that UID the window holds, so an ant finds its frame's
    /// SINR without scanning the window. Looked up only, never iterated.
    std::unordered_map<uint64_t, std::pair<double, uint32_t>> m_rxSinrIndex;
    std::map<::anthocnet::core::NodeAddress, double> m_neighborSinrDb;
    /// #1420: fired once per stray ant (see RecvStrayAnt).
    TracedCallback<uint8_t, uint8_t, uint32_t> m_strayAntTrace;
    /// #1421: fired once per ICMP error met (see IcmpErrorCallback).
    TracedCallback<Ipv4Address, bool, bool> m_icmpErrorTrace;
    /// #918: decisions for DeferredRouteOutput, kept between packets so the
    /// data path does not allocate a vector per packet.
    std::vector<::anthocnet::core::RouteDecision> m_dataDecisions;

    // WifiMac handle for the item-10/A2 queue-occupancy signal (null on non-wifi
    // devices, where the p2p/ISL transmit-queue reader below takes over, #206).
    Ptr<WifiMac> m_wifiMac;

    // #206 step 2: per-interface transmit-queue congestion for non-wifi
    // devices — the p2p/ISL regime, where each interface is one ISL with its
    // own queue and the useful signal is per-next-hop. `queue` is the device's
    // "TxQueue" (PointToPointNetDevice, CsmaNetDevice and SimpleNetDevice all
    // expose the attribute); the EWMA samples inter-dequeue spacing while the
    // queue stays backlogged — the transmitter-side analogue of the wifi
    // inter-ack EWMA (#68), which excludes propagation by construction (the
    // sender never waits for it). Smoothing shares MacServiceAlpha.
    struct TxQueueState {
        Ptr<Queue<Packet>> queue;
        double ewmaSec = 0.0;  ///< 0 = no sample yet (core falls back)
        Time lastDequeue;      ///< previous Dequeue timestamp
        bool backlogAtLastDequeue = false;
    };
    std::map<uint32_t, TxQueueState> m_txQueues;  ///< iface index -> queue state
    void NotifyTxDequeue(uint32_t interface, Ptr<const Packet> p);
    static void TxDequeueTrace(RoutingProtocol* self, uint32_t interface, Ptr<const Packet> p);

    // L3 forwarding callbacks cached from RouteInput (Ipv4L3Protocol passes the
    // same bound callbacks on every call). OnTxFailure needs them to re-inject
    // a MAC-dropped data packet it only sees as a raw MPDU (issue #46).
    UnicastForwardCallback m_cachedUcb;
    ErrorCallback m_cachedEcb;

    // Destinations this node has ever had a usable next hop for (issue #21):
    // separates a first-time reactive setup (never routed) from a
    // reconvergence wait (route was known and lost) when a data packet is
    // deferred, so the hold-time attribution can tell the two apart.
    std::set<::anthocnet::core::NodeAddress> m_everRouted;

    // Issue #215 drop-cause counters (see the accessors above).
    uint64_t m_repairDiscardedPackets = 0;
    uint64_t m_macReinjectedPackets = 0;

    // trace sources (item 15): ant sent/received. Route add/remove and the
    // rest of swarm-core's router-observer events are the base's (#917).
    TracedCallback<uint8_t, uint8_t, bool> m_txAntTrace;
    TracedCallback<uint8_t, uint8_t> m_rxAntTrace;
    // #917: true while this node's own ant sockets are sending, so the
    // RouteOutput lookup a unicast or subnet-broadcast ant triggers is not
    // reported as a data decision.
    bool m_sendingAnt = false;
    // #386: MAC-failure re-injection (see MacReinjectCallback above).
    TracedCallback<const Ipv4Header&, Ptr<const Packet>> m_macReinjectTrace;
    // #402: the cap counterpart — a MAC retry-limit-dropped data packet hit
    // MaxReinjectPerPacket and was NOT re-injected, so its MAC drop stays
    // terminal. Same signature and packet form as MacReinject (it reuses
    // MacReinjectCallback); fired only inside the m_maxReinjectPerPacket != 0
    // branch of OnTxFailure, so it can never fire at the default cap 0.
    TracedCallback<const Ipv4Header&, Ptr<const Packet>> m_macReinjectSkipTrace;
};

}  // namespace anthocnet
}  // namespace ns3

#endif  // ANTHOCNET_ROUTING_PROTOCOL_H
