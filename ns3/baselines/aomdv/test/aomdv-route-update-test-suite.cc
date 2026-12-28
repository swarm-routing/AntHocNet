// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
/*
 * Which paths one AOMDV route discovery leaves (swarm-routing/sim-tools#309),
 * against the route update rules of Marina & Das 2006, Fig. 9
 * (https://doi.org/10.1002/wcm.432), and what a link break does to them
 * (swarm-routing/sim-tools#310, section 3.2.3).
 *
 * The diamond: two paths at each end.
 *
 *        A
 *      /   \
 *     S     D      S and D do not hear each other, nor do A and B.
 *      \   /
 *        B
 *
 * Two scenes where a second path must not form are described at their tests.
 */
#include "ns3/aomdv-helper.h"
#include "ns3/aomdv-packet.h"
#include "ns3/aomdv-routing-protocol.h"
#include "ns3/aomdv-rtable.h"
#include "ns3/boolean.h"
#include "ns3/icmp-error-guard-helper.h"
#include "ns3/inet-socket-address.h"
#include "ns3/internet-stack-helper.h"
#include "ns3/ipv4-address-helper.h"
#include "ns3/ipv4-l3-protocol.h"
#include "ns3/mobility-helper.h"
#include "ns3/mobility-model.h"
#include "ns3/node-container.h"
#include "ns3/nstime.h"
#include "ns3/output-stream-wrapper.h"
#include "ns3/packet.h"
#include "ns3/propagation-delay-model.h"
#include "ns3/propagation-loss-model.h"
#include "ns3/rng-seed-manager.h"
#include "ns3/simple-channel.h"
#include "ns3/simple-net-device-helper.h"
#include "ns3/simple-net-device.h"
#include "ns3/simulator.h"
#include "ns3/test.h"
#include "ns3/udp-header.h"
#include "ns3/udp-socket-factory.h"
#include "ns3/wifi-helper.h"
#include "ns3/wifi-mac-helper.h"
#include "ns3/yans-wifi-channel.h"
#include "ns3/yans-wifi-helper.h"

#include <algorithm>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <utility>

// Scoped test enums: see aomdv-id-cache-test-suite.cc.
#ifdef AOMDV_NS3_SCOPED_TEST_ENUMS
#define AOMDV_TEST_TYPE_SYSTEM TestSuite::Type::SYSTEM
#define AOMDV_TEST_QUICK       TestCase::Duration::QUICK
#else
#define AOMDV_TEST_TYPE_SYSTEM SYSTEM
#define AOMDV_TEST_QUICK       TestCase::QUICK
#endif

namespace ns3 {
namespace aomdv {

/// Nodes that hear only the given neighbours; node 0 sends one packet.
class SceneTest : public TestCase
{
protected:
  SceneTest (const std::string &name, uint32_t run)
    : TestCase (name + ", run " + std::to_string (run)), m_run (run)
  {
  }

  void Build (uint32_t n, const std::set<std::pair<uint32_t, uint32_t>> &links,
              bool hello = false)
  {
    RngSeedManager::SetSeed (1);
    RngSeedManager::SetRun (m_run);
    m_nodes.Create (n);
    if (m_wifi)
      {
        InstallWifi ();
      }
    else
      {
        SimpleNetDeviceHelper link;
        m_devs = link.Install (m_nodes);
      }
    for (uint32_t x = 0; x < n; ++x)
      {
        for (uint32_t y = x + 1; y < n; ++y)
          {
            SetLink (x, y, links.count ({x, y}) != 0);
          }
      }
    AomdvHelper routing;
    // Without hellos no node knows another beforehand, so every route comes
    // from the discoveries made here.
    routing.Set ("EnableHello", BooleanValue (hello));
    // Nor may a gratuitous reply replace a route before it is read.
    routing.Set ("GratuitousReply", BooleanValue (false));
    InternetStackHelper stack;
    stack.SetRoutingHelper (bench::IcmpErrorGuardHelper (routing));  // NS3-001 (AntHocNet#843)
    stack.Install (m_nodes);
    Ipv4AddressHelper address;
    address.SetBase ("10.1.1.0", "255.255.255.0");
    m_ifs = address.Assign (m_devs);
  }

  /// Ad hoc Wi-Fi: unlike the simple device, it reports a frame nobody
  /// acknowledged, which is how a node that keeps sending notices a break.
  void InstallWifi ()
  {
    MobilityHelper mobility;
    mobility.Install (m_nodes);
    m_loss = CreateObject<MatrixPropagationLossModel> ();
    Ptr<YansWifiChannel> channel = CreateObject<YansWifiChannel> ();
    channel->SetPropagationLossModel (m_loss);
    channel->SetPropagationDelayModel (CreateObject<ConstantSpeedPropagationDelayModel> ());
    YansWifiPhyHelper phy;
    phy.SetChannel (channel);
    WifiMacHelper mac;
    mac.SetType ("ns3::AdhocWifiMac");
    WifiHelper wifi;
    wifi.SetStandard (WIFI_STANDARD_80211a);
    wifi.SetRemoteStationManager ("ns3::ConstantRateWifiManager");
    m_devs = wifi.Install (phy, mac, m_nodes);
    WifiHelper::AssignStreams (m_devs, 1);
  }

  void SetLink (uint32_t x, uint32_t y, bool up)
  {
    if (m_wifi)
      {
        m_loss->SetLoss (m_nodes.Get (x)->GetObject<MobilityModel> (),
                         m_nodes.Get (y)->GetObject<MobilityModel> (), up ? 50 : 200);
        return;
      }
    Ptr<SimpleChannel> channel = DynamicCast<SimpleChannel> (m_devs.Get (0)->GetChannel ());
    Ptr<SimpleNetDevice> dx = DynamicCast<SimpleNetDevice> (m_devs.Get (x));
    Ptr<SimpleNetDevice> dy = DynamicCast<SimpleNetDevice> (m_devs.Get (y));
    if (up)
      {
        channel->UnBlackList (dx, dy);
        channel->UnBlackList (dy, dx);
      }
    else
      {
        channel->BlackList (dx, dy);
        channel->BlackList (dy, dx);
      }
  }

  void Send (uint32_t from, Time at, Ipv4Address dst, uint16_t port = PORT)
  {
    Ptr<Socket> source = Socket::CreateSocket (m_nodes.Get (from), UdpSocketFactory::GetTypeId ());
    source->Bind ();
    source->Connect (InetSocketAddress (dst, port));
    Simulator::Schedule (at, [source] { source->Send (Create<Packet> (64)); });
  }

  /// Node 0 sends one packet to `dst` at 2 s; the simulation is left at 2.5 s,
  /// with its events still pending, so the tables can be read.
  void Discover (Ipv4Address dst)
  {
    Send (0, Seconds (2), dst);
    Simulator::Stop (Seconds (2.5));
    Simulator::Run ();
  }

