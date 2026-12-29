// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Daniel Henrique Joppi

/*
 * NS-3 test suite for AntHocNet:
 *   1. AntHeader serialize/deserialize round-trip (the riskiest adapter seam).
 *   2. A deterministic multi-hop delivery test over SimpleNetDevices (no wifi
 *      randomness): a 3-node line 0-1-2 with the 0<->2 link black-listed, so a
 *      packet from 0 to 2 must be routed through 1. This guards the actual
 *      routing path (hello, neighbour learning, reactive discovery, forwarding
 *      and delivery), not just packet encoding.
 */
#include "ns3/test.h"
#include "ns3/packet.h"
#include "ns3/simulator.h"
#include "ns3/rng-seed-manager.h"
#include "ns3/node-container.h"
#include "ns3/simple-net-device.h"
#include "ns3/simple-channel.h"
#include "ns3/simple-net-device-helper.h"
#include "ns3/internet-stack-helper.h"
#include "ns3/ipv4-address-helper.h"
#include "ns3/socket.h"
#include "ns3/udp-socket-factory.h"
#include "ns3/udp-header.h"
#include "ns3/udp-l4-protocol.h"
#include "ns3/ipv4-raw-socket-factory.h"
#include "ns3/inet-socket-address.h"

#include "ns3/wifi-helper.h"
#include "ns3/yans-wifi-helper.h"
#include "ns3/wifi-mac-helper.h"
#include "ns3/mobility-helper.h"
#include "ns3/mobility-model.h"
#include "ns3/constant-position-mobility-model.h"
#include "ns3/position-allocator.h"
#include "ns3/vector.h"
#include "ns3/double.h"
#include "ns3/data-rate.h"
#include "ns3/ipv4.h"
#include "ns3/ipv4-l3-protocol.h"
#include "ns3/icmpv4.h"
#include "ns3/icmpv4-l4-protocol.h"
#include "ns3/string.h"
#include "ns3/uinteger.h"
#include "ns3/boolean.h"
#include "ns3/integer.h"
#include "ns3/nstime.h"

#include <sstream>
#include <vector>
#include <string>
#include <vector>

#include "ns3/anthocnet-packet.h"
#include "anthocnet/core/ant_message_codec.h"
#include "anthocnet/core/config.h"
#include "ns3/anthocnet-helper.h"
#include "ns3/swarm-lifecycle-helper.h"
#include "ns3/anthocnet-routing-protocol.h"
#include "ns3/anthocnet-rqueue.h"

using namespace ns3;
using ::anthocnet::core::AntDirection;
using ::anthocnet::core::AntMessage;
using ::anthocnet::core::AntType;

class AntHeaderRoundTripTestCase : public TestCase {
public:
    AntHeaderRoundTripTestCase() : TestCase("AntHeader serialize/deserialize round-trip") {}

    void DoRun() override {
        AntMessage m;
        m.type = AntType::Proactive;
        m.direction = AntDirection::Down;
        m.src = 3;
        m.dst = 17;
        m.seqNum = 70000;  // > 16 bits
        m.timeStart = 1.25;
        m.lifeAnt = 2.0;
        m.broadcastBudget = 2;
        m.visited.push(3, 0.0);  // swarm-core's VisitedPath (S5): no brace list
        m.visited.push(4, 0.01);
        m.visited.push(7, 0.02);
        m.history.push(17, 0.05);
        m.helloDests = {{8, 1.0}, {9, 0.5}};

        Ptr<Packet> packet = Create<Packet>();
        ns3::anthocnet::AntHeader out(m);
        packet->AddHeader(out);

        ns3::anthocnet::AntHeader in;
        packet->RemoveHeader(in);
        const AntMessage& r = in.Message();

        NS_TEST_ASSERT_MSG_EQ(static_cast<int>(r.type), static_cast<int>(AntType::Proactive),
                              "type");
        NS_TEST_ASSERT_MSG_EQ(static_cast<int>(r.direction), static_cast<int>(AntDirection::Down),
                              "direction");
        NS_TEST_ASSERT_MSG_EQ(r.src, 3, "src");
        NS_TEST_ASSERT_MSG_EQ(r.dst, 17, "dst");
        NS_TEST_ASSERT_MSG_EQ(r.seqNum, 70000u, "seqNum");
        NS_TEST_ASSERT_MSG_EQ_TOL(r.timeStart, 1.25, 1e-9, "timeStart");
        NS_TEST_ASSERT_MSG_EQ(r.broadcastBudget, 2, "broadcastBudget");
        NS_TEST_ASSERT_MSG_EQ(r.visited.size(), 3u, "visited size");
        NS_TEST_ASSERT_MSG_EQ(r.visited.hops()[2].node, 7, "visited node");
        NS_TEST_ASSERT_MSG_EQ_TOL(r.visited.hops()[1].time, 0.01, 1e-9, "visited time");
        NS_TEST_ASSERT_MSG_EQ(r.history.size(), 1u, "history size");
        NS_TEST_ASSERT_MSG_EQ(r.helloDests.size(), 2u, "hello size");
        NS_TEST_ASSERT_MSG_EQ(r.helloDests[1].node, 9, "hello node");
        NS_TEST_ASSERT_MSG_EQ_TOL(r.helloDests[1].pheromone, 0.5, 1e-9, "hello ph");
    }
};

// ADR-0025 (#573): the hello's optional kinematics section survives the ns-3
// header, a hello without it decodes as absent, and the header length moves
// by exactly the section's 25 bytes.
class AntHeaderKinematicsTestCase : public TestCase {
public:
    AntHeaderKinematicsTestCase()
        : TestCase("AntHeader carries the optional hello kinematics section") {}

    void DoRun() override {
        AntMessage m;
        m.type = AntType::Hello;
        m.direction = ::anthocnet::core::AntDirection::Up;
        m.src = 4;
        m.helloDests = {{8, 1.0}};
        const uint32_t plain = ns3::anthocnet::AntHeader(m).GetSerializedSize();

        m.hasKinematics = true;
        m.kinematics = ::anthocnet::core::Kinematics{1250.5, -300.25, 0.0, 20.0, -7.5, 0.0};
        ns3::anthocnet::AntHeader out(m);
        NS_TEST_ASSERT_MSG_EQ(out.GetSerializedSize(),
                              plain + ::anthocnet::core::codec::kKinematicsSize, "section size");
        Ptr<Packet> packet = Create<Packet>();
        packet->AddHeader(out);
        ns3::anthocnet::AntHeader in;
        packet->RemoveHeader(in);
        const AntMessage& r = in.Message();
        NS_TEST_ASSERT_MSG_EQ(r.hasKinematics, true, "section present");
        NS_TEST_ASSERT_MSG_EQ_TOL(r.kinematics.x, 1250.5, 1e-3, "x");
        NS_TEST_ASSERT_MSG_EQ_TOL(r.kinematics.vy, -7.5, 1e-6, "vy");
        NS_TEST_ASSERT_MSG_EQ(r.helloDests.size(), 1u, "adverts intact");

        m.hasKinematics = false;
        Ptr<Packet> bare = Create<Packet>();
        bare->AddHeader(ns3::anthocnet::AntHeader(m));
        ns3::anthocnet::AntHeader in2;
        bare->RemoveHeader(in2);
        NS_TEST_ASSERT_MSG_EQ(in2.Message().hasKinematics, false, "absent, not the origin");
    }
};

// Deterministic multi-hop delivery over SimpleNetDevices.
class AntHocNetDeliveryTestCase : public TestCase {
public:
    AntHocNetDeliveryTestCase() : TestCase("Multi-hop delivery over a 3-node line"), m_rxBytes(0) {}

    void DoRun() override {
        RngSeedManager::SetSeed(1);
        RngSeedManager::SetRun(1);

        NodeContainer nodes;
        nodes.Create(3);

        // Shared SimpleChannel; black-list the 0<->2 link so 0 and 2 are not
        // direct neighbours and traffic must traverse node 1.
        Ptr<SimpleChannel> channel = CreateObject<SimpleChannel>();
        SimpleNetDeviceHelper devHelper;
        NetDeviceContainer devices = devHelper.Install(nodes, channel);
        Ptr<SimpleNetDevice> d0 = DynamicCast<SimpleNetDevice>(devices.Get(0));
        Ptr<SimpleNetDevice> d2 = DynamicCast<SimpleNetDevice>(devices.Get(2));
        channel->BlackList(d0, d2);
        channel->BlackList(d2, d0);

        AntHocNetHelper anthocnet;
        InternetStackHelper internet;
        internet.SetRoutingHelper(anthocnet);
        internet.Install(nodes);

        Ipv4AddressHelper address;
        address.SetBase("10.1.0.0", "255.255.255.0");
        Ipv4InterfaceContainer ifs = address.Assign(devices);

        const uint16_t port = 9;

        // Receiver on node 2 counts bytes.
        Ptr<Socket> rx = Socket::CreateSocket(nodes.Get(2), UdpSocketFactory::GetTypeId());
        rx->Bind(InetSocketAddress(Ipv4Address::GetAny(), port));
        rx->SetRecvCallback(MakeCallback(&AntHocNetDeliveryTestCase::Receive, this));

        // Sender on node 0 -> node 2, after routes have a chance to form.
        Ptr<Socket> tx = Socket::CreateSocket(nodes.Get(0), UdpSocketFactory::GetTypeId());
        tx->Connect(InetSocketAddress(ifs.GetAddress(2), port));
        for (double t = 10.0; t < 18.0; t += 0.5) {
            Simulator::Schedule(Seconds(t), &AntHocNetDeliveryTestCase::Send, this, tx);
        }

        Simulator::Stop(Seconds(20.0));
        Simulator::Run();
        Simulator::Destroy();

        NS_TEST_ASSERT_MSG_GT(m_rxBytes, 0u, "node 2 received no data over the 2-hop path");
    }

private:
    void Send(Ptr<Socket> s) { s->Send(Create<Packet>(64)); }
    void Receive(Ptr<Socket> s) {
        Ptr<Packet> p;
        while ((p = s->Recv())) m_rxBytes += p->GetSize();
    }
    uint32_t m_rxBytes;
};

// #1080 — a unicast ant leaves at ns-3's default TTL, not the base's TTL 1.
//
// AntHocNet's RouteOutput routes a unicast ant by the pheromone table, so an
// ant to a next hop that is no longer a neighbour goes through a gateway that
// relays it at the IP layer. The base's control sockets send with TTL 1 (one
// hop), and the ant was then dropped as TTL-exceeded (S10a); the standard
// cells of grid, FANET, VANET and disaster moved. Every unicast ant of the
// 3-node line's run must leave with a TTL above 1.
class UnicastAntTtlTestCase : public TestCase {
public:
    UnicastAntTtlTestCase() : TestCase("Unicast ants leave at the default TTL (#1080)") {}

    void DoRun() override {
        RngSeedManager::SetSeed(1);
        RngSeedManager::SetRun(1);
        NodeContainer nodes;
        nodes.Create(3);
        Ptr<SimpleChannel> channel = CreateObject<SimpleChannel>();
        SimpleNetDeviceHelper devHelper;
        NetDeviceContainer devices = devHelper.Install(nodes, channel);
        Ptr<SimpleNetDevice> d0 = DynamicCast<SimpleNetDevice>(devices.Get(0));
        Ptr<SimpleNetDevice> d2 = DynamicCast<SimpleNetDevice>(devices.Get(2));
        channel->BlackList(d0, d2);
        channel->BlackList(d2, d0);
        AntHocNetHelper anthocnet;
        InternetStackHelper internet;
        internet.SetRoutingHelper(anthocnet);
        internet.Install(nodes);
        Ipv4AddressHelper address;
        address.SetBase("10.1.0.0", "255.255.255.0");
        Ipv4InterfaceContainer ifs = address.Assign(devices);
        for (uint32_t i = 0; i < nodes.GetN(); ++i) {
            nodes.Get(i)->GetObject<Ipv4L3Protocol>()->TraceConnectWithoutContext(
                "SendOutgoing", MakeCallback(&UnicastAntTtlTestCase::Out, this));
        }
        // Data 0 -> 2 makes the reactive setup's backward ants, unicasts.
        Ptr<Socket> tx = Socket::CreateSocket(nodes.Get(0), UdpSocketFactory::GetTypeId());
        tx->Connect(InetSocketAddress(ifs.GetAddress(2), 9));
        for (double t = 10.0; t < 14.0; t += 0.5) {
            Simulator::Schedule(Seconds(t), [tx]() { tx->Send(Create<Packet>(64)); });
        }
        Simulator::Stop(Seconds(16.0));
        Simulator::Run();
        Simulator::Destroy();

        NS_TEST_ASSERT_MSG_GT(m_unicastAnts, 0u, "the run sent no unicast ant");
        NS_TEST_ASSERT_MSG_EQ(m_ttlOne, 0u, "a unicast ant left with TTL 1");
    }

private:
    void Out(const Ipv4Header& h, Ptr<const Packet> p, uint32_t) {
        if (h.GetProtocol() != UdpL4Protocol::PROT_NUMBER ||
            h.GetDestination().IsSubnetDirectedBroadcast(Ipv4Mask("255.255.255.0")) ||
            h.GetDestination().IsBroadcast()) {
            return;
        }
        UdpHeader udp;
        p->PeekHeader(udp);
        if (udp.GetDestinationPort() != ns3::anthocnet::RoutingProtocol::ANT_PORT) return;
        ++m_unicastAnts;
        if (h.GetTtl() <= 1) ++m_ttlOne;
    }
    uint32_t m_unicastAnts = 0;
    uint32_t m_ttlOne = 0;
};

// Issue #1038 — a deferred packet whose route appeared before its loopback
// reception. RouteOutput found no route and bounced the packet through
// loopback; ns-3 delivers it there as a zero-delay event, and a hello received
// in between gives the node its route. The core then answers onDataPacket with
// a data Unicast, which carries no ant. The adapter sent a default-constructed
// ant to the next hop for it and left the packet queued. It must forward the
// packet at once and send no ant.
class DeferredDataWithRouteTestCase : public TestCase {
public:
    DeferredDataWithRouteTestCase()
        : TestCase("A deferred packet that has a route is forwarded, with no ant (#1038)") {}

