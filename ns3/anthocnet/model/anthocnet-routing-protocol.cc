// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Daniel Henrique Joppi

#include "anthocnet-routing-protocol.h"
#include "anthocnet-packet.h"
#include "anthocnet/core/ant_message_codec.h"
#include "anthocnet/core/link_metric_registry.h"

#include "ns3/swarm-wifi-link-monitor.h"

#include "ns3/log.h"
#include "ns3/node.h"
#include "ns3/mobility-model.h"
#include "ns3/boolean.h"
#include "ns3/double.h"
#include "ns3/enum.h"
#include "ns3/icmpv4.h"
#include "ns3/icmpv4-l4-protocol.h"
#include "ns3/string.h"
#include "ns3/wifi-phy.h"
#include "ns3/pointer.h"
#include "ns3/uinteger.h"
#include "ns3/inet-socket-address.h"
#include "ns3/udp-socket-factory.h"
#include "ns3/ipv4-route.h"
#include "ns3/simulator.h"
#include "ns3/trace-source-accessor.h"
#include "ns3/wifi-net-device.h"
#include "ns3/wifi-mac-queue.h"
#include "ns3/qos-utils.h"
#include "ns3/ipv4-interface.h"
#include "ns3/arp-cache.h"
#include "ns3/udp-header.h"
#include "ns3/tag.h"

#include <cstdint>
#include <limits>
#include <utility>