  /// The usable paths node `at` holds towards `dst`, next hop -> hop count, read from
  /// its printed table ("<gateway> TAB <own address> TAB <expiry> TAB <hops>"
  /// per path, after "<dst> TAB <flag>").
  std::map<std::string, int> Paths (uint32_t at, Ipv4Address dst)
  {
    std::ostringstream os;
    m_nodes.Get (at)->GetObject<RoutingProtocol> ()->PrintRoutingTable (
        Create<OutputStreamWrapper> (&os));
    std::ostringstream to;
    to << dst << "\t";
    std::istringstream in (os.str ());
    const std::regex path ("([0-9]+(\\.[0-9]+){3})\t" + Text (at) + "\t[^\t]*\t([0-9]+)$");
    std::map<std::string, int> paths;
    bool inEntry = false;
    for (std::string line; std::getline (in, line);)
      {
        if (!line.empty () && line[0] != '\t')
          {
            const bool isDst = line.rfind (to.str (), 0) == 0;
            line = line.substr (line.find ('\t') + 1);
            inEntry = isDst && line.rfind ("UP", 0) == 0;
          }
        std::smatch m;
        if (inEntry && std::regex_search (line, m, path))
          {
            paths[m[1]] = std::stoi (m[3]);
          }
      }
    return paths;
  }

  std::set<std::string> NextHops (uint32_t at, Ipv4Address dst)
  {
    std::set<std::string> hops;
    for (const auto &path : Paths (at, dst))
      {
        hops.insert (path.first);
      }
    return hops;
  }

  std::string Text (uint32_t n) const
  {
    std::ostringstream s;
    s << m_ifs.GetAddress (n);
    return s.str ();
  }

  static constexpr uint16_t PORT = 9;
  NodeContainer m_nodes;
  NetDeviceContainer m_devs;
  Ptr<MatrixPropagationLossModel> m_loss;
  bool m_wifi = false;  ///< set before Build () by a scene that breaks a link
  Ipv4InterfaceContainer m_ifs;

private:
  uint32_t m_run;
};

class DiamondTest : public SceneTest
{
public:
  DiamondTest (uint32_t run, bool hello)
    : SceneTest (std::string ("one discovery on a diamond leaves two paths at each end, ")
                     + (hello ? "with hellos" : "without hellos"),
                 run),
      m_hello (hello)
  {
  }

private:
  enum { S, A, B, D };

  void Receive (Ptr<Socket> socket)
  {
    while (socket->Recv ())
      {
        ++m_received;
      }
  }

  void DoRun () override
  {
    Build (4, {{S, A}, {S, B}, {A, D}, {B, D}}, m_hello);
    Ptr<Socket> sink = Socket::CreateSocket (m_nodes.Get (D), UdpSocketFactory::GetTypeId ());
    sink->Bind (InetSocketAddress (Ipv4Address::GetAny (), PORT));
    sink->SetRecvCallback (MakeCallback (&DiamondTest::Receive, this));
    Discover (m_ifs.GetAddress (D));
    const std::set<std::string> relays = {Text (A), Text (B)};
    const bool forward = NextHops (S, m_ifs.GetAddress (D)) == relays;
    const bool reverse = NextHops (D, m_ifs.GetAddress (S)) == relays;
    const bool self = NextHops (S, m_ifs.GetAddress (S)).empty ();
    Simulator::Destroy ();

    // The scene itself works, so a failure below is about the second path.
    NS_TEST_ASSERT_MSG_EQ (m_received, 1, "the packet crosses the diamond");
    if (!m_hello)
      {
        NS_TEST_EXPECT_MSG_EQ (reverse, true, "D holds a reverse path over A and one over B");
      }
    NS_TEST_EXPECT_MSG_EQ (forward, true, "S holds a next hop over A and one over B");
    NS_TEST_EXPECT_MSG_EQ (self, true, "S holds no route to itself");
  }

  bool m_hello;  ///< the relays then know D and answer themselves; D hears no request
  uint32_t m_received = 0;
};

/// S, A and B all hear each other. A and B hear S's request from S and again
/// from the other; the copy is no shorter than what they advertise, so the
/// direct path stays the only one.
class TriangleTest : public SceneTest
{
public:
  TriangleTest (uint32_t run)
    : SceneTest ("a relay next to the originator keeps its direct path", run)
  {
  }

private:
  enum { S, A, B };

  void DoRun () override
  {
    Build (3, {{S, A}, {S, B}, {A, B}});
    Discover (Ipv4Address ("10.1.1.99"));  // nobody: the request reaches everyone
    const std::set<std::string> direct = {Text (S)};
    const bool a = NextHops (A, m_ifs.GetAddress (S)) == direct;
    const bool b = NextHops (B, m_ifs.GetAddress (S)) == direct;
    Simulator::Destroy ();
    NS_TEST_EXPECT_MSG_EQ (a, true, "A reaches S directly and only so");
    NS_TEST_EXPECT_MSG_EQ (b, true, "B reaches S directly and only so");
  }
};

/// S, A and D all hear each other. D answers S's request from S, then hears A's
/// copy: a second path, which must not replace the direct one. D comes up after S's
/// first request, which A does not relay (TTL 1).
class NeighbourDestinationTest : public SceneTest
{
public:
  NeighbourDestinationTest (uint32_t run)
    : SceneTest ("a destination next to the originator keeps its direct path", run)
  {
  }

private:
  enum { S, A, D };

  void DoRun () override
  {
    Build (3, {{S, A}});
    Simulator::Schedule (Seconds (2.1), [this] {
      SetLink (S, D, true);
      SetLink (A, D, true);
    });
    Discover (m_ifs.GetAddress (D));
    const std::set<std::string> hops = NextHops (D, m_ifs.GetAddress (S));
    const bool both = hops == std::set<std::string> {Text (S), Text (A)};
    Simulator::Destroy ();
    NS_TEST_EXPECT_MSG_EQ (both, true, "D reaches S directly, and over A as the alternate");
  }
};

/// S-A-I and S-B-J, with I and J neighbours. One of them may take a second path
/// over the other when it hears that copy first; both doing so is a loop. The
/// paths are disjoint, so only the advertised hop count stops it (Fig. 9,
/// line 10).
class PentagonTest : public SceneTest
{
public:
  PentagonTest (uint32_t run)
    : SceneTest ("two relays do not route to the originator over each other", run)
  {
  }

private:
  enum { S, A, B, I, J };

  void DoRun () override
  {
    Build (5, {{S, A}, {S, B}, {A, I}, {B, J}, {I, J}});
    Discover (Ipv4Address ("10.1.1.99"));
    const std::set<std::string> i = NextHops (I, m_ifs.GetAddress (S));
    const std::set<std::string> j = NextHops (J, m_ifs.GetAddress (S));
    const bool shortest = i.count (Text (A)) != 0 && j.count (Text (B)) != 0;
    const bool loop = i.count (Text (J)) != 0 && j.count (Text (I)) != 0;
    Simulator::Destroy ();
    NS_TEST_EXPECT_MSG_EQ (shortest, true, "I reaches S over A, and J over B");
    NS_TEST_EXPECT_MSG_EQ (loop, false, "I and J do not route to S over each other");
  }
};

/// R reaches D over A (2 hops) and over C and B (3 hops). It answers X's request
/// itself, and must advertise the longer path, 3 hops: X then counts 4.
class RelayReplyTest : public SceneTest
{
public:
  RelayReplyTest (uint32_t run)
    : SceneTest ("a relay's own reply advertises its longest path", run)
  {
  }

private:
  enum { R, A, B, C, D, X };

