// SPDX-License-Identifier: MIT OR GPL-2.0-only
// Copyright (C) 2026 Daniel Henrique Joppi

// #760/#919 — the retry for data held without a route (onPendingData). Off, it
// is issue #21's flood on every call; on, a budget per destination shared with
// the data path, with back-off, held back by other nodes' reactive ants.
#include "anthocnet/core/ant_router_logic.h"
#include "anthocnet/core/config.h"
#include "test_support.h"

#include <string>

using namespace anthocnet::core;
using anthocnet::test::FakeClock;
using anthocnet::test::ScriptedRng;

namespace {

constexpr NodeAddress kDest = 9;
constexpr double kTick = 0.25;  // the adapter's retry period

int reactiveAnts(const std::vector<RouteDecision>& ds) {
    int n = 0;
    for (const RouteDecision& d : ds) {
        if (d.message && d.message->type == AntType::Reactive && d.message->isForward()) ++n;
    }
    return n;
}

int pending(AntRouterLogic& router, NodeAddress dest = kDest) {
    std::vector<RouteDecision> out;
    router.onPendingData(dest, out);
    return reactiveAnts(out);
}

// Reactive ants launched at each of `ticks` retry ticks after a data packet
// launched one at t = 0, as a string of digits.
std::string ticks(AntRouterLogic& router, FakeClock& clock, int n) {
    std::string s;
    for (int i = 0; i < n; ++i) {
        clock.advance(kTick);
        s += static_cast<char>('0' + pending(router));
    }
    return s;
}

AntMessage foreignReactive(NodeAddress src, std::uint32_t seq, NodeAddress dst) {
    AntMessage m;
    m.type = AntType::Reactive;
    m.direction = AntDirection::Up;
    m.src = src;
    m.dst = dst;
    m.seqNum = seq;
    m.broadcastBudget = -1;
    m.visited.push(src, 0.0);
    return m;
}

Config budgetOn() {
    Config cfg;
    cfg.enableRetryBudget = true;
    return cfg;
}

}  // namespace

int main() {
    // Off (default): every call floods, and the data path's limit is neither
    // read nor spent.
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(0, Config{}, clock, rng);
        CHECK_EQ(pending(router), 1);
        CHECK_EQ(pending(router), 1);
        CHECK_EQ(reactiveAnts(router.onDataPacket(kDest)), 1);
        CHECK(ticks(router, clock, 8) == "11111111");
    }

    // On: the waits are 0.25, 0.5, then 1 s, from the data packet's own ant.
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(0, budgetOn(), clock, rng);
        CHECK_EQ(reactiveAnts(router.onDataPacket(kDest)), 1);
        CHECK_EQ(pending(router), 0);
        CHECK(ticks(router, clock, 11) == "10100010001");
    }

    // One budget: a retry also holds the data path back, and each destination
    // has its own.
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(0, budgetOn(), clock, rng);
        CHECK_EQ(pending(router), 1);  // nothing sent yet: retry at once
        clock.advance(0.5);
        CHECK_EQ(reactiveAnts(router.onDataPacket(kDest)), 0);
        CHECK_EQ(pending(router, 8), 1);
    }

    // Another node's ant for the same destination holds the retry back, but
    // never below one per reactiveRetryInterval.
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(0, budgetOn(), clock, rng);
        CHECK_EQ(reactiveAnts(router.onDataPacket(kDest)), 1);
        std::string s;
        for (std::uint32_t i = 0; i < 8; ++i) {
            clock.advance(kTick / 2);
            router.onReceiveAnt(foreignReactive(5, i, kDest), 5);
            clock.advance(kTick / 2);
            s += static_cast<char>('0' + pending(router));
        }
        CHECK(s == "00010001");
    }

    // An ant for another destination does not.
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(0, budgetOn(), clock, rng);
        CHECK_EQ(reactiveAnts(router.onDataPacket(kDest)), 1);
        clock.advance(kTick / 2);
        router.onReceiveAnt(foreignReactive(5, 1, 7), 5);
        clock.advance(kTick / 2);
        CHECK_EQ(pending(router), 1);
    }

    // A formed route sends the held data (a Unicast without an ant), gate off
    // or on, and resets the back-off.
    for (const Config& cfg : {Config{}, budgetOn()}) {
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(0, cfg, clock, rng);
        router.onDataPacket(kDest);
        ticks(router, clock, 3);
        router.table().setPheromoneRegular(kDest, 5, 0.8);
        std::vector<RouteDecision> out;
        router.onPendingData(kDest, out);
        CHECK_EQ(out.size(), static_cast<std::size_t>(1));
        CHECK(out[0].action == RouteAction::Unicast);
        CHECK_EQ(out[0].nextHop, 5);
        CHECK(!out[0].message);
        if (cfg.enableRetryBudget) {
            router.table().setPheromoneRegular(kDest, 5, 0.0);
            clock.advance(1.0);
            CHECK_EQ(reactiveAnts(router.onDataPacket(kDest)), 1);
            CHECK(ticks(router, clock, 3) == "101");
        }
    }

    // The reactive ablation gate holds with the budget on.
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        Config cfg = budgetOn();
        cfg.enableReactive = false;
        AntRouterLogic router(0, cfg, clock, rng);
        CHECK_EQ(pending(router), 0);
    }
    return RUN_TESTS();
}