namespace ns3 {

NS_LOG_COMPONENT_DEFINE("AntHocNetRoutingProtocol");

namespace anthocnet {

using ::anthocnet::core::AntMessage;
using ::anthocnet::core::AntType;
using ::anthocnet::core::kInvalidAddress;
using ::anthocnet::core::NodeAddress;
using ::anthocnet::core::RouteAction;
using ::anthocnet::core::RouteDecision;

NS_OBJECT_ENSURE_REGISTERED(RoutingProtocol);

const uint16_t RoutingProtocol::ANT_PORT = 6900;

RoutingProtocol::RoutingProtocol()
    : m_started(false),
      m_helloInterval(Seconds(1.0)),
      m_proactiveInterval(Seconds(10.0)),
      m_alpha(0.7),
      m_betaAnts(20.0),
      m_betaData(20.0),
      m_gamma(0.7),
      m_hopCountAlpha(0.0),
      m_enableProactive(true),
      m_enableDiffusion(true),
      m_enableReactive(true),
      m_enableRepair(true),
      m_enableLinkFail(true),
      m_deferRepairNote(false),
      m_enableDirectedReactive(false),
      m_shareKinematics(false),
      m_enableLinkLifetime(false),
      m_linkLifetimeRange(250.0),
      m_linkLifetimeHorizon(3.0),
      m_linkLifetimeFloor(0.05),
      m_enableRetryBudget(false),
      m_retryInitialInterval(0.25),
      m_enableQuietMode(true),
      m_quietTolerance(0.2),
      m_quietBackoffFactor(2.0),
      m_quietMaxBackoff(8),
      m_enableAdaptiveEvaporation(false),
      m_adaptiveEvapRefChurn(0.1),
      m_adaptiveEvapMin(0.25),
      m_adaptiveEvapMax(4.0),
      m_adaptiveEvapTau(10.0),
      m_deterministicMath(true),
      m_proactiveBroadcastProb(0.1),
      m_proactiveVirtualMargin(0.0),
      m_maxHelloAdverts(10),
      m_sessionTtl(5.0),
      m_txFailureThreshold(3),
      m_enableMacFailureDetector(true),
      m_maxReinjectPerPacket(0),
      m_repairWaitFactor(5.0),
      m_repairTimeout(1.0),
      m_hopTime(0.003),
      m_enableMultipath(true),
      m_antAcceptanceFactor(0.9),
      m_antAcceptanceFactorNewHop(2.0),
      m_linkfailNotifyInterval(5.0),
      m_queueTimeout(Seconds(3)),
      m_reconvHoldCap(Seconds(0.2)),
      m_repairHoldCap(Seconds(0)),
      m_reactiveRetryInterval(Seconds(0.25)),
      m_macServiceAlpha(0.7),
      m_lastAckTime(Seconds(0)),
      m_enableMacMetric(false),
      m_linkMetric("classic"),
      m_sinrCriticalDb(17.0),
      m_sinrPenaltyCost(3.0) {}

RoutingProtocol::~RoutingProtocol() = default;

TypeId RoutingProtocol::GetTypeId() {
    static TypeId tid =
        TypeId("ns3::anthocnet::RoutingProtocol")
            .SetParent<SwarmRoutingBase>()
            .SetGroupName("AntHocNet")
            .AddConstructor<RoutingProtocol>()
            .AddAttribute("HelloInterval", "Hello-ant beacon interval.", TimeValue(Seconds(1.0)),
                          MakeTimeAccessor(&RoutingProtocol::m_helloInterval), MakeTimeChecker())
            .AddAttribute(
                "ProactiveInterval", "Proactive forward-ant interval.", TimeValue(Seconds(10.0)),
                MakeTimeAccessor(&RoutingProtocol::m_proactiveInterval), MakeTimeChecker())
            .AddAttribute("TimerJitter",
                          "Relative jitter on the hello and proactive timers (#496). "
                          "> 0: each node's first firing is a uniform phase in "
                          "[0, interval) and every later period is interval x "
                          "U[1-j, 1+j]. 0: the pre-#496 fixed timers, where every "
                          "node beacons at the same instants and hidden terminals "
                          "collide on every hello (spurious neighbour evictions). "
                          "The NS-2 adapter has always jittered these timers.",
                          DoubleValue(0.05), MakeDoubleAccessor(&RoutingProtocol::m_timerJitter),
                          MakeDoubleChecker<double>(0.0, 0.5))
            .AddAttribute("IcmpErrorRouting",
                          "How an ICMP error (destination unreachable, time exceeded) is "
                          "routed (#1421). AsData: as application data, so its destination "
                          "becomes a session and a missing route starts a discovery. "
                          "IfRouteExists: only on a route that exists, else dropped, with no "
                          "session, no discovery and no repair or re-injection when the MAC "
                          "loses it. Never: not sent and not forwarded. A change during a run "
                          "does not drop an error already queued; what happens when the MAC "
                          "loses one follows the mode at that moment. An error that a program "
                          "sends itself through a raw socket is data at its source. "
                          "Default AsData, the behaviour before the attribute.",
                          EnumValue(ICMP_AS_DATA),
                          MakeEnumAccessor<IcmpErrorRouting>(&RoutingProtocol::m_icmpErrorRouting),
                          MakeEnumChecker(ICMP_AS_DATA, "AsData", ICMP_IF_ROUTE_EXISTS,
                                          "IfRouteExists", ICMP_NEVER, "Never"))
            .AddAttribute("Alpha",
                          "Evaporation retention factor per evaporation interval "
                          "(legacy ALFA, ADR-0012). NOT the thesis's alpha: that "
                          "is the hop-count moving average, HopCountAlpha (#185).",
                          DoubleValue(0.7), MakeDoubleAccessor(&RoutingProtocol::m_alpha),
                          MakeDoubleChecker<double>())
            .AddAttribute("BetaAnts", "Eq.1 exponent for ant next-hop choice (thesis beta1/beta2).",
                          DoubleValue(20.0), MakeDoubleAccessor(&RoutingProtocol::m_betaAnts),
                          MakeDoubleChecker<double>())
            .AddAttribute("BetaData", "Eq.1 exponent for greedy data routing (thesis beta3).",
                          DoubleValue(20.0), MakeDoubleAccessor(&RoutingProtocol::m_betaData),
                          MakeDoubleChecker<double>())
            .AddAttribute("Gamma", "Reinforcement weight (GAMA).", DoubleValue(0.7),
                          MakeDoubleAccessor(&RoutingProtocol::m_gamma),
                          MakeDoubleChecker<double>())
            .AddAttribute("HopCountAlpha",
                          "The thesis's alpha (eq. 4.2): hop-count moving average "
                          "per (destination, next hop), h <- a*h + (1-a)*h_ant, "
                          "before the hop count enters the pheromone metric "
                          "(#185). Ducatelle 2007: \"alpha is always kept on "
                          "0.7\". Default 0 = no smoothing (each ant's own hop "
                          "count, the pre-#185 behaviour). Range [0, 0.99].",
                          DoubleValue(0.0), MakeDoubleAccessor(&RoutingProtocol::m_hopCountAlpha),
                          MakeDoubleChecker<double>(0.0, 0.99))
            .AddAttribute("EnableProactive", "Master switch for proactive ants + diffusion.",
                          BooleanValue(true),
                          MakeBooleanAccessor(&RoutingProtocol::m_enableProactive),
                          MakeBooleanChecker())
            .AddAttribute(
                "EnableDiffusion", "Hello pheromone adverts + virtual table.", BooleanValue(true),
                MakeBooleanAccessor(&RoutingProtocol::m_enableDiffusion), MakeBooleanChecker())
            .AddAttribute("EnableReactive",
                          "Reactive forward ants ([1] §3.1 route discovery). Off "
                          "removes the only source of regular pheromone, so data "
                          "for an unknown destination stays queued — an ablation "
                          "switch, not an operating mode.",
                          BooleanValue(true),
                          MakeBooleanAccessor(&RoutingProtocol::m_enableReactive),
                          MakeBooleanChecker())
            .AddAttribute("EnableRepair",
                          "Local repair ants after a link break ([1] §3.5). Off "
                          "leaves reconvergence to a fresh reactive discovery.",
                          BooleanValue(true), MakeBooleanAccessor(&RoutingProtocol::m_enableRepair),
                          MakeBooleanChecker())
            .AddAttribute("EnableLinkFail",
                          "Link-failure notifications ([1] §3.5). Off suppresses "
                          "only the outbound note; local pruning and the pending "
                          "queue release still run.",
                          BooleanValue(true),
                          MakeBooleanAccessor(&RoutingProtocol::m_enableLinkFail),
                          MakeBooleanChecker())
            .AddAttribute("DeferRepairNote",
                          "Hold back the link-failure note for a destination under "
                          "local repair until the repair has failed ([1] §3.4, #1465). "
                          "Default off: the note goes out with the repair ant. "
                          "Read when the routing logic is created.",
                          BooleanValue(false),
                          MakeBooleanAccessor(&RoutingProtocol::m_deferRepairNote),
                          MakeBooleanChecker())
            .AddAttribute("P2pHelloEvery",
                          "On point-to-point interfaces (ISLs), send a hello only every "
                          "this many hello ticks (#204). Above 1, an interface that is up "
                          "refreshes its known peers' liveness on every tick, as a hello "
                          "would. "
                          "1 = every tick (default, the old behaviour). Use it only "
                          "where an ISL failure takes the interface down (Ipv4::SetDown): "
                          "a link that silently drops while up would stay alive.",
                          UintegerValue(1), MakeUintegerAccessor(&RoutingProtocol::m_p2pHelloEvery),
                          MakeUintegerChecker<uint32_t>(1))
            .AddAttribute("EnableDirectedReactive",
                          "Steer a reactive forward ant along the diffused virtual "
                          "gradient (ADR-0007) instead of broadcasting, when the "
                          "regular table has no entry. Default off: this is the "
                          "A/B arm against stock [1] §3.1 flooding.",
                          BooleanValue(false),
                          MakeBooleanAccessor(&RoutingProtocol::m_enableDirectedReactive),
                          MakeBooleanChecker())
            .AddAttribute("ShareKinematics",
                          "Put this node's position and velocity (from its "
                          "MobilityModel) on its hellos, and keep what neighbours' "
                          "hellos say (ADR-0025, #573). Adds 25 bytes to each "
                          "hello. Default off; on its own it changes no routing "
                          "decision. Link-lifetime prediction (#574) reads it.",
                          BooleanValue(false),
                          MakeBooleanAccessor(&RoutingProtocol::m_shareKinematics),
                          MakeBooleanChecker())
            .AddAttribute("EnableLinkLifetime",
                          "Discount next hops whose link is predicted to break soon "
                          "(#574): pheromone x min(1, LET / LinkLifetimeHorizon), "
                          "floored at LinkLifetimeFloor, for next-hop choice only. "
                          "LET from both nodes' kinematics (implies ShareKinematics). "
                          "Default off.",
                          BooleanValue(false),
                          MakeBooleanAccessor(&RoutingProtocol::m_enableLinkLifetime),
                          MakeBooleanChecker())
            .AddAttribute("LinkLifetimeRange",
                          "Radio range (m) the link-lifetime prediction assumes (#574). "
                          "Set it to the scenario's range.",
                          DoubleValue(250.0),
                          MakeDoubleAccessor(&RoutingProtocol::m_linkLifetimeRange),
                          MakeDoubleChecker<double>(0.0))
            .AddAttribute("LinkLifetimeHorizon",
                          "Predicted link lifetime (s) at or above which a next hop is "
                          "not discounted (#574).",
                          DoubleValue(3.0),
                          MakeDoubleAccessor(&RoutingProtocol::m_linkLifetimeHorizon),
                          MakeDoubleChecker<double>(0.0))
            .AddAttribute(
                "LinkLifetimeFloor", "Smallest weight a link predicted to break keeps (#574).",
                DoubleValue(0.05), MakeDoubleAccessor(&RoutingProtocol::m_linkLifetimeFloor),
                MakeDoubleChecker<double>(0.0, 1.0))
            .AddAttribute("EnableQuietMode",
                          "Back proactive ants off on a stable route (#571): a "
                          "destination whose best next hop and pheromone do not change "
                          "is probed every QuietBackoffFactor^k rounds, up to "
                          "QuietMaxBackoff; any route change or neighbour event resets "
                          "it. Default on since v2.3.0 (the v2.3.0 campaign).",
                          BooleanValue(true),
                          MakeBooleanAccessor(&RoutingProtocol::m_enableQuietMode),
                          MakeBooleanChecker())
            .AddAttribute("QuietTolerance",
                          "Relative pheromone change that still counts as a stable "
                          "route (#571).",
                          DoubleValue(0.2), MakeDoubleAccessor(&RoutingProtocol::m_quietTolerance),
                          MakeDoubleChecker<double>(0.0))
            .AddAttribute("QuietBackoffFactor",
                          "Geometric growth of the quiet-mode back-off (#571).", DoubleValue(2.0),
                          MakeDoubleAccessor(&RoutingProtocol::m_quietBackoffFactor),
                          MakeDoubleChecker<double>(1.0))
            .AddAttribute(
                "QuietMaxBackoff", "Longest quiet-mode back-off, in proactive rounds (#571).",
                UintegerValue(8), MakeUintegerAccessor(&RoutingProtocol::m_quietMaxBackoff),
                MakeUintegerChecker<uint32_t>(1))
            .AddAttribute(
                "EnableAdaptiveEvaporation",
                "Make each destination's evaporation rate follow its route churn (#572): decay x "
                "clamp(churn / AdaptiveEvapRefChurn, AdaptiveEvapMin, AdaptiveEvapMax), churn = "
                "smoothed best-next-hop changes per second. Default off.",
                BooleanValue(false),
                MakeBooleanAccessor(&RoutingProtocol::m_enableAdaptiveEvaporation),
                MakeBooleanChecker())
            .AddAttribute(
                "AdaptiveEvapRefChurn",
                "Churn (best-hop changes/s) at which the fixed evaporation rate applies (#572).",
                DoubleValue(0.1), MakeDoubleAccessor(&RoutingProtocol::m_adaptiveEvapRefChurn),
                MakeDoubleChecker<double>(0.0))
            .AddAttribute("AdaptiveEvapMin",
                          "Slowest adaptive decay, as a multiple of the fixed rate (#572).",
                          DoubleValue(0.25),
                          MakeDoubleAccessor(&RoutingProtocol::m_adaptiveEvapMin),
                          MakeDoubleChecker<double>(0.0))
            .AddAttribute("AdaptiveEvapMax",
                          "Fastest adaptive decay, as a multiple of the fixed rate (#572).",
                          DoubleValue(4.0), MakeDoubleAccessor(&RoutingProtocol::m_adaptiveEvapMax),
                          MakeDoubleChecker<double>(0.0))
            .AddAttribute("AdaptiveEvapTau", "Time constant (s) of the churn estimate (#572).",
                          DoubleValue(10.0),
                          MakeDoubleAccessor(&RoutingProtocol::m_adaptiveEvapTau),
                          MakeDoubleChecker<double>(0.0))
            .AddAttribute("DeterministicMath",
                          "Compute every pow/exp behind a routing decision (evaporation, "
                          "selection weights, quiet-mode back-off, churn EWMA, the classic "
                          "metric) with swarm-core's deterministic det::pow/det::exp instead "
                          "of the libm, so native and WebAssembly builds agree bit for bit "
                          "(AHN-001, #1294). Default on.",
                          BooleanValue(true),
                          MakeBooleanAccessor(&RoutingProtocol::m_deterministicMath),
                          MakeBooleanChecker())
            .AddAttribute("ProactiveBroadcastProb",
                          "Per-hop explore-broadcast probability for proactive ants.",
                          DoubleValue(0.1),
                          MakeDoubleAccessor(&RoutingProtocol::m_proactiveBroadcastProb),
                          MakeDoubleChecker<double>())
            .AddAttribute("ProactiveVirtualMargin",
                          "Fraction by which the best virtual pheromone must "
                          "exceed the best regular pheromone before a proactive "
                          "forward ant is actually sent. Ducatelle 2007 thesis: "
                          "\"only if the best virtual pheromone is significantly "
                          "better (in our experiments: at least 10% better) than "
                          "the best regular pheromone, a proactive forward ant is "
                          "sent out\". 0 disables the gate (send every tick, "
                          "pre-#180 behaviour) and is the DEFAULT: the thesis's "
                          "0.10 was measured harmful (#180) because the gate "
                          "compares a bootstrapped virtual estimate against a "
                          "measured regular one, suppressing ~all maintenance and "
                          "tripling reactive rediscovery. Do not raise it without "
                          "re-deriving the condition first.",
                          DoubleValue(0.0),
                          MakeDoubleAccessor(&RoutingProtocol::m_proactiveVirtualMargin),
                          MakeDoubleChecker<double>(0.0))
            .AddAttribute("MaxHelloAdverts",
                          "Diffusion advert cap k: at most this many destinations "
                          "per hello ant (#186). Ducatelle 2007 thesis: \"k is "
                          "normally kept on 10\"; its section 5.3.4 sweeps "
                          "k = 0/2/5/10/20 and reports performance improving "
                          "monotonically with k. 0 sends no adverts. Bounded by "
                          "the wire format's 64-advert limit. Slots go to active "
                          "sessions first, then best pheromone (the thesis picks "
                          "at random; see docs/fidelity.md).",
                          UintegerValue(10),
                          MakeUintegerAccessor(&RoutingProtocol::m_maxHelloAdverts),
                          MakeUintegerChecker<uint32_t>(0, 64))
            .AddAttribute("SessionTtl",
                          "Seconds a data session stays active for proactive probing.",
                          DoubleValue(5.0), MakeDoubleAccessor(&RoutingProtocol::m_sessionTtl),
                          MakeDoubleChecker<double>())
            .AddAttribute("TxFailureThreshold",
                          "Consecutive MAC transmit-failures to the same next hop "
                          "before detector D treats the link as broken (issue #19 "
                          "debounce).",
                          UintegerValue(3),
                          MakeUintegerAccessor(&RoutingProtocol::m_txFailureThreshold),
                          MakeUintegerChecker<uint32_t>(1))
            .AddAttribute("EnableMacFailureDetector",
                          "Enable the WifiMac transmit-failure detector (ADR-0008 "
                          "detector D). The hello-timeout detector (A) always runs.",
                          BooleanValue(true),
                          MakeBooleanAccessor(&RoutingProtocol::m_enableMacFailureDetector),
                          MakeBooleanChecker())
            .AddAttribute("MaxReinjectPerPacket",
                          "Issue #386 remedy: caps how many times a single data "
                          "packet may be re-injected by the #46 MAC-failure "
                          "detector across its whole path (a packet tag carries "
                          "the count with the packet, so the cap is path-global, "
                          "not per-node). 0 = unlimited, the historical "
                          "behaviour, and the cap logic is unreachable. "
                          "Motivation: the #386 direct measurement — packets "
                          "are re-injected ~2.1-2.3 times on average and ~62% "
                          "of re-injections are of already-delivered packets. "
                          "The default is decided by the v1.5.0 sweep.",
                          UintegerValue(0),
                          MakeUintegerAccessor(&RoutingProtocol::m_maxReinjectPerPacket),
                          MakeUintegerChecker<uint32_t>())
            .AddAttribute("RepairWaitFactor",
                          "Local-repair wait as a multiple of the lost path's "
                          "estimated end-to-end delay ([1] section 3.5, D6).",
                          DoubleValue(5.0),
                          MakeDoubleAccessor(&RoutingProtocol::m_repairWaitFactor),
                          MakeDoubleChecker<double>())
            .AddAttribute("RepairTimeout",
                          "Flat local-repair wait (s) when the lost path has no "
                          "usable delay estimate.",
                          DoubleValue(1.0), MakeDoubleAccessor(&RoutingProtocol::m_repairTimeout),
                          MakeDoubleChecker<double>())
            .AddAttribute("HopTime",
                          "Fixed unloaded-hop reference time T_hop (s): weights "
                          "hop count against measured delay in the goodness "
                          "(T_d + h*T_hop)/2, and is the A2 fallback service "
                          "time. Default 3 ms, the value from the 2007 "
                          "Ducatelle thesis (#88); it was a provisional 50 ms "
                          "before that source was checked.",
                          DoubleValue(0.003), MakeDoubleAccessor(&RoutingProtocol::m_hopTime),
                          MakeDoubleChecker<double>(0.0))
            .AddAttribute("EnableMultipath",
                          "Multipath reactive setup (issue #96, [1] §3.1): admit "
                          "later same-generation reactive ants through the "
                          "AntAcceptanceFactor band instead of strict (src,seq) "
                          "dedup, laying down several good paths, and absorb "
                          "LinkFails while a usable alternate hop survives. "
                          "false = pre-#96 single-path setup.",
                          BooleanValue(true),
                          MakeBooleanAccessor(&RoutingProtocol::m_enableMultipath),
                          MakeBooleanChecker())
            .AddAttribute("AntAcceptanceFactor",
                          "Base multipath acceptance factor a1 (issue #96; [1] "
                          "§3.1 says 1.5, the 2007 thesis says its authors ran "
                          "0.9 — \"a1 is set quite low (to 0.9), in order to "
                          "only allow the best ants through\", lines 4655-4659, "
                          "which is the default on this #177 arm B branch). Used "
                          "only when EnableMultipath is on: a node forwards a "
                          "later same-generation reactive ant only if both its "
                          "hops and travel time are within this factor of the "
                          "best seen — unless its first hop is new, in which "
                          "case AntAcceptanceFactorNewHop applies. Higher admits "
                          "MORE copies (more multipath, up to a flood); no value "
                          "reproduces strict single-path dedup — use "
                          "EnableMultipath=false for that.",
                          DoubleValue(0.9),
                          MakeDoubleAccessor(&RoutingProtocol::m_antAcceptanceFactor),
                          // Lower bound relaxed from 1.0 for #177 arm B: a1 < 1
                          // is the thesis parameterisation, and is what makes
                          // the band suppress rather than admit.
                          MakeDoubleChecker<double>(0.0))
            .AddAttribute("AntAcceptanceFactorNewHop",
                          "Disjoint-path acceptance factor a2 (issue #177, 2007 "
                          "thesis lines 4667-4671: \"To boost the creation of "
                          "disjoint paths ... If this first hop is different "
                          "from those taken by previously accepted ants, we "
                          "apply a higher (less restrictive) acceptance factor "
                          "a2 ... (a2 was set to 2)\"). Applied in place of "
                          "AntAcceptanceFactor when the ant's first hop after "
                          "the source is one no previously accepted ant of that "
                          "route setup used. Keep >= AntAcceptanceFactor, or the "
                          "mechanism penalises disjointness instead of "
                          "rewarding it.",
                          DoubleValue(2.0),
                          MakeDoubleAccessor(&RoutingProtocol::m_antAcceptanceFactorNewHop),
                          MakeDoubleChecker<double>(0.0))
            .AddAttribute("LinkfailNotifyInterval",
                          "Minimum spacing (s) between LinkFail notifications "
                          "originated about the same destination (issue #20); "
                          "0 disables the cooldown.",
                          DoubleValue(5.0),
                          MakeDoubleAccessor(&RoutingProtocol::m_linkfailNotifyInterval),
                          MakeDoubleChecker<double>(0.0))
            .AddAttribute("QueueTimeout",
                          "How long a data packet may wait in the pending queue "
                          "for a route before being dropped (issue #21: the "
                          "paper's deliver-late vs discard trade; the #21 "
                          "frontier picked 3 s: delay99 7.6->2.1 s for "
                          "-2.4 pp PDR, still above AODV).",
                          TimeValue(Seconds(3)), MakeTimeAccessor(&RoutingProtocol::m_queueTimeout),
                          MakeTimeChecker())
            .AddAttribute("ReconvHoldCap",
                          "Issue #21 lever L2 (multipath drop-vs-late trade): "
                          "cap the total time a RECONV-held data packet (waiting "
                          "for a lost route to re-form) may wait since it first "
                          "entered the queue, bounded by QueueTimeout. RECONV "
                          "holds carry 60-71% of the delay-tail mass (#21 "
                          "attribution); capping them below the 3 s timeout "
                          "truncates delay99/jitter at a PDR cost (aged-out "
                          "packets become drops). Default 200 ms from the #309 "
                          "20-seed sweep, adopted by #371 for the v1.5.0 "
                          "re-baseline: beats AODV on every published metric "
                          "with a far smaller tail. The earlier 1 s (#103 A/B; "
                          "shipped v1.3.0-v1.4.0) was delivery-biased and off "
                          "the measured frontier. "
                          "0 = disabled (revert to QueueTimeout, pre-#103).",
                          TimeValue(Seconds(0.2)),
                          MakeTimeAccessor(&RoutingProtocol::m_reconvHoldCap), MakeTimeChecker())
            .AddAttribute("RepairHoldCap",
                          "Issue #21 lever L2: same cap for REPAIR-held packets "
                          "(re-injected after a MAC transmit failure while local "
                          "repair runs). REPAIR holds are mostly near-zero already "
                          "(immediate flush when an alternate survives), so this "
                          "is secondary to ReconvHoldCap. 0 = disabled.",
                          TimeValue(Seconds(0)),
                          MakeTimeAccessor(&RoutingProtocol::m_repairHoldCap), MakeTimeChecker())
            .AddAttribute("ReactiveRetryInterval",
                          "How often to re-flood a reactive forward ant for "
                          "destinations that still have data waiting in the "
                          "pending queue but no route (issue #21). The core's "
                          "data-driven retry only fires when a data packet "
                          "arrives (~1 pkt/s at paper CBR), so a lost first "
                          "re-discovery attempt otherwise waits a full second — "
                          "the reconvergence hold that dominates the delay/jitter "
                          "tail. This timer retries independently; 0 disables it "
                          "(pre-#21 behaviour).",
                          TimeValue(Seconds(0.25)),
                          MakeTimeAccessor(&RoutingProtocol::m_reactiveRetryInterval),
                          MakeTimeChecker())
            .AddAttribute("EnableRetryBudget",
                          "Limit the ReactiveRetryInterval retries in the core (#760, "
                          "#919): one budget per destination shared with the data path, "
                          "starting at RetryInitialInterval, doubling up to the core's "
                          "1 s, and held back by another node's reactive ant for the "
                          "same destination. Default off: every timer tick retries.",
                          BooleanValue(false),
                          MakeBooleanAccessor(&RoutingProtocol::m_enableRetryBudget),
                          MakeBooleanChecker())
            .AddAttribute(
                "RetryInitialInterval",
                "First wait (s) of the retry budget (EnableRetryBudget); 0: every tick retries.",
                DoubleValue(0.25), MakeDoubleAccessor(&RoutingProtocol::m_retryInitialInterval),
                MakeDoubleChecker<double>(0.0))
            .AddAttribute("MacServiceAlpha",
                          "EWMA weight of the previous estimate when smoothing "
                          "the measured per-packet MAC service time (issue #68; "
                          "the paper-family smoothing coefficient, cf. #70).",
                          DoubleValue(0.7), MakeDoubleAccessor(&RoutingProtocol::m_macServiceAlpha),
                          MakeDoubleChecker<double>(0.0, 1.0))
            .AddAttribute("EnableMacMetric",
                          "Congestion-aware per-hop cost (item 10/A2): forward ants "
                          "record (MAC-queue+1)*hop-time instead of wall-clock "
                          "transit, so paths shift off loaded nodes.",
                          BooleanValue(false),
                          MakeBooleanAccessor(&RoutingProtocol::m_enableMacMetric),
                          MakeBooleanChecker())
            .AddAttribute("LinkMetric",
                          "Link metric, by its core registry name (#144): \"classic\" "
                          "(delay + hops, [1] eq. 2; the default) or \"sinr\" (the 2007 "
                          "thesis's SINR metric, eq. 4.11, #181). An unknown name is a "
                          "fatal configuration error.",
                          StringValue("classic"),
                          MakeStringAccessor(&RoutingProtocol::m_linkMetric), MakeStringChecker())
            .AddAttribute("SinrCriticalDb",
                          "SINR metric only (#181): a link whose SINR is at or below this "
                          "(dB) costs SinrPenaltyCost hops instead of one (thesis SINR_c).",
                          DoubleValue(17.0), MakeDoubleAccessor(&RoutingProtocol::m_sinrCriticalDb),
                          MakeDoubleChecker<double>())
            .AddAttribute("SinrPenaltyCost",
                          "SINR metric only (#181): the cost of a link at or below "
                          "SinrCriticalDb, in hops (thesis c_const).",
                          DoubleValue(3.0), MakeDoubleAccessor(&RoutingProtocol::m_sinrPenaltyCost),
                          MakeDoubleChecker<double>(1.0))
            .AddTraceSource("Tx",
                            "An ant control packet was put on the medium by this "
                            "node (type, direction, broadcast).",
                            MakeTraceSourceAccessor(&RoutingProtocol::m_txAntTrace),
                            "ns3::anthocnet::RoutingProtocol::AntTxCallback")
            .AddTraceSource("Rx",
                            "A non-duplicate ant control packet was received and "
                            "processed (type, direction).",
                            MakeTraceSourceAccessor(&RoutingProtocol::m_rxAntTrace),
                            "ns3::anthocnet::RoutingProtocol::AntRxCallback")
            .AddTraceSource("StrayAnt",
                            "An ant for this node arrived over another link than the one "
                            "its destination address belongs to and is dropped (#1420): its "
                            "type and direction, and the interface it arrived on.",
                            MakeTraceSourceAccessor(&RoutingProtocol::m_strayAntTrace),
                            "ns3::anthocnet::RoutingProtocol::StrayAntCallback")
            .AddTraceSource("IcmpError",
                            "This node met an ICMP error to send or to relay (#1421): "
                            "its destination, whether it is relayed, and whether it got "
                            "a route. Fires in every IcmpErrorRouting mode.",
                            MakeTraceSourceAccessor(&RoutingProtocol::m_icmpErrorTrace),
                            "ns3::anthocnet::RoutingProtocol::IcmpErrorCallback")
            .AddTraceSource("MacReinject",
                            "A MAC retry-limit-dropped data packet was "
                            "re-injected into the pending queue (#46/#386). "
                            "Fired once per re-injection, immediately before "
                            "Enqueue; the packet is the queued form (UDP "
                            "header + payload, no IP header).",
                            MakeTraceSourceAccessor(&RoutingProtocol::m_macReinjectTrace),
                            "ns3::anthocnet::RoutingProtocol::MacReinjectCallback")
            .AddTraceSource("MacReinjectSkip",
                            "A MAC retry-limit-dropped data packet hit the "
                            "MaxReinjectPerPacket cap and was NOT re-injected "
                            "(#402): the MAC drop is terminal. Fired at the "
                            "cap early-return; same packet form as "
                            "MacReinject (UDP header + payload, no IP "
                            "header). Never fires at the default cap 0.",
                            MakeTraceSourceAccessor(&RoutingProtocol::m_macReinjectSkipTrace),
                            "ns3::anthocnet::RoutingProtocol::MacReinjectCallback");
    return tid;
}

// --- observability: forward core events to ns-3 trace sources (item 15) ------

void RoutingProtocol::onAntSent(::anthocnet::core::AntType type,
                                ::anthocnet::core::AntDirection dir, bool broadcast) {
    m_txAntTrace(static_cast<uint8_t>(type), static_cast<uint8_t>(dir), broadcast);
}

void RoutingProtocol::onAntReceived(::anthocnet::core::AntType type,
                                    ::anthocnet::core::AntDirection dir) {
    m_rxAntTrace(static_cast<uint8_t>(type), static_cast<uint8_t>(dir));
}

// swarm-core's events go to the base's observer: its trace sources
// (RouteChanged, ControlTx, ControlRx, DataDecision, StateSize) and counters.
void RoutingProtocol::onRouteChanged(::anthocnet::core::NodeAddress dest,
                                     ::anthocnet::core::NodeAddress nb, bool added) {
    Observer().onRouteChanged(dest, nb, added);
}

void RoutingProtocol::onControlSent(uint8_t kind, bool broadcast, uint32_t bytes) {
    Observer().onControlSent(kind, broadcast, bytes);
}

void RoutingProtocol::onControlReceived(uint8_t kind, uint32_t bytes) {
    Observer().onControlReceived(kind, bytes);
}

void RoutingProtocol::onDataDecision(::anthocnet::core::NodeAddress dest,
                                     ::anthocnet::core::RouteAction action) {
    Observer().onDataDecision(dest, action);
}

void RoutingProtocol::onStateSize(uint32_t entries, uint32_t bytes) {
    Observer().onStateSize(entries, bytes);
}

std::string RoutingProtocol::GetKindName(uint8_t kind) {
    const char* name = ::anthocnet::core::findKindName(kind);
    return name ? std::string(name) : std::to_string(kind);
}

void RoutingProtocol::GetPheromoneDiag(Ipv4Address dest, Ipv4Address neighbor, double& regular,
                                       double& virt) const {
    regular = 0.0;
    virt = 0.0;
    if (!m_logic) return;
    const NodeAddress d = ToCore(dest);
    const NodeAddress n = ToCore(neighbor);
    regular = m_logic->table().getPheromoneRegular(d, n);
    virt = m_logic->table().getPheromoneVirtual(d, n);
}

// --- item 10/A2: MAC congestion signals (core::ILinkState) ------------------

int RoutingProtocol::macQueueLength(NodeAddress nextHop) const {
    // Wifi regime: packets backlogged at the wifi MAC across all access
    // categories — the queue a newly-forwarded packet would wait behind.
    // Summed over the per-AC txop queues (unified since ns-3.36, the CI-matrix
    // floor). Single radio: every next hop shares this one MAC queue, so the
    // per-next-hop parameter (#206) is ignored — and preferred where it
    // exists, keeping pre-#206 wifi behaviour byte-identical.
    if (m_wifiMac) {
        uint32_t total = 0;
        // AC_BE_NQOS is essential: a non-QoS mac (AdhocWifiMac, the MANET
        // default) keeps its single DCF queue under AC_BE_NQOS, not AC_BE —
        // without it GetTxopQueue returns nullptr and the backlog always reads
        // 0, so the whole A2 signal was silently absent (issue #73).
        for (AcIndex ac : {AC_BE_NQOS, AC_BE, AC_BK, AC_VI, AC_VO}) {
            Ptr<WifiMacQueue> q = m_wifiMac->GetTxopQueue(ac);
            if (q) total += q->GetNPackets();
        }
        return static_cast<int>(total);
    }
    // p2p/ISL regime (#206): the backlog lives in the per-interface device
    // transmit queue. A named next hop reads the one queue the packet would
    // wait in; kInvalidAddress means no single outgoing interface (broadcast,
    // or the path's terminal) — aggregate across them, per the ILinkState
    // contract.
    if (m_txQueues.empty()) return 0;
    if (nextHop == kInvalidAddress) {
        uint32_t total = 0;
        for (const auto& kv : m_txQueues) {
            if (kv.second.queue) total += kv.second.queue->GetNPackets();
        }
        return static_cast<int>(total);
    }
    if (m_ifaces.empty()) return 0;  // ResolveNextHop needs an iface
    Ipv4Address gateway;
    Ptr<NetDevice> dev;
    uint32_t iface = 0;
    ResolveNextHop(nextHop, gateway, dev, iface);
    const auto it = m_txQueues.find(iface);
    if (it == m_txQueues.end() || !it->second.queue) return 0;
    return static_cast<int>(it->second.queue->GetNPackets());
}

::anthocnet::core::Time RoutingProtocol::macServiceTime(NodeAddress nextHop) const {
    // Wifi regime (issue #68): EWMA of inter-ack spacing sampled while the MAC
    // queue stayed backlogged, so contention and retransmissions are included
    // but queue wait is not — (Q+1)*T̂_mac must not double-count the queue.
    // 0 until the first sample; the core then falls back to the unloaded
    // reference hop time (ILinkState contract).
    if (m_wifiMac || m_txQueues.empty()) return m_macServiceEwmaSec;
    // p2p/ISL regime (#206): per-interface inter-dequeue EWMA — serialisation
    // only, never propagation (an ISL's 3-18 ms is real delay but not
    // congestion; folding it in would swamp the signal's dynamic range).
    if (nextHop != kInvalidAddress) {
        if (m_ifaces.empty()) return 0.0;
        Ipv4Address gateway;
        Ptr<NetDevice> dev;
        uint32_t iface = 0;
        ResolveNextHop(nextHop, gateway, dev, iface);
        const auto it = m_txQueues.find(iface);
        return it != m_txQueues.end() ? it->second.ewmaSec : 0.0;
    }
    // Aggregate (broadcast / terminal): mean of the sampled interfaces, 0 (=
    // fall back to the unloaded reference) when none has a sample yet.
    double sum = 0.0;
    int n = 0;
    for (const auto& kv : m_txQueues) {
        if (kv.second.ewmaSec > 0.0) {
            sum += kv.second.ewmaSec;
            ++n;
        }
    }
    return n > 0 ? sum / n : 0.0;
}

void RoutingProtocol::TxDequeueTrace(RoutingProtocol* self, uint32_t interface,
                                     Ptr<const Packet> p) {
    self->NotifyTxDequeue(interface, p);
}

void RoutingProtocol::NotifyTxDequeue(uint32_t interface, Ptr<const Packet>) {
    // A valid pure-service sample is the spacing between two consecutive
    // dequeues during which the queue never emptied — the device pulls the
    // next packet the moment the previous one finishes serialising, so that
    // spacing IS the per-packet service time (and never includes propagation:
    // the sender does not wait for it). Mirrors NotifyAckedMpdu.
    auto it = m_txQueues.find(interface);
    if (it == m_txQueues.end()) return;
    TxQueueState& st = it->second;
    const Time now = Simulator::Now();
    if (st.backlogAtLastDequeue && st.lastDequeue.IsStrictlyPositive()) {
        const double sample = (now - st.lastDequeue).GetSeconds();
        if (sample > 0.0) {
            st.ewmaSec = st.ewmaSec > 0.0
                             ? m_macServiceAlpha * st.ewmaSec + (1.0 - m_macServiceAlpha) * sample
                             : sample;
        }
    }
    st.lastDequeue = now;
    st.backlogAtLastDequeue = st.queue && st.queue->GetNPackets() > 0;
}

void RoutingProtocol::NotifyAckedMpdu(Ptr<const WifiMpdu>) {
    // A valid pure-service sample is the spacing between two consecutive
    // successful transmissions during which the MAC never idled — i.e. the
    // queue was still non-empty at the previous ack.
    const Time now = Simulator::Now();
    if (m_backlogAtLastAck && m_lastAckTime.IsStrictlyPositive()) {
        const double sample = (now - m_lastAckTime).GetSeconds();
        if (sample > 0.0) {
            m_macServiceEwmaSec =
                m_macServiceEwmaSec > 0.0
                    ? m_macServiceAlpha * m_macServiceEwmaSec + (1.0 - m_macServiceAlpha) * sample
                    : sample;
        }
    }
    m_lastAckTime = now;
    m_backlogAtLastAck = macQueueLength(kInvalidAddress) > 0;
}

// --- lifecycle --------------------------------------------------------------

void RoutingProtocol::SetIpv4(Ptr<Ipv4> ipv4) {
    NS_ASSERT(ipv4);
    m_ipv4 = ipv4;
    SwarmRoutingBase::SetIpv4(ipv4);
}

void RoutingProtocol::DoInitialize() {
    m_config.alpha = m_alpha;
    m_config.betaAnts = m_betaAnts;
    m_config.betaData = m_betaData;
    m_config.gamma = m_gamma;
    m_config.hopCountAlpha = m_hopCountAlpha;
    m_config.enableProactive = m_enableProactive;
    m_config.enableDiffusion = m_enableDiffusion;
    m_config.enableReactive = m_enableReactive;
    m_config.enableRepair = m_enableRepair;
    m_config.enableLinkFail = m_enableLinkFail;
    m_config.deferRepairNote = m_deferRepairNote;
    m_config.enableDirectedReactive = m_enableDirectedReactive;
    m_config.shareKinematics = m_shareKinematics;
    m_config.enableLinkLifetime = m_enableLinkLifetime;
    m_config.linkLifetimeRange = m_linkLifetimeRange;
    m_config.linkLifetimeHorizon = m_linkLifetimeHorizon;
    m_config.linkLifetimeFloor = m_linkLifetimeFloor;
    m_config.enableRetryBudget = m_enableRetryBudget;
    m_config.retryInitialInterval = m_retryInitialInterval;
    m_config.enableQuietMode = m_enableQuietMode;
    m_config.quietTolerance = m_quietTolerance;
    m_config.quietBackoffFactor = m_quietBackoffFactor;
    m_config.quietMaxBackoff = static_cast<int>(m_quietMaxBackoff);
    m_config.enableAdaptiveEvaporation = m_enableAdaptiveEvaporation;
    m_config.adaptiveEvapRefChurn = m_adaptiveEvapRefChurn;
    m_config.adaptiveEvapMin = m_adaptiveEvapMin;
    m_config.adaptiveEvapMax = m_adaptiveEvapMax;
    m_config.adaptiveEvapTau = m_adaptiveEvapTau;
    m_config.deterministicMath = m_deterministicMath;
    m_config.proactiveBroadcastProb = m_proactiveBroadcastProb;
    m_config.proactiveVirtualMargin = m_proactiveVirtualMargin;
    m_config.maxHelloAdverts = m_maxHelloAdverts;
    m_config.sessionTtl = m_sessionTtl;
    m_config.helloInterval = m_helloInterval.GetSeconds();
    m_config.proactiveInterval = m_proactiveInterval.GetSeconds();
    m_config.txFailureThreshold = static_cast<int>(m_txFailureThreshold);
    m_config.repairWaitFactor = m_repairWaitFactor;
    m_config.repairTimeout = m_repairTimeout;
    m_config.hopTimeSec = m_hopTime;
    m_config.enableMultipath = m_enableMultipath;
    m_config.antAcceptanceFactor = m_antAcceptanceFactor;
    m_config.antAcceptanceFactorNewHop = m_antAcceptanceFactorNewHop;
    m_config.linkfailNotifyInterval = m_linkfailNotifyInterval;
    m_config.enableMacMetric = m_enableMacMetric;
    // The pending queue is the base's DeferredPacketQueue (S10b of #1019),
    // configured as AntHocNet's RequestQueue was: QueueTimeout re-armed at
    // each enqueue, the per-reason caps (#21), and no purge on a timer, so an
    // expired packet is dropped when the queue is next used, as before.
    // Issue #21 L2: per-reason hold caps (default 0 == disabled). SETUP stays
    // uncapped on QueueTimeout; only the tail-dominant RECONV/REPAIR holds cap.
    ConfigurePendingQueue(*GetDeferredQueue(), m_queueTimeout, m_reconvHoldCap, m_repairHoldCap);
    SetAttribute("PeriodicPurge", BooleanValue(false));
    // The ControlTx/ControlRx kind names, for the base's GetKindName (#917).
    SetKindNames(GetTypeId(), ::anthocnet::core::kControlKindNames);
    SwarmRoutingBase::DoInitialize();
}

void RoutingProtocol::DoDispose() {
    m_ipv4 = nullptr;
    m_ifaces.clear();
    m_logic.reset();
    SwarmRoutingBase::DoDispose();  // closes the control sockets
}

// --- shutdown, crash, restart (#974) -----------------------------------------

// A leaving node sends nothing: the papers describe no message for it, and a
// neighbour finds out as it does for any lost link, by the missing hellos or a
// failed transmission (docs/fidelity.md, "Known deviations").
void RoutingProtocol::DoNodeShutdown() {
    ++m_downs;
    // Without the observer: a trace sink that hears of it could start the node
    // before the base has finished taking it down, which would leave it down with
    // its timers running. DoNodeStart reports the empty tables.
    if (m_logic) m_logic->setObserver(nullptr);
    Forget();
    if (m_logic) m_logic->setObserver(this);
}

void RoutingProtocol::DoNodeCrash() { DoNodeShutdown(); }

void RoutingProtocol::DoNodeStart() {
    // Again: the MAC and the PHY may have reported something meanwhile, and the
    // core's evaporation counts from here.
    Forget();
    m_startEvent = Simulator::GetEventCount();
    if (m_logic) StartTimers();
}

void RoutingProtocol::Forget() {
    m_helloTimer.Cancel();
    m_proactiveTimer.Cancel();
    m_reactiveRetryTimer.Cancel();
    m_started = false;
    m_helloTicks = 0;
    m_ifaceNeighbors.clear();
    m_everRouted.clear();
    m_rxSinrByUid.clear();
    m_rxSinrIndex.clear();
    m_neighborSinrDb.clear();
    m_macServiceEwmaSec = 0.0;
    m_lastAckTime = Time();
    m_backlogAtLastAck = false;
    for (auto& kv : m_txQueues) {
        const Ptr<Queue<Packet>> queue = kv.second.queue;
        kv.second = TxQueueState();
        kv.second.queue = queue;  // the device's, read as long as it is up
    }
    if (m_logic) m_logic->reset();  // last: it reports to the trace sinks
}

void RoutingProtocol::StartTimers() {
    // A node that is down gets its timers from DoNodeStart, not from an
    // interface that comes up before it.
    if (m_started || IsDown()) return;
    m_started = true;

    m_helloTimer.SetFunction(&RoutingProtocol::HelloTimerExpire, this);
    m_proactiveTimer.SetFunction(&RoutingProtocol::ProactiveTimerExpire, this);
    // #496: desynchronise the nodes' timers (all nodes Start() at t~0).
    m_helloTimer.Schedule(TimerDelay(m_helloInterval, true));
    m_proactiveTimer.Schedule(TimerDelay(m_proactiveInterval, true));

    // Issue #21: drive re-discovery for held data at a sub-second cadence
    // (0 disables). Off the data-packet path, so a broken route re-forms
    // without waiting for the next CBR packet to trigger the retry.
    if (m_reactiveRetryInterval.IsStrictlyPositive()) {
        m_reactiveRetryTimer.SetFunction(&RoutingProtocol::ReactiveRetryTimerExpire, this);
        m_reactiveRetryTimer.Schedule(m_reactiveRetryInterval);
    }
}

// --- interface notifications ------------------------------------------------

// --- #181: per-neighbour SINR from the wifi PHY (core::ILinkQuality) ---------

namespace {

/// What the monitor trace hands over, picked out by type: the received packet
/// and its signal/noise. The trace's argument list has changed across ns-3
/// releases, so PhySniffer takes it from WifiPhy::MonitorSnifferRxCallback
/// rather than spelling it out, and keeps only these two.
struct SniffSample {
    Ptr<const Packet> packet;
    double sinrDb = std::numeric_limits<double>::quiet_NaN();
};
inline void Pick(SniffSample& s, Ptr<const Packet> p) { s.packet = p; }
inline void Pick(SniffSample& s, const SignalNoiseDbm& sn) {
    // ns-3 sets noise = rx power / SNR, where the SNR includes interference
    // (PhyEntity::GetReceptionStatus), so signal - noise is the SINR in dB.
    s.sinrDb = sn.signal - sn.noise;
}
template <typename T>
inline void Pick(SniffSample&, const T&) {}

template <typename Fn>
struct PhySniffer;
template <typename... A>
struct PhySniffer<void (*)(A...)> {
    static void Fire(RoutingProtocol* rp, A... args) {
        SniffSample s;
        (Pick(s, args), ...);
        if (s.packet) rp->NotifyPhyRxSinr(s.packet, s.sinrDb);
    }
    static void Connect(Ptr<WifiPhy> phy, RoutingProtocol* rp) {
        phy->TraceConnectWithoutContext("MonitorSnifferRx", MakeBoundCallback(&Fire, rp));
    }
};

/// How many recent MPDUs to remember. The ant is handed to the socket in the
/// same simulated instant its frame is received, so a short window is enough.
constexpr std::size_t kSinrWindow = 64;

}  // namespace

void RoutingProtocol::NotifyPhyRxSinr(Ptr<const Packet> packet, double sinrDb) {
    const uint64_t uid = packet->GetUid();
    m_rxSinrByUid.emplace_back(uid, sinrDb);
    auto& indexed = m_rxSinrIndex[uid];
    indexed.first = sinrDb;  // the newest sample of a UID wins, as the scan did
    ++indexed.second;
    if (m_rxSinrByUid.size() > kSinrWindow) {
        auto it = m_rxSinrIndex.find(m_rxSinrByUid.front().first);
        if (--it->second.second == 0) m_rxSinrIndex.erase(it);
        m_rxSinrByUid.pop_front();
    }
}

double RoutingProtocol::sinrDbFrom(NodeAddress neighbor) const {
    auto it = m_neighborSinrDb.find(neighbor);
    return it == m_neighborSinrDb.end() ? std::numeric_limits<double>::quiet_NaN() : it->second;
}

double RoutingProtocol::residualEnergyFraction() const {
    return m_energyProbe.IsNull() ? std::numeric_limits<double>::quiet_NaN() : m_energyProbe();
}

// --- #573: own position and velocity (core::IKinematics, ADR-0025) ----------

bool RoutingProtocol::self(::anthocnet::core::Kinematics& out) const {
    Ptr<Node> node = GetObject<Node>();
    Ptr<MobilityModel> mobility = node ? node->GetObject<MobilityModel>() : nullptr;
    if (!mobility) return false;  // absent, not the origin
    const Vector p = mobility->GetPosition();
    const Vector v = mobility->GetVelocity();
    out = ::anthocnet::core::Kinematics{p.x, p.y, p.z, v.x, v.y, v.z};
    return true;
}

void RoutingProtocol::NotifyInterfaceUp(uint32_t interface) {
    // The base opens this interface's control sockets (one on the unicast
    // address, one on the subnet broadcast; the same checks as below).
    SwarmRoutingBase::NotifyInterfaceUp(interface);
    Ptr<Ipv4L3Protocol> l3 = m_ipv4->GetObject<Ipv4L3Protocol>();
    if (l3->GetNAddresses(interface) == 0) return;
    Ipv4InterfaceAddress iface = m_ipv4->GetAddress(interface, 0);
    if (iface.GetLocal() == Ipv4Address("127.0.0.1")) return;

    // Create the core logic on the first real interface, keyed by its address.
    if (!m_logic) {
        m_config.alpha = m_alpha;
        m_config.betaAnts = m_betaAnts;
        m_config.betaData = m_betaData;
        m_config.gamma = m_gamma;
        m_config.hopCountAlpha = m_hopCountAlpha;
        m_config.enableProactive = m_enableProactive;
        m_config.enableDiffusion = m_enableDiffusion;
        m_config.enableReactive = m_enableReactive;
        m_config.enableRepair = m_enableRepair;
        m_config.enableLinkFail = m_enableLinkFail;
        m_config.deferRepairNote = m_deferRepairNote;
        m_config.enableDirectedReactive = m_enableDirectedReactive;
        m_config.shareKinematics = m_shareKinematics;
        m_config.enableLinkLifetime = m_enableLinkLifetime;
        m_config.linkLifetimeRange = m_linkLifetimeRange;
        m_config.linkLifetimeHorizon = m_linkLifetimeHorizon;
        m_config.linkLifetimeFloor = m_linkLifetimeFloor;
        m_config.enableRetryBudget = m_enableRetryBudget;
        m_config.retryInitialInterval = m_retryInitialInterval;
        m_config.enableQuietMode = m_enableQuietMode;
        m_config.quietTolerance = m_quietTolerance;
        m_config.quietBackoffFactor = m_quietBackoffFactor;
        m_config.quietMaxBackoff = static_cast<int>(m_quietMaxBackoff);
        m_config.enableAdaptiveEvaporation = m_enableAdaptiveEvaporation;
        m_config.adaptiveEvapRefChurn = m_adaptiveEvapRefChurn;
        m_config.adaptiveEvapMin = m_adaptiveEvapMin;
        m_config.adaptiveEvapMax = m_adaptiveEvapMax;
        m_config.adaptiveEvapTau = m_adaptiveEvapTau;
        m_config.deterministicMath = m_deterministicMath;
        m_config.proactiveBroadcastProb = m_proactiveBroadcastProb;
        m_config.proactiveVirtualMargin = m_proactiveVirtualMargin;
        m_config.maxHelloAdverts = m_maxHelloAdverts;
        m_config.sessionTtl = m_sessionTtl;
        m_config.helloInterval = m_helloInterval.GetSeconds();
        m_config.proactiveInterval = m_proactiveInterval.GetSeconds();
        m_config.txFailureThreshold = static_cast<int>(m_txFailureThreshold);
        m_config.repairWaitFactor = m_repairWaitFactor;
        m_config.repairTimeout = m_repairTimeout;
        m_config.hopTimeSec = m_hopTime;
        m_config.enableMultipath = m_enableMultipath;
        m_config.antAcceptanceFactor = m_antAcceptanceFactor;
        m_config.antAcceptanceFactorNewHop = m_antAcceptanceFactorNewHop;
        m_config.linkfailNotifyInterval = m_linkfailNotifyInterval;
        m_config.enableMacMetric = m_enableMacMetric;
        m_config.sinrCriticalDb = m_sinrCriticalDb;
        m_config.sinrPenaltyCost = m_sinrPenaltyCost;
        // #144: resolve the metric through the core registry; a typo must
        // never quietly run the classic metric instead.
        const ::anthocnet::core::ILinkMetric* metric =
            ::anthocnet::core::metrics::find(m_linkMetric);
        if (!metric) {
            NS_FATAL_ERROR("anthocnet: unknown LinkMetric \""
                           << m_linkMetric
                           << "\"; valid: " << ::anthocnet::core::metrics::registeredNames());
        }
        m_logic.reset(new ::anthocnet::core::AntRouterLogic(
            ToCore(iface.GetLocal()), m_config, Clock(), Rng(), metric, /*linkState*/ this,
            /*linkQuality*/ this));
        m_logic->setObserver(this);    // fan core events to the trace sources
        m_logic->setKinematics(this);  // ADR-0025; read only with ShareKinematics
        m_logic->setEnergy(this);      // #145; read only by the energy metric
    }

    // The base opened its control sockets above; keep the interface in
    // device order for SendAnt's fan-out (#362).
    ControlIface& ci = m_ifaces[l3->GetNetDevice(interface)->GetIfIndex()];
    ci.interface = interface;
    ci.address = iface;
    if (!ci.unicast) {  // #1080: unicast ants at the default TTL, see ControlIface
        ci.unicast = Socket::CreateSocket(GetObject<Node>(), UdpSocketFactory::GetTypeId());
        ci.unicast->SetRecvCallback(MakeCallback(&RoutingProtocol::RecvStrayAnt, this));
        ci.unicast->BindToNetDevice(l3->GetNetDevice(interface));
        ci.unicast->Bind(InetSocketAddress(Ipv4Address::GetAny(), ANT_PORT));
    }

    // ADR-0008 detector D: a failed unicast to a next hop is reported
    // immediately (NS-2 parity). The node's WifiLinkMonitor (swarm-core) reads
    // the WifiMac "DroppedMpdu" trace, and the base hands every retry-limit
    // drop to OnTxFailure (S10c of #1019, swarm-routing/ns3-swarm-core#128).
    // Installed here, with the first wifi interface, unless the node already
    // has one; the base connects to it (swarm-routing/ns3-swarm-core#171).
    // Only wifi devices have one; for others (e.g. SimpleNetDevice) detector A
    // (the hello-timeout maintenance tick) remains the sole, mandatory detector.
    Ptr<NetDevice> dev = l3->GetNetDevice(interface);
    Ptr<WifiNetDevice> wifi = dev ? dev->GetObject<WifiNetDevice>() : nullptr;
    if (wifi) {
        Ptr<Node> node = m_ipv4->GetObject<Node>();
        if (node && !node->GetObject<WifiLinkMonitor>()) {
            CreateObject<WifiLinkMonitor>()->Install(node);
        }
        Ptr<WifiMac> wmac = wifi->GetMac();
        if (wmac) {
            // Issue #68: sample measured MAC service time on each success.
            wmac->TraceConnectWithoutContext("AckedMpdu",
                                             MakeCallback(&RoutingProtocol::NotifyAckedMpdu, this));
            // Keep the first wifi MAC for the item-10/A2 queue-occupancy signal.
            if (!m_wifiMac) m_wifiMac = wmac;
        }
        // #181: a metric that reads link quality gets the PHY's per-frame
        // SINR. Not wired otherwise, so classic runs pay nothing.
        Ptr<WifiPhy> phy = wifi->GetPhy();
        if (phy && ::anthocnet::core::metrics::get(m_linkMetric).usesLinkQuality()) {
            PhySniffer<WifiPhy::MonitorSnifferRxCallback>::Connect(phy, this);
        }
    }

    // #206 step 2: non-wifi devices (the p2p/ISL regime) carry their backlog
    // in the per-device transmit queue instead. Grab it through the generic
    // "TxQueue" attribute — PointToPointNetDevice, CsmaNetDevice and
    // SimpleNetDevice all expose one, so no device-specific module dependency
    // — and sample the service time from its "Dequeue" trace. Which regime a
    // node runs is decided by what the build's scenario instantiated: wifi
    // devices select the MAC reader above, queue-bearing devices select this
    // one. A device with neither (loopback) contributes no signal.
    if (!wifi && dev) {
        PointerValue txq;
        if (dev->GetAttributeFailSafe("TxQueue", txq)) {
            Ptr<Queue<Packet>> q = txq.Get<Queue<Packet>>();
            if (q) {
                m_txQueues[interface].queue = q;
                q->TraceConnectWithoutContext(
                    "Dequeue",
                    MakeBoundCallback(&RoutingProtocol::TxDequeueTrace, this, interface));
            }
        }
    }

    StartTimers();
}

void RoutingProtocol::NotifyInterfaceDown(uint32_t interface) {
    Ipv4InterfaceAddress iface = m_ipv4->GetAddress(interface, 0);
    SwarmRoutingBase::NotifyInterfaceDown(interface);  // closes its control sockets
    for (auto it = m_ifaces.begin(); it != m_ifaces.end(); ++it) {
        if (it->second.address == iface) {
            if (it->second.unicast) it->second.unicast->Close();
            m_ifaces.erase(it);
            break;
        }
    }

    // #206: stop reading a dead ISL's transmit queue — its residual backlog
    // must not keep inflating the aggregate congestion signal.
    m_txQueues.erase(interface);

    // ADR-0008 detector-D equivalent for non-wifi links (#260). A scripted ISL
    // break (Ipv4::SetDown, the stock ns-3 way to cut a point-to-point link)
    // surfaces here and nowhere else: a PointToPointNetDevice has no
    // retry-limit signal, never reports its link down, and a packet routed at
    // a down interface is dropped by Ipv4L3Protocol before any device trace
    // could fire. A real ISL terminal reports loss-of-light locally within
    // milliseconds, so treating this local event as a definitive transmit
    // failure is more faithful than waiting for the hello timeout (detector A,
    // which stays on as the mandatory backstop — e.g. for silent losses this
    // path never sees). Wifi devices keep their DroppedMpdu path (OnTxFailure,
    // byte-identical) and are excluded here; both fast paths share the
    // EnableMacFailureDetector ablation gate.
    if (!m_enableMacFailureDetector || !m_logic) return;
    Ptr<NetDevice> dev = m_ipv4->GetNetDevice(interface);
    if (dev && dev->GetObject<WifiNetDevice>()) return;
    auto nbIt = m_ifaceNeighbors.find(interface);
    if (nbIt == m_ifaceNeighbors.end()) return;  // cannot attribute a next hop: no-op
    const std::set<NodeAddress> lost = nbIt->second;
    m_ifaceNeighbors.erase(nbIt);
    const uint64_t downs = m_downs;
    for (NodeAddress nb : lost) {
        // Converge on the shared reportTxFailure seam (prune + LinkFail
        // notifications), like the wifi path. Its txFailureThreshold debounce
        // exists to filter transient per-frame collisions (issue #19); an
        // interface-down is not transient, so it counts as a full failure
        // streak — drive the seam to its threshold instead of bypassing it,
        // leaving core/ and the threshold's meaning untouched. No data packet
        // is in hand, so dataDest stays invalid: no repair ant here, and held
        // data re-routes through the normal reactive path.
        std::vector<RouteDecision> decisions = m_logic->reportTxFailure(nb, kInvalidAddress);
        for (int k = 1; k < m_config.txFailureThreshold && decisions.empty() && m_downs == downs;
             ++k) {
            decisions = m_logic->reportTxFailure(nb, kInvalidAddress);
        }
        if (m_downs != downs) return;
        ExecuteDecisions(decisions, kInvalidAddress);
        if (m_downs != downs) return;
    }
}

void RoutingProtocol::NotifyAddAddress(uint32_t interface, Ipv4InterfaceAddress address) {
    SwarmRoutingBase::NotifyAddAddress(interface, address);
}
void RoutingProtocol::NotifyRemoveAddress(uint32_t interface, Ipv4InterfaceAddress address) {
    SwarmRoutingBase::NotifyRemoveAddress(interface, address);
}

// --- routing ----------------------------------------------------------------

void RoutingProtocol::ResolveNextHop(NodeAddress next, Ipv4Address& gateway, Ptr<NetDevice>& dev,
                                     uint32_t& iface) const {
    // The base's rule (#203 here, swarm-routing/ns3-swarm-core#127): (1) a
    // directly attached subnet, the next hop itself the gateway, which every
    // single-interface topology takes; (2) a multi-interface peer the core
    // names by its canonical address, through the link its hello arrived on
    // (SetPeerRoute in RecvControl), at its address there; (3) the first
    // interface. Callers check m_ifaces is not empty first.
    const NextHopRoute hop = SwarmRoutingBase::ResolveNextHop(ToIpv4(next));
    gateway = hop.gateway;
    iface = static_cast<uint32_t>(hop.ifIdx);
    dev = m_ipv4->GetNetDevice(iface);
}

Ptr<Ipv4Route> RoutingProtocol::LoopbackRoute(const Ipv4Header& header, Ptr<NetDevice> oif) const {
    Ptr<Ipv4Route> route = Create<Ipv4Route>();
    route->SetDestination(header.GetDestination());
    route->SetGateway(Ipv4Address("127.0.0.1"));
    // Pick a source address on an available interface.
    for (const auto& kv : m_ifaces) {
        Ipv4InterfaceAddress addr = kv.second.address;
        if (!oif ||
            m_ipv4->GetInterfaceForDevice(oif) == m_ipv4->GetInterfaceForAddress(addr.GetLocal())) {
            route->SetSource(addr.GetLocal());
            break;
        }
    }
    if (route->GetSource() == Ipv4Address()) {
        if (!m_ifaces.empty()) route->SetSource(m_ifaces.begin()->second.address.GetLocal());
    }
    route->SetOutputDevice(m_ipv4->GetNetDevice(0));  // loopback device
    return route;
}

namespace {

// #1421: which packets of the ns-3 stack this adapter offers to the core as data
// is a host policy, as for the node's own ants (IsDataDatagram): the core knows no
// ICMP. What a session, a discovery or a repair does is decided in the core.
//
// Icmpv4L4Protocol::SendMessage asks for an error's route before it adds
// the ICMP header, so `p` starts with the error's body: 4 bytes, then the IPv4
// header of the datagram it reports (20 bytes: ns-3 sends no options) and that
// datagram's first 8 bytes. The error goes to that datagram's source. An echo
// message fails that check.
bool IsIcmpErrorToSend(Ptr<const Packet> p, const Ipv4Header& header) {
    uint8_t b[32];
    if (header.GetProtocol() != Icmpv4L4Protocol::PROT_NUMBER || !p || p->GetSize() < sizeof(b)) {
        return false;
    }
    p->CopyData(b, sizeof(b));
    return b[4] == 0x45 && Ipv4Address::Deserialize(b + 16) == header.GetDestination();
}

// The same for a packet to relay, which carries its ICMP header.
bool IsIcmpErrorToRelay(Ptr<const Packet> p, const Ipv4Header& header) {
    uint8_t type = 0;
    if (header.GetProtocol() != Icmpv4L4Protocol::PROT_NUMBER || p->CopyData(&type, 1) != 1) {
        return false;
    }
    return type == Icmpv4Header::ICMPV4_DEST_UNREACH || type == Icmpv4Header::ICMPV4_TIME_EXCEEDED;
}

}  // namespace

Ptr<Ipv4Route> RoutingProtocol::RouteOutput(Ptr<Packet> p, const Ipv4Header& header,
                                            Ptr<NetDevice> oif, Socket::SocketErrno& sockerr) {
    sockerr = Socket::ERROR_NOTERROR;
    // A node the base's lifecycle took down routes nothing (#974).
    if (!m_logic || m_ifaces.empty() || IsDown()) {
        sockerr = Socket::ERROR_NOROUTETOHOST;
        return nullptr;
    }

    const uint64_t downs = m_downs;
    Ipv4Address dst = header.GetDestination();
    // Locally-originated data: mark this destination as an active session so
    // proactive ants monitor its path (item 04).
    // An ICMP error is not data, unless IcmpErrorRouting says so (#1421).
    const bool icmpError = IsIcmpErrorToSend(p, header);
    if (icmpError && m_startEvent == Simulator::GetEventCount()) {
        // The node went down and up inside this event (#974). ns-3 reports a
        // packet the old life lost, and a node that was off reports nothing.
        sockerr = Socket::ERROR_NOROUTETOHOST;
        return nullptr;
    }
    if (icmpError && m_icmpErrorRouting == ICMP_NEVER) {
        m_icmpErrorTrace(dst, false, false);
        sockerr = Socket::ERROR_NOROUTETOHOST;
        return nullptr;
    }
    const bool asData = !icmpError || m_icmpErrorRouting == ICMP_AS_DATA;
    if (asData) m_logic->noteDataSession(ToCore(dst));
    NodeAddress next = m_logic->nextHopForData(ToCore(dst));
    if (icmpError) {
        m_icmpErrorTrace(dst, false, next != kInvalidAddress);
        if (m_downs != downs) {  // #1482: a trace sink took the node down
            sockerr = Socket::ERROR_NOROUTETOHOST;
            return nullptr;
        }
    }
    if (next != kInvalidAddress) {
        m_everRouted.insert(ToCore(dst));  // #21: this dest has been routed
        Ipv4Address gateway;
        Ptr<NetDevice> dev;
        uint32_t ifIdx;
        ResolveNextHop(next, gateway, dev, ifIdx);  // #203
        Ptr<Ipv4Route> route = Create<Ipv4Route>();
        route->SetDestination(dst);
        route->SetGateway(gateway);
        route->SetSource(m_ipv4->SourceAddressSelection(ifIdx, dst));
        route->SetOutputDevice(dev);
        if (!m_sendingAnt) onDataDecision(ToCore(dst), RouteAction::Unicast);
        if (m_downs != downs) {  // #1482: a trace sink took the node down
            sockerr = Socket::ERROR_NOROUTETOHOST;
            return nullptr;
        }
        return route;
    }

    if (!asData) {
        sockerr = Socket::ERROR_NOROUTETOHOST;
        return nullptr;  // ns-3 drops the error
    }

    // No route yet: bounce through loopback so RouteInput can queue it and we
    // launch a reactive forward ant.
    return LoopbackRoute(header, oif);
}

namespace {

// #917: marks this node's ant sends (m_sendingAnt) for as long as it lives.
class AntSendScope {
public:
    explicit AntSendScope(bool& flag) : m_flag(flag) { m_flag = true; }
    AntSendScope(const AntSendScope&) = delete;
    AntSendScope& operator=(const AntSendScope&) = delete;
    ~AntSendScope() { m_flag = false; }

private:
    bool& m_flag;
};

// #917: an ant reaches RouteInput as a UDP datagram to ANT_PORT (RouteInput's
// packet carries no IP header, so the UDP header comes first); any other
// locally delivered packet is data, and its delivery a DataDecision.
bool IsDataDatagram(Ptr<const Packet> p, const Ipv4Header& header) {
    if (header.GetProtocol() != 17) return true;  // not UDP: not an ant
    UdpHeader udp;
    if (p->GetSize() < udp.GetSerializedSize()) return true;
    p->PeekHeader(udp);
    return udp.GetDestinationPort() != RoutingProtocol::ANT_PORT;
}

}  // namespace

bool RoutingProtocol::RouteInput(Ptr<const Packet> p, const Ipv4Header& header,
                                 Ptr<const NetDevice> idev, const UnicastForwardCallback& ucb,
                                 const MulticastForwardCallback& /* mcb */,
                                 const LocalDeliverCallback& lcb, const ErrorCallback& ecb) {
    if (!m_logic || m_ifaces.empty() || IsDown()) return false;
    const uint64_t downs = m_downs;

    // Ipv4L3Protocol passes the same bound callbacks on every call; cache them
    // so OnTxFailure can re-inject a MAC-dropped data packet (issue #46).
    m_cachedUcb = ucb;
    m_cachedEcb = ecb;

    Ipv4Address dst = header.GetDestination();

    // Locally destined?
    int32_t iif = m_ipv4->GetInterfaceForDevice(idev);
    if (m_ipv4->IsDestinationAddress(dst, iif)) {
        if (!lcb.IsNull()) {
            if (IsDataDatagram(p, header)) onDataDecision(ToCore(dst), RouteAction::Deliver);
            if (m_downs != downs) return false;  // #1482: a trace sink took the node down
            lcb(p, header, iif);
        }
        return true;
    }

    // Deferred (came back via loopback): queue and request a route.
    if (idev == m_ipv4->GetNetDevice(0)) {
        // #522: the packet will leave through ucb -> Ipv4L3Protocol::IpForward,
        // which decrements the TTL for a hop no radio carried (the loopback
        // bounce). Add it back, as ns-3's AODV does in SendPacketFromQueue
        // ("compensate extra TTL decrement by fake loopback routing"), so the
        // TTL-derived hop count of a held packet is not one too high.
        Ipv4Header compensated = header;
        compensated.SetTtl(header.GetTtl() + 1);
        DeferredRouteOutput(p, compensated, ucb, ecb);
        return true;
    }

    // In-transit forwarding.
    // TODO(A1): pass the L2 previous hop to exclude it (loop suppression). NS-3
    // RouteInput does not expose it cleanly (the IP source is the origin, not the
    // prev hop), so exclusion is NS-2-only for now; NS-3 still relies on TTL.
    const bool icmpError = IsIcmpErrorToRelay(p, header);
    if (icmpError && m_icmpErrorRouting == ICMP_NEVER) {
        m_icmpErrorTrace(dst, true, false);
        if (!ecb.IsNull()) ecb(p, header, Socket::ERROR_NOROUTETOHOST);
        return true;
    }
    NodeAddress next = m_logic->nextHopForData(ToCore(dst));
    if (icmpError) {
        m_icmpErrorTrace(dst, true, next != kInvalidAddress);
        if (m_downs != downs) return false;  // #1482: a trace sink took the node down
    }
    if (next != kInvalidAddress) {
        m_everRouted.insert(ToCore(dst));  // #21: this dest has been routed
        Ipv4Address gateway;
        Ptr<NetDevice> dev;
        uint32_t ifIdx;
        ResolveNextHop(next, gateway, dev, ifIdx);  // #203
        Ptr<Ipv4Route> route = Create<Ipv4Route>();
        route->SetDestination(dst);
        route->SetGateway(gateway);
        route->SetSource(header.GetSource());
        route->SetOutputDevice(dev);
        onDataDecision(ToCore(dst), RouteAction::Unicast);
        if (m_downs != downs) return false;  // #1482: a trace sink took the node down
        ucb(route, p, header);
        return true;
    }

    if (icmpError && m_icmpErrorRouting != ICMP_AS_DATA) {
        if (!ecb.IsNull()) ecb(p, header, Socket::ERROR_NOROUTETOHOST);
        return true;
    }

    // No route: queue and emit a reactive forward ant.
    DeferredRouteOutput(p, header, ucb, ecb);
    return true;
}

uint8_t RoutingProtocol::HoldClassFor(Ipv4Address dst) {
    // #21 attribution: a deferred packet is either a first-time reactive setup
    // (this dest was never routed) or a reconvergence wait (route was known and
    // lost). OnTxFailure's re-injection path holds its own as HOLD_REPAIR.
    return m_everRouted.count(ToCore(dst)) ? HOLD_RECONV : HOLD_SETUP;
}

void RoutingProtocol::DeferredRouteOutput(Ptr<const Packet> p, const Ipv4Header& header,
                                          UnicastForwardCallback ucb, ErrorCallback ecb) {
    // The base holds it in the class HoldClassFor names, then calls
    // StartDiscovery: the core's onDataPacket.
    // A sink called on the way may defer a packet of its own: give the count back.
    const uint64_t outer = std::exchange(m_downsAtDefer, m_downs);
    Defer(p, header, ucb, ecb);
    m_downsAtDefer = outer;
}

void RoutingProtocol::StartDiscovery(Ipv4Address dst) {
    // A packet the full queue dropped for this one had a sink that took the node
    // down and up: this one belongs to the old life as well.
    const uint64_t downs = m_downsAtDefer;
    if (m_downs != downs) {
        GetDeferredQueue()->Flush();
        return;
    }
    // Ask the core what to do; it returns Queue + a reactive forward ant.
    // #918: into the kept vector. Taken out of the member while it runs, so a
    // packet routed from inside ExecuteDecisions gets a vector of its own.
    std::vector<RouteDecision> decisions;
    decisions.swap(m_dataDecisions);
    m_logic->onDataPacket(ToCore(dst), kInvalidAddress, decisions);
    if (m_downs != downs) {
        // #1482: a trace sink took the node down, and its queue with it
    } else if (decisions.size() == 1 && decisions[0].action == RouteAction::Unicast &&
               !decisions[0].message) {
        // A route formed since RouteOutput: send the packet Defer just queued,
        // and any older ones, now (#1038). onDataPacket reported its Unicast.
        FlushQueue(ToCore(dst), /*newestReported=*/true);
    } else {
        ExecuteDecisions(decisions, ToCore(dst));
    }
    decisions.clear();
    m_dataDecisions.swap(decisions);
}

Ipv4Address RoutingProtocol::SelectNextHop(Ipv4Address dst, Ipv4Address, Ipv4Address,
                                           Ptr<const Packet>) {
    const NodeAddress next = m_logic ? m_logic->nextHopForData(ToCore(dst)) : kInvalidAddress;
    return next == kInvalidAddress ? Ipv4Address() : ToIpv4(next);
}

// --- ant I/O ----------------------------------------------------------------

void RoutingProtocol::SendAnt(const AntMessage& msg, Ipv4Address dest) {
    if (m_ifaces.empty()) return;
    const AntSendScope sending(m_sendingAnt);
    Ptr<Packet> packet = Create<Packet>();
    AntHeader header(msg);
    packet->AddHeader(header);

    // Every send goes through one of the base's control sockets:
    if (dest == Ipv4Address("255.255.255.255")) {
        // a broadcast: on each interface in device order (#362), whatever the
        // order the interfaces came up in (BroadcastControlOn,
        // swarm-routing/ns3-swarm-core#166).
        BroadcastAnt(packet, /*skipP2p=*/false);
        return;
    }

    // a unicast: out of the interface that actually reaches this next hop,
    // addressed to where it is reachable on that link (#203). A backward ant
    // retraces a path made of canonical addresses, so on a multi-interface
    // node the ant's next hop is routinely NOT on the subnet it must be sent
    // over. The ant goes to the gateway out of the interface whose subnet
    // holds it, as the base's UnicastControl picks them; when no interface
    // reaches it (it went down, or the hop is unknown) nothing is sent, as
    // there. It leaves by that interface's unicast socket at ns-3's default
    // TTL, not the base's TTL-1 socket (#1080, see ControlIface).
    Ipv4Address gateway;
    Ptr<NetDevice> dev;
    uint32_t ifIdx;
    ResolveNextHop(ToCore(dest), gateway, dev, ifIdx);
    if (IsDown()) return;
    const NextHopRoute hop = SwarmRoutingBase::ResolveNextHop(gateway);
    for (const auto& kv : m_ifaces) {
        if (static_cast<int32_t>(kv.second.interface) == hop.ifIdx && kv.second.unicast) {
            kv.second.unicast->SendTo(packet->Copy(), 0, InetSocketAddress(hop.gateway, ANT_PORT));
            return;
        }
    }
}

void RoutingProtocol::BroadcastAnt(Ptr<const Packet> packet, bool skipP2p) {
    // By key, not by iterator: a trace sink may take the node down, and its
    // interfaces with it, during a send (#974).
    const uint64_t downs = m_downs;
    for (auto it = m_ifaces.begin(); it != m_ifaces.end();) {
        const uint32_t key = it->first;
        const uint32_t interface = it->second.interface;
        if (!skipP2p || !m_ipv4->GetNetDevice(interface)->IsPointToPoint()) {
            BroadcastControlOn(packet->Copy(), interface);
            if (m_downs != downs) return;
        }
        it = m_ifaces.upper_bound(key);
    }
}

void RoutingProtocol::ExecuteDecisions(const std::vector<RouteDecision>& decisions,
                                       NodeAddress flushDest) {
    const uint64_t downs = m_downs;
    for (const RouteDecision& d : decisions) {
        // #1482: a trace sink took the node down; what is left was decided by
        // the old life, also when the node is up again.
        if (m_downs != downs) return;
        switch (d.action) {
            case RouteAction::Unicast:
                // Without an ant it is a data Unicast: onPendingData found a
                // route to `flushDest`. Forward the packets held for it; never
                // send an ant (#1038).
                if (d.message) {
                    SendAnt(*d.message, ToIpv4(d.nextHop));
                } else {
                    FlushQueue(flushDest);
                }
                break;
            case RouteAction::Broadcast:
                if (d.message) SendAnt(*d.message, Ipv4Address("255.255.255.255"));
                break;
            case RouteAction::Deliver:
                // handled by caller (FlushQueue), nothing to send
                break;
            case RouteAction::DiscardPending:
                // Local repair timed out (D6): release the buffered packets.
                DiscardQueue(d.nextHop);
                break;
            case RouteAction::Queue:
            case RouteAction::Drop:
            case RouteAction::None:
                break;
        }
    }
}

void RoutingProtocol::RecvControl(Ptr<Packet> packet, Ipv4Address sender, Ipv4Address receiver) {
    AntHeader header;
    packet->RemoveHeader(header);
    AntMessage incoming = std::move(header.Message());  // #918: the header is done with it

    // #203: a hello carries both of the sender's names — `src` is how the core
    // will name it in pheromone tables and retraced ant paths, `sender` is where
    // it actually is on this link. They differ only when the peer is
    // multi-interface and reached us over something other than its first
    // interface, which is precisely the case ResolveNextHop needs help with.
    if (incoming.type == AntType::Hello && incoming.src != kInvalidAddress) {
        const Ipv4Address canonical = ToIpv4(incoming.src);
        // The interface it arrived on: the base names it by its address (the
        // subnet-broadcast socket's or the unicast one's, the same interface).
        const int32_t i = receiver == Ipv4Address() ? -1 : m_ipv4->GetInterfaceForAddress(receiver);
        if (i >= 0) {
            // #260: record both names the core may hold this neighbour under
            // (learnNeighbor sees the link-local prevHop on every ant and the
            // canonical src on hellos) so the non-wifi interface-down fast
            // path can attribute which next hops a link break severed.
            std::set<NodeAddress>& nbs = m_ifaceNeighbors[static_cast<uint32_t>(i)];
            nbs.insert(ToCore(sender));
            nbs.insert(incoming.src);
            if (canonical != sender) SetPeerRoute(canonical, static_cast<uint32_t>(i), sender);
        }
    }

    NodeAddress prevHop = ToCore(sender);
    // #181: the SINR this ant's frame arrived with is the latest sample of the
    // link from prevHop (the newest of its UID: a retransmission shares it).
    if (!m_rxSinrIndex.empty()) {
        auto it = m_rxSinrIndex.find(packet->GetUid());
        if (it != m_rxSinrIndex.end()) m_neighborSinrDb[prevHop] = it->second.first;
    }
    // #918: the core takes the decoded ant itself; keep what is read after.
    const NodeAddress antSrc = incoming.src;
    const bool backward = incoming.isBackward();
    const uint64_t downs = m_downs;
    std::vector<RouteDecision> decisions = m_logic->onReceiveAnt(std::move(incoming), prevHop);
    if (m_downs != downs) return;  // #1482: a trace sink took the node down

    // A Deliver means a route to incoming.src was just discovered. And any
    // backward ant that traverses this node installs/refreshes a route toward
    // its origin (incoming.src) at EVERY retraced hop, not just at the data
    // source that gets the Deliver — so flush held packets here too (#21: the
    // reconv hold released only at the origin left intermediate-node queues
    // waiting for the 3 s purge). FlushQueue self-guards: it re-queues
    // anything whose route still doesn't resolve.
    bool flushed = false;
    for (const RouteDecision& d : decisions) {
        if (d.action == RouteAction::Deliver) {
            FlushQueue(antSrc);
            flushed = true;
            break;
        }
    }
    if (!flushed && backward) {
        FlushQueue(antSrc);
    }
    if (m_downs != downs) return;
    ExecuteDecisions(decisions, antSrc);
}

void RoutingProtocol::RecvStrayAnt(Ptr<Socket> socket) {
    Address from;
    while (Ptr<Packet> packet = socket->RecvFrom(from)) {
        const Ipv4Address sender = InetSocketAddress::ConvertFrom(from).GetIpv4();
        const int32_t i = m_ipv4->GetInterfaceForDevice(socket->GetBoundNetDevice());
        if (!m_logic || IsDown() || i < 0 || m_ipv4->GetInterfaceForAddress(sender) >= 0) continue;
        if (m_strayAntTrace.IsEmpty()) continue;  // nobody asks
        // Through the checking decoder: nothing vouches for what arrives here.
        std::vector<uint8_t> bytes(packet->GetSize());
        packet->CopyData(bytes.data(), packet->GetSize());
        AntMessage ant;
        if (!::anthocnet::core::codec::deserialize(bytes, ant)) continue;
        m_strayAntTrace(static_cast<uint8_t>(ant.type), static_cast<uint8_t>(ant.direction),
                        static_cast<uint32_t>(i));
    }
}

void RoutingProtocol::FlushQueue(NodeAddress coreDest, bool newestReported) {
    // A node the base's lifecycle took down forwards nothing, from the retry
    // timer or a MAC re-injection either (#974).
    if (IsDown()) return;
    const uint64_t downs = m_downs;
    Ipv4Address dst = ToIpv4(coreDest);
    // Expired packets go first (through their error callbacks), then every
    // packet to `dst`, in queue order.
    std::vector<DeferredPacket> pending = GetDeferredQueue()->Release(dst);
    if (pending.empty()) return;  // #918: the usual case on a backward ant

    std::vector<DeferredPacket> back;
    for (DeferredPacket& e : pending) {
        NodeAddress next = m_downs != downs ? kInvalidAddress : m_logic->nextHopForData(coreDest);
        if (next == kInvalidAddress) {
            // Route vanished again; re-queue (below, in order, keeping its
            // first enqueue time and hold class).
            back.push_back(std::move(e));
            continue;
        }
        Ipv4Address gateway;
        Ptr<NetDevice> dev;
        uint32_t ifIdx;
        ResolveNextHop(next, gateway, dev, ifIdx);  // #203
        Ptr<Ipv4Route> route = Create<Ipv4Route>();
        route->SetDestination(dst);
        route->SetGateway(gateway);
        route->SetSource(e.header.GetSource());
        route->SetOutputDevice(dev);
        if (!e.ucb.IsNull()) {
            m_everRouted.insert(coreDest);  // #21: this dest has been routed
            if (!newestReported || &e != &pending.back()) {
                onDataDecision(coreDest, RouteAction::Unicast);
            }
            if (m_downs != downs) {  // #1482: a trace sink took the node down
                back.push_back(std::move(e));
                continue;
            }
            GetDeferredQueue()->NoteForwarded(e);  // #21: attribute this packet's hold
            e.ucb(route, e.packet, e.header);
        }
    }
    if (!back.empty()) GetDeferredQueue()->Requeue(std::move(back));
    // Lost as NodeDown, as the base does; the node may be up again by now.
    if (m_downs != downs) GetDeferredQueue()->Flush();
}

void RoutingProtocol::DiscardQueue(NodeAddress coreDest) {
    // Expired packets go first, as aged-out drops (#21), as they did when the
    // queue was AntHocNet's own; the rest to `coreDest` are discarded through
    // their error callbacks.
    Ptr<DeferredPacketQueue> q = GetDeferredQueue();
    q->Purge();
    const uint32_t before = q->Size();
    DiscardDeferred(ToIpv4(coreDest));
    const uint32_t discarded = before - q->Size();
    // #215: count the packets, not just the event — the core counts the events
    // (repairDiscards()), but only the adapter owns the queue and so knows how
    // many packets each expired repair released.
    m_repairDiscardedPackets += discarded;
    for (uint32_t k = 0; k < discarded; ++k) onDataDecision(coreDest, RouteAction::Drop);
}

// --- timers -----------------------------------------------------------------

void RoutingProtocol::HelloTimerExpire() {
    // Whenever a trace sink took the node down (#1482), stop: what is left to
    // send is the old life's, and the timer is DoNodeStart's to schedule.
    const uint64_t downs = m_downs;
    if (m_logic) {
        // Liveness/maintenance tick first (ADR-0008 detector A) — the only way
        // NS-3 detects neighbour loss — then beacon a hello. The tick returns
        // LinkFail broadcasts and repair-timeout DiscardPending actions (D6).
        const std::vector<RouteDecision> decisions = m_logic->onMaintenanceTick();
        if (m_downs != downs) return;
        ExecuteDecisions(decisions, kInvalidAddress);
        if (m_downs != downs) return;
        AntMessage hello = m_logic->createHelloAnt();
        if (m_downs != downs) return;
        const bool p2pTick = m_helloTicks++ % m_p2pHelloEvery == 0;
        // #204: with the throttle on, an ISL that is up vouches for the peers
        // heard on it (#260's per-interface names) on every tick, exactly as
        // receiving their hello would (learnNeighbor on both names). Also on
        // the tick that sends one: the peer's own hello comes at another time,
        // and two intervals without a refresh is what detector A calls a loss.
        if (m_p2pHelloEvery > 1) RefreshP2pPeers();
        if (m_downs != downs) return;
        if (p2pTick) {
            SendAnt(hello, Ipv4Address("255.255.255.255"));
        } else {
            // #204: this tick skips the point-to-point interfaces. Shared media
            // still get their hello.
            Ptr<Packet> packet = Create<Packet>();
            packet->AddHeader(AntHeader(hello));
            const AntSendScope sending(m_sendingAnt);
            BroadcastAnt(packet, /*skipP2p=*/true);
        }
        if (m_downs != downs) return;
    }
    m_helloTimer.Schedule(TimerDelay(m_helloInterval, false));
}

void RoutingProtocol::RefreshP2pPeers() {
    const uint64_t downs = m_downs;
    for (const auto& kv : m_ifaces) {
        const int32_t i = m_ipv4->GetInterfaceForAddress(kv.second.address.GetLocal());
        if (i < 0 || !m_ipv4->GetNetDevice(i)->IsPointToPoint() || !m_ipv4->IsUp(i)) continue;
        auto nit = m_ifaceNeighbors.find(static_cast<uint32_t>(i));
        if (nit == m_ifaceNeighbors.end()) continue;
        for (NodeAddress n : nit->second) {
            m_logic->learnNeighbor(n);
            if (m_downs != downs) return;  // #1482: a trace sink took the node down
        }
    }
}

void RoutingProtocol::ProactiveTimerExpire() {
    const uint64_t downs = m_downs;
    if (m_logic) {
        // One proactive ant per active data session (empty when proactive is
        // gated off or no session is active), each routed by combined pheromone.
        const std::vector<AntMessage> ants = m_logic->createProactiveAnts();
        for (const AntMessage& prfa : ants) {
            if (m_downs != downs) return;  // as in HelloTimerExpire
            NodeAddress next = m_logic->selectNextHop(prfa.dst, /*proactive=*/true);
            if (next == kInvalidAddress) {
                SendAnt(prfa, Ipv4Address("255.255.255.255"));
            } else {
                SendAnt(prfa, ToIpv4(next));
            }
        }
        if (m_downs != downs) return;
    }
    m_proactiveTimer.Schedule(TimerDelay(m_proactiveInterval, false));
}

void RoutingProtocol::ReactiveRetryTimerExpire() {
    // Issue #21: the reconvergence hold — data waiting for a broken route to
    // re-form — dominates the delay/jitter tail. The core only re-emits a
    // reactive ant when a data packet arrives (~1 pkt/s at paper CBR), so a
    // lost first attempt waits a full second. Re-flood discovery here, off the
    // data path, for every destination still holding data with no route. Bounded
    // by the pending queue: once a route forms the packets flush and the
    // destination stops being retried; unreachable destinations age out at
    // QueueTimeout. This timer only asks; the retry policy is the core's.
    const uint64_t downs = m_downs;
    if (m_logic) {
        // Expired packets go first, then the destinations still held.
        GetDeferredQueue()->Purge();
        for (Ipv4Address dst : GetDeferredQueue()->Destinations()) {
            if (m_downs != downs) return;  // as in HelloTimerExpire
            const NodeAddress coreDst = ToCore(dst);
            // The core decides (#760, #919): retry discovery, wait, or, when a
            // route formed without a Deliver or a traversing backward ant (a
            // hello-learned neighbour, a LinkFail side effect), send the held
            // packets now rather than leave them to the 3 s purge (#21).
            std::vector<RouteDecision> decisions;
            m_logic->onPendingData(coreDst, decisions);
            if (m_downs != downs) return;
            ExecuteDecisions(decisions, coreDst);
        }
        if (m_downs != downs) return;
    }
    m_reactiveRetryTimer.Schedule(m_reactiveRetryInterval);
}

// --- MAC transmit-failure hook (ADR-0008 detector D) ------------------------

// #386 remedy: counts how many times the #46 detector has re-injected this data
// packet, across its whole path — a PacketTag travels with the packet between
// hops inside the simulation, so the count is path-global, not per-node. Pure
// ns-3 metadata: never serialized to the medium, invisible to Packet::GetSize()
// and to every header parse. Consulted and stamped only when
// MaxReinjectPerPacket != 0; at the default 0 the tag never exists.
class ReinjCountTag : public Tag {
public:
    static TypeId GetTypeId() {
        static TypeId tid = TypeId("ns3::anthocnet::ReinjCountTag")
                                .SetParent<Tag>()
                                .SetGroupName("AntHocNet")
                                .AddConstructor<ReinjCountTag>();
        return tid;
    }
    TypeId GetInstanceTypeId() const override { return GetTypeId(); }
    uint32_t GetSerializedSize() const override { return 2; }
    void Serialize(TagBuffer i) const override { i.WriteU16(m_count); }
    void Deserialize(TagBuffer i) override { m_count = i.ReadU16(); }
    void Print(std::ostream& os) const override { os << "reinjCount=" << m_count; }

