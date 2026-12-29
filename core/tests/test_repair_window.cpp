// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: MIT OR GPL-2.0-only

// #1408: the local-repair wait window ([1] §3.5, D6) is repairWaitFactor × the
// lost path's delay, in seconds, under every link metric. 1 / pheromone is that
// delay only under the classic metric; under the SINR and energy metrics it is
// a cost in hop equivalents (1 for a good hop), so a 3-hop path used to get
// a deadline of 15 s instead of 45 ms. The deadline is checked on the maintenance
// tick, which this test drives by hand.
#include <cstdint>
#include <string>

#include "anthocnet/core/ant_router_logic.h"
#include "anthocnet/core/config.h"
#include "anthocnet/core/link_metric_registry.h"
#include "test_support.h"

using namespace anthocnet::core;
using anthocnet::test::FakeClock;
using anthocnet::test::ScriptedRng;

namespace {

// What the metric deposits for `hops` hops whose per-hop values sum to
// `pathValue` (seconds for classic, link costs for the other two).
double deposit(const ILinkMetric& metric, const Config& cfg, double hops, double pathValue) {
    LinkObservation obs;
    obs.hops = hops;
    obs.pathTime = pathValue;
    obs.hopTime = cfg.hopTimeSec;
    return metric.pheromone(obs);
}

bool discards(AntRouterLogic& router) {
    bool found = false;
    for (const RouteDecision& d : router.onMaintenanceTick()) {
        if (d.action == RouteAction::DiscardPending) found = true;
    }
    return found;
}

// The registry's metric. Its own get() takes a std::string: with a reference to
// its result, GCC 13 warns of a dangling one (-Wdangling-reference).
const ILinkMetric& metricOf(const char* name) { return metrics::get(name); }

// Break the only path to node 9, which carries `pheromone`, and check that the
// failed repair is given up at `window` seconds: not before, and not later.
void checkWindow(const std::string& metric, double pheromone, double window) {
    Config cfg;
    cfg.txFailureThreshold = 1;
    FakeClock clock;
    ScriptedRng rng({0.5});
    AntRouterLogic router(/*addr*/ 0, cfg, clock, rng, &metrics::get(metric));
    router.learnNeighbor(5);
    router.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 5, pheromone);

    router.reportTxFailure(/*next*/ 5, /*dataDest*/ 9);
    CHECK_EQ(router.antsSent(AntType::Repair), static_cast<std::uint64_t>(1));

    clock.advance(window * 0.99);
    CHECK(!discards(router));
    clock.advance(window * 0.02);
    CHECK(discards(router));
    CHECK_EQ(router.repairDiscards(), static_cast<std::uint64_t>(1));
}

}  // namespace

int main() {
    const Config cfg;
    const ILinkMetric& classic = metricOf(metrics::kClassic);
    const ILinkMetric& sinr = metricOf(metrics::kSinr);
    const ILinkMetric& energy = metricOf(metrics::kEnergy);
    const double t = cfg.hopTimeSec;

    // 1. The unit of 1 / pheromone, for a 3-hop path of unloaded good links:
    //    seconds under classic, hop equivalents under the other two.
    CHECK_NEAR(1.0 / deposit(classic, cfg, 3, 3 * t), 3 * t, 1e-12);
    CHECK_NEAR(1.0 / deposit(sinr, cfg, 3, 3.0), 3.0, 1e-12);
    CHECK_NEAR(1.0 / deposit(energy, cfg, 3, 3.0), 3.0, 1e-12);

    // 2. That path gets the same window under every metric: 5 × 9 ms = 45 ms.
    const double window = cfg.repairWaitFactor * 3 * t;
    checkWindow(metrics::kClassic, deposit(classic, cfg, 3, 3 * t), window);
    checkWindow(metrics::kSinr, deposit(sinr, cfg, 3, 3.0), window);
    checkWindow(metrics::kEnergy, deposit(energy, cfg, 3, 3.0), window);

    // 3. The classic window follows the measured delay, as before: 100 ms over
    //    3 hops estimates (100 + 9) / 2 ms.
    checkWindow(metrics::kClassic, deposit(classic, cfg, 3, 0.1),
                cfg.repairWaitFactor * (0.1 + 3 * t) / 2.0);

    // 4. A bad link counts as its cost in hops: two good links and one below
    //    SINR_c are 2 + sinrPenaltyCost hop times.
    const double cost = 2.0 + cfg.sinrPenaltyCost;
    checkWindow(metrics::kSinr, deposit(sinr, cfg, 3, cost), cfg.repairWaitFactor * cost * t);

    return RUN_TESTS();
}