    void DoRun() override {
        RngSeedManager::SetSeed(1);
        RngSeedManager::SetRun(1);
        NodeContainer nodes;
        nodes.Create(2);
        Ptr<SimpleChannel> channel = CreateObject<SimpleChannel>();
        SimpleNetDeviceHelper devHelper;
        NetDeviceContainer devices = devHelper.Install(nodes, channel);
        AntHocNetHelper anthocnet;
        InternetStackHelper internet;
        internet.SetRoutingHelper(anthocnet);
        internet.Install(nodes);
        Ipv4AddressHelper address;
        address.SetBase("10.1.0.0", "255.255.255.0");
        Ipv4InterfaceContainer ifs = address.Assign(devices);
        nodes.Get(0)->GetObject<Ipv4L3Protocol>()->TraceConnectWithoutContext(
            "SendOutgoing", MakeCallback(&DeferredDataWithRouteTestCase::Out, this));
        nodes.Get(0)->GetObject<ns3::anthocnet::RoutingProtocol>()->TraceConnectWithoutContext(
            "DataDecision", MakeCallback(&DeferredDataWithRouteTestCase::Decision, this));
        const Ipv4Address dst = ifs.GetAddress(1);
        // At 10 s the hellos have made node 1 a neighbour of node 0.
        Simulator::Schedule(Seconds(10.0), &DeferredDataWithRouteTestCase::LoopbackReception, this,
                            nodes.Get(0), ifs.GetAddress(0), dst);
        Simulator::Stop(Seconds(11.0));
        Simulator::Run();
        Simulator::Destroy();

        NS_TEST_ASSERT_MSG_EQ(m_hadRoute, true, "node 0 had no route: the case was not set up");
        NS_TEST_EXPECT_MSG_EQ(m_unicastAnts, 0u, "an ant was sent for a decision without one");
        NS_TEST_EXPECT_MSG_EQ(m_forwarded, 1u, "the deferred packet was not forwarded at once");
        NS_TEST_EXPECT_MSG_EQ(m_gateway, dst, "forwarded to the wrong next hop");
        NS_TEST_EXPECT_MSG_EQ(m_reported, 1u, "one packet forwarded, not one Unicast reported");
    }

private:
    // What Ipv4L3Protocol does with a packet RouteOutput sent to loopback.
    void LoopbackReception(Ptr<Node> node, Ipv4Address src, Ipv4Address dst) {
        Ptr<Ipv4> ipv4 = node->GetObject<Ipv4>();
        Ptr<Ipv4RoutingProtocol> routing = ipv4->GetRoutingProtocol();
        Ptr<Packet> p = Create<Packet>(64);
        UdpHeader udp;
        udp.SetSourcePort(1000);
        udp.SetDestinationPort(9);
        p->AddHeader(udp);
        Ipv4Header header;
        header.SetSource(src);
        header.SetDestination(dst);
        header.SetProtocol(UdpL4Protocol::PROT_NUMBER);
        header.SetPayloadSize(p->GetSize());
        header.SetTtl(64);

        Socket::SocketErrno err;
        Ptr<Ipv4Route> route = routing->RouteOutput(p, header, nullptr, err);
        m_hadRoute = route && route->GetOutputDevice() != ipv4->GetNetDevice(0);

        m_watching = true;
        routing->RouteInput(p, header, ipv4->GetNetDevice(0),
                            MakeCallback(&DeferredDataWithRouteTestCase::Forward, this),
                            Ipv4RoutingProtocol::MulticastForwardCallback(),
                            Ipv4RoutingProtocol::LocalDeliverCallback(),
                            Ipv4RoutingProtocol::ErrorCallback());
        m_watching = false;
    }
    void Forward(Ptr<Ipv4Route> route, Ptr<const Packet>, const Ipv4Header&) {
        if (!m_watching) return;  // a later flush is not "at once"
        ++m_forwarded;
        m_gateway = route->GetGateway();
    }
    void Out(const Ipv4Header& h, Ptr<const Packet> p, uint32_t) {
        if (!m_watching || h.GetProtocol() != UdpL4Protocol::PROT_NUMBER) return;
        UdpHeader udp;
        p->PeekHeader(udp);
        if (udp.GetDestinationPort() == ns3::anthocnet::RoutingProtocol::ANT_PORT) ++m_unicastAnts;
    }
    void Decision(Ipv4Address, ::anthocnet::core::RouteAction action) {
        if (m_watching && action == ::anthocnet::core::RouteAction::Unicast) ++m_reported;
    }
    bool m_hadRoute = false;
    bool m_watching = false;
    uint32_t m_unicastAnts = 0;
    uint32_t m_reported = 0;
    uint32_t m_forwarded = 0;
    Ipv4Address m_gateway;
};

// Issue #203 — delivery across a node with MORE THAN ONE interface.
//
// Same 3-node line as above, but built from two separate channels on two
// separate subnets, so the middle node has two interfaces:
//
//     0 (10.1.1.1) --- (10.1.1.2) 1 (10.1.2.1) --- (10.1.2.2) 2
//
// This is the satellite/ISL shape (#192, #194) and it fails before #203: the
// data path derived its output device from m_socketAddresses.begin(), so node 1
// forwarded packets for 10.1.2.2 back out of its 10.1.1.0/24 device, and
// backward ants unicast to a canonical address that is not on the link they
// were sent over.
class MultiInterfaceDeliveryTestCase : public TestCase {
public:
    MultiInterfaceDeliveryTestCase()
        : TestCase("Multi-hop delivery through a multi-interface node (#203)"), m_rxBytes(0) {}

    void DoRun() override {
        RngSeedManager::SetSeed(1);
        RngSeedManager::SetRun(1);

        NodeContainer nodes;
        nodes.Create(3);

        // Two point-to-point-style links, each its own channel: 0<->1 and 1<->2.
        // Node 1 therefore holds one device (and one subnet) per link, and 0 and
        // 2 share no medium at all.
        NodeContainer leftPair(nodes.Get(0), nodes.Get(1));
        NodeContainer rightPair(nodes.Get(1), nodes.Get(2));
        SimpleNetDeviceHelper devHelper;
        NetDeviceContainer leftDevs = devHelper.Install(leftPair, CreateObject<SimpleChannel>());
        NetDeviceContainer rightDevs = devHelper.Install(rightPair, CreateObject<SimpleChannel>());

        AntHocNetHelper anthocnet;
        InternetStackHelper internet;
        internet.SetRoutingHelper(anthocnet);
        internet.Install(nodes);

        Ipv4AddressHelper address;
        address.SetBase("10.1.1.0", "255.255.255.0");
        Ipv4InterfaceContainer leftIfs = address.Assign(leftDevs);
        address.SetBase("10.1.2.0", "255.255.255.0");
        Ipv4InterfaceContainer rightIfs = address.Assign(rightDevs);

        const uint16_t port = 9;

        Ptr<Socket> rx = Socket::CreateSocket(nodes.Get(2), UdpSocketFactory::GetTypeId());
        rx->Bind(InetSocketAddress(Ipv4Address::GetAny(), port));
        rx->SetRecvCallback(MakeCallback(&MultiInterfaceDeliveryTestCase::Receive, this));

        // Node 0 -> node 2's address, which lives on the far subnet and is only
        // reachable through node 1's second interface.
        Ptr<Socket> tx = Socket::CreateSocket(nodes.Get(0), UdpSocketFactory::GetTypeId());
        tx->Connect(InetSocketAddress(rightIfs.GetAddress(1), port));
        for (double t = 10.0; t < 18.0; t += 0.5) {
            Simulator::Schedule(Seconds(t), &MultiInterfaceDeliveryTestCase::Send, this, tx);
        }

        Simulator::Stop(Seconds(20.0));
        Simulator::Run();
        Simulator::Destroy();

        NS_TEST_ASSERT_MSG_GT(m_rxBytes, 0u,
                              "node 2 received no data across the multi-interface relay");
    }

private:
    void Send(Ptr<Socket> s) { s->Send(Create<Packet>(64)); }
    void Receive(Ptr<Socket> s) {
        Ptr<Packet> p;
        while ((p = s->Recv())) m_rxBytes += p->GetSize();
    }
    uint32_t m_rxBytes;
};

// #362, S10b of #1019 — a broadcast leaves on every interface in device order,
// whatever order the interfaces came up in.
//
// Node 0 has two devices, each on its own channel and subnet: node 1 on the
// first (10.1.1.0/24), node 2 on the second (10.1.2.0/24). After its first
// interface goes down and comes back up, SwarmRoutingBase lists that
// interface's sockets last, so BroadcastControl would send on interface 2
// first. Every hello must still leave on interface 1, then interface 2, in the
// same instant (BroadcastControlOn in device order), and reach both
// neighbours. (Two interfaces on one subnet, the case the review of #1054
// raised, cannot be tested here: ns-3 sends a subnet-directed broadcast from
// either of them out of the same interface, so the second neighbour hears
// nothing whichever socket sends it.)
class DeviceOrderBroadcastTestCase : public TestCase {
public:
    DeviceOrderBroadcastTestCase()
        : TestCase("Broadcasts leave in device order after an interface down/up (#362)") {}

    void DoRun() override {
        RngSeedManager::SetSeed(1);
        RngSeedManager::SetRun(1);
        NodeContainer nodes;
        nodes.Create(3);
        SimpleNetDeviceHelper devHelper;
        NetDeviceContainer a = devHelper.Install(NodeContainer(nodes.Get(0), nodes.Get(1)),
                                                 CreateObject<SimpleChannel>());
        NetDeviceContainer b = devHelper.Install(NodeContainer(nodes.Get(0), nodes.Get(2)),
                                                 CreateObject<SimpleChannel>());
        AntHocNetHelper anthocnet;
        InternetStackHelper internet;
        internet.SetRoutingHelper(anthocnet);
        internet.Install(nodes);
        Ipv4AddressHelper address;
        address.SetBase("10.1.1.0", "255.255.255.0");
        address.Assign(a);  // node 0's interface 1
        address.SetBase("10.1.2.0", "255.255.255.0");
        address.Assign(b);  // node 0's interface 2

        Ptr<Ipv4> ip0 = nodes.Get(0)->GetObject<Ipv4>();
        ip0->GetObject<Ipv4L3Protocol>()->TraceConnectWithoutContext(
            "Tx", MakeCallback(&DeviceOrderBroadcastTestCase::Tx, this));
        for (uint32_t n = 1; n < 3; ++n) {
            nodes.Get(n)->GetObject<Ipv4>()->GetRoutingProtocol()->TraceConnectWithoutContext(
                "Rx", MakeBoundCallback(&DeviceOrderBroadcastTestCase::Rx, &m_hellosAt[n]));
        }
        Simulator::Schedule(Seconds(3.0), [ip0]() { ip0->SetDown(1); });
        Simulator::Schedule(Seconds(4.0), [ip0]() { ip0->SetUp(1); });
        Simulator::Stop(Seconds(12.0));
        Simulator::Run();
        Simulator::Destroy();
        Close();  // the last group: no later broadcast closed it

        NS_TEST_ASSERT_MSG_GT(m_ticksAfter, 3u, "node 0 sent hellos after the down/up cycle");
        NS_TEST_ASSERT_MSG_EQ(m_badOrder, 0u, "a hello left in another order than interface 1, 2");
        NS_TEST_ASSERT_MSG_GT(m_hellosAt[1], 3u, "node 1 (interface 1) heard node 0's hellos");
        NS_TEST_ASSERT_MSG_GT(m_hellosAt[2], 3u, "node 2 (interface 2) heard node 0's hellos");
    }

private:
    // Node 0's control broadcasts after the cycle, grouped by the instant they
    // left: each group must be exactly interfaces 1, 2.
    void Tx(Ptr<const Packet> p, Ptr<Ipv4>, uint32_t iface) {
        const Time now = Simulator::Now();
        if (now < Seconds(5.0)) return;
        Ipv4Header ip;
        p->PeekHeader(ip);
        if (!ip.GetDestination().IsSubnetDirectedBroadcast(Ipv4Mask("255.255.255.0"))) return;
        if (now != m_groupAt) {
            Close();
            m_groupAt = now;
        }
        m_group.push_back(iface);
    }
    void Close() {
        if (m_group.empty()) return;
        ++m_ticksAfter;
        if (m_group != std::vector<uint32_t>{1, 2}) ++m_badOrder;
        m_group.clear();
    }
    static void Rx(uint32_t* count, uint8_t type, uint8_t) {
        if (Simulator::Now() >= Seconds(5.0) && type == 1) ++*count;  // AntType::Hello
    }

    Time m_groupAt;
    std::vector<uint32_t> m_group;
    uint32_t m_ticksAfter = 0;
    uint32_t m_badOrder = 0;
    uint32_t m_hellosAt[3] = {0, 0, 0};
};

// #1421 — an ICMP error is not application data.
//
// Two neighbours, no traffic. Node 0 reports an unreachable network three
// times: to node 1, which it has a route to, to an address nobody holds, and
// (as a relay) hands on another node's error for such an address. As data (the
// default) the two unknown addresses are flooded for and node 1 becomes a
// session, probed by proactive ants. In the other modes no ant is sent for any
// of them, and only IfRouteExists still delivers the error node 0 has a route
// for. An echo request without a route is data in every mode.
class IcmpErrorRoutingTestCase : public TestCase {
public:
    explicit IcmpErrorRoutingTestCase(const std::string& mode)
        : TestCase("ICMP errors are routed " + mode + " (#1421)"), m_mode(mode) {}