  void DoRun () override
  {
    Build (6, {{R, A}, {A, D}, {R, C}, {B, C}, {B, D}, {R, X}});
    const Ipv4Address d = m_ifs.GetAddress (D);
    Send (X, Seconds (2.5), d);
    Send (0, Seconds (2), d);
    Simulator::Stop (Seconds (2.9));
    Simulator::Run ();
    const std::map<std::string, int> atR = {{Text (A), 2}, {Text (C), 3}};
    const std::map<std::string, int> atX = {{Text (R), 4}};
    const bool two = Paths (R, d) == atR;
    const bool longest = Paths (X, d) == atX;
    Simulator::Destroy ();
    NS_TEST_ASSERT_MSG_EQ (two, true, "R holds the short and the long path to D");
    NS_TEST_EXPECT_MSG_EQ (longest, true, "X counts one hop more than R's longest path");
  }
};

/// S - M - R - X - D with hellos. X knows D and answers; R forwards the reply. S's
/// packet has left its queue by then, so no data follows. The reply alone must keep
/// R's route to S for ActiveRouteTimeout, 20 s here, not the 5.4 s of the request.
class ReverseLifetimeTest : public SceneTest
{
public:
  ReverseLifetimeTest (uint32_t run)
    : SceneTest ("a forwarded reply extends the route back", run)
  {
  }

private:
  enum { S, M, R, X, D };

  void DoRun () override
  {
    Build (5, {{S, M}, {M, R}, {R, X}, {X, D}}, true);
    m_nodes.Get (S)->GetObject<RoutingProtocol> ()->SetAttribute (
        "MaxQueueTime", TimeValue (MilliSeconds (1)));
    m_nodes.Get (R)->GetObject<RoutingProtocol> ()->SetAttribute (
        "ActiveRouteTimeout", TimeValue (Seconds (20)));
    Send (S, Seconds (2), m_ifs.GetAddress (D));
    bool found = false;
    Simulator::Schedule (Seconds (4), [this, &found] {
      found = !NextHops (S, m_ifs.GetAddress (D)).empty ();
    });
    Simulator::Stop (Seconds (10));
    Simulator::Run ();
    const std::set<std::string> hops = NextHops (R, m_ifs.GetAddress (S));
    const std::set<std::string> back = {Text (M)};
    Simulator::Destroy ();
    NS_TEST_ASSERT_MSG_EQ (found, true, "the reply reached S");
    NS_TEST_EXPECT_MSG_EQ ((hops == back), true, "R still reaches S over M");
  }
};

/// S, B and C are neighbours of M; M - X - D, with hellos. S's search gives M a route
/// to D for 30 s. D's own search for B then replaces the path under a newer number,
/// for some 5 s. M answers C itself after that. It must pass on what its path has
/// left, not the 30 s of the entry, or C keeps a route that M has lost.
class RelayAnswerTest : public SceneTest
{
public:
  RelayAnswerTest (uint32_t run)
    : SceneTest ("a relay's own answer carries its path's lifetime", run)
  {
  }

private:
  enum { S, B, C, M, X, D };

  void DoRun () override
  {
    Build (6, {{S, M}, {B, M}, {C, M}, {M, X}, {X, D}}, true);
    m_nodes.Get (D)->GetObject<RoutingProtocol> ()->SetAttribute (
        "MyRouteTimeout", TimeValue (Seconds (30)));
    m_nodes.Get (S)->GetObject<RoutingProtocol> ()->SetAttribute (
        "DestinationOnly", BooleanValue (true));
    Send (S, Seconds (2), m_ifs.GetAddress (D));
    Send (D, Seconds (3), m_ifs.GetAddress (B));
    Send (C, Seconds (4), m_ifs.GetAddress (D));
    bool found = false;
    Simulator::Schedule (Seconds (5), [this, &found] {
      found = !NextHops (C, m_ifs.GetAddress (D)).empty ();
    });
    Simulator::Stop (Seconds (15));
    Simulator::Run ();
    const bool relay = NextHops (M, m_ifs.GetAddress (D)).empty ();
    const bool source = NextHops (C, m_ifs.GetAddress (D)).empty ();
    Simulator::Destroy ();
    NS_TEST_ASSERT_MSG_EQ (found, true, "C got a route");
    NS_TEST_ASSERT_MSG_EQ (relay, true, "M's path has timed out");
    NS_TEST_EXPECT_MSG_EQ (source, true, "and C's route with it");
  }
};

/// S and C are neighbours of M; M - X - D, with hellos. X's search gives M and X a route
/// to S for 30 s, C's gives M one to D. S then searches for D itself, under a newer
/// number, so M's path to S has some 5 s; M answers, and tells X of S unasked. X must
/// get what the path has left, not the 30 s of the entry.
class GratuitousReplyTest : public SceneTest
{
public:
  GratuitousReplyTest (uint32_t run)
    : SceneTest ("a gratuitous reply carries its path's lifetime", run)
  {
  }

private:
  enum { S, C, M, X, D };

  void DoRun () override
  {
    Build (5, {{S, M}, {C, M}, {M, X}, {X, D}}, true);
    Ptr<RoutingProtocol> source = m_nodes.Get (S)->GetObject<RoutingProtocol> ();
    source->SetAttribute ("MyRouteTimeout", TimeValue (Seconds (30)));
    source->SetAttribute ("GratuitousReply", BooleanValue (true));
    m_nodes.Get (X)->GetObject<RoutingProtocol> ()->SetAttribute (
        "DestinationOnly", BooleanValue (true));
    Send (X, Seconds (2), m_ifs.GetAddress (S));
    Send (C, Seconds (3), m_ifs.GetAddress (D));
    Send (S, Seconds (4), m_ifs.GetAddress (D));
    bool found = false;
    Simulator::Schedule (Seconds (5), [this, &found] {
      found = !NextHops (X, m_ifs.GetAddress (S)).empty ();
    });
    Simulator::Stop (Seconds (15));
    Simulator::Run ();
    const bool lost = NextHops (X, m_ifs.GetAddress (S)).empty ();
    Simulator::Destroy ();
    NS_TEST_ASSERT_MSG_EQ (found, true, "X knows S");
    NS_TEST_EXPECT_MSG_EQ (lost, true, "but not for 30 s");
  }
};

/// The diamond on Wi-Fi with hellos on: the relays know D and answer S
/// themselves, for as long as they know it (2 to 3 s).
/// S sends to D twice a second from 2 s on.
class BreakTest : public SceneTest
{
protected:
  enum { S, A, B, D };
  using SceneTest::SceneTest;

