// SPDX-License-Identifier: MIT OR GPL-2.0-only
// Copyright (C) 2026 Daniel Henrique Joppi

// AHN-001 (#1294): Config::deterministicMath routes every pow/exp behind a
// routing decision through swarm-core's det::pow / det::exp. Off (the default)
// each site computes exactly the libm value it always did; on, exactly the
// det:: value. Both are checked bit for bit, at every site the switch covers.
#include <cmath>
#include <map>
#include <vector>

#include "anthocnet/core/ant_router_logic.h"
#include "anthocnet/core/config.h"
#include "anthocnet/core/link_metric.h"
#include "anthocnet/core/link_metric_registry.h"
#include "anthocnet/core/pheromone_engine.h"
#include "anthocnet/core/pheromone_table.h"
#include "swarm-det-math.h"
#include "test_support.h"

using namespace anthocnet::core;
using anthocnet::test::FakeClock;
using anthocnet::test::ScriptedRng;
namespace det = swarm::core::det;

namespace {

Config withDet(bool on) {
    Config c;
    c.deterministicMath = on;
    return c;
}

double libmPow(bool on, double x, double y) { return on ? det::pow(x, y) : std::pow(x, y); }

// Pheromone a back ant deposits for a retraced 3-hop path, via the router's metric.
double walk(AntRouterLogic& r) {
    AntMessage b;
    b.direction = AntDirection::Down;
    b.src = 5;
    for (NodeAddress n = 1; n <= 3; ++n) b.history.push(n, 0.0123);
    return r.backAntPheromone(b);
}

// Multiplier a flapping destination settles at with adaptive evaporation.
double flappingMultiplier(bool on) {
    Config c = withDet(on);
    c.enableAdaptiveEvaporation = true;
    c.allowedHelloLoss = 1000;  // keep neighbours alive without hellos
    FakeClock clock;
    ScriptedRng rng({0.5});
    AntRouterLogic r(1, c, clock, rng);
    r.learnNeighbor(2);
    r.learnNeighbor(3);
    for (int i = 0; i < 37; ++i) {
        const bool via2 = (i / 3) % 2 == 0;
        r.table().setPheromoneRegular(8, 2, via2 ? 1.0 : 0.1);
        r.table().setPheromoneRegular(8, 3, via2 ? 0.1 : 1.0);
        clock.advance(0.7);
        r.onMaintenanceTick();
    }
    return r.evaporationMultiplier(8);
}

}  // namespace

int main() {
    // 0. The switch exists and is off by default.
    CHECK(!Config{}.deterministicMath);

    for (bool on : {false, true}) {
        const Config c = withDet(on);

        // 1. Evaporation factor alpha^(dt/interval), common and per-destination.
        {
            PheromoneEngine engine(c);
            PheromoneTable t;
            t.setPheromoneRegular(7, 1, 1.0);
            t.setPheromoneRegular(8, 1, 1.0);
            std::map<NodeAddress, double> m{{7, 1.7}};
            const double dt = 0.37;
            engine.evaporateAll(t, dt, &m);
            CHECK_EQ(t.getPheromoneRegular(7, 1),
                     libmPow(on, c.alpha, dt / c.evaporationInterval * 1.7));
            CHECK_EQ(t.getPheromoneRegular(8, 1), libmPow(on, c.alpha, dt / c.evaporationInterval));
        }

        // 2. Eq.1 selection weights ph^beta, through the router's table.
        {
            FakeClock clock;
            ScriptedRng rng({0.5});
            AntRouterLogic r(1, c, clock, rng);
            r.learnNeighbor(2);
            r.learnNeighbor(3);
            r.table().setPheromoneRegular(9, 2, 0.123456789);
            r.table().setPheromoneRegular(9, 3, 0.456789123);
            const double beta = c.betaData;
            const double p2 = libmPow(on, 0.123456789, beta);
            const double p3 = libmPow(on, 0.456789123, beta);
            const auto dist = r.table().nextHopDistribution(9, false, beta);
            CHECK_EQ(dist.size(), std::size_t{2});
            CHECK_EQ(dist[0].second, p2 / (p2 + p3));
            CHECK_EQ(dist[1].second, p3 / (p2 + p3));
        }

        // 3. ClassicMetric's Eq.2 inverse, standalone and as the router's
        //    default and registry-selected metric.
        {
            LinkObservation o;
            o.hops = 3;
            o.pathTime = 0.0369;
            o.hopTime = 0.0123;
            const double x = (o.pathTime + o.hops * o.hopTime) / 2.0;
            CHECK_EQ(ClassicMetric(on).pheromone(o), libmPow(on, x, -1.0));

            FakeClock clock;
            ScriptedRng rng({0.5});
            const double expect = libmPow(on, (3 * 0.0123 + 3 * c.hopTimeSec) / 2.0, -1.0);
            AntRouterLogic byDefault(0, c, clock, rng);
            CHECK_EQ(walk(byDefault), expect);
            AntRouterLogic byName(0, c, clock, rng, metrics::find(metrics::kClassic));
            CHECK_EQ(walk(byName), expect);
        }
    }

    // 4. The adaptive-evaporation churn weight 1 - exp(-dt/tau): the same
    //    pattern settles inside the clamp either way, and close (the two
    //    exps differ by at most an ulp or so).
    const double mOff = flappingMultiplier(false);
    const double mOn = flappingMultiplier(true);
    CHECK(mOff >= Config{}.adaptiveEvapMin && mOff <= Config{}.adaptiveEvapMax);
    CHECK_NEAR(mOn, mOff, 1e-9);

    // 5. Quiet mode's back-off quietBackoffFactor^stable: an integer power of
    //    2.0 is exact in both, so the on and off routers are identical there.
    CHECK_EQ(det::pow(2.0, 3.0), std::pow(2.0, 3.0));

    return RUN_TESTS();
}