    void DoRun() override {
        RngSeedManager::SetSeed(1);
        RngSeedManager::SetRun(1);
        NodeContainer nodes;
        nodes.Create(2);
        SimpleNetDeviceHelper devHelper;
        NetDeviceContainer devs = devHelper.Install(nodes, CreateObject<SimpleChannel>());
        AntHocNetHelper anthocnet;
        anthocnet.Set("IcmpErrorRouting", StringValue(m_mode));
        InternetStackHelper internet;
        internet.SetRoutingHelper(anthocnet);
        internet.Install(nodes);
        Ipv4AddressHelper address;
        address.SetBase("10.1.1.0", "255.255.255.0");
        Ipv4InterfaceContainer ifs = address.Assign(devs);

        Ptr<Node> n0 = nodes.Get(0);
        Ptr<ns3::anthocnet::RoutingProtocol> rp = DynamicCast<ns3::anthocnet::RoutingProtocol>(
            n0->GetObject<Ipv4>()->GetRoutingProtocol());
        rp->TraceConnectWithoutContext("Tx", MakeCallback(&IcmpErrorRoutingTestCase::Ant, this));
        rp->TraceConnectWithoutContext("IcmpError",
                                       MakeCallback(&IcmpErrorRoutingTestCase::Error, this));
        n0->GetObject<Ipv4L3Protocol>()->TraceConnectWithoutContext(
            "Tx", MakeCallback(&IcmpErrorRoutingTestCase::IpTx, this));

        const Ipv4Address peer = ifs.GetAddress(1);
        Simulator::Schedule(Seconds(5.0), [n0, peer]() { Report(n0, peer); });
        Simulator::Schedule(Seconds(6.0), [n0]() { Report(n0, Ipv4Address("10.1.1.77")); });
        Simulator::Schedule(Seconds(7.0), [this, rp, devs, peer]() {
            Relay(rp, devs.Get(0), peer, Icmpv4Header::ICMPV4_TIME_EXCEEDED, "10.1.1.78");
        });
        Simulator::Schedule(Seconds(40.0), [this]() { m_antsForErrors = m_ants; });
        Simulator::Schedule(Seconds(41.0), [this, rp, devs, peer]() {
            Relay(rp, devs.Get(0), peer, Icmpv4Header::ICMPV4_ECHO, "10.1.1.79");
        });
        Simulator::Stop(Seconds(42.0));
        Simulator::Run();
        Simulator::Destroy();

        const bool asData = m_mode == "AsData";
        NS_TEST_EXPECT_MSG_EQ((m_antsForErrors > 0), asData,
                              m_antsForErrors << " ants were sent for ICMP errors");
        NS_TEST_EXPECT_MSG_GT(m_ants, m_antsForErrors, "an echo request starts a discovery");
        NS_TEST_EXPECT_MSG_EQ(m_errors, 3u, "the trace counts each error once");
        NS_TEST_EXPECT_MSG_EQ(m_relayed, 1u, "one of them is relayed");
        const uint32_t routed = m_mode == "Never" ? 0 : 1;
        NS_TEST_EXPECT_MSG_EQ(m_routed, routed, "errors that got a route");
        NS_TEST_EXPECT_MSG_EQ(m_sent, routed, "errors node 0 put on the link");
        // The relayed error is dropped with its trace, not held and not lost.
        NS_TEST_EXPECT_MSG_EQ(m_refusedBeforeEcho, (asData ? 0u : 1u), "relayed errors refused");
    }

private:
    // Node `n` reports to `source` that a datagram of its had no route.
    static void Report(Ptr<Node> n, Ipv4Address source) {
        Ipv4Header offending;
        offending.SetSource(source);
        offending.SetDestination(Ipv4Address("10.9.9.9"));
        offending.SetProtocol(17);
        n->GetObject<Icmpv4L4Protocol>()->SendDestUnreachNetwork(offending, Create<Packet>(64));
    }
    // An ICMP message of `type` for `dst` reaches `rp` from `from`, to be forwarded.
    void Relay(Ptr<ns3::anthocnet::RoutingProtocol> rp, Ptr<NetDevice> dev, Ipv4Address from,
               uint8_t type, const char* dst) {
        Ptr<Packet> p = Create<Packet>(32);
        Icmpv4Header icmp;
        icmp.SetType(type);
        p->AddHeader(icmp);
        Ipv4Header ip;
        ip.SetSource(from);
        ip.SetDestination(Ipv4Address(dst));
        ip.SetProtocol(1);
        ip.SetTtl(10);
        ip.SetPayloadSize(p->GetSize());
        const bool handled =
            rp->RouteInput(p, ip, dev, MakeCallback(&IcmpErrorRoutingTestCase::Forward, this),
                           Ipv4RoutingProtocol::MulticastForwardCallback(),
                           Ipv4RoutingProtocol::LocalDeliverCallback(),
                           MakeCallback(&IcmpErrorRoutingTestCase::Refused, this));
        NS_TEST_EXPECT_MSG_EQ(handled, true, "the router took the packet");
    }
    void Forward(Ptr<Ipv4Route>, Ptr<const Packet>, const Ipv4Header&) {}
    void Refused(Ptr<const Packet>, const Ipv4Header&, Socket::SocketErrno) {
        if (Simulator::Now() == Seconds(7.0)) ++m_refusedBeforeEcho;
    }
    void Ant(uint8_t type, uint8_t, bool) {
        if (type != 1) ++m_ants;  // every ant but a hello
    }
    void Error(Ipv4Address, bool relayed, bool routed) {
        // Later ones are ns-3.49's own: a held error that times out has no route
        // either, which it reports in turn (Ipv4L3Protocol::SendIcmpNoRoute).
        if (Simulator::Now() > Seconds(7.0)) return;
        ++m_errors;
        m_relayed += relayed ? 1 : 0;
        m_routed += routed ? 1 : 0;
    }
    void IpTx(Ptr<const Packet> p, Ptr<Ipv4>, uint32_t iface) {
        Ipv4Header ip;
        p->PeekHeader(ip);
        if (iface != 0 && ip.GetProtocol() == 1) ++m_sent;
    }

    std::string m_mode;
    uint32_t m_ants = 0;
    uint32_t m_antsForErrors = 0;
    uint32_t m_errors = 0;
    uint32_t m_relayed = 0;
    uint32_t m_routed = 0;
    uint32_t m_sent = 0;
    uint32_t m_refusedBeforeEcho = 0;
};

// #1482 — a sink on IcmpError takes the node down.
//
// Node 0 meets one ICMP error, its own or one to relay, for its neighbour or for
// an address nobody holds, and crashes in the trace. It must not forward the error,
// hold it or start a discovery for it afterwards; nor when it starts again at
// once (#974).
class IcmpErrorSinkTestCase : public TestCase {
public:
    IcmpErrorSinkTestCase(bool relay, bool route, bool restart)
        : TestCase(std::string(restart ? "Crash and restart" : "Crash") +
                   " from an IcmpError sink, " + (relay ? "relayed" : "own") +
                   (route ? " error with" : " error without") + " a route (#1482)"),
          m_relay(relay),
          m_route(route),
          m_restart(restart) {}

    void DoRun() override {
        RngSeedManager::SetSeed(1);
        RngSeedManager::SetRun(1);
        NodeContainer nodes;
        nodes.Create(2);
        SimpleNetDeviceHelper devHelper;
        NetDeviceContainer devs = devHelper.Install(nodes, CreateObject<SimpleChannel>());
        AntHocNetHelper anthocnet;
        InternetStackHelper internet;
        internet.SetRoutingHelper(anthocnet);
        internet.Install(nodes);
        Ipv4AddressHelper address;
        address.SetBase("10.1.1.0", "255.255.255.0");
        const Ipv4Address peer = address.Assign(devs).GetAddress(1);
        const Ptr<Node> n0 = nodes.Get(0);
        m_protocol = DynamicCast<ns3::anthocnet::RoutingProtocol>(
            n0->GetObject<Ipv4>()->GetRoutingProtocol());
        m_protocol->TraceConnectWithoutContext("IcmpError",
                                               MakeCallback(&IcmpErrorSinkTestCase::Error, this));
        m_protocol->TraceConnectWithoutContext("Tx",
                                               MakeCallback(&IcmpErrorSinkTestCase::Ant, this));
        n0->GetObject<Ipv4L3Protocol>()->TraceConnectWithoutContext(
            "Tx", MakeCallback(&IcmpErrorSinkTestCase::IpTx, this));

        const Ipv4Address target = m_route ? peer : Ipv4Address("10.1.1.77");
        const Ptr<NetDevice> dev = devs.Get(0);
        Simulator::Schedule(Seconds(5.0), [this, n0, dev, peer, target]() {
            m_relay ? Relay(dev, peer, target) : Report(n0, target);
            m_held = m_protocol->GetDeferredQueue()->Size();
        });
        Simulator::Stop(Seconds(8.0));  // hellos would have gone out by then
        Simulator::Run();
        m_protocol = nullptr;
        Simulator::Destroy();

        NS_TEST_EXPECT_MSG_EQ(m_errors, 1u, "the node met one error");
        NS_TEST_EXPECT_MSG_EQ(m_routed, m_route, "whether it had a route");
        NS_TEST_EXPECT_MSG_EQ(m_held, 0u, "the node held the error");
        NS_TEST_EXPECT_MSG_EQ(m_sent, 0u, "the node sent something for the error");
    }

private:
    static void Report(Ptr<Node> n, Ipv4Address source) {
        Ipv4Header offending;
        offending.SetSource(source);
        offending.SetDestination(Ipv4Address("10.9.9.9"));
        offending.SetProtocol(17);
        n->GetObject<Icmpv4L4Protocol>()->SendDestUnreachNetwork(offending, Create<Packet>(64));
    }
    void Relay(Ptr<NetDevice> dev, Ipv4Address from, Ipv4Address target) {
        Ptr<Packet> p = Create<Packet>(32);
        Icmpv4Header icmp;
        icmp.SetType(Icmpv4Header::ICMPV4_TIME_EXCEEDED);
        p->AddHeader(icmp);
        Ipv4Header ip;
        ip.SetSource(from);
        ip.SetDestination(target);
        ip.SetProtocol(1);
        ip.SetTtl(10);
        ip.SetPayloadSize(p->GetSize());
        m_protocol->RouteInput(p, ip, dev, MakeCallback(&IcmpErrorSinkTestCase::Forward, this),
                               Ipv4RoutingProtocol::MulticastForwardCallback(),
                               Ipv4RoutingProtocol::LocalDeliverCallback(),
                               Ipv4RoutingProtocol::ErrorCallback());
    }
    void Error(Ipv4Address, bool, bool routed) {
        ++m_errors;
        m_routed = routed;
        m_protocol->Crash();
        if (m_restart) {
            m_protocol->Start();
            m_event = Simulator::GetEventCount();
        }
    }
    void Forward(Ptr<Ipv4Route>, Ptr<const Packet>, const Ipv4Header&) { ++m_sent; }
    void Ant(uint8_t, uint8_t, bool) { Count(); }
    void IpTx(Ptr<const Packet>, Ptr<Ipv4>, uint32_t) { Count(); }
    void Count() {
        if (m_protocol && m_protocol->IsDown()) ++m_sent;
        if (m_event != 0 && Simulator::GetEventCount() == m_event) ++m_sent;
    }

    bool m_relay;
    bool m_route;
    bool m_restart;
    uint64_t m_event = 0;  // the event the node restarted in
    Ptr<ns3::anthocnet::RoutingProtocol> m_protocol;
    uint32_t m_errors = 0;
    bool m_routed = false;
    uint32_t m_held = 0;
    uint32_t m_sent = 0;
};

// #1420 — an ant that arrives over another link than its address's.
//
// Node 0 -- node 1 -- node 2, a link and a subnet each. Node 0 sends ants to
// node 1 by its address on the far link, which node 1 receives on the near one:
// a forward one under node 0's own address there, then a forward and a backward
// one under an address of no link of node 1. The StrayAnt trace reports each
// once, and none reaches the core. A datagram too short for an ant is not one.
//
// With `crashes` the trace's sink crashes node 1 at the first ant (#1482): it
// then meets no other.
class StrayAntTestCase : public TestCase {
public:
    explicit StrayAntTestCase(bool crashes)
        : TestCase(std::string("An ant for another link's address is counted and dropped") +
                   (crashes ? ", crash from the sink (#1482)" : " (#1420)")),
          m_crashes(crashes) {}

    void DoRun() override {
        RngSeedManager::SetSeed(1);
        RngSeedManager::SetRun(1);
        NodeContainer nodes;
        nodes.Create(3);
        SimpleNetDeviceHelper devHelper;
        NetDeviceContainer near = devHelper.Install(NodeContainer(nodes.Get(0), nodes.Get(1)),
                                                    CreateObject<SimpleChannel>());
        NetDeviceContainer far = devHelper.Install(NodeContainer(nodes.Get(1), nodes.Get(2)),
                                                   CreateObject<SimpleChannel>());
        AntHocNetHelper anthocnet;
        InternetStackHelper internet;
        internet.SetRoutingHelper(anthocnet);
        internet.Install(nodes);
        Ipv4AddressHelper address;
        address.SetBase("10.1.1.0", "255.255.255.0");
        const Ipv4Address nearAddress = address.Assign(near).GetAddress(0);
        address.SetBase("10.1.2.0", "255.255.255.0");
        const Ipv4Address target = address.Assign(far).GetAddress(0);

        m_protocol = DynamicCast<ns3::anthocnet::RoutingProtocol>(
            nodes.Get(1)->GetObject<Ipv4>()->GetRoutingProtocol());
        m_protocol->TraceConnectWithoutContext("StrayAnt",
                                               MakeCallback(&StrayAntTestCase::Stray, this));
        m_protocol->TraceConnectWithoutContext("Rx", MakeCallback(&StrayAntTestCase::Rx, this));

        const Ptr<NetDevice> out = near.Get(0);
        const Address mac = near.Get(1)->GetAddress();
        const Ipv4Address stranger("10.8.8.8");
        Simulator::Schedule(Seconds(5.0), [=]() {
            SendAnt(out, mac, nearAddress, target, "10.7.7.1", AntDirection::Up);
        });
        Simulator::Schedule(Seconds(5.1), [=]() {
            SendAnt(out, mac, stranger, target, "10.7.7.2", AntDirection::Up);
        });
        Simulator::Schedule(Seconds(5.2), [=]() {
            SendAnt(out, mac, stranger, target, "10.7.7.3", AntDirection::Down);
        });
        Simulator::Schedule(Seconds(5.3), [=]() {
            Send(out, mac, Create<Packet>(3), nearAddress, target);  // too short for an ant
        });
        Simulator::Stop(Seconds(6.0));
        Simulator::Run();
        Simulator::Destroy();
        m_protocol = nullptr;

        NS_TEST_EXPECT_MSG_EQ(m_stray, m_crashes ? 1u : 3u, "the trace counts each stray ant once");
        NS_TEST_EXPECT_MSG_EQ(m_backward, m_crashes ? 0u : 1u, "the trace names the direction");
        NS_TEST_EXPECT_MSG_EQ(m_wrong, 0u, "the trace names the type and the arrival interface");
        NS_TEST_EXPECT_MSG_EQ(m_received, 0u, "a stray ant reached the core");
    }

private:
    // Puts the ant on the wire from device `out`, addressed at the link layer to
    // `mac`, as the relay that hands it on would.
    static void SendAnt(Ptr<NetDevice> out, const Address& mac, Ipv4Address source,
                        Ipv4Address target, const char* origin, AntDirection direction) {
        AntMessage ant;
        ant.type = ::anthocnet::core::AntType::Reactive;
        ant.direction = direction;
        ant.src = static_cast<::anthocnet::core::NodeAddress>(Ipv4Address(origin).Get());
        ant.dst = static_cast<::anthocnet::core::NodeAddress>(Ipv4Address("10.7.7.9").Get());
        ant.seqNum = 1;
        ant.visited.push(ant.src);
        Ptr<Packet> p = Create<Packet>();
        p->AddHeader(ns3::anthocnet::AntHeader(ant));
        Send(out, mac, p, source, target);
    }
    static void Send(Ptr<NetDevice> out, const Address& mac, Ptr<Packet> p, Ipv4Address source,
                     Ipv4Address target) {
        UdpHeader udp;
        udp.SetSourcePort(ns3::anthocnet::RoutingProtocol::ANT_PORT);
        udp.SetDestinationPort(ns3::anthocnet::RoutingProtocol::ANT_PORT);
        p->AddHeader(udp);
        Ipv4Header ip;
        ip.SetSource(source);
        ip.SetDestination(target);
        ip.SetProtocol(17);
        ip.SetTtl(60);
        ip.SetPayloadSize(p->GetSize());
        p->AddHeader(ip);
        out->Send(p, mac, Ipv4L3Protocol::PROT_NUMBER);
    }
    void Stray(uint8_t type, uint8_t direction, uint32_t interface) {
        ++m_stray;
        if (direction == static_cast<uint8_t>(AntDirection::Down)) ++m_backward;
        if (type != REACTIVE || interface != 1) ++m_wrong;
        if (m_crashes) m_protocol->Crash();
    }
    void Rx(uint8_t type, uint8_t) {
        if (type == REACTIVE) ++m_received;
    }