  /// Build the scene and watch what `dst` receives and what every node sends.
  void Watch (uint32_t n, const std::set<std::pair<uint32_t, uint32_t>> &links, uint32_t dst)
  {
    m_wifi = true;
    Build (n, links, true);
    m_sink = Socket::CreateSocket (m_nodes.Get (dst), UdpSocketFactory::GetTypeId ());
    m_sink->Bind (InetSocketAddress (Ipv4Address::GetAny (), PORT));
    m_sink->SetRecvCallback (MakeCallback (&BreakTest::Receive, this));
    for (uint32_t n = 0; n < m_nodes.GetN (); ++n)
      {
        m_nodes.Get (n)->GetObject<Ipv4L3Protocol> ()->TraceConnectWithoutContext (
            "Tx", MakeCallback (&BreakTest::Transmit, this));
      }
    // Fill the ARP caches first, one link at a time: two relays that cannot hear
    // each other answer a request at once, and their ARP requests would collide.
    Time at = Seconds (1.2);
    for (const auto &link : links)
      {
        Send (link.first, at, m_ifs.GetAddress (link.second), PORT + 1);
        Send (link.second, at + MilliSeconds (10), m_ifs.GetAddress (link.first), PORT + 1);
        at += MilliSeconds (20);
      }
  }

  /// Node 0 sends to `dst`.
  void Start (Time stop, uint32_t n, const std::set<std::pair<uint32_t, uint32_t>> &links,
              uint32_t dst)
  {
    Watch (n, links, dst);
    Ptr<Socket> source = Socket::CreateSocket (m_nodes.Get (0), UdpSocketFactory::GetTypeId ());
    source->Bind ();
    source->Connect (InetSocketAddress (m_ifs.GetAddress (dst), PORT));
    for (Time t = Seconds (2); t < stop; t += Seconds (0.5))
      {
        Simulator::Schedule (t, [source] { source->Send (Create<Packet> (64)); });
      }
    Simulator::Stop (stop);
  }

  void StartDiamond (Time stop)
  {
    Start (stop, 4, {{S, A}, {S, B}, {A, D}, {B, D}}, D);
  }

  void Cut (Time at, uint32_t x, uint32_t y)
  {
    Simulator::Schedule (at, [this, x, y] { SetLink (x, y, false); });
  }

  /// The packets D got from `from` on.
  uint32_t Received (Time from) const
  {
    return std::distance (m_received.lower_bound (from), m_received.end ());
  }

  /// The route requests any node sent from `from` on.
  uint32_t Requests (Time from) const
  {
    return std::distance (m_requests.lower_bound (from), m_requests.end ());
  }

  /// The route requests node `n` made for itself from `from` on.
  uint32_t OwnRequests (uint32_t n, Time from)
  {
    const std::multiset<Time> &own = m_ownRequests[Text (n)];
    return std::distance (own.lower_bound (from), own.end ());
  }

  /// The newest sequence number of node `n` in a reply, and in a route error.
  uint32_t Replied (uint32_t n)
  {
    return m_replied[m_ifs.GetAddress (n)];
  }

  uint32_t Reported (uint32_t n)
  {
    return m_reported[m_ifs.GetAddress (n)];
  }

  /// When node `n` sent a route error.
  const std::multiset<Time> &Errors (uint32_t n)
  {
    return m_errors[Text (n)];
  }

private:
  void Receive (Ptr<Socket> socket)
  {
    while (socket->Recv ())
      {
        m_received.insert (Simulator::Now ());
      }
  }

  void Transmit (Ptr<const Packet> packet, Ptr<Ipv4>, uint32_t)
  {
    Ptr<Packet> p = packet->Copy ();
    Ipv4Header ip;
    UdpHeader udp;
    p->RemoveHeader (ip);
    if (ip.GetProtocol () != 17 || !p->RemoveHeader (udp)
        || udp.GetDestinationPort () != RoutingProtocol::AOMDV_PORT)
      {
        return;
      }
    std::ostringstream from;
    from << ip.GetSource ();
    TypeHeader type;
    p->RemoveHeader (type);
    if (type.Get () == AOMDVTYPE_RREQ)
      {
        m_requests.insert (Simulator::Now ());
        RreqHeader rreq;
        p->RemoveHeader (rreq);
        if (rreq.GetOrigin () == ip.GetSource ())
          {
            m_ownRequests[from.str ()].insert (Simulator::Now ());
          }
      }
    else if (type.Get () == AOMDVTYPE_RREP)
      {
        RrepHeader rrep;
        p->RemoveHeader (rrep);
        uint32_t &newest = m_replied[rrep.GetDst ()];
        newest = std::max (newest, rrep.GetDstSeqno ());
      }
    else if (type.Get () == AOMDVTYPE_RERR)
      {
        m_errors[from.str ()].insert (Simulator::Now ());
        RerrHeader rerr;
        p->RemoveHeader (rerr);
        for (std::pair<Ipv4Address, uint32_t> lost; rerr.RemoveUnDestination (lost);)
          {
            uint32_t &newest = m_reported[lost.first];
            newest = std::max (newest, lost.second);
          }
      }
  }

  Ptr<Socket> m_sink;
  std::multiset<Time> m_received;
  std::multiset<Time> m_requests;
  std::map<std::string, std::multiset<Time>> m_ownRequests;
  std::map<std::string, std::multiset<Time>> m_errors;
  std::map<Ipv4Address, uint32_t> m_replied;
  std::map<Ipv4Address, uint32_t> m_reported;
};

/// One relay loses D. S goes on over the other, with no new route request.
/// Which relay S used first depends on the run, so each is cut in turn.
class FailoverTest : public BreakTest
{
public:
  FailoverTest (uint32_t run, bool cutA)
    : BreakTest (std::string ("a break beyond ") + (cutA ? "A" : "B")
                     + " leaves the path over the other relay",
                 run),
      m_cut (cutA ? A : B)
  {
  }

private:
  void DoRun () override
  {
    StartDiamond (Seconds (10));
    Cut (Seconds (2.75), m_cut, D);
    std::set<std::string> before;
    Simulator::Schedule (Seconds (2.7), [this, &before] {
      before = NextHops (S, m_ifs.GetAddress (D));
    });
    Simulator::Run ();
    const std::set<std::string> after = NextHops (S, m_ifs.GetAddress (D));
    const std::set<std::string> other = {Text (m_cut == A ? B : A)};
    Simulator::Destroy ();
    NS_TEST_ASSERT_MSG_EQ (before.size (), 2, "S holds both paths before the break");
    NS_TEST_EXPECT_MSG_EQ ((after == other), true, "S keeps the path that still works, only");
    NS_TEST_EXPECT_MSG_EQ (Requests (Seconds (2.5)), 0, "no new route discovery");
    // The packet of 3 s may be the frame that shows the relay the break.
    NS_TEST_EXPECT_MSG_EQ (Received (Seconds (3.5)), 13, "every packet from 3.5 s on arrives");
  }

