// SPDX-License-Identifier: MIT OR GPL-2.0-only
// Copyright (C) 2026 Daniel Henrique Joppi

// AHN-001 (#1294): Config::deterministicMath routes every pow/exp behind a
// routing decision through swarm-core's det::pow / det::exp. Off (the default)
// each site computes exactly the libm value it always did; on, exactly the
// det:: value. Both are checked bit for bit, at every site the switch covers.
// The pow/exp inputs are ones where glibc and det:: round differently (found
// by a scan), so on glibc a site that ignores the switch fails its on-case.
// pow(x, -1) is 1/x rounded once in both, so the metric's check pins the
// wiring, not a difference.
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

// The flapping pattern below: dest 8's best hop alternates every 3 ticks.
constexpr int kTicks = 37;
constexpr double kTick = 0.5;  // exact in binary, so every dt is 0.5
bool via2(int i) { return (i / 3) % 2 == 0; }

Config adaptiveConfig(bool on) {
    Config c = withDet(on);
    c.enableAdaptiveEvaporation = true;
    c.adaptiveEvapRefChurn = 0.5;  // keeps the multiplier inside the clamp
    c.adaptiveEvapTau = 4.427;
    c.allowedHelloLoss = 1000;  // keep neighbours alive without hellos
    return c;
}

// The multiplier dest 8 has after the pattern, from the router.
double flappingMultiplier(bool on) {
    const Config c = adaptiveConfig(on);
    FakeClock clock;
    ScriptedRng rng({0.5});
    AntRouterLogic r(1, c, clock, rng);
    r.learnNeighbor(2);
    r.learnNeighbor(3);
    for (int i = 0; i < kTicks; ++i) {
        r.table().setPheromoneRegular(8, 2, via2(i) ? 1.0 : 0.1);
        r.table().setPheromoneRegular(8, 3, via2(i) ? 0.1 : 1.0);
        clock.advance(kTick);
        r.onMaintenanceTick();
    }
    return r.evaporationMultiplier(8);
}

// The same multiplier, computed independently: the #572 EWMA with weight
// 1 - exp(-dt/tau) from the selected backend, unclamped by construction.
double expectedMultiplier(bool on) {
    const Config c = adaptiveConfig(on);
    double rate = 0.0;
    double now = 0.0;
    double last = 0.0;
    for (int i = 0; i < kTicks; ++i) {
        now += kTick;  // FakeClock accumulates, so dt is now - last, not kTick
        const double dt = now - last;
        last = now;
        if (i == 0) continue;  // the first tick only records the best hop
        const double x = -dt / c.adaptiveEvapTau;
        const double w = 1.0 - (on ? det::exp(x) : std::exp(x));
        const double changed = via2(i) != via2(i - 1) ? 1.0 : 0.0;
        rate = (1.0 - w) * rate + w * changed / dt;
    }
    return rate / c.adaptiveEvapRefChurn;
}

// Which of `rounds` proactive rounds sent an ant toward 9 on a stable route,
// from the router (quiet mode, #571).
std::vector<int> quietPattern(const Config& c, int rounds) {
    FakeClock clock;
    ScriptedRng rng({0.5});
    AntRouterLogic r(1, c, clock, rng);
    r.table().setPheromoneRegular(9, 2, 1.0);
    r.noteDataSession(9);
    std::vector<int> sent;
    for (int i = 0; i < rounds; ++i) sent.push_back(r.createProactiveAnts().empty() ? 0 : 1);
    return sent;
}

// The same schedule, computed independently: back-off
// min(quietMaxBackoff, quietBackoffFactor^stable) from the selected backend.
std::vector<int> expectedQuietPattern(const Config& c, int rounds) {
    std::vector<int> sent;
    int skipped = 0;
    for (int stable = 0; stable < rounds; ++stable) {
        double backoff = libmPow(c.deterministicMath, c.quietBackoffFactor, stable);
        if (backoff > c.quietMaxBackoff) backoff = c.quietMaxBackoff;
        if (skipped + 1 >= backoff) {
            skipped = 0;
            sent.push_back(1);
        } else {
            ++skipped;
            sent.push_back(0);
        }
    }
    return sent;
}

}  // namespace

int main() {
    // 0. The switch exists and is on by default (#1294 decision).
    CHECK(Config{}.deterministicMath);

    for (bool on : {false, true}) {
        const Config c = withDet(on);

        // 1. Evaporation factor alpha^(dt/interval), common and per-destination.
        {
            PheromoneEngine engine(c);
            PheromoneTable t;
            t.setPheromoneRegular(7, 1, 1.0);
            t.setPheromoneRegular(8, 1, 1.0);
            std::map<NodeAddress, double> m{{7, 1.54}};
            const double dt = 0.0832;
            engine.evaporateAll(t, dt, &m);
            CHECK_EQ(t.getPheromoneRegular(7, 1),
                     libmPow(on, c.alpha, dt / c.evaporationInterval * 1.54));
            CHECK_EQ(t.getPheromoneRegular(8, 1), libmPow(on, c.alpha, dt / c.evaporationInterval));
        }

        // 2. Eq.1 selection weights ph^beta, through the router's table.
        {
            FakeClock clock;
            ScriptedRng rng({0.5});
            AntRouterLogic r(1, c, clock, rng);
            r.learnNeighbor(2);
            r.learnNeighbor(3);
            r.table().setPheromoneRegular(9, 2, 0.0166);
            r.table().setPheromoneRegular(9, 3, 0.05212);
            const double beta = c.betaData;
            const double p2 = libmPow(on, 0.0166, beta);
            const double p3 = libmPow(on, 0.05212, beta);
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

    for (bool on : {false, true}) {
        // 4. The adaptive-evaporation churn weight 1 - exp(-dt/tau): the
        //    router's multiplier is the selected backend's EWMA, bit for bit,
        //    and inside the clamp (so the clamp cannot hide a wrong value).
        const double m = flappingMultiplier(on);
        CHECK_EQ(m, expectedMultiplier(on));
        CHECK(m > Config{}.adaptiveEvapMin && m < Config{}.adaptiveEvapMax);

        // 5. Quiet mode's back-off quietBackoffFactor^stable, with a
        //    non-integer factor: the router's emission schedule is the one
        //    the selected backend's powers give.
        Config q = withDet(on);
        q.enableQuietMode = true;
        q.enableDiffusion = false;  // keep the emission gate out of the way
        q.sessionTtl = 1e9;
        q.quietBackoffFactor = 1.37;
        q.quietMaxBackoff = 8;
        const std::vector<int> p = quietPattern(q, 60);
        CHECK(p == expectedQuietPattern(q, 60));
        CHECK(p[0] == 1 && p[1] == 0 && p[2] == 1);  // 1.37 > 1 skips; 1.37^2 < 2 sends
    }
    // An integer power of 2.0 (the shipped factor) is exact in both.
    CHECK_EQ(det::pow(2.0, 3.0), std::pow(2.0, 3.0));

    return RUN_TESTS();
}