    static constexpr auto REACTIVE = static_cast<uint8_t>(::anthocnet::core::AntType::Reactive);
    bool m_crashes;
    Ptr<ns3::anthocnet::RoutingProtocol> m_protocol;
    uint32_t m_stray = 0;
    uint32_t m_backward = 0;
    uint32_t m_wrong = 0;
    uint32_t m_received = 0;
};

// #204 — hellos on point-to-point links every N ticks, liveness from the up
// interface in between.
//
// The #203 relay with both links in point-to-point mode. Run once sending a
// hello every tick (P2pHelloEvery=1) and once every 5th tick: delivery must
// hold in both (the peer map #203 needs is learned from the hellos still sent,
// and no neighbour expires between them), and the relay must transmit fewer
// packets with the throttle. The run is long enough for the timer jitter to
// move the two ends' hello ticks apart: then a neighbour that is refreshed only
// on the ticks without a hello goes two intervals unrefreshed and expires.
class P2pHelloThrottleTestCase : public TestCase {
public:
    P2pHelloThrottleTestCase()
        : TestCase("Point-to-point hello throttle keeps delivery, sends less (#204)") {}

    void DoRun() override {
        uint32_t rx1 = 0, rx5 = 0, tx1 = 0, tx5 = 0;
        RunOnce(1, rx1, tx1);
        NS_TEST_ASSERT_MSG_EQ(m_linkFail, 0u, "a stable line reported a link failure");
        RunOnce(5, rx5, tx5);
        NS_TEST_ASSERT_MSG_EQ(m_linkFail, 0u,
                              "the throttle let a live neighbour expire on a link that is up");
        NS_TEST_ASSERT_MSG_GT(rx1, 0u, "no delivery with a hello every tick");
        NS_TEST_ASSERT_MSG_GT(rx5, 0u, "no delivery with a hello every 5th tick");
        NS_TEST_ASSERT_MSG_EQ(rx5, rx1, "the throttle lost data on a stable line");
        NS_TEST_ASSERT_MSG_LT(tx5, tx1, "the throttle did not reduce the relay's transmissions");
    }

private:
    void RunOnce(uint32_t every, uint32_t& rxBytes, uint32_t& relayTx) {
        RngSeedManager::SetSeed(1);
        RngSeedManager::SetRun(1);
        m_rx = 0;
        m_tx = 0;
        m_linkFail = 0;
        NodeContainer nodes;
        nodes.Create(3);
        SimpleNetDeviceHelper devHelper;
        devHelper.SetNetDevicePointToPointMode(true);
        NetDeviceContainer leftDevs = devHelper.Install(NodeContainer(nodes.Get(0), nodes.Get(1)),
                                                        CreateObject<SimpleChannel>());
        NetDeviceContainer rightDevs = devHelper.Install(NodeContainer(nodes.Get(1), nodes.Get(2)),
                                                         CreateObject<SimpleChannel>());
        AntHocNetHelper anthocnet;
        anthocnet.Set("P2pHelloEvery", UintegerValue(every));
        InternetStackHelper internet;
        internet.SetRoutingHelper(anthocnet);
        internet.Install(nodes);
        Ipv4AddressHelper address;
        address.SetBase("10.1.1.0", "255.255.255.0");
        address.Assign(leftDevs);
        address.SetBase("10.1.2.0", "255.255.255.0");
        Ipv4InterfaceContainer rightIfs = address.Assign(rightDevs);
        nodes.Get(1)->GetObject<Ipv4L3Protocol>()->TraceConnectWithoutContext(
            "Tx", MakeCallback(&P2pHelloThrottleTestCase::CountTx, this));
        for (uint32_t i = 0; i < nodes.GetN(); ++i) {
            nodes.Get(i)->GetObject<Ipv4>()->GetRoutingProtocol()->TraceConnectWithoutContext(
                "Tx", MakeCallback(&P2pHelloThrottleTestCase::CountLinkFail, this));
        }

        const uint16_t port = 9;
        Ptr<Socket> rx = Socket::CreateSocket(nodes.Get(2), UdpSocketFactory::GetTypeId());
        rx->Bind(InetSocketAddress(Ipv4Address::GetAny(), port));
        rx->SetRecvCallback(MakeCallback(&P2pHelloThrottleTestCase::Receive, this));
        Ptr<Socket> tx = Socket::CreateSocket(nodes.Get(0), UdpSocketFactory::GetTypeId());
        tx->Connect(InetSocketAddress(rightIfs.GetAddress(1), port));
        for (double t = 10.0; t < 298.0; t += 0.5) {
            Simulator::Schedule(Seconds(t), &P2pHelloThrottleTestCase::Send, tx);
        }
        Simulator::Stop(Seconds(300.0));
        Simulator::Run();
        Simulator::Destroy();
        rxBytes = m_rx;
        relayTx = m_tx;
    }
    static void Send(Ptr<Socket> s) { s->Send(Create<Packet>(64)); }
    void Receive(Ptr<Socket> s) {
        Ptr<Packet> p;
        while ((p = s->Recv())) m_rx += p->GetSize();
    }
    void CountTx(Ptr<const Packet>, Ptr<Ipv4>, uint32_t) { ++m_tx; }
    void CountLinkFail(uint8_t type, uint8_t, bool) {
        if (type == static_cast<uint8_t>(AntType::LinkFail)) ++m_linkFail;
    }
    uint32_t m_rx = 0;
    uint32_t m_tx = 0;
    uint32_t m_linkFail = 0;
};

// #641 — StrongestNextHop, the read-only query --vizTrace draws routes with.
//
// On a three-node point-to-point line the only route from node 0 to node 2 is
// through node 1, so once data has flowed the strongest next hop node 0 holds
// toward node 2 must be node 1's address on their shared link. Before the
// protocol starts, the query answers 0.0.0.0 rather than guessing.
class StrongestNextHopTestCase : public TestCase {
public:
    StrongestNextHopTestCase()
        : TestCase("StrongestNextHop names the route the pheromone holds (#641)") {}

    void DoRun() override {
        using ns3::anthocnet::RoutingProtocol;
        RngSeedManager::SetSeed(1);
        RngSeedManager::SetRun(1);
        NodeContainer nodes;
        nodes.Create(3);
        SimpleNetDeviceHelper devHelper;
        devHelper.SetNetDevicePointToPointMode(true);
        NetDeviceContainer leftDevs = devHelper.Install(NodeContainer(nodes.Get(0), nodes.Get(1)),
                                                        CreateObject<SimpleChannel>());
        NetDeviceContainer rightDevs = devHelper.Install(NodeContainer(nodes.Get(1), nodes.Get(2)),
                                                         CreateObject<SimpleChannel>());
        AntHocNetHelper anthocnet;
        InternetStackHelper internet;
        internet.SetRoutingHelper(anthocnet);
        internet.Install(nodes);
        Ipv4AddressHelper address;
        address.SetBase("10.1.1.0", "255.255.255.0");
        Ipv4InterfaceContainer leftIfs = address.Assign(leftDevs);
        address.SetBase("10.1.2.0", "255.255.255.0");
        Ipv4InterfaceContainer rightIfs = address.Assign(rightDevs);
        Ptr<RoutingProtocol> rp0 =
            DynamicCast<RoutingProtocol>(nodes.Get(0)->GetObject<Ipv4>()->GetRoutingProtocol());
        NS_TEST_ASSERT_MSG_NE(rp0, nullptr, "node 0 runs AntHocNet");
        const Ipv4Address dest = rightIfs.GetAddress(1);
        const Ipv4Address relay = leftIfs.GetAddress(1);  // read before Destroy
        NS_TEST_ASSERT_MSG_EQ(rp0->StrongestNextHop(dest), Ipv4Address(),
                              "a query before the protocol starts answers 0.0.0.0");

        const uint16_t port = 9;
        Ptr<Socket> rx = Socket::CreateSocket(nodes.Get(2), UdpSocketFactory::GetTypeId());
        rx->Bind(InetSocketAddress(Ipv4Address::GetAny(), port));
        Ptr<Socket> tx = Socket::CreateSocket(nodes.Get(0), UdpSocketFactory::GetTypeId());
        tx->Connect(InetSocketAddress(dest, port));
        for (double t = 5.0; t < 15.0; t += 0.5) {
            Simulator::Schedule(Seconds(t), &StrongestNextHopTestCase::Send, tx);
        }
        Ipv4Address seen;
        Simulator::Schedule(Seconds(15.0), [&]() { seen = rp0->StrongestNextHop(dest); });
        Simulator::Stop(Seconds(16.0));
        Simulator::Run();
        Simulator::Destroy();
        NS_TEST_ASSERT_MSG_EQ(seen, relay, "node 0's strongest next hop toward node 2 is node 1");
    }

private:
    static void Send(Ptr<Socket> s) { s->Send(Create<Packet>(64)); }
};

// #206 — the per-next-hop congestion signal on non-wifi devices.
//
// The same multi-interface relay shape as the #203 test (one SimpleNetDevice
// per link, so node 1 has one transmit queue per neighbour), with the relay's
// egress toward node 2 slowed to 32 kb/s so a data burst backlogs that queue
// while the queue toward node 0 stays idle. The ILinkState surface must then
// DISCRIMINATE: a positive backlog and a sampled service time toward the
// loaded next hop, (near-)nothing toward the idle one, and an aggregate at
// least as large as any single queue. A node-wide signal cannot pass this —
// it would read the same value for both hops, which is exactly the silent
// failure #206 exists to prevent.
class PerHopCongestionSignalTestCase : public TestCase {
public:
    PerHopCongestionSignalTestCase()
        : TestCase("Per-next-hop congestion signal on non-wifi devices (#206)"),
          m_qLoaded(0),
          m_qIdle(0),
          m_qAggregate(0),
          m_tLoaded(0.0),
          m_tIdle(0.0) {}

    void DoRun() override {
        using ns3::anthocnet::RoutingProtocol;
        RngSeedManager::SetSeed(1);
        RngSeedManager::SetRun(1);

        NodeContainer nodes;
        nodes.Create(3);

        NodeContainer leftPair(nodes.Get(0), nodes.Get(1));
        NodeContainer rightPair(nodes.Get(1), nodes.Get(2));
        SimpleNetDeviceHelper devHelper;
        NetDeviceContainer leftDevs = devHelper.Install(leftPair, CreateObject<SimpleChannel>());
        NetDeviceContainer rightDevs = devHelper.Install(rightPair, CreateObject<SimpleChannel>());

        // Slow the relay's egress toward node 2. The left link keeps the
        // default infinite rate, so its queue drains instantly and stays idle.
        Ptr<SimpleNetDevice> relayRight = DynamicCast<SimpleNetDevice>(rightDevs.Get(0));
        relayRight->SetAttribute("DataRate", DataRateValue(DataRate("32kbps")));

        AntHocNetHelper anthocnet;
        InternetStackHelper internet;
        internet.SetRoutingHelper(anthocnet);
        internet.Install(nodes);

        Ipv4AddressHelper address;
        address.SetBase("10.1.1.0", "255.255.255.0");
        Ipv4InterfaceContainer leftIfs = address.Assign(leftDevs);
        address.SetBase("10.1.2.0", "255.255.255.0");
        Ipv4InterfaceContainer rightIfs = address.Assign(rightDevs);

        const uint16_t port = 9;
        Ptr<Socket> rx = Socket::CreateSocket(nodes.Get(2), UdpSocketFactory::GetTypeId());
        rx->Bind(InetSocketAddress(Ipv4Address::GetAny(), port));
        rx->SetRecvCallback(MakeCallback(&PerHopCongestionSignalTestCase::Drain, this));

        // A sustained 1000-byte burst from node 0: at 32 kb/s the relay drains
        // ~4 pkt/s, so sending 40/s from t=10 guarantees a deep backlog toward
        // node 2 at the probe time.
        Ptr<Socket> tx = Socket::CreateSocket(nodes.Get(0), UdpSocketFactory::GetTypeId());
        tx->Connect(InetSocketAddress(rightIfs.GetAddress(1), port));
        for (double t = 10.0; t < 14.0; t += 0.025) {
            Simulator::Schedule(Seconds(t), &PerHopCongestionSignalTestCase::Send, this, tx);
        }

        Simulator::Schedule(Seconds(13.0), &PerHopCongestionSignalTestCase::Probe, this,
                            nodes.Get(1), RoutingProtocol::ToCore(rightIfs.GetAddress(1)),
                            RoutingProtocol::ToCore(leftIfs.GetAddress(0)));

        Simulator::Stop(Seconds(15.0));
        Simulator::Run();
        Simulator::Destroy();

        NS_TEST_ASSERT_MSG_GT(m_qLoaded, 0, "no backlog read toward the loaded next hop");
        // The instant-drain queue can momentarily hold the packet being
        // serialised within a timestep; anything beyond that is a real backlog
        // and breaks the discrimination this test pins.
        NS_TEST_ASSERT_MSG_LT(m_qIdle, 2, "backlog read toward the idle next hop");
        NS_TEST_ASSERT_MSG_GT(m_qLoaded, m_qIdle, "signal does not discriminate between next hops");
        NS_TEST_ASSERT_MSG_GT_OR_EQ(m_qAggregate, m_qLoaded,
                                    "aggregate smaller than a single queue");
        // Service time toward the loaded hop: sampled (positive) and at the
        // serialisation scale — 1000 B at 32 kb/s is 0.25 s; ants are smaller.
        // A value near an ISL's propagation delay would mean the decomposition
        // folded propagation in, which it must not.
        NS_TEST_ASSERT_MSG_GT(m_tLoaded, 0.0, "no service-time sample toward the loaded next hop");
        NS_TEST_ASSERT_MSG_LT(m_tLoaded, 1.0, "service time off the serialisation scale");
        NS_TEST_ASSERT_MSG_EQ(m_tIdle, 0.0, "service-time sample on the never-backlogged link");
    }

private:
    void Send(Ptr<Socket> s) { s->Send(Create<Packet>(1000)); }
    void Drain(Ptr<Socket> s) {
        Ptr<Packet> p;
        while ((p = s->Recv())) {
        }
    }
    void Probe(Ptr<Node> relay, ::anthocnet::core::NodeAddress towardLoaded,
               ::anthocnet::core::NodeAddress towardIdle) {
        Ptr<ns3::anthocnet::RoutingProtocol> rp =
            relay->GetObject<ns3::anthocnet::RoutingProtocol>();
        NS_TEST_ASSERT_MSG_EQ((rp != nullptr), true, "relay has no AntHocNet protocol");
        if (!rp) return;
        m_qLoaded = rp->macQueueLength(towardLoaded);
        m_qIdle = rp->macQueueLength(towardIdle);
        m_qAggregate = rp->macQueueLength(::anthocnet::core::kInvalidAddress);
        m_tLoaded = rp->macServiceTime(towardLoaded);
        m_tIdle = rp->macServiceTime(towardIdle);
    }