  uint32_t m_cut;
};

/// S reaches the diamond's near corner R only: S - R - {A, B} - D. R reports the
/// loss of D when its last path is gone, not at the first break (3.2.3).
class RouteErrorTest : public BreakTest
{
public:
  RouteErrorTest (uint32_t run, bool cutA)
    : BreakTest (std::string ("a relay reports only the loss of its last path, ")
                     + (cutA ? "A" : "B") + " first",
                 run),
      m_first (cutA ? 2 : 3)
  {
  }

private:
  void DoRun () override
  {
    const uint32_t source = 0, relay = 1, dst = 4, second = 5 - m_first;
    Start (Seconds (10), 5, {{0, 1}, {1, 2}, {1, 3}, {2, 4}, {3, 4}}, dst);
    Cut (Seconds (2.75), m_first, dst);
    Cut (Seconds (6.75), second, dst);
    uint32_t before = 0;
    Simulator::Schedule (Seconds (2.7), [this, &before, dst] {
      before = NextHops (relay, m_ifs.GetAddress (dst)).size ();
    });
    Simulator::Run ();
    const std::multiset<Time> errors = Errors (relay);
    const uint32_t left = NextHops (source, m_ifs.GetAddress (dst)).size ();
    const uint32_t replied = Replied (dst), reported = Reported (dst);
    Simulator::Destroy ();
    NS_TEST_ASSERT_MSG_EQ (before, 2, "R holds both paths before the breaks");
    NS_TEST_ASSERT_MSG_EQ (errors.empty (), false, "R reports a loss");
    NS_TEST_EXPECT_MSG_GT (*errors.begin (), Seconds (6.75), "not while it has a path left");
    NS_TEST_EXPECT_MSG_LT (*errors.begin (), Seconds (7.5), "but with the last one");
    NS_TEST_EXPECT_MSG_EQ (left, 0, "S holds no path to D");
    // D itself is silent, so only the loss can have raised its number.
    NS_TEST_EXPECT_MSG_GT (reported, replied, "the error carries a newer number than any reply");
  }

  uint32_t m_first;
};

/// Every path breaks, and one link comes back: S finds D again. D sends nothing
/// itself, so its sequence number moves only if a request asks for a newer one.
class RediscoveryTest : public BreakTest
{
public:
  RediscoveryTest (uint32_t run)
    : BreakTest ("a destination lost on every path is found again", run)
  {
  }

private:
  void DoRun () override
  {
    StartDiamond (Seconds (12));
    Cut (Seconds (4), A, D);
    Cut (Seconds (4), B, D);
    Simulator::Schedule (Seconds (7), [this] { SetLink (B, D, true); });
    Simulator::Run ();
    const std::set<std::string> hops = NextHops (S, m_ifs.GetAddress (D));
    const std::set<std::string> back = {Text (B)};
    Simulator::Destroy ();
    NS_TEST_EXPECT_MSG_EQ ((hops == back), true, "S reaches D over B again");
    NS_TEST_EXPECT_MSG_GT (Received (Seconds (10)), 0, "packets arrive again");
  }
};

/// S and D send to each other, S over one relay. The packets S receives must not keep
/// its other path alive: nothing shows that it still works.
class UnusedPathTest : public BreakTest
{
public:
  UnusedPathTest (uint32_t run) : BreakTest ("an unused path times out under traffic", run)
  {
  }

private:
  void DoRun () override
  {
    StartDiamond (Seconds (18));
    const Ipv4Address src = m_ifs.GetAddress (S), dst = m_ifs.GetAddress (D);
    for (Time t = Seconds (2.25); t < Seconds (18); t += Seconds (0.5))
      {
        Send (D, t, src);
      }
    uint32_t before = 0;
    Simulator::Schedule (Seconds (3), [this, &before, dst] { before = NextHops (S, dst).size (); });
    Simulator::Run ();
    const uint32_t after = NextHops (S, dst).size ();
    Simulator::Destroy ();
    NS_TEST_ASSERT_MSG_EQ (before, 2, "S holds both paths at first");
    NS_TEST_EXPECT_MSG_EQ (after, 1, "and only the one it uses in the end");
    NS_TEST_EXPECT_MSG_EQ (Received (Seconds (2)), 32, "every packet arrives");
  }
};

/// S reaches D over A and over B; then D itself comes into range. Hearing it adds the
/// direct path and must not cost S the other two.
class ComesIntoRangeTest : public BreakTest
{
public:
  ComesIntoRangeTest (uint32_t run)
    : BreakTest ("a destination that comes into range keeps its other paths", run)
  {
  }

private:
  void DoRun () override
  {
    StartDiamond (Seconds (4));
    const Ipv4Address dst = m_ifs.GetAddress (D);
    uint32_t before = 0;
    Simulator::Schedule (Seconds (2.3), [this, &before, dst] {
      before = NextHops (S, dst).size ();
      SetLink (S, D, true);
    });
    std::set<std::string> hops;
    Simulator::Schedule (Seconds (3.7), [this, &hops, dst] { hops = NextHops (S, dst); });
    Simulator::Run ();
    const std::set<std::string> all = {Text (A), Text (B), Text (D)};
    Simulator::Destroy ();
    NS_TEST_ASSERT_MSG_EQ (before, 2, "S holds both paths before");
    NS_TEST_EXPECT_MSG_EQ ((hops == all), true, "and three with the direct one");
  }
};

/// As above, but D raised its number before S hears it: D asked for E, which only D
/// hears. D's hello then carries the newer number, and the old paths must go.
class NewerHelloTest : public BreakTest
{
public:
  NewerHelloTest (uint32_t run)
    : BreakTest ("a hello with a newer number replaces the older paths", run)
  {
  }

private:
  void DoRun () override
  {
    const uint32_t e = 4;
    Start (Seconds (4), 5, {{S, A}, {S, B}, {A, D}, {B, D}}, D);
    const Ipv4Address dst = m_ifs.GetAddress (D);
    uint32_t before = 0;
    Simulator::Schedule (Seconds (2.3), [this, e] { SetLink (D, e, true); });
    Send (D, Seconds (2.3), m_ifs.GetAddress (e));
    Simulator::Schedule (Seconds (2.45), [this, &before, dst] {
      before = NextHops (S, dst).size ();
      SetLink (S, D, true);
    });
    std::set<std::string> hops;
    Simulator::Schedule (Seconds (3.7), [this, &hops, dst] { hops = NextHops (S, dst); });
    Simulator::Run ();
    const std::set<std::string> direct = {Text (D)};
    const uint32_t asked = OwnRequests (D, Seconds (2.3));
    Simulator::Destroy ();
    NS_TEST_ASSERT_MSG_EQ (asked, 1, "D asks once, and raises its number");
    NS_TEST_ASSERT_MSG_EQ (before, 2, "S holds both paths before");
    NS_TEST_EXPECT_MSG_EQ ((hops == direct), true, "and the direct one alone after");
  }
};

/// The expanding ring search: a relay passes a request on with one hop less to go,
/// so the first request, with TTL 1, stays with the neighbours.
class RingSearchTest : public BreakTest
{
public:
  RingSearchTest (uint32_t run) : BreakTest ("the first request is not relayed", run)
  {
  }

private:
  void DoRun () override
  {
    Watch (3, {{0, 1}, {1, 2}}, 2);
    Send (0, Seconds (2), Ipv4Address ("10.1.1.99"));  // nobody
    uint32_t first = 0, second = 0;
    // The retry with TTL 3 follows after 240 ms, and both other nodes relay it.
    Simulator::Schedule (Seconds (2.2), [this, &first] { first = Requests (Seconds (2)); });
    Simulator::Schedule (Seconds (2.5), [this, &second] { second = Requests (Seconds (2.2)); });
    Simulator::Stop (Seconds (2.6));
    Simulator::Run ();
    Simulator::Destroy ();
    NS_TEST_EXPECT_MSG_EQ (first, 1, "only the source sends the first request");
    NS_TEST_EXPECT_MSG_EQ (second, 3, "and every node the second");
  }
};

/// S - A - B - C, C sends to A. S searches for nobody, so A relays requests with
/// S's growing number. When B loses A it must report A's number, not S's.
class NeighbourNumberTest : public BreakTest
{
public:
  NeighbourNumberTest (uint32_t run)
    : BreakTest ("a relayed request leaves the relay's own number alone", run)
  {
  }

private:
  void DoRun () override
  {
    const uint32_t b = 1, a = 2, s = 3;
    Start (Seconds (4.5), 4, {{0, 1}, {1, 2}, {2, 3}}, a);
    Send (s, Seconds (2.1), Ipv4Address ("10.1.1.99"));
    Cut (Seconds (3.4), b, a);
    Simulator::Run ();
    const uint32_t replied = Replied (a), reported = Reported (a);
    Simulator::Destroy ();
    NS_TEST_ASSERT_MSG_GT (reported, 0, "B reports the loss of A");
    NS_TEST_EXPECT_MSG_LT (reported, replied + 2, "one above A's own number at most");
  }
};

/// Each break raises the destination's number, so a node can ask for one well above
/// the destination's own. The reply must carry it, or that node refuses the reply.
class RaisedNumberTest : public BreakTest
{
public:
  RaisedNumberTest (uint32_t run)
    : BreakTest ("a destination catches up with the number asked for", run)
  {
  }

private:
  void DoRun () override
  {
    Watch (2, {{0, 1}}, 1);
    const Ipv4Address origin = m_ifs.GetAddress (0), dst = m_ifs.GetAddress (1);
    Ptr<Socket> socket = Socket::CreateSocket (m_nodes.Get (0), UdpSocketFactory::GetTypeId ());
    socket->Bind ();
    socket->Connect (InetSocketAddress (dst, RoutingProtocol::AOMDV_PORT));
    Simulator::Schedule (Seconds (2), [socket, origin, dst] {
      Ptr<Packet> packet = Create<Packet> ();
      packet->AddHeader (RreqHeader (0, 0, 0, 1000, dst, 50, origin, 1000, origin));
      packet->AddHeader (TypeHeader (AOMDVTYPE_RREQ));
      socket->Send (packet);
    });
    Simulator::Stop (Seconds (2.5));
    Simulator::Run ();
    const uint32_t replied = Replied (1);
    Simulator::Destroy ();
    NS_TEST_EXPECT_MSG_EQ (replied, 50, "the reply carries the number asked for");
  }
};

/// S - M - R - D. The link M-R breaks while data runs both ways, so R loses its
/// route to S and counts S's number up. S's next request carries just that number.
class SameNumberRequestTest : public BreakTest
{
public:
  SameNumberRequestTest (uint32_t run)
    : BreakTest ("a request with the number already known renews a lost route", run)
  {
  }

private:
  enum { S, M, R, D };