    uint16_t m_count = 0;
};

NS_OBJECT_ENSURE_REGISTERED(ReinjCountTag);

void RoutingProtocol::OnTxFailure(Ipv4Address /*neighbor*/, Mac48Address mac, Ptr<const Packet> p,
                                  const Ipv4Header* header, bool /*control*/) {
    // Detector D is a latency optimisation over the mandatory hello-timeout
    // detector A (ADR-0008); it can be gated off for ablation (issue #46).
    // The base calls this once per unicast frame the MAC gave up on at its
    // retry limit (a broadcast or group frame has no single next hop); other
    // drop reasons (queue full, lifetime expiry) are congestion, not topology.
    if (!m_enableMacFailureDetector) return;
    if (!m_logic || m_ifaces.empty()) return;

    // The neighbour by its MAC, as the core knows it (MapMacToCore: the table's
    // neighbours in the ARP caches), not the monitor's guess at its IP.
    NodeAddress next;
    if (!MapMacToCore(mac, next)) return;  // unknown peer — nothing to prune

    // Only a failed *data* packet triggers a repair ant (ant control traffic
    // is UDP to ANT_PORT, which the base flags and hands no datagram for —
    // mirror NS-2, which repairs only non-ant packets). dataDest stays
    // kInvalidAddress when the frame carried no whole IPv4 datagram, so the
    // dead neighbour is still pruned.
    NodeAddress dataDest = kInvalidAddress;
    Ptr<Packet> pkt;
    Ipv4Header ipHeader;  // kept for re-injection (#46)
    bool haveData = false;
    // Nor does an ICMP error, unless IcmpErrorRouting counts it as data (#1421).
    const bool asData =
        m_icmpErrorRouting == ICMP_AS_DATA || !p || !header || !IsIcmpErrorToRelay(p, *header);
    if (p && header && asData) {
        pkt = p->Copy();
        ipHeader = *header;
        dataDest = ToCore(ipHeader.GetDestination());
        haveData = true;
    }

    // Converge on the shared core path: prune + LinkFail notifications + (for
    // data) a bounded, counted repair ant. ExecuteDecisions broadcasts them.
    const uint64_t downs = m_downs;
    const std::vector<RouteDecision> decisions = m_logic->reportTxFailure(next, dataDest);
    if (m_downs != downs) return;  // #1482: a trace sink took the node down
    ExecuteDecisions(decisions, kInvalidAddress);
    if (m_downs != downs) return;  // the packet went down with the node

    // NS-2 parity (issue #46): re-inject the failed data packet through the
    // pending queue so it is retransmitted once a route exists, instead of
    // being lost with only the *route* recovering. The MAC trace fires without
    // the routing callbacks, so resume it with the ones cached from RouteInput;
    // queue entries hold the packet without its IP header, matching RouteInput's
    // convention. The immediate flush retries right away when an alternate
    // route survived the prune (FlushQueue re-queues if none did). The retry
    // costs one extra TTL decrement, like any real retransmission path.
    if (haveData && ipHeader.GetTtl() > 1 && !m_cachedUcb.IsNull()) {
        // #386 remedy: per-packet re-injection cap. Deliberately a split, not a
        // merged path: at the default 0 (= unlimited, the historical behaviour)
        // the packet is neither peeked for nor stamped with ReinjCountTag, so
        // the hot path — and the packet's metadata — stays byte-identical to
        // pre-#386 code. Only a non-zero cap ever touches the tag.
        if (m_maxReinjectPerPacket != 0) {
            ReinjCountTag tag;
            const bool tagged = pkt->PeekPacketTag(tag);
            const uint32_t count = tagged ? tag.m_count : 0u;
            if (count >= m_maxReinjectPerPacket) {
                // Cap reached: skip the re-injection exactly as if the detector
                // had not matched (the prune + repair ant above still ran). No
                // counter, no enqueue — the #386 books count actual
                // re-injections only. The #402 skip trace is the one thing
                // fired here: without it the harness cannot see capped skips
                // at all, and the #388 drop attribution double-counts every
                // capped-terminal drop of a delivered packet (+8.50 pp residue
                // on the cap=1 probe cell). Same (header, packet) form as the
                // MacReinject trace, so the listener reuses the (flow, seq)
                // parse unchanged.
                m_macReinjectSkipTrace(ipHeader, pkt);
                return;
            }
            // count < cap <= 2^32-1, so count+1 wraps uint16_t only for caps
            // above 65535; saturate rather than wrap (the cap then never fires
            // again for this packet, degrading to unlimited — harmless).
            if (count < 0xffff) tag.m_count = static_cast<uint16_t>(count + 1);
            if (tagged)
                pkt->ReplacePacketTag(tag);
            else
                pkt->AddPacketTag(tag);
        }
        DeferredPacket entry;
        entry.packet = pkt;
        entry.header = ipHeader;
        entry.ucb = m_cachedUcb;
        entry.ecb = m_cachedEcb;
        entry.holdClass = HOLD_REPAIR;  // #21: held during local repair (#46)
        ++m_macReinjectedPackets;       // #215: this MAC failure was not terminal
        // #386: same site as the counter, so a listener's event count and
        // MacReinjectedPackets() agree by construction (scenario_check asserts
        // events == reinjected on exactly that ground).
        m_macReinjectTrace(ipHeader, pkt);
        // Into the base's queue directly, not Defer: no discovery here, the
        // flush below retries at once.
        GetDeferredQueue()->Enqueue(entry);
        if (m_downs != downs) {  // #1482: a trace sink took the node down
            GetDeferredQueue()->Flush();
            return;
        }
        FlushQueue(dataDest);
    }
}

bool RoutingProtocol::MapMacToCore(const Mac48Address& mac, NodeAddress& out) const {
    if (!m_ipv4 || !m_logic) return false;
    Ptr<Ipv4L3Protocol> l3 = m_ipv4->GetObject<Ipv4L3Protocol>();
    if (!l3) return false;

    // Resolve the failed next-hop MAC to a core address by forward-looking each
    // known neighbour's IP in the per-interface ARP cache and matching its MAC.
    // We use the public Ipv4Interface::GetArpCache() + the stable 1:1 forward
    // Lookup(Ipv4Address) — ArpL3Protocol::FindCache is private and
    // ArpCache::LookupInverse's return type drifts across ns-3 versions.
    const auto& neighbors = m_logic->table().neighbors();
    for (uint32_t i = 0; i < l3->GetNInterfaces(); ++i) {
        Ptr<ArpCache> cache = l3->GetInterface(i)->GetArpCache();
        if (!cache) continue;
        for (NodeAddress nb : neighbors) {
            ArpCache::Entry* entry = cache->Lookup(ToIpv4(nb));
            if (!entry) continue;
            // An entry still resolving (WAIT_REPLY) carries no MAC yet; guard
            // ConvertFrom, which asserts on a non-48-bit address.
            const Address resolved = entry->GetMacAddress();
            if (Mac48Address::IsMatchingType(resolved) &&
                Mac48Address::ConvertFrom(resolved) == mac) {
                out = nb;
                return true;
            }
        }
    }
    return false;
}

// --- helpers ----------------------------------------------------------------

int64_t RoutingProtocol::AssignStreams(int64_t stream) {
    return SwarmRoutingBase::AssignStreams(stream);  // the Rng() port's one stream
}

int64_t RoutingProtocol::AssignTimerStreams(int64_t stream) {
    m_timerRng->SetStream(stream);
    return 1;
}

Time RoutingProtocol::TimerDelay(Time base, bool first) {
    if (m_timerJitter <= 0.0) return base;
    const double scale = first ? m_timerRng->GetValue(0.0, 1.0)
                               : m_timerRng->GetValue(1.0 - m_timerJitter, 1.0 + m_timerJitter);
    return Seconds(base.GetSeconds() * scale);
}

void RoutingProtocol::PrintRoutingTable(Ptr<OutputStreamWrapper> stream, Time::Unit) const {
    std::ostream* os = stream->GetStream();
    *os << "AntHocNet routing table for node " << (m_ipv4 ? m_ipv4->GetObject<Node>()->GetId() : 0)
        << "\n";
    if (m_logic) {
        const auto& table = m_logic->table();
        for (NodeAddress dest : table.regularDestinations()) {
            *os << "  dest " << ToIpv4(dest) << " neighbours:";
            for (NodeAddress nb : table.neighbors()) {
                double ph = table.getPheromoneRegular(dest, nb);
                if (ph > 0) *os << " " << ToIpv4(nb) << "(" << ph << ")";
            }
            *os << "\n";
        }
    }
}

}  // namespace anthocnet
}  // namespace ns3