    int m_qLoaded;
    int m_qIdle;
    int m_qAggregate;
    double m_tLoaded;
    double m_tIdle;
};

// B3 — address mapping never aliases the core's kInvalidAddress sentinel.
class AddressMappingTestCase : public TestCase {
public:
    AddressMappingTestCase() : TestCase("ToCore/ToIpv4 address mapping (B3)") {}

    void DoRun() override {
        using ns3::anthocnet::RoutingProtocol;
        const ::anthocnet::core::NodeAddress invalid = ::anthocnet::core::kInvalidAddress;

        // The limited broadcast must never collide with "no route" (-1).
        NS_TEST_ASSERT_MSG_NE(RoutingProtocol::ToCore(Ipv4Address("255.255.255.255")), invalid,
                              "broadcast aliases kInvalidAddress");

        // MSB-set / arbitrary unicast addresses round-trip without aliasing it.
        const char* addrs[] = {"128.0.0.1", "200.1.2.3", "10.1.0.5", "192.168.1.1"};
        for (const char* s : addrs) {
            Ipv4Address a(s);
            ::anthocnet::core::NodeAddress core = RoutingProtocol::ToCore(a);
            NS_TEST_ASSERT_MSG_NE(core, invalid, "unicast aliases kInvalidAddress");
            NS_TEST_ASSERT_MSG_EQ(RoutingProtocol::ToIpv4(core), a, "round-trip");
        }
    }
};

// #918: the pending queue's in-place flush, now swarm-core's DeferredPacketQueue
// configured as AntHocNet's (ConfigurePendingQueue; S10b of #1019). Every
// backward ant at every node flushes its origin, so a flush for a destination
// with nothing queued must leave the queue exactly as it was; a real flush
// hands out that destination's packets in queue order and keeps the others'
// order; an aged entry is still purged first, through its error callback, and
// counted against its hold reason.
class RequestQueueInPlaceTestCase : public TestCase {
public:
    RequestQueueInPlaceTestCase()
        : TestCase("Pending queue: in-place, order-preserving flush (#918)") {}

    void DoRun() override {
        using ns3::DeferredPacket;
        using ns3::DeferredPacketQueue;
        Ptr<DeferredPacketQueue> q = CreateObject<DeferredPacketQueue>();
        ns3::anthocnet::ConfigurePendingQueue(*q, Seconds(10), Seconds(0.2), Seconds(0));
        const char* dsts[] = {"10.0.0.1", "10.0.0.2", "10.0.0.1", "10.0.0.3", "10.0.0.2"};
        std::vector<uint64_t> uids;
        for (const char* d : dsts) {
            DeferredPacket e;
            e.packet = Create<Packet>(8);
            e.header.SetDestination(Ipv4Address(d));
            uids.push_back(e.packet->GetUid());
            q->Enqueue(e);
        }

        // No match: nothing out, nothing moved.
        std::vector<DeferredPacket> out = q->Release(Ipv4Address("10.0.0.9"));
        NS_TEST_ASSERT_MSG_EQ(out.size(), 0u, "a flush with no match dequeues nothing");
        NS_TEST_ASSERT_MSG_EQ(q->Size(), 5u, "a flush with no match keeps every entry");

        // A match: that destination's packets, in queue order.
        out = q->Release(Ipv4Address("10.0.0.1"));
        NS_TEST_ASSERT_MSG_EQ(out.size(), 2u, "both packets for 10.0.0.1");
        NS_TEST_ASSERT_MSG_EQ(out[0].packet->GetUid(), uids[0], "queue order kept (1st)");
        NS_TEST_ASSERT_MSG_EQ(out[1].packet->GetUid(), uids[2], "queue order kept (2nd)");
        NS_TEST_ASSERT_MSG_EQ(q->Size(), 3u, "the other three stay");

        // The rest kept their order: drain them one destination at a time.
        std::vector<DeferredPacket> rest = q->Release(Ipv4Address("10.0.0.2"));
        for (DeferredPacket& e : q->Release(Ipv4Address("10.0.0.3"))) rest.push_back(e);
        NS_TEST_ASSERT_MSG_EQ(rest.size(), 3u, "three left");
        NS_TEST_ASSERT_MSG_EQ(rest[0].packet->GetUid(), uids[1], "kept order (10.0.0.2 first)");
        NS_TEST_ASSERT_MSG_EQ(rest[1].packet->GetUid(), uids[4], "kept order (10.0.0.2 second)");
        NS_TEST_ASSERT_MSG_EQ(rest[2].packet->GetUid(), uids[3], "kept order (10.0.0.3)");
        NS_TEST_ASSERT_MSG_EQ(q->Size(), 0u, "empty");

        // Aging: an expired entry leaves through its error callback on the
        // next flush, even one that matches nothing; a live one stays. A
        // reconvergence hold also expires at its cap (0.2 s here).
        m_errors = 0;
        Ptr<DeferredPacketQueue> aging = CreateObject<DeferredPacketQueue>();
        ns3::anthocnet::ConfigurePendingQueue(*aging, Seconds(1), Seconds(0.2), Seconds(0));
        DeferredPacket old;
        old.packet = Create<Packet>(8);
        old.header.SetDestination(Ipv4Address("10.0.0.1"));
        old.ecb = MakeCallback(&RequestQueueInPlaceTestCase::OnError, this);
        aging->Enqueue(old);
        DeferredPacket reconv = old;
        reconv.header.SetDestination(Ipv4Address("10.0.0.4"));
        reconv.holdClass = ns3::anthocnet::HOLD_RECONV;
        aging->Enqueue(reconv);
        Simulator::Schedule(Seconds(0.5), [&aging]() {
            DeferredPacket young;
            young.packet = Create<Packet>(8);
            young.header.SetDestination(Ipv4Address("10.0.0.2"));
            aging->Enqueue(young);
        });
        std::vector<DeferredPacket> none;
        Simulator::Schedule(Seconds(1.2),
                            [&aging, &none]() { none = aging->Release(Ipv4Address("10.0.0.9")); });
        Simulator::Run();
        Simulator::Destroy();
        NS_TEST_ASSERT_MSG_EQ(none.size(), 0u, "nothing matched");
        NS_TEST_ASSERT_MSG_EQ(m_errors, 2u, "the aged entries were purged through their ecb");
        NS_TEST_ASSERT_MSG_EQ(aging->Size(), 1u, "the live one stays");
        const ns3::anthocnet::HoldStats h = ns3::anthocnet::HoldStatsOf(aging->Stats());
        NS_TEST_ASSERT_MSG_EQ(h.droppedCount[ns3::anthocnet::HOLD_SETUP], 1u,
                              "the setup hold counted as dropped");
        NS_TEST_ASSERT_MSG_EQ(h.droppedCount[ns3::anthocnet::HOLD_RECONV], 1u,
                              "the reconvergence hold counted as dropped");
        NS_TEST_ASSERT_MSG_EQ_TOL(h.droppedSumS[ns3::anthocnet::HOLD_RECONV], 0.5, 1e-9,
                                  "dropped when the queue was next used (0.5 s), not at its cap");
    }

private:
    void OnError(Ptr<const Packet>, const Ipv4Header&, Socket::SocketErrno) { ++m_errors; }
    uint32_t m_errors = 0;
};

// Repair ant fires on a MAC transmit-failure (ADR-0008 detector D, issue #19).
// Two adhoc-wifi nodes within range establish a data session; the receiver is
// then moved out of range so the sender's unicasts fail after the retry limit.
// The WifiMac "DroppedMpdu" trace must drive a bounded repair ant, observed via
// the protocol's "Tx" trace (type == Repair). SimpleNetDevice has no such
// failure model, so this case requires real wifi.
class RepairAntOnLinkBreakTestCase : public TestCase {
public:
    RepairAntOnLinkBreakTestCase()
        : TestCase("Repair ant fires on MAC tx-failure (detector D)"), m_repairAnts(0) {}

    void DoRun() override {
        RngSeedManager::SetSeed(1);
        RngSeedManager::SetRun(1);

        NodeContainer nodes;
        nodes.Create(2);

        // Disk connectivity model so the link is purely a function of distance.
        WifiHelper wifi;
        wifi.SetStandard(WIFI_STANDARD_80211b);
        YansWifiChannelHelper channel;
        channel.SetPropagationDelay("ns3::ConstantSpeedPropagationDelayModel");
        channel.AddPropagationLoss("ns3::RangePropagationLossModel", "MaxRange",
                                   DoubleValue(120.0));
        YansWifiPhyHelper phy;
        phy.SetChannel(channel.Create());
        WifiMacHelper mac;
        mac.SetType("ns3::AdhocWifiMac");
        NetDeviceContainer devices = wifi.Install(phy, mac, nodes);

        // Node 0 at the origin, node 1 in range (60 m < 120 m).
        MobilityHelper mobility;
        Ptr<ListPositionAllocator> pos = CreateObject<ListPositionAllocator>();
        pos->Add(Vector(0.0, 0.0, 0.0));
        pos->Add(Vector(60.0, 0.0, 0.0));
        mobility.SetPositionAllocator(pos);
        mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
        mobility.Install(nodes);

        AntHocNetHelper anthocnet;
        InternetStackHelper internet;
        internet.SetRoutingHelper(anthocnet);
        internet.Install(nodes);

        Ipv4AddressHelper address;
        address.SetBase("10.1.0.0", "255.255.255.0");
        Ipv4InterfaceContainer ifs = address.Assign(devices);

        // Count repair ants put on the medium across both nodes (item-15 Tx trace).
        for (uint32_t i = 0; i < nodes.GetN(); ++i) {
            Ptr<Ipv4> ipv4 = nodes.Get(i)->GetObject<Ipv4>();
            Ptr<ns3::anthocnet::RoutingProtocol> rp =
                DynamicCast<ns3::anthocnet::RoutingProtocol>(ipv4->GetRoutingProtocol());
            if (rp) {
                rp->TraceConnectWithoutContext(
                    "Tx", MakeCallback(&RepairAntOnLinkBreakTestCase::CountTx, this));
            }
        }

        const uint16_t port = 9;
        Ptr<Socket> rx = Socket::CreateSocket(nodes.Get(1), UdpSocketFactory::GetTypeId());
        rx->Bind(InetSocketAddress(Ipv4Address::GetAny(), port));

        Ptr<Socket> tx = Socket::CreateSocket(nodes.Get(0), UdpSocketFactory::GetTypeId());
        tx->Connect(InetSocketAddress(ifs.GetAddress(1), port));
        // Send densely so a live session exists before the break and, after it,
        // detector D reaches Config::txFailureThreshold consecutive MAC drops
        // (the #19 debounce) well before detector A's hello-timeout (~2 s) would
        // evict the moved node — otherwise A removes it first and D never fires
        // the repair. The simulation is deterministic (fixed seed/run), so this
        // ordering is stable across ns-3 versions.
        for (double t = 5.0; t < 28.0; t += 0.1) {
            Simulator::Schedule(Seconds(t), &RepairAntOnLinkBreakTestCase::Send, this, tx);
        }

        // Break the link at t=15 s: move node 1 far out of range.
        Simulator::Schedule(Seconds(15.0), &RepairAntOnLinkBreakTestCase::MoveAway, this,
                            nodes.Get(1));

        Simulator::Stop(Seconds(30.0));
        Simulator::Run();
        Simulator::Destroy();

        NS_TEST_ASSERT_MSG_GT(m_repairAnts, 0u,
                              "no repair ant was sent after the induced link break");
    }

private:
    void Send(Ptr<Socket> s) { s->Send(Create<Packet>(64)); }
    void MoveAway(Ptr<Node> n) {
        n->GetObject<MobilityModel>()->SetPosition(Vector(5000.0, 0.0, 0.0));
    }
    void CountTx(uint8_t type, uint8_t /*dir*/, bool /*broadcast*/) {
        if (type == static_cast<uint8_t>(AntType::Repair)) ++m_repairAnts;
    }
    uint32_t m_repairAnts;
};

// #1421: an ICMP error that the relay's MAC gives up on. With AsData it counts as
// data: the relay starts a repair and re-injects it. With IfRouteExists it does
// neither. Same wifi line as above with three nodes; node 0 sends hand-made errors
// (destination unreachable) for node 2, which walks away.
class IcmpErrorMacFailureTestCase : public TestCase {
public:
    explicit IcmpErrorMacFailureTestCase(const std::string& mode)
        : TestCase("An ICMP error lost at the MAC, " + mode + " (#1421)"), m_mode(mode) {}

    void DoRun() override {
        RngSeedManager::SetSeed(1);
        RngSeedManager::SetRun(1);
        NodeContainer nodes;
        nodes.Create(3);
        WifiHelper wifi;
        wifi.SetStandard(WIFI_STANDARD_80211b);
        YansWifiChannelHelper channel;
        channel.SetPropagationDelay("ns3::ConstantSpeedPropagationDelayModel");
        channel.AddPropagationLoss("ns3::RangePropagationLossModel", "MaxRange",
                                   DoubleValue(120.0));
        YansWifiPhyHelper phy;
        phy.SetChannel(channel.Create());
        WifiMacHelper mac;
        mac.SetType("ns3::AdhocWifiMac");
        NetDeviceContainer devices = wifi.Install(phy, mac, nodes);
        MobilityHelper mobility;
        Ptr<ListPositionAllocator> pos = CreateObject<ListPositionAllocator>();
        for (double x : {0.0, 80.0, 160.0}) pos->Add(Vector(x, 0.0, 0.0));
        mobility.SetPositionAllocator(pos);
        mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
        mobility.Install(nodes);
        AntHocNetHelper anthocnet;
        anthocnet.Set("IcmpErrorRouting", StringValue(m_mode));
        InternetStackHelper internet;
        internet.SetRoutingHelper(anthocnet);
        internet.Install(nodes);
        Ipv4AddressHelper address;
        address.SetBase("10.1.0.0", "255.255.255.0");
        Ipv4InterfaceContainer ifs = address.Assign(devices);

        Ptr<Ipv4RoutingProtocol> relay = nodes.Get(1)->GetObject<Ipv4>()->GetRoutingProtocol();
        relay->TraceConnectWithoutContext(
            "Tx", MakeCallback(&IcmpErrorMacFailureTestCase::CountTx, this));
        relay->TraceConnectWithoutContext(
            "MacReinject", MakeCallback(&IcmpErrorMacFailureTestCase::CountReinject, this));
        relay->TraceConnectWithoutContext(
            "IcmpError", MakeCallback(&IcmpErrorMacFailureTestCase::CountError, this));

        Ptr<Socket> raw = Socket::CreateSocket(nodes.Get(0), Ipv4RawSocketFactory::GetTypeId());
        raw->SetAttribute("Protocol", UintegerValue(Icmpv4L4Protocol::PROT_NUMBER));
        raw->Bind();
        raw->Connect(InetSocketAddress(ifs.GetAddress(2), 0));
        for (double t = 5.0; t < 28.0; t += 0.1) {
            Simulator::Schedule(Seconds(t), &IcmpErrorMacFailureTestCase::Send, raw);
        }
        Simulator::Schedule(Seconds(15.0), &MobilityModel::SetPosition,
                            nodes.Get(2)->GetObject<MobilityModel>(), Vector(5000, 0, 0));
        Simulator::Stop(Seconds(30.0));
        Simulator::Run();
        Simulator::Destroy();

        const bool asData = m_mode == "AsData";
        NS_TEST_ASSERT_MSG_GT(m_routed, 0u, "the relay forwarded no ICMP error");
        // Node 2 leaves at 15 s; errors follow every 0.1 s. The hello timeout needs
        // over a second, so a report this early is the MAC failure's.
        NS_TEST_ASSERT_MSG_GT(m_linkLoss, Seconds(15.0), "the relay did not report the lost link");
        NS_TEST_ASSERT_MSG_LT(m_linkLoss, Seconds(15.5), "the hello timeout reported the link");
        NS_TEST_ASSERT_MSG_EQ(m_repairs > 0, asData, "repair ants for an ICMP error");
        NS_TEST_ASSERT_MSG_EQ(m_reinjected > 0, asData, "an ICMP error was re-injected");
    }

private:
    static void Send(Ptr<Socket> s) {
        Icmpv4Header icmp;
        icmp.SetType(Icmpv4Header::ICMPV4_DEST_UNREACH);
        Ptr<Packet> p = Create<Packet>(32);
        p->AddHeader(icmp);
        s->Send(p);
    }
    void CountTx(uint8_t type, uint8_t, bool) {
        if (type == static_cast<uint8_t>(AntType::Repair)) ++m_repairs;
        if (type == static_cast<uint8_t>(AntType::LinkFail) && m_linkLoss.IsZero()) {
            m_linkLoss = Simulator::Now();
        }
    }
    void CountReinject(const Ipv4Header&, Ptr<const Packet>) { ++m_reinjected; }
    void CountError(Ipv4Address, bool relayed, bool routed) {
        if (relayed && routed) ++m_routed;
    }