  void DoRun () override
  {
    Watch (4, {{S, M}, {M, R}, {R, D}}, D);
    const Ipv4Address s = m_ifs.GetAddress (S), d = m_ifs.GetAddress (D);
    Send (S, Seconds (2), d);
    Cut (Seconds (2.9), M, R);
    Send (D, Seconds (3), s);
    Send (S, Seconds (3), d);
    uint32_t lost = 1;
    Simulator::Schedule (Seconds (3.3), [this, &lost, s] {
      lost = NextHops (R, s).size ();
      SetLink (M, R, true);
    });
    Send (S, Seconds (3.5), d);
    Simulator::Stop (Seconds (4.5));
    Simulator::Run ();
    const uint32_t requests = OwnRequests (S, Seconds (3.4));
    Simulator::Destroy ();
    NS_TEST_ASSERT_MSG_EQ (lost, 0, "R lost its route to S");
    NS_TEST_EXPECT_MSG_EQ (Received (Seconds (3.4)), 1, "the packet arrives");
    NS_TEST_EXPECT_MSG_EQ (requests, 1, "S asks once");
  }
};

/// S - A - D. The link A-D breaks soon after the reply, before the time at which S
/// would have repeated its request. S keeps the lost route's sequence number.
class RetryTimerTest : public BreakTest
{
public:
  RetryTimerTest (uint32_t run) : BreakTest ("a reply ends the wait for a repeated request", run)
  {
  }

private:
  enum { S, A, D };

  void DoRun () override
  {
    Watch (3, {{S, A}, {A, D}}, D);
    const Ipv4Address d = m_ifs.GetAddress (D);
    Send (S, Seconds (2), d);
    Cut (Seconds (2.1), A, D);
    Send (S, Seconds (2.11), d);
    bool early = false;
    Simulator::Schedule (Seconds (2.2), [this, &early, d] { early = IsDown (S, d); });
    Simulator::Stop (Seconds (3));
    Simulator::Run ();
    const bool late = IsDown (S, d);
    Simulator::Destroy ();
    NS_TEST_ASSERT_MSG_EQ (early, true, "S has heard of the loss");
    NS_TEST_EXPECT_MSG_EQ (late, true, "S still knows the lost route");
  }

