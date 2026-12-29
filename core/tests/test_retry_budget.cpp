// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: MIT OR GPL-2.0-only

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

    // A backward ant that restores the route ends the back-off too: the adapter
    // then flushes without asking onPendingData.
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(0, budgetOn(), clock, rng);
        router.onDataPacket(kDest);
        CHECK(ticks(router, clock, 7) == "1010001");  // the wait is now 1 s
        AntMessage back;
        back.type = AntType::Reactive;
        back.direction = AntDirection::Down;
        back.src = kDest;
        back.dst = 0;
        back.seqNum = 1;
        back.history.push(0, 0.0);
        back.history.push(kDest, 0.01);
        router.onReceiveAnt(back, kDest);
        CHECK(router.nextHopForData(kDest) != kInvalidAddress);
        router.table().setPheromoneRegular(kDest, kDest, 0.0);
        clock.advance(1.0);
        CHECK_EQ(reactiveAnts(router.onDataPacket(kDest)), 1);
        CHECK(ticks(router, clock, 3) == "101");
    }

    // An ant of an earlier outage does not advance the back-off of a new one
    // that the retry timer starts.
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(0, budgetOn(), clock, rng);
        router.onDataPacket(kDest);
        CHECK(ticks(router, clock, 3) == "101");
        router.table().setPheromoneRegular(kDest, 5, 0.8);
        CHECK_EQ(pending(router), 0);
        router.table().setPheromoneRegular(kDest, 5, 0.0);
        clock.advance(1.5);
        CHECK_EQ(pending(router), 1);
        CHECK(ticks(router, clock, 3) == "101");
    }

    // An ant heard in an earlier outage holds nothing back in a new one.
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(0, budgetOn(), clock, rng);
        router.onDataPacket(kDest);
        clock.advance(kTick / 2);
        router.onReceiveAnt(foreignReactive(5, 1, kDest), 5);
        router.table().setPheromoneRegular(kDest, 5, 0.8);
        CHECK_EQ(pending(router), 0);
        router.table().setPheromoneRegular(kDest, 5, 0.0);
        clock.advance(kTick / 2);
        CHECK_EQ(pending(router), 1);
    }

    // Ants heard are remembered for at most maxHistory destinations (golden
    // rule 5); one that is not remembered only holds nothing back.
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        Config cfg = budgetOn();
        cfg.maxHistory = 2;
        AntRouterLogic router(0, cfg, clock, rng);
        CHECK_EQ(reactiveAnts(router.onDataPacket(kDest)), 1);
        clock.advance(kTick / 2);
        router.onReceiveAnt(foreignReactive(5, 1, 100), 5);
        router.onReceiveAnt(foreignReactive(5, 2, 101), 5);
        router.onReceiveAnt(foreignReactive(5, 3, kDest), 5);  // full
        clock.advance(kTick / 2);
        CHECK_EQ(pending(router), 1);
        clock.advance(1.0);  // the two are too old to matter: room again
        CHECK_EQ(reactiveAnts(router.onDataPacket(kDest)), 1);
        clock.advance(kTick);
        router.onReceiveAnt(foreignReactive(5, 4, kDest), 5);
        clock.advance(kTick);  // the wait is 0.5 s: due by this node's own ant
        CHECK_EQ(pending(router), 0);
    }

    // Entries that are spent go once per interval, also without a limit
    // (maxHistory 0).
    for (std::size_t limit : {0, 1000}) {
        FakeClock clock;
        ScriptedRng rng({0.5});
        Config cfg = budgetOn();
        cfg.maxHistory = limit;
        AntRouterLogic router(0, cfg, clock, rng);
        for (int i = 0; i < 400; ++i) {
            clock.advance(0.05);  // 20 destinations an interval
            router.onReceiveAnt(foreignReactive(5, static_cast<std::uint32_t>(i), 100 + i), 5);
            CHECK(router.heardReactiveCount() <= 41);
        }
        CHECK(router.heardReactiveCount() > 15);
    }

    // The back-off ends with the data: a packet long after the last held one
    // expired starts at the first wait again.
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(0, budgetOn(), clock, rng);
        router.onDataPacket(kDest);
        CHECK(ticks(router, clock, 7) == "1010001");  // the wait is now 1 s
        clock.advance(5.0);
        CHECK_EQ(reactiveAnts(router.onDataPacket(kDest)), 1);
        CHECK(ticks(router, clock, 3) == "101");
    }

    // A route found and lost again: the first packet of the new outage launches
    // an ant once the first wait has passed since the last one, not before, and
    // spends the full limit from then on. Without the budget it waits 1 s.
    // From 0.45 s on, the first wait measures 0.24999999999999994 s.
    for (const double start : {0.0, 0.45})
        for (const Config& cfg : {Config{}, budgetOn()}) {
            FakeClock clock;
            clock.set(start);
            ScriptedRng rng({0.5});
            AntRouterLogic router(0, cfg, clock, rng);
            CHECK_EQ(reactiveAnts(router.onDataPacket(kDest)), 1);
            const auto flap = [&router] {
                router.table().setPheromoneRegular(kDest, 5, 0.8);
                CHECK(router.onDataPacket(kDest)[0].action == RouteAction::Unicast);
                router.table().setPheromoneRegular(kDest, 5, 0.0);
            };
            clock.advance(0.125);
            flap();
            CHECK_EQ(reactiveAnts(router.onDataPacket(kDest)), 0);
            clock.set(start + 0.25);
            CHECK_EQ(reactiveAnts(router.onDataPacket(kDest)), cfg.enableRetryBudget ? 1 : 0);
            clock.advance(0.5);
            CHECK_EQ(reactiveAnts(router.onDataPacket(kDest)), 0);
        }

    // With directed discovery the data path's ant follows a virtual hint; a
    // retry is a broadcast.
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        Config cfg = budgetOn();
        cfg.enableDirectedReactive = true;
        AntRouterLogic router(0, cfg, clock, rng);
        router.learnNeighbor(5);
        router.table().setPheromoneVirtual(kDest, 5, 0.8);
        const auto sent = router.onDataPacket(kDest);
        CHECK_EQ(reactiveAnts(sent), 1);
        CHECK(sent.back().action == RouteAction::Unicast);
        clock.advance(kTick);
        std::vector<RouteDecision> out;
        router.onPendingData(kDest, out);
        CHECK_EQ(reactiveAnts(out), 1);
        CHECK(!out.empty() && out[0].action == RouteAction::Broadcast);
    }

    // A first wait of 0 is no budget: every call retries.
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        Config cfg = budgetOn();
        cfg.retryInitialInterval = 0.0;
        AntRouterLogic router(0, cfg, clock, rng);
        CHECK_EQ(reactiveAnts(router.onDataPacket(kDest)), 1);
        CHECK(ticks(router, clock, 4) == "1111");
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