    std::string m_mode;
    uint32_t m_repairs = 0;
    uint32_t m_reinjected = 0;
    uint32_t m_routed = 0;
    Time m_linkLoss;  // the first LinkFail ant
};

// #917: swarm-core's router-observer trace sources (ControlTx, ControlRx,
// DataDecision, StateSize) report every event, and connecting them changes
// nothing (org rule 5): the same seed gives the same Tx/RouteChanged event
// stream and the same delivered bytes with them connected and without.
class ObserverTracesTestCase : public TestCase {
public:
    ObserverTracesTestCase()
        : TestCase("Router-observer traces report and leave the run unchanged") {}

    void DoRun() override {
        const std::string without = Run(false);
        const std::string with = Run(true);
        NS_TEST_ASSERT_MSG_EQ(with, without, "connecting the observer traces changed the run");
        NS_TEST_ASSERT_MSG_GT(m_controlTx, 0u, "no ControlTx");
        NS_TEST_ASSERT_MSG_GT(m_controlRx, 0u, "no ControlRx");
        NS_TEST_ASSERT_MSG_EQ(m_unnamedKinds, 0u, "a control kind without a name");
        NS_TEST_ASSERT_MSG_EQ(m_zeroBytes, 0u, "a control message of 0 bytes");
        NS_TEST_ASSERT_MSG_GT(m_forwarded, 0u, "no Unicast data decision");
        NS_TEST_ASSERT_MSG_GT(m_delivered, 0u, "no Deliver data decision");
        // One Deliver per 64-byte datagram the sink got: ants are not data.
        NS_TEST_ASSERT_MSG_EQ(m_delivered, m_rxBytes / 64, "Deliver count != data delivered");
        NS_TEST_ASSERT_MSG_GT(m_queued, 0u, "no Queue data decision");
        NS_TEST_ASSERT_MSG_GT(m_stateReports, 0u, "no StateSize report");
        NS_TEST_ASSERT_MSG_EQ(m_badStateBytes, 0u, "StateSize bytes are not entries x 16");
        NS_TEST_ASSERT_MSG_EQ(ns3::anthocnet::RoutingProtocol::GetKindName(0x82),
                              std::string("REACTIVE_BANT"), "kind name");
        NS_TEST_ASSERT_MSG_EQ(ns3::anthocnet::RoutingProtocol::GetKindName(0x7f),
                              std::string("127"), "unnamed kind");
    }

private:
    // The 3-node line of AntHocNetDeliveryTestCase; returns its event stream.
    std::string Run(bool observe) {
        RngSeedManager::SetSeed(1);
        RngSeedManager::SetRun(1);
        m_events.str("");
        m_rxBytes = 0;

        NodeContainer nodes;
        nodes.Create(3);
        Ptr<SimpleChannel> channel = CreateObject<SimpleChannel>();
        SimpleNetDeviceHelper devHelper;
        NetDeviceContainer devices = devHelper.Install(nodes, channel);
        Ptr<SimpleNetDevice> d0 = DynamicCast<SimpleNetDevice>(devices.Get(0));
        Ptr<SimpleNetDevice> d2 = DynamicCast<SimpleNetDevice>(devices.Get(2));
        channel->BlackList(d0, d2);
        channel->BlackList(d2, d0);

        AntHocNetHelper anthocnet;
        InternetStackHelper internet;
        internet.SetRoutingHelper(anthocnet);
        internet.Install(nodes);
        Ipv4AddressHelper address;
        address.SetBase("10.1.0.0", "255.255.255.0");
        // Both runs share this process, where streams are otherwise numbered
        // on from the previous run: fix them, before the interfaces come up and
        // the first hello is jittered, so the runs draw the same values.
        anthocnet.AssignStreams(nodes, 0);
        internet.AssignStreams(nodes, 1000);
        Ipv4InterfaceContainer ifs = address.Assign(devices);

        for (uint32_t i = 0; i < nodes.GetN(); ++i) {
            Ptr<ns3::anthocnet::RoutingProtocol> rp = DynamicCast<ns3::anthocnet::RoutingProtocol>(
                nodes.Get(i)->GetObject<Ipv4>()->GetRoutingProtocol());
            rp->TraceConnectWithoutContext("Tx", MakeCallback(&ObserverTracesTestCase::Tx, this));
            rp->TraceConnectWithoutContext("RouteChanged",
                                           MakeCallback(&ObserverTracesTestCase::Route, this));
            if (!observe) continue;
            rp->TraceConnectWithoutContext("ControlTx",
                                           MakeCallback(&ObserverTracesTestCase::ControlTx, this));
            rp->TraceConnectWithoutContext("ControlRx",
                                           MakeCallback(&ObserverTracesTestCase::ControlRx, this));
            rp->TraceConnectWithoutContext("DataDecision",
                                           MakeCallback(&ObserverTracesTestCase::Decision, this));
            rp->TraceConnectWithoutContext("StateSize",
                                           MakeCallback(&ObserverTracesTestCase::State, this));
        }

        const uint16_t port = 9;
        Ptr<Socket> rx = Socket::CreateSocket(nodes.Get(2), UdpSocketFactory::GetTypeId());
        rx->Bind(InetSocketAddress(Ipv4Address::GetAny(), port));
        rx->SetRecvCallback(MakeCallback(&ObserverTracesTestCase::Receive, this));
        Ptr<Socket> tx = Socket::CreateSocket(nodes.Get(0), UdpSocketFactory::GetTypeId());
        tx->Connect(InetSocketAddress(ifs.GetAddress(2), port));
        for (double t = 10.0; t < 18.0; t += 0.5) {
            Simulator::Schedule(Seconds(t), &ObserverTracesTestCase::Send, this, tx);
        }
        Simulator::Stop(Seconds(20.0));
        Simulator::Run();
        Simulator::Destroy();
        m_events << "rx " << m_rxBytes << "\n";
        return m_events.str();
    }

    void Send(Ptr<Socket> s) { s->Send(Create<Packet>(64)); }
    void Receive(Ptr<Socket> s) {
        Ptr<Packet> p;
        while ((p = s->Recv())) m_rxBytes += p->GetSize();
    }
    void Tx(uint8_t type, uint8_t dir, bool broadcast) {
        m_events << Simulator::Now().GetNanoSeconds() << " tx " << unsigned(type) << ' '
                 << unsigned(dir) << ' ' << broadcast << "\n";
    }
    // SwarmRoutingBase's RouteChanged and DataDecision signatures (S10 of #1019).
    void Route(Ipv4Address dest, Ipv4Address nb, bool added) {
        m_events << Simulator::Now().GetNanoSeconds() << " route " << dest << ' ' << nb << ' '
                 << added << "\n";
    }
    void ControlTx(uint8_t kind, bool /*broadcast*/, uint32_t bytes) {
        ++m_controlTx;
        if (ns3::anthocnet::RoutingProtocol::GetKindName(kind) == std::to_string(kind))
            ++m_unnamedKinds;
        if (bytes == 0) ++m_zeroBytes;
    }
    void ControlRx(uint8_t kind, uint32_t bytes) {
        ++m_controlRx;
        if (ns3::anthocnet::RoutingProtocol::GetKindName(kind) == std::to_string(kind))
            ++m_unnamedKinds;
        if (bytes == 0) ++m_zeroBytes;
    }
    void Decision(Ipv4Address /*dest*/, ::anthocnet::core::RouteAction action) {
        using ::anthocnet::core::RouteAction;
        if (action == RouteAction::Unicast) ++m_forwarded;
        if (action == RouteAction::Deliver) ++m_delivered;
        if (action == RouteAction::Queue) ++m_queued;
    }
    void State(uint32_t entries, uint32_t bytes) {
        ++m_stateReports;
        if (bytes != entries * 16u) ++m_badStateBytes;
    }

    std::ostringstream m_events;
    uint32_t m_rxBytes = 0;
    uint32_t m_controlTx = 0;
    uint32_t m_controlRx = 0;
    uint32_t m_unnamedKinds = 0;
    uint32_t m_zeroBytes = 0;
    uint32_t m_forwarded = 0;
    uint32_t m_delivered = 0;
    uint32_t m_queued = 0;
    uint32_t m_stateReports = 0;
    uint32_t m_badStateBytes = 0;
};

// Every ns-3 attribute that writes a core::Config field starts at core::Config{}'s
// value (#793; it replaces the regex check tools/checks/check-default-parity.py,
// #258). The user-visible default is the attribute's initial value, not the
// constructor initialiser: ns-3 sets attributes after the constructor runs. So
// this reads both the TypeId's initial value and the attribute of a freshly
// created object, converted to the core's units (Time -> seconds), and compares
// them with the compiled Config{}. The map lives here, so renaming a core
// field is a compile error and renaming an attribute fails the lookup; neither
// is silently skipped. Deliberately not mapped: ReactiveRetryInterval, the
// adapter's own retry timer, a different quantity from the core's
// reactiveRetryInterval (docs/configuration.md §3.3 item 2).
class ConfigDefaultsMatchCoreTestCase : public TestCase {
public:
    ConfigDefaultsMatchCoreTestCase()
        : TestCase("ns-3 attribute defaults equal core::Config{} (#793)") {}

    void DoRun() override {
        using ns3::anthocnet::RoutingProtocol;
        const ::anthocnet::core::Config c;
        const struct {
            const char* attribute;
            double core;
        } fields[] = {
            {"Alpha", static_cast<double>(c.alpha)},
            {"BetaAnts", static_cast<double>(c.betaAnts)},
            {"BetaData", static_cast<double>(c.betaData)},
            {"Gamma", static_cast<double>(c.gamma)},
            {"HopCountAlpha", static_cast<double>(c.hopCountAlpha)},
            {"EnableProactive", static_cast<double>(c.enableProactive)},
            {"EnableDiffusion", static_cast<double>(c.enableDiffusion)},
            {"EnableReactive", static_cast<double>(c.enableReactive)},
            {"EnableRepair", static_cast<double>(c.enableRepair)},
            {"EnableLinkFail", static_cast<double>(c.enableLinkFail)},
            {"DeferRepairNote", static_cast<double>(c.deferRepairNote)},
            {"EnableDirectedReactive", static_cast<double>(c.enableDirectedReactive)},
            {"ShareKinematics", static_cast<double>(c.shareKinematics)},
            {"EnableLinkLifetime", static_cast<double>(c.enableLinkLifetime)},
            {"LinkLifetimeRange", static_cast<double>(c.linkLifetimeRange)},
            {"LinkLifetimeHorizon", static_cast<double>(c.linkLifetimeHorizon)},
            {"LinkLifetimeFloor", static_cast<double>(c.linkLifetimeFloor)},
            {"EnableRetryBudget", static_cast<double>(c.enableRetryBudget)},
            {"RetryInitialInterval", static_cast<double>(c.retryInitialInterval)},
            {"EnableQuietMode", static_cast<double>(c.enableQuietMode)},
            {"QuietTolerance", static_cast<double>(c.quietTolerance)},
            {"QuietBackoffFactor", static_cast<double>(c.quietBackoffFactor)},
            {"QuietMaxBackoff", static_cast<double>(c.quietMaxBackoff)},
            {"EnableAdaptiveEvaporation", static_cast<double>(c.enableAdaptiveEvaporation)},
            {"AdaptiveEvapRefChurn", static_cast<double>(c.adaptiveEvapRefChurn)},
            {"AdaptiveEvapMin", static_cast<double>(c.adaptiveEvapMin)},
            {"AdaptiveEvapMax", static_cast<double>(c.adaptiveEvapMax)},
            {"AdaptiveEvapTau", static_cast<double>(c.adaptiveEvapTau)},
            {"DeterministicMath", static_cast<double>(c.deterministicMath)},
            {"ProactiveBroadcastProb", static_cast<double>(c.proactiveBroadcastProb)},
            {"ProactiveVirtualMargin", static_cast<double>(c.proactiveVirtualMargin)},
            {"MaxHelloAdverts", static_cast<double>(c.maxHelloAdverts)},
            {"SessionTtl", static_cast<double>(c.sessionTtl)},
            {"HelloInterval", static_cast<double>(c.helloInterval)},
            {"ProactiveInterval", static_cast<double>(c.proactiveInterval)},
            {"TxFailureThreshold", static_cast<double>(c.txFailureThreshold)},
            {"RepairWaitFactor", static_cast<double>(c.repairWaitFactor)},
            {"RepairTimeout", static_cast<double>(c.repairTimeout)},
            {"HopTime", static_cast<double>(c.hopTimeSec)},
            {"EnableMultipath", static_cast<double>(c.enableMultipath)},
            {"AntAcceptanceFactor", static_cast<double>(c.antAcceptanceFactor)},
            {"AntAcceptanceFactorNewHop", static_cast<double>(c.antAcceptanceFactorNewHop)},
            {"LinkfailNotifyInterval", static_cast<double>(c.linkfailNotifyInterval)},
            {"EnableMacMetric", static_cast<double>(c.enableMacMetric)},
            {"SinrCriticalDb", static_cast<double>(c.sinrCriticalDb)},
            {"SinrPenaltyCost", static_cast<double>(c.sinrPenaltyCost)},
        };
        const TypeId tid = RoutingProtocol::GetTypeId();
        Ptr<RoutingProtocol> fresh = CreateObject<RoutingProtocol>();
        for (const auto& f : fields) {
            struct TypeId::AttributeInformation info;
            NS_TEST_ASSERT_MSG_EQ(tid.LookupAttributeByName(f.attribute, &info), true,
                                  "no attribute " << f.attribute << " on RoutingProtocol");
            NS_TEST_EXPECT_MSG_EQ(AsCoreValue(*info.initialValue), f.core,
                                  f.attribute << ": attribute initial value differs from "
                                                 "core::Config{}");
            Ptr<AttributeValue> now = info.checker->Create();
            fresh->GetAttribute(f.attribute, *now);
            NS_TEST_EXPECT_MSG_EQ(AsCoreValue(*now), f.core,
                                  f.attribute << ": a new RoutingProtocol differs from "
                                                 "core::Config{}");
        }
    }

private:
    // The attribute's value in the core's units, as a double (bools 0/1).
    static double AsCoreValue(const AttributeValue& v) {
        if (const auto* d = dynamic_cast<const DoubleValue*>(&v)) return d->Get();
        if (const auto* b = dynamic_cast<const BooleanValue*>(&v)) return b->Get() ? 1.0 : 0.0;
        if (const auto* u = dynamic_cast<const UintegerValue*>(&v))
            return static_cast<double>(u->Get());
        if (const auto* i = dynamic_cast<const IntegerValue*>(&v))
            return static_cast<double>(i->Get());
        if (const auto* t = dynamic_cast<const TimeValue*>(&v)) return t->Get().GetSeconds();
        NS_FATAL_ERROR("attribute value of an unmapped type");
        return 0.0;
    }
};