  /// Node `at` holds a lost route to `dst`.
  bool IsDown (uint32_t at, Ipv4Address dst)
  {
    std::ostringstream os, entry;
    m_nodes.Get (at)->GetObject<RoutingProtocol> ()->PrintRoutingTable (
        Create<OutputStreamWrapper> (&os));
    entry << "\n" << dst << "\tDOWN";
    return os.str ().find (entry.str ()) != std::string::npos;
  }
};

/// A path in use lives on; one that is not used ends with the reply's lifetime.
class PathTimeoutTest : public BreakTest
{
public:
  PathTimeoutTest (uint32_t run) : BreakTest ("an unused path times out, a used one does not", run)
  {
  }

private:
  void DoRun () override
  {
    StartDiamond (Seconds (16));
    // The relays answer at 2 s, for no more than the 3 s they know D.
    uint32_t early = 0;
    Simulator::Schedule (Seconds (5.5), [this, &early] {
      early = NextHops (S, m_ifs.GetAddress (D)).size ();
    });
    Simulator::Run ();
    const uint32_t paths = NextHops (S, m_ifs.GetAddress (D)).size ();
    Simulator::Destroy ();
    NS_TEST_EXPECT_MSG_EQ (early, 1, "the unused path is gone in time");
    NS_TEST_EXPECT_MSG_EQ (paths, 1, "S holds the path in use, only");
    NS_TEST_EXPECT_MSG_EQ (Requests (Seconds (3)), 0, "no new route discovery");
    NS_TEST_EXPECT_MSG_EQ (Received (Seconds (0)), 28, "every packet arrives");
  }
};

/// Removing paths from an entry keeps its count right, adjacent matches included.
class PathRemovalTest : public TestCase
{
public:
  PathRemovalTest () : TestCase ("paths leave an entry by next hop and by interface")
  {
  }

private:
  void DoRun () override
  {
    const Ipv4Address x ("10.1.1.2"), y ("10.1.1.3");
    const Ipv4InterfaceAddress i (Ipv4Address ("10.1.1.1"), Ipv4Mask ("255.255.255.0"));
    const Ipv4InterfaceAddress j (Ipv4Address ("10.1.2.1"), Ipv4Mask ("255.255.255.0"));
    RoutingTableEntry byHop (Ipv4Address ("10.1.1.9"), true, 1, Seconds (1));
    byHop.PathInsert (nullptr, x, 2, Seconds (1), Ipv4Address ("10.1.1.4"), i);
    byHop.PathInsert (nullptr, x, 2, Seconds (1), Ipv4Address ("10.1.1.5"), i);
    byHop.PathInsert (nullptr, y, 2, Seconds (1), Ipv4Address ("10.1.1.6"), i);
    RoutingTableEntry byInterface = byHop;
    byInterface.PathInsert (nullptr, x, 2, Seconds (1), Ipv4Address ("10.1.1.7"), j);
    byHop.PathDelete (x);
    NS_TEST_EXPECT_MSG_EQ (byHop.GetNumberofPaths (), 1, "only the path over y is left");
    NS_TEST_EXPECT_MSG_EQ (byHop.PathFind ()->GetNextHop (), y, "and it is that one");
    byInterface.DeletePathFromInterface (i);
    NS_TEST_EXPECT_MSG_EQ (byInterface.GetNumberofPaths (), 1, "only the path on j is left");
    Simulator::Destroy ();
  }
};

/// One route error holds 255 destinations; the sender starts another for the rest.
class ErrorCapacityTest : public TestCase
{
public:
  ErrorCapacityTest () : TestCase ("a full route error takes no further destination")
  {
  }

private:
  void DoRun () override
  {
    RerrHeader rerr;
    uint32_t taken = 0;
    for (uint32_t i = 1; i <= 300; ++i)
      {
        taken += rerr.AddUnDestination (Ipv4Address (0x0a010000 + i), i);
      }
    NS_TEST_EXPECT_MSG_EQ (taken, 255, "the count is one byte");
    NS_TEST_EXPECT_MSG_EQ (uint32_t (rerr.GetDestCount ()), 255, "and it did not wrap");
    NS_TEST_EXPECT_MSG_EQ (rerr.AddUnDestination (Ipv4Address (0x0a010001), 1), true,
                           "a destination it already holds is no overflow");
  }
};

/// Two interfaces per node, one network each (#1457). On network 0 S and D reach
/// each other over A only, on network 1 over B only. One sender on S is bound to an
/// interface, another is not.
class TwoInterfacesTest : public TestCase
{
protected:
  TwoInterfacesTest (const std::string &name, uint32_t run)
    : TestCase (name + ", run " + std::to_string (run)), m_run (run)
  {
  }

  enum { S, A, B, D, N };

  void Build (bool hello)
  {
    RngSeedManager::SetSeed (1);
    RngSeedManager::SetRun (m_run);
    m_nodes.Create (N);
    AomdvHelper routing;
    routing.Set ("EnableHello", BooleanValue (hello));
    // A relay that knows D from a hello would answer for it, on its network only.
    routing.Set ("DestinationOnly", BooleanValue (true));
    InternetStackHelper stack;
    stack.SetRoutingHelper (bench::IcmpErrorGuardHelper (routing));  // NS3-001 (AntHocNet#843)
    stack.Install (m_nodes);
    const char *base[] = {"10.1.1.0", "10.1.2.0"};
    for (uint32_t net = 0; net < 2; ++net)
      {
        SimpleNetDeviceHelper link;
        m_devs[net] = link.Install (m_nodes);
        Ipv4AddressHelper address;
        address.SetBase (base[net], "255.255.255.0");
        m_ifs[net] = address.Assign (m_devs[net]);
        const uint32_t relay = net == 0 ? A : B;
        for (uint32_t x = 0; x < N; ++x)
          {
            for (uint32_t y = x + 1; y < N; ++y)
              {
                if (x != relay && y != relay)
                  {
                    Cut (net, x, y);
                  }
              }
          }
        Cut (net, A, B);
      }
    m_sink = Socket::CreateSocket (m_nodes.Get (D), UdpSocketFactory::GetTypeId ());
    m_sink->Bind (InetSocketAddress (Ipv4Address::GetAny (), PORT));
  }

  void Cut (uint32_t net, uint32_t x, uint32_t y)
  {
    Ptr<SimpleChannel> channel = DynamicCast<SimpleChannel> (m_devs[net].Get (0)->GetChannel ());
    Ptr<SimpleNetDevice> dx = DynamicCast<SimpleNetDevice> (m_devs[net].Get (x));
    Ptr<SimpleNetDevice> dy = DynamicCast<SimpleNetDevice> (m_devs[net].Get (y));
    channel->BlackList (dx, dy);
    channel->BlackList (dy, dx);
  }

  /// A socket on S towards D; `net` < 0 leaves it unbound.
  Ptr<Socket> Sender (int net)
  {
    Ptr<Socket> source = Socket::CreateSocket (m_nodes.Get (S), UdpSocketFactory::GetTypeId ());
    source->Bind ();
    if (net >= 0)
      {
        source->BindToNetDevice (m_devs[net].Get (S));
      }
    source->Connect (InetSocketAddress (m_ifs[0].GetAddress (D), PORT));
    return source;
  }

  /// The sizes of the packets D has received so far.
  std::multiset<uint32_t> Received ()
  {
    while (Ptr<Packet> p = m_sink->Recv ())
      {
        m_received.insert (p->GetSize ());
      }
    return m_received;
  }

