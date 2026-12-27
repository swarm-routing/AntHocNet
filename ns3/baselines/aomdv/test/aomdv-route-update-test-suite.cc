// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
/*
 * Which paths one AOMDV route discovery leaves (swarm-routing/sim-tools#309),
 * against the route update rules of Marina & Das 2006, Fig. 9
 * (https://doi.org/10.1002/wcm.432).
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
#include "ns3/aomdv-routing-protocol.h"
#include "ns3/boolean.h"
#include "ns3/icmp-error-guard-helper.h"
#include "ns3/inet-socket-address.h"
#include "ns3/internet-stack-helper.h"
#include "ns3/ipv4-address-helper.h"
#include "ns3/node-container.h"
#include "ns3/nstime.h"
#include "ns3/output-stream-wrapper.h"
#include "ns3/packet.h"
#include "ns3/rng-seed-manager.h"
#include "ns3/simple-channel.h"
#include "ns3/simple-net-device-helper.h"
#include "ns3/simple-net-device.h"
#include "ns3/simulator.h"
#include "ns3/test.h"
#include "ns3/udp-socket-factory.h"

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
    SimpleNetDeviceHelper link;
    NetDeviceContainer devs = link.Install (m_nodes);
    Ptr<SimpleChannel> channel = DynamicCast<SimpleChannel> (devs.Get (0)->GetChannel ());
    for (uint32_t x = 0; x < n; ++x)
      {
        for (uint32_t y = x + 1; y < n; ++y)
          {
            if (links.count ({x, y}) == 0)
              {
                Ptr<SimpleNetDevice> dx = DynamicCast<SimpleNetDevice> (devs.Get (x));
                Ptr<SimpleNetDevice> dy = DynamicCast<SimpleNetDevice> (devs.Get (y));
                channel->BlackList (dx, dy);
                channel->BlackList (dy, dx);
              }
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
    m_ifs = address.Assign (devs);
  }

  void Send (uint32_t from, Time at, Ipv4Address dst)
  {
    Ptr<Socket> source = Socket::CreateSocket (m_nodes.Get (from), UdpSocketFactory::GetTypeId ());
    source->Bind ();
    source->Connect (InetSocketAddress (dst, PORT));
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

  /// The paths node `at` holds towards `dst`, next hop -> hop count, read from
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
            inEntry = line.rfind (to.str (), 0) == 0;
            line = line.substr (line.find ('\t') + 1);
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
/// copy: a second path, which must not replace the direct one.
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
    Build (3, {{S, A}, {S, D}, {A, D}});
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
      }
  }
} g_routeUpdateTestSuite; ///< the test suite

}  // namespace aomdv
}  // namespace ns3