// A trace sink may take its own node down and up again (Shutdown, Crash, Start),
// in the middle of whatever the protocol was doing (#1482). From the sink's call
// on, the node sends nothing and holds nothing until it starts; afterwards it
// works again. A restart inside the sink's event ends that life as well: what the
// node was handling does not leave it, and it knows no route (#974). A three-node wifi line with data 0 -> 2; node 2 walks away for a
// while, so that the MAC-failure and drop sources of the relay fire too.
class LifecycleFromSinkTestCase : public TestCase {
public:
    LifecycleFromSinkTestCase(const std::string& source, SwarmLifecycleOp op, bool startNow,
                              uint32_t node = 1, Time from = Seconds(10.0))
        : TestCase((op == SwarmLifecycleOp::Crash ? "Crash" : "Shutdown") + std::string(" and ") +
                   (startNow ? "restart" : "later start") + " from a " + source + " sink, node " +
                   std::to_string(node) + " from " + std::to_string(from.GetMilliSeconds()) +
                   " ms (#1482)"),
          m_source(source),
          m_op(op),
          m_startNow(startNow),
          m_node(node),
          m_from(from) {}

    void DoRun() override {
        RngSeedManager::SetSeed(1);
        RngSeedManager::SetRun(1);
        NodeContainer nodes;
        nodes.Create(3);
        WifiHelper wifi;
        wifi.SetStandard(WIFI_STANDARD_80211b);
        YansWifiChannelHelper channel;
        channel.SetPropagationDelay("ns3::ConstantSpeedPropagationDelayModel");
        channel.AddPropagationLoss("ns3::RangePropagationLossModel", "MaxRange",
                                   DoubleValue(120.0));
        YansWifiPhyHelper phy;
        phy.SetChannel(channel.Create());
        WifiMacHelper mac;
        mac.SetType("ns3::AdhocWifiMac");
        NetDeviceContainer devices = wifi.Install(phy, mac, nodes);
        MobilityHelper mobility;
        Ptr<ListPositionAllocator> pos = CreateObject<ListPositionAllocator>();
        for (double x : {0.0, 80.0, 160.0}) pos->Add(Vector(x, 0.0, 0.0));
        mobility.SetPositionAllocator(pos);
        mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
        mobility.Install(nodes);

        AntHocNetHelper anthocnet;
        // A cap, so that a packet's second MAC failure reaches the skip source.
        if (m_source == "MacReinjectSkip") anthocnet.Set("MaxReinjectPerPacket", UintegerValue(1));
        InternetStackHelper internet;
        internet.SetRoutingHelper(anthocnet);
        internet.Install(nodes);
        Ipv4AddressHelper address;
        address.SetBase("10.1.0.0", "255.255.255.0");
        Ipv4InterfaceContainer ifs = address.Assign(devices);

        Ptr<Ipv4> ipv4 = nodes.Get(m_node)->GetObject<Ipv4>();
        m_protocol = DynamicCast<ns3::anthocnet::RoutingProtocol>(ipv4->GetRoutingProtocol());
        Connect();
        ipv4->GetObject<Ipv4L3Protocol>()->TraceConnectWithoutContext(
            "Tx", MakeCallback(&LifecycleFromSinkTestCase::IpTx, this));

        for (uint32_t i = 0; i < 3; ++i) m_addresses.push_back(ifs.GetAddress(i));

        const uint16_t port = 9;
        Ptr<Socket> rx = Socket::CreateSocket(nodes.Get(2), UdpSocketFactory::GetTypeId());
        rx->Bind(InetSocketAddress(Ipv4Address::GetAny(), port));
        rx->SetRecvCallback(MakeCallback(&LifecycleFromSinkTestCase::Receive, this));
        Ptr<Socket> tx = Socket::CreateSocket(nodes.Get(0), UdpSocketFactory::GetTypeId());
        tx->Connect(InetSocketAddress(ifs.GetAddress(2), port));
        for (double t = 5.0; t < 35.0; t += 0.1) {
            Simulator::Schedule(Seconds(t), &LifecycleFromSinkTestCase::Send, tx);
        }
        Ptr<MobilityModel> far = nodes.Get(2)->GetObject<MobilityModel>();
        Simulator::Schedule(Seconds(15.0), &MobilityModel::SetPosition, far, Vector(5000, 0, 0));
        Simulator::Schedule(Seconds(22.0), &MobilityModel::SetPosition, far, Vector(160, 0, 0));
        if (m_source == "Lifecycle") {
            Simulator::Schedule(Seconds(12.0), &LifecycleFromSinkTestCase::GoDown, this);
        }
        Simulator::Stop(Seconds(36.0));
        Simulator::Run();
        const bool up = !m_protocol->IsDown();
        m_protocol = nullptr;
        Simulator::Destroy();

        NS_TEST_ASSERT_MSG_EQ(m_fired, true, "the " << m_source << " source never fired");
        NS_TEST_ASSERT_MSG_EQ(up, true, "the node did not come back");
        NS_TEST_ASSERT_MSG_EQ(m_sentDown, 0u, "the node sent a packet while it was down");
        NS_TEST_ASSERT_MSG_EQ(m_heldDown, 0u, "the node held a packet while it was down");
        NS_TEST_ASSERT_MSG_EQ(m_rxDown, 0u, "the node delivered a packet while it was down");
        NS_TEST_ASSERT_MSG_EQ(m_sentOld, 0u, "the restarted node sent what the old life handled");
        NS_TEST_ASSERT_MSG_EQ(m_heldOld, 0u, "the restarted node held what the old life handled");
        NS_TEST_ASSERT_MSG_EQ(m_routesOld, 0u, "a route outlived the restart");
        NS_TEST_ASSERT_MSG_GT(m_rxLate, 0u, "nothing was delivered after the restart");
    }

private:
    void Connect() {
        bool ok = false;
        if (m_source == "Tx") {
            ok = m_protocol->TraceConnectWithoutContext(
                "Tx", MakeCallback(&LifecycleFromSinkTestCase::OnTx, this));
        } else if (m_source == "Rx") {
            ok = m_protocol->TraceConnectWithoutContext(
                "Rx", MakeCallback(&LifecycleFromSinkTestCase::OnRx, this));
        } else if (m_source == "MacReinject" || m_source == "MacReinjectSkip") {
            ok = m_protocol->TraceConnectWithoutContext(
                m_source, MakeCallback(&LifecycleFromSinkTestCase::OnReinject, this));
        } else if (m_source == "ControlTx") {
            ok = m_protocol->TraceConnectWithoutContext(
                "ControlTx", MakeCallback(&LifecycleFromSinkTestCase::OnControlTx, this));
        } else if (m_source == "ControlRx") {
            ok = m_protocol->TraceConnectWithoutContext(
                "ControlRx", MakeCallback(&LifecycleFromSinkTestCase::OnControlRx, this));
        } else if (m_source == "RouteChanged") {
            ok = m_protocol->TraceConnectWithoutContext(
                "RouteChanged", MakeCallback(&LifecycleFromSinkTestCase::OnRoute, this));
        } else if (m_source == "DataDecision") {
            ok = m_protocol->TraceConnectWithoutContext(
                "DataDecision", MakeCallback(&LifecycleFromSinkTestCase::OnDecision, this));
        } else if (m_source == "StateSize") {
            ok = m_protocol->TraceConnectWithoutContext(
                "StateSize", MakeCallback(&LifecycleFromSinkTestCase::OnState, this));
        } else if (m_source == "Lifecycle") {
            ok = m_protocol->TraceConnectWithoutContext(
                "Lifecycle", MakeCallback(&LifecycleFromSinkTestCase::OnLifecycle, this));
        } else if (m_source == "Drop") {
            ok = m_protocol->GetDeferredQueue()->TraceConnectWithoutContext(
                "Drop", MakeCallback(&LifecycleFromSinkTestCase::OnDrop, this));
        }
        NS_TEST_ASSERT_MSG_EQ(ok, true, "no trace source " << m_source);
    }

    void OnTx(uint8_t, uint8_t, bool) { Fire(); }
    void OnRx(uint8_t, uint8_t) { Fire(); }
    void OnReinject(const Ipv4Header&, Ptr<const Packet>) { Fire(); }
    void OnControlTx(uint8_t, bool, uint32_t) { Fire(); }
    void OnControlRx(uint8_t, uint32_t) { Fire(); }
    void OnRoute(Ipv4Address, Ipv4Address, bool) { Fire(); }
    void OnDecision(Ipv4Address, swarm::core::RouteAction) { Fire(); }
    void OnState(uint32_t, uint32_t) { Fire(); }
    void OnDrop(Ptr<const Packet>, const Ipv4Header&, DeferredDropReason) { Fire(); }
    void OnLifecycle(SwarmNodeState state, SwarmLifecycleOp) {
        if (state != SwarmNodeState::Down || m_fired) return;
        m_fired = true;
        StartAsAsked();
    }

    // The first event from m_from on: 10 s, when data flows, or later.
    void Fire() {
        if (m_fired || Simulator::Now() < m_from) return;
        m_fired = true;
        GoDown();
        StartAsAsked();
    }
    void GoDown() {
        if (m_op == SwarmLifecycleOp::Crash) {
            m_protocol->Crash();
        } else {
            m_protocol->Shutdown();
        }
    }
    void StartAsAsked() {
        if (m_startNow) {
            m_protocol->Start();
            m_restart = Simulator::GetEventCount();
            Simulator::ScheduleNow(&LifecycleFromSinkTestCase::LookBack, this);
        } else {
            Simulator::Schedule(Seconds(1.0), &LifecycleFromSinkTestCase::StartLater, this);
        }
    }
    void StartLater() {
        m_heldDown = m_protocol->GetDeferredQueue()->Size();
        m_protocol->Start();
    }
    // The event with the restart is over.
    void LookBack() {
        m_heldOld = m_protocol->GetDeferredQueue()->Size();
        for (const Ipv4Address& dest : m_addresses) {
            for (const Ipv4Address& next : m_addresses) {
                double regular = 0.0, virt = 0.0;
                m_protocol->GetPheromoneDiag(dest, next, regular, virt);
                if (regular > 0.0 || virt > 0.0) ++m_routesOld;
            }
        }
    }
    void IpTx(Ptr<const Packet>, Ptr<Ipv4>, uint32_t) {
        if (m_protocol && m_protocol->IsDown()) ++m_sentDown;
        if (m_restart != 0 && Simulator::GetEventCount() == m_restart) ++m_sentOld;
    }
    static void Send(Ptr<Socket> s) { s->Send(Create<Packet>(64)); }
    void Receive(Ptr<Socket> s) {
        while (s->Recv()) {
            if (m_node == 2 && m_protocol && m_protocol->IsDown()) ++m_rxDown;
            if (Simulator::Now() > Seconds(28.0)) ++m_rxLate;
        }
    }

    std::string m_source;
    SwarmLifecycleOp m_op;
    bool m_startNow;
    uint32_t m_node;
    Time m_from;
    Ptr<ns3::anthocnet::RoutingProtocol> m_protocol;
    bool m_fired = false;
    uint32_t m_sentDown = 0;
    uint32_t m_heldDown = 0;
    uint32_t m_rxDown = 0;
    uint32_t m_rxLate = 0;
    std::vector<Ipv4Address> m_addresses;
    uint64_t m_restart = 0;  // the event the node restarted in
    uint32_t m_sentOld = 0;
    uint32_t m_heldOld = 0;
    uint32_t m_routesOld = 0;
};

// #974 — the relay of a three-node wifi line goes down for 5 s, by
// SwarmLifecycleHelper: node, interfaces and radio. No route of its first life
// survives, data 0 -> 2 flows again after the restart, and the same seed with the
// same schedule gives the same run.
class RelayRestartTestCase : public TestCase {
public:
    explicit RelayRestartTestCase(SwarmLifecycleOp op)
        : TestCase(op == SwarmLifecycleOp::Crash ? "Relay crash and restart (#974)"
                                                 : "Relay shutdown and restart (#974)"),
          m_op(op) {}