  static constexpr uint16_t PORT = 9;
  NodeContainer m_nodes;
  NetDeviceContainer m_devs[2];
  Ipv4InterfaceContainer m_ifs[2];

private:
  uint32_t m_run;
  Ptr<Socket> m_sink;
  std::multiset<uint32_t> m_received;
};

/// The only route is on network 0. A packet bound to network 1 waits first in the
/// queue: it is dropped when the reply arrives, and those behind it still leave.
class BoundPacketInQueueTest : public TwoInterfacesTest
{
public:
  BoundPacketInQueueTest (uint32_t run)
    : TwoInterfacesTest ("a queued packet bound to another interface does not hold up the rest", run)
  {
  }

private:
  void DoRun () override
  {
    Build (false);
    Cut (1, B, D);
    Ptr<Socket> bound = Sender (1);
    Ptr<Socket> open = Sender (-1);
    Simulator::Schedule (Seconds (2), [bound, open] {
      bound->Send (Create<Packet> (100));
      open->Send (Create<Packet> (200));
      open->Send (Create<Packet> (300));
    });
    Simulator::Stop (Seconds (4));
    Simulator::Run ();
    const std::multiset<uint32_t> received = Received ();
    Simulator::Destroy ();
    NS_TEST_EXPECT_MSG_EQ (received.count (100), 0, "no route on the interface it is bound to");
    NS_TEST_EXPECT_MSG_EQ (received.count (200), 1, "the first packet behind it arrives");
    NS_TEST_EXPECT_MSG_EQ (received.count (300), 1, "the second packet behind it arrives");
  }
};

/// A limit of the arm, kept as in stock aodv (README): while a route is valid, a
/// sender bound to an interface that the path in use does not leave by gets an error
/// and no new discovery. Here the path in use breaks and the one on the other interface
/// is left.
class BoundSenderTest : public TwoInterfacesTest
{
public:
  BoundSenderTest (uint32_t run)
    : TwoInterfacesTest ("a sender bound to the lost interface gets an error, others go on", run)
  {
  }

private:
  void DoRun () override
  {
    Build (true);
    Ptr<Socket> bound[] = {Sender (0), Sender (1)};
    Ptr<Socket> open = Sender (-1);
    int used = -1;  // the network of the path in use; jitter decides which
    int after = 0;
    Socket::SocketErrno error = Socket::ERROR_NOTERROR;
    m_nodes.Get (S)->GetObject<Ipv4L3Protocol> ()->TraceConnectWithoutContext (
        "Tx", MakeCallback (&BoundSenderTest::Transmit, this));
    Simulator::Schedule (Seconds (2), [open] { open->Send (Create<Packet> (200)); });
    Simulator::Schedule (Seconds (2.5), [&] {
      const int sent[] = {bound[0]->Send (Create<Packet> (100)),
                          bound[1]->Send (Create<Packet> (100))};
      NS_TEST_ASSERT_MSG_EQ (sent[0] + sent[1], 99, "one bound sender is served, one refused");
      used = sent[0] == 100 ? 0 : 1;
    });
    Simulator::Schedule (Seconds (2.6), [&] { Cut (used, S, used == 0 ? A : B); });
    // By then S has missed the hellos; both paths were made to last 11 s.
    Simulator::Schedule (Seconds (8), [&, open] {
      m_before = m_requests;
      after = bound[used]->Send (Create<Packet> (101));
      error = bound[used]->GetErrno ();
      open->Send (Create<Packet> (201));
    });
    Simulator::Stop (Seconds (9));
    Simulator::Run ();
    const std::multiset<uint32_t> received = Received ();
    Simulator::Destroy ();
    NS_TEST_EXPECT_MSG_EQ (received.count (100), 1, "sent while its interface has the path in use");
    NS_TEST_EXPECT_MSG_EQ (after, -1, "refused once the only path left is on the other");
    NS_TEST_EXPECT_MSG_EQ (error, Socket::ERROR_NOROUTETOHOST, "and told why");
    NS_TEST_EXPECT_MSG_GT (m_before, 0, "the first packet started a discovery");
    NS_TEST_EXPECT_MSG_EQ (m_requests, m_before, "the refused one did not");
    NS_TEST_EXPECT_MSG_EQ (received.count (201), 1, "the unbound sender uses the path left");
  }

  /// Counts the route requests S sends.
  void Transmit (Ptr<const Packet> packet, Ptr<Ipv4>, uint32_t)
  {
    Ptr<Packet> p = packet->Copy ();
    Ipv4Header ip;
    UdpHeader udp;
    p->RemoveHeader (ip);
    if (ip.GetProtocol () != 17 || !p->RemoveHeader (udp)
        || udp.GetDestinationPort () != RoutingProtocol::AOMDV_PORT)
      {
        return;
      }
    TypeHeader type;
    p->RemoveHeader (type);
    if (type.Get () == AOMDVTYPE_RREQ)
      {
        ++m_requests;
      }
  }

  uint32_t m_requests = 0;  ///< route requests S has sent
  uint32_t m_before = 0;    ///< of these, before the refused packet
};

class RouteUpdateTestSuite : public TestSuite
{
public:
  RouteUpdateTestSuite () : TestSuite ("aomdv-route-update", AOMDV_TEST_TYPE_SYSTEM)
  {
    // The relays' rebroadcast jitter decides which copy arrives first.
    for (uint32_t run = 1; run <= 5; ++run)
      {
        AddTestCase (new DiamondTest (run, false), AOMDV_TEST_QUICK);
        AddTestCase (new DiamondTest (run, true), AOMDV_TEST_QUICK);
        AddTestCase (new TriangleTest (run), AOMDV_TEST_QUICK);
        AddTestCase (new NeighbourDestinationTest (run), AOMDV_TEST_QUICK);
        AddTestCase (new RelayReplyTest (run), AOMDV_TEST_QUICK);
        AddTestCase (new PentagonTest (run), AOMDV_TEST_QUICK);
        AddTestCase (new ReverseLifetimeTest (run), AOMDV_TEST_QUICK);
        AddTestCase (new RelayAnswerTest (run), AOMDV_TEST_QUICK);
        AddTestCase (new RaisedNumberTest (run), AOMDV_TEST_QUICK);
        AddTestCase (new RingSearchTest (run), AOMDV_TEST_QUICK);
        AddTestCase (new GratuitousReplyTest (run), AOMDV_TEST_QUICK);
        AddTestCase (new UnusedPathTest (run), AOMDV_TEST_QUICK);
        AddTestCase (new ComesIntoRangeTest (run), AOMDV_TEST_QUICK);
        AddTestCase (new NewerHelloTest (run), AOMDV_TEST_QUICK);
        AddTestCase (new NeighbourNumberTest (run), AOMDV_TEST_QUICK);
        AddTestCase (new FailoverTest (run, true), AOMDV_TEST_QUICK);
        AddTestCase (new FailoverTest (run, false), AOMDV_TEST_QUICK);
        AddTestCase (new RouteErrorTest (run, true), AOMDV_TEST_QUICK);
        AddTestCase (new RouteErrorTest (run, false), AOMDV_TEST_QUICK);
        AddTestCase (new RediscoveryTest (run), AOMDV_TEST_QUICK);
        AddTestCase (new SameNumberRequestTest (run), AOMDV_TEST_QUICK);
        AddTestCase (new RetryTimerTest (run), AOMDV_TEST_QUICK);
        AddTestCase (new PathTimeoutTest (run), AOMDV_TEST_QUICK);
        AddTestCase (new BoundPacketInQueueTest (run), AOMDV_TEST_QUICK);
        AddTestCase (new BoundSenderTest (run), AOMDV_TEST_QUICK);
      }
    AddTestCase (new PathRemovalTest (), AOMDV_TEST_QUICK);
    AddTestCase (new ErrorCapacityTest (), AOMDV_TEST_QUICK);
  }
} g_routeUpdateTestSuite; ///< the test suite

}  // namespace aomdv
}  // namespace ns3