    void DoRun() override {
        const std::string first = Life(true);
        const std::string second = Life(false);
        NS_TEST_ASSERT_MSG_EQ((first == second), true, "the same schedule gave another run");
    }

private:
    std::string Life(bool check) {
        m_log.str("");
        m_received.clear();
        m_downSends = 0;
        RngSeedManager::SetSeed(1);
        RngSeedManager::SetRun(1);
        RngSeedManager::ResetNextStreamIndex();  // the first run used some
        NodeContainer nodes;
        nodes.Create(3);
        WifiHelper wifi;
        wifi.SetStandard(WIFI_STANDARD_80211b);
        YansWifiChannelHelper channel;
        channel.SetPropagationDelay("ns3::ConstantSpeedPropagationDelayModel");
        channel.AddPropagationLoss("ns3::RangePropagationLossModel", "MaxRange",
                                   DoubleValue(120.0));
        YansWifiPhyHelper phy;
        phy.SetChannel(channel.Create());
        WifiMacHelper mac;
        mac.SetType("ns3::AdhocWifiMac");
        NetDeviceContainer devices = wifi.Install(phy, mac, nodes);
        MobilityHelper mobility;
        Ptr<ListPositionAllocator> pos = CreateObject<ListPositionAllocator>();
        for (double x : {0.0, 80.0, 160.0}) pos->Add(Vector(x, 0.0, 0.0));
        mobility.SetPositionAllocator(pos);
        mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
        mobility.Install(nodes);
        AntHocNetHelper anthocnet;
        InternetStackHelper internet;
        internet.SetRoutingHelper(anthocnet);
        internet.Install(nodes);
        Ipv4AddressHelper address;
        address.SetBase("10.1.0.0", "255.255.255.0");
        Ipv4InterfaceContainer ifs = address.Assign(devices);
        for (uint32_t i = 0; i < nodes.GetN(); ++i) {
            nodes.Get(i)->GetObject<Ipv4L3Protocol>()->TraceConnectWithoutContext(
                "Tx", MakeCallback(&RelayRestartTestCase::IpTx, this));
        }
        m_relay = DynamicCast<ns3::anthocnet::RoutingProtocol>(
            nodes.Get(1)->GetObject<Ipv4>()->GetRoutingProtocol());
        // A sink that starts the node as soon as it sees it down: the empty
        // tables are not reported until the node is up.
        m_relay->TraceConnectWithoutContext("StateSize",
                                            MakeCallback(&RelayRestartTestCase::StateSize, this));
        m_relay->TraceConnectWithoutContext("Tx", MakeCallback(&RelayRestartTestCase::Ant, this));

        const uint16_t port = 9;
        Ptr<Socket> rx = Socket::CreateSocket(nodes.Get(2), UdpSocketFactory::GetTypeId());
        rx->Bind(InetSocketAddress(Ipv4Address::GetAny(), port));
        rx->SetRecvCallback(MakeCallback(&RelayRestartTestCase::Receive, this));
        Ptr<Socket> tx = Socket::CreateSocket(nodes.Get(0), UdpSocketFactory::GetTypeId());
        tx->Connect(InetSocketAddress(ifs.GetAddress(2), port));
        for (double t = 5.0; t < 30.0; t += 0.1) {
            Simulator::Schedule(Seconds(t), &RelayRestartTestCase::Send, tx);
        }

        const SwarmLifecycleHelper lifecycle;
        lifecycle.Schedule(Seconds(12.03), nodes.Get(1), m_op);
        lifecycle.Schedule(Seconds(17.03), nodes.Get(1), SwarmLifecycleOp::Start);
        std::vector<int> routes;  // the relay's, before, down, and just restarted
        std::vector<uint32_t> entries;
        for (double t : {12.02, 14.0, 17.0300001}) {
            Simulator::Schedule(Seconds(t), [this, &routes, &entries, ifs]() {
                int n = 0;
                for (uint32_t dest : {0, 2}) {
                    for (uint32_t next : {0, 2}) {
                        double regular = 0.0, virt = 0.0;
                        m_relay->GetPheromoneDiag(ifs.GetAddress(dest), ifs.GetAddress(next),
                                                  regular, virt);
                        n += regular > 0.0 || virt > 0.0;
                    }
                }
                routes.push_back(n);
                entries.push_back(m_entries);
            });
        }
        Simulator::Stop(Seconds(31.0));
        Simulator::Run();
        m_relay = nullptr;
        Simulator::Destroy();

        const auto received = [this](double from, double to) {
            uint32_t n = 0;
            for (double t : m_received) n += t >= from && t < to;
            return n;
        };
        if (check) {
            NS_TEST_EXPECT_MSG_EQ(routes.size(), 3u, "three looks at the relay's table");
            NS_TEST_EXPECT_MSG_GT(routes[0], 0, "the relay had no route to forget");
            NS_TEST_EXPECT_MSG_EQ(routes[1], 0, "the relay kept a route while it was down");
            NS_TEST_EXPECT_MSG_EQ(routes[2], 0, "a route outlived the restart");
            NS_TEST_EXPECT_MSG_EQ(entries[2], 0u, "the restart did not report empty tables");
            NS_TEST_EXPECT_MSG_GT(received(6.0, 12.0), 50u, "delivery before");
            NS_TEST_EXPECT_MSG_EQ(received(12.1, 17.0), 0u, "delivery without a relay");
            NS_TEST_EXPECT_MSG_GT(received(20.0, 31.0), 90u, "delivery did not recover");
            NS_TEST_EXPECT_MSG_EQ(m_downSends, 0u, "the relay sent while it was down");
        }
        return m_log.str();
    }

    void StateSize(uint32_t entries, uint32_t) {
        if (m_relay->IsDown()) m_relay->Start();
        m_entries = entries;
    }
    void Ant(uint8_t, uint8_t, bool) {
        if (m_relay->IsDown()) ++m_downSends;
    }
    static void Send(Ptr<Socket> s) { s->Send(Create<Packet>(64)); }
    void Receive(Ptr<Socket> s) {
        while (s->Recv()) m_received.push_back(Simulator::Now().GetSeconds());
    }
    void IpTx(Ptr<const Packet> p, Ptr<Ipv4> ipv4, uint32_t iface) {
        const Ptr<Ipv4RoutingProtocol> rp = ipv4->GetRoutingProtocol();
        if (rp == m_relay && m_relay->IsDown()) ++m_downSends;
        m_log << Simulator::Now().GetTimeStep() << ' ' << ipv4->GetObject<Node>()->GetId() << ' '
              << iface << ' ';
        p->CopyData(&m_log, p->GetSize());  // the bytes: a printed ant leaves fields out
        m_log << '\n';
    }

    SwarmLifecycleOp m_op;
    Ptr<ns3::anthocnet::RoutingProtocol> m_relay;
    std::ostringstream m_log;
    std::vector<double> m_received;
    uint32_t m_downSends = 0;
    uint32_t m_entries = 0;
};

// #974 — a packet held at a node that goes down, with its interfaces still up, is
// lost with the node: neither it nor a hello or a discovery leaves before Start,
// though the destination comes into reach meanwhile. Afterwards the node beacons
// again, and a new packet arrives.
class HeldPacketDownTestCase : public TestCase {
public:
    explicit HeldPacketDownTestCase(SwarmLifecycleOp op)
        : TestCase(op == SwarmLifecycleOp::Crash ? "Held packet at a crash (#974)"
                                                 : "Held packet at a shutdown (#974)"),
          m_op(op) {}

    void DoRun() override {
        RngSeedManager::SetSeed(1);
        RngSeedManager::SetRun(1);
        NodeContainer nodes;
        nodes.Create(2);
        SimpleNetDeviceHelper devHelper;
        Ptr<SimpleChannel> channel = CreateObject<SimpleChannel>();
        NetDeviceContainer devs = devHelper.Install(nodes, channel);
        const auto cut = [&devs, channel](bool apart) {
            for (uint32_t i : {0, 1}) {
                Ptr<SimpleNetDevice> a = DynamicCast<SimpleNetDevice>(devs.Get(i));
                Ptr<SimpleNetDevice> b = DynamicCast<SimpleNetDevice>(devs.Get(1 - i));
                apart ? channel->BlackList(a, b) : channel->UnBlackList(a, b);
            }
        };
        cut(true);
        AntHocNetHelper anthocnet;
        InternetStackHelper internet;
        internet.SetRoutingHelper(anthocnet);
        internet.Install(nodes);
        Ipv4AddressHelper address;
        address.SetBase("10.1.1.0", "255.255.255.0");
        const Ipv4Address peer = address.Assign(devs).GetAddress(1);
        m_protocol = DynamicCast<ns3::anthocnet::RoutingProtocol>(
            nodes.Get(0)->GetObject<Ipv4>()->GetRoutingProtocol());
        nodes.Get(0)->GetObject<Ipv4L3Protocol>()->TraceConnectWithoutContext(
            "Tx", MakeCallback(&HeldPacketDownTestCase::IpTx, this));

        const uint16_t port = 9;
        Ptr<Socket> rx = Socket::CreateSocket(nodes.Get(1), UdpSocketFactory::GetTypeId());
        rx->Bind(InetSocketAddress(Ipv4Address::GetAny(), port));
        rx->SetRecvCallback(MakeCallback(&HeldPacketDownTestCase::Receive, this));
        Ptr<Socket> tx = Socket::CreateSocket(nodes.Get(0), UdpSocketFactory::GetTypeId());
        tx->Connect(InetSocketAddress(peer, port));

        Simulator::Schedule(Seconds(5.0), [tx]() { tx->Send(Create<Packet>(64)); });
        Simulator::Schedule(Seconds(5.1), [this]() {
            m_heldBefore = m_protocol->GetDeferredQueue()->Size();
            m_op == SwarmLifecycleOp::Crash ? m_protocol->Crash() : m_protocol->Shutdown();
            m_heldAfter = m_protocol->GetDeferredQueue()->Size();
        });
        Simulator::Schedule(Seconds(5.2), [cut]() { cut(false); });
        Simulator::Schedule(Seconds(7.0), [this]() {
            m_sentBeforeStart = m_sentDown;
            m_receivedBefore = m_received;
            m_protocol->Start();
            m_sent = 0;
        });
        Simulator::Schedule(Seconds(9.9), [this]() { m_receivedOld = m_received; });
        Simulator::Schedule(Seconds(10.0), [tx]() { tx->Send(Create<Packet>(64)); });
        Simulator::Stop(Seconds(12.0));
        Simulator::Run();
        m_protocol = nullptr;
        Simulator::Destroy();

        NS_TEST_EXPECT_MSG_EQ(m_heldBefore, 1u, "the node did not hold the packet");
        NS_TEST_EXPECT_MSG_EQ(m_heldAfter, 0u, "the packet stayed in the queue");
        NS_TEST_EXPECT_MSG_EQ(m_sentBeforeStart, 0u, "the node sent something while it was down");
        NS_TEST_EXPECT_MSG_EQ(m_receivedBefore, 0u, "the packet left a node that was down");
        NS_TEST_EXPECT_MSG_EQ(m_receivedOld, 0u, "the packet came back with the node");
        NS_TEST_EXPECT_MSG_GT(m_sent, 2u, "the restarted node does not beacon");
        NS_TEST_EXPECT_MSG_EQ(m_received, 1u, "the packet sent after the restart");
    }

private:
    void IpTx(Ptr<const Packet>, Ptr<Ipv4>, uint32_t) {
        ++m_sent;
        if (m_protocol->IsDown()) ++m_sentDown;
    }
    void Receive(Ptr<Socket> s) {
        while (s->Recv()) ++m_received;
    }

    SwarmLifecycleOp m_op;
    Ptr<ns3::anthocnet::RoutingProtocol> m_protocol;
    uint32_t m_heldBefore = 0;
    uint32_t m_heldAfter = 0;
    uint32_t m_sent = 0;
    uint32_t m_sentDown = 0;
    uint32_t m_sentBeforeStart = 0;
    uint32_t m_received = 0;
    uint32_t m_receivedBefore = 0;
    uint32_t m_receivedOld = 0;
};

class AntHocNetTestSuite : public TestSuite {
public:
    AntHocNetTestSuite() : TestSuite("anthocnet", TestSuite::Type::UNIT) {
        AddTestCase(new AntHeaderRoundTripTestCase(), TestCase::Duration::QUICK);
        AddTestCase(new AntHeaderKinematicsTestCase(), TestCase::Duration::QUICK);
        AddTestCase(new AddressMappingTestCase(), TestCase::Duration::QUICK);
        AddTestCase(new AntHocNetDeliveryTestCase(), TestCase::Duration::QUICK);
        AddTestCase(new UnicastAntTtlTestCase(), TestCase::Duration::QUICK);
        AddTestCase(new DeferredDataWithRouteTestCase(), TestCase::Duration::QUICK);
        AddTestCase(new MultiInterfaceDeliveryTestCase(), TestCase::Duration::QUICK);
        AddTestCase(new DeviceOrderBroadcastTestCase(), TestCase::Duration::QUICK);
        AddTestCase(new IcmpErrorRoutingTestCase("AsData"), TestCase::Duration::QUICK);
        AddTestCase(new IcmpErrorRoutingTestCase("IfRouteExists"), TestCase::Duration::QUICK);
        AddTestCase(new IcmpErrorRoutingTestCase("Never"), TestCase::Duration::QUICK);
        AddTestCase(new StrayAntTestCase(false), TestCase::Duration::QUICK);
        AddTestCase(new StrayAntTestCase(true), TestCase::Duration::QUICK);
        for (bool relay : {false, true}) {
            for (bool route : {false, true}) {
                for (bool restart : {false, true}) {
                    AddTestCase(new IcmpErrorSinkTestCase(relay, route, restart),
                                TestCase::Duration::QUICK);
                }
            }
        }
        AddTestCase(new P2pHelloThrottleTestCase(), TestCase::Duration::QUICK);
        AddTestCase(new StrongestNextHopTestCase(), TestCase::Duration::QUICK);
        AddTestCase(new PerHopCongestionSignalTestCase(), TestCase::Duration::QUICK);
        AddTestCase(new RepairAntOnLinkBreakTestCase(), TestCase::Duration::QUICK);
        for (const char* mode : {"AsData", "IfRouteExists"}) {
            AddTestCase(new IcmpErrorMacFailureTestCase(mode), TestCase::Duration::QUICK);
        }
        AddTestCase(new ObserverTracesTestCase(), TestCase::Duration::QUICK);
        for (const char* source :
             {"Tx", "Rx", "MacReinject", "MacReinjectSkip", "ControlTx", "ControlRx",
              "RouteChanged", "DataDecision", "StateSize", "Lifecycle", "Drop"}) {
            for (auto op : {SwarmLifecycleOp::Crash, SwarmLifecycleOp::Shutdown}) {
                for (bool startNow : {true, false}) {
                    AddTestCase(new LifecycleFromSinkTestCase(source, op, startNow),
                                TestCase::Duration::QUICK);
                }
            }
        }
        for (auto op : {SwarmLifecycleOp::Crash, SwarmLifecycleOp::Shutdown}) {
            AddTestCase(new RelayRestartTestCase(op), TestCase::Duration::QUICK);
            AddTestCase(new HeldPacketDownTestCase(op), TestCase::Duration::QUICK);
        }
        // A data decision at the source and at the destination.
        for (uint32_t node : {0, 2}) {
            AddTestCase(
                new LifecycleFromSinkTestCase("DataDecision", SwarmLifecycleOp::Crash, false, node),
                TestCase::Duration::QUICK);
        }
        // Node 2 is back in reach at 22 s: just after that send, the source flushes
        // the two packets it held, and the sink hears of the first one.
        AddTestCase(new LifecycleFromSinkTestCase("DataDecision", SwarmLifecycleOp::Crash, false, 0,
                                                  MilliSeconds(22001)),
                    TestCase::Duration::QUICK);
        AddTestCase(new RequestQueueInPlaceTestCase(), TestCase::Duration::QUICK);
        AddTestCase(new ConfigDefaultsMatchCoreTestCase(), TestCase::Duration::QUICK);
    }
};

static AntHocNetTestSuite g_antHocNetTestSuite;
