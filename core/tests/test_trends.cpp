// SPDX-License-Identifier: MIT OR GPL-2.0-only
// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)

/*
 * Trend regressions on the discrete-event testbench (issue #155): claims the
 * protocol makes that no single-node test can check and that otherwise need an
 * ns-3 run. They assert trends and bounds, never exact counts: a tuning change
 * may move the numbers, not the direction. The bench is an ideal MAC, so these
 * say nothing about contention or loss.
 */
#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "anthocnet/core/config.h"
#include "test_support.h"
#include "testbench.h"

using namespace anthocnet::core;
using anthocnet::test::Testbench;

namespace {

std::uint64_t sent(Testbench& tb, int nodes, AntType type) {
    std::uint64_t total = 0;
    for (int i = 0; i < nodes; ++i) total += tb.node(i).antsSent(type);
    return total;
}

void cbr(Testbench& tb, int from, int dest, double gap, double until) {
    for (int i = 0; 0.5 + gap * i < until; ++i)
        tb.at(0.5 + gap * i, [&tb, from, dest] { tb.sendData(from, dest); });
}

/// A width x height grid, node y * width + x.
void grid(Testbench& tb, int width, int height) {
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const int n = y * width + x;
            if (x + 1 < width) tb.linkUp(n, n + 1);
            if (y + 1 < height) tb.linkUp(n, n + width);
        }
    }
}

// --- local repair instead of a new flood ------------------------------------

/// Reactive ants the network sends in the 6 s after link 5-6 of a line 0..7
/// breaks, with a one-node detour (8) beside it, and the packets delivered in
/// that time. By default the link-failure note goes out with the repair ant and
/// takes the upstream routes away, and the source then floods whatever the
/// repair does; without notes, or with the note held back for the repair
/// (deferRepairNote, #1465), it does not.
struct AfterBreak {
    std::uint64_t reactive;
    std::uint64_t repair;
    int delivered;
};
AfterBreak breakWithDetour(bool enableRepair, bool enableLinkFail = false,
                           bool deferRepairNote = false) {
    Config cfg;
    cfg.enableRepair = enableRepair;
    cfg.enableLinkFail = enableLinkFail;
    cfg.deferRepairNote = deferRepairNote;
    constexpr int kNodes = 9;
    Testbench tb(kNodes, cfg);
    for (int i = 0; i < 7; ++i) tb.linkUp(i, i + 1);
    tb.linkUp(5, 8);
    tb.linkUp(8, 6);
    // 4 packets/s: a gap well above the repair ant's round trip, so the repair
    // is what finds the route, not the next packet's discovery.
    cbr(tb, 0, 7, 0.25, 16.0);
    std::uint64_t before = 0;
    int deliveredBefore = 0;
    tb.at(9.9, [&] {
        before = sent(tb, kNodes, AntType::Reactive);
        deliveredBefore = tb.dataDelivered;
        tb.linkDown(5, 6);
    });
    tb.runUntil(16.0);
    return {sent(tb, kNodes, AntType::Reactive) - before, sent(tb, kNodes, AntType::Repair),
            tb.dataDelivered - deliveredBefore};
}

void testRepairReplacesFlood() {
    const AfterBreak with = breakWithDetour(true);
    const AfterBreak without = breakWithDetour(false);
    CHECK(with.repair > 0);
    CHECK_EQ(without.repair, static_cast<std::uint64_t>(0));
    // The repair ant alone restores the path; without it a flood has to.
    CHECK_EQ(with.reactive, static_cast<std::uint64_t>(0));
    CHECK(without.reactive > 0);
    // Both recover: 24 packets are sent in this time, and at most
    // txFailureThreshold of them may be lost finding the break.
    CHECK(with.delivered >= 20);
    CHECK(without.delivered >= 20);
}

/// Notes on: the repair spares the network the flood only if the note waits for
/// its outcome ([1] §3.4, #1465).
void testNoteWaitsForRepair() {
    const AfterBreak now = breakWithDetour(true, true, false);
    const AfterBreak deferred = breakWithDetour(true, true, true);
    CHECK(now.repair > 0);
    CHECK(deferred.repair > 0);
    CHECK(now.reactive > 0);
    CHECK_EQ(deferred.reactive, static_cast<std::uint64_t>(0));
    CHECK(deferred.delivered >= now.delivered);
}

/// The default configuration, a break where the source already knows a second
/// path (a ladder: every node has a rung): the notes are absorbed there and
/// nobody floods (#96).
void testKnownAlternateNeedsNoFlood() {
    Config cfg;
    constexpr int kWidth = 12;
    constexpr int kNodes = 2 * kWidth;
    Testbench tb(kNodes, cfg);
    grid(tb, kWidth, 2);
    cbr(tb, 0, kWidth - 1, 0.05, 20.0);
    std::uint64_t before = 0;
    int deliveredBefore = 0;
    tb.at(10.0, [&] {
        before = sent(tb, kNodes, AntType::Reactive);
        deliveredBefore = tb.dataDelivered;
        tb.linkDown(2, 3);
    });
    tb.runUntil(20.0);
    CHECK_EQ(sent(tb, kNodes, AntType::Reactive), before);
    // A note storm (#20) would have every node pass the note on, 24 or more;
    // absorbed at the first node with an alternate it takes a handful.
    const std::uint64_t notes = sent(tb, kNodes, AntType::LinkFail);
    CHECK(notes > 0);
    CHECK(notes < static_cast<std::uint64_t>(kNodes) / 2);
    CHECK(tb.dataDelivered - deliveredBefore > 180);  // of about 200 sent
}

// --- a partition does not start a storm --------------------------------------

void testPartitionStaysBounded() {
    Config cfg;
    constexpr int kWidth = 6;
    constexpr int kHeight = 4;
    constexpr int kNodes = kWidth * kHeight;
    Testbench tb(kNodes, cfg);
    grid(tb, kWidth, kHeight);
    cbr(tb, 0, kNodes - 1, 0.25, 130.0);  // data for the far side never stops
    tb.at(10.0, [&] {
        for (int y = 0; y < kHeight; ++y) tb.linkDown(y * kWidth + 2, y * kWidth + 3);
    });
    std::uint64_t at20 = 0, at70 = 0, hello20 = 0, hello70 = 0;
    std::size_t entries20 = 0;
    const auto ants = [&] { return tb.controlSent(); };
    const auto entries = [&] {
        std::size_t most = 0;
        for (int i = 0; i < kNodes; ++i) most = std::max(most, tb.node(i).table().numEntries());
        return most;
    };
    tb.at(20.0, [&] {
        at20 = ants(), hello20 = sent(tb, kNodes, AntType::Hello), entries20 = entries();
    });
    tb.at(70.0, [&] { at70 = ants(), hello70 = sent(tb, kNodes, AntType::Hello); });
    tb.runUntil(120.0);
    const std::uint64_t hello120 = sent(tb, kNodes, AntType::Hello);
    const std::uint64_t first = (at70 - hello70) - (at20 - hello20);
    const std::uint64_t second = (ants() - hello120) - (at70 - hello70);
    CHECK(first > 0);  // the source does keep looking
    // One discovery a second (reactiveRetryInterval), which each of the source
    // side's 12 nodes passes on at most a few times (antAcceptanceFactor lets
    // later, better copies through): 4 a node is the storm line.
    CHECK(first < static_cast<std::uint64_t>(50 * (kNodes / 2) * 4));
    // The same rate a minute later, not a growing one (10 % for the edges).
    CHECK(second * 10 <= first * 11);
    // Nor do the tables grow (golden rule 5).
    CHECK(entries() <= entries20);
}

// --- diffusion ----------------------------------------------------------------

/// When the source first has a route to the end of a line of `hops` hops whose
/// last link comes up only at t = 20 s, by proactive ants alone (reactive
/// discovery floods to any distance and would hide them); -1: never.
double routeByProactiveAnts(int hops, bool enableDiffusion) {
    Config cfg;
    cfg.enableReactive = false;
    cfg.enableDiffusion = enableDiffusion;
    Testbench tb(hops + 1, cfg);
    for (int i = 0; i + 1 < hops; ++i) tb.linkUp(i, i + 1);
    tb.at(20.0, [&tb, hops] { tb.linkUp(hops - 1, hops); });
    cbr(tb, 0, hops, 0.25, 120.0);
    double first = -1.0;
    for (int i = 0; i < 480; ++i) {
        tb.at(0.1 + 0.25 * i, [&tb, &first, hops] {
            if (first < 0.0 && tb.node(0).nextHopForData(hops) != kInvalidAddress) first = tb.now();
        });
    }
    tb.runUntil(120.0);
    return first;
}

void testDiffusionExtendsReach() {
    // A proactive ant without pheromone to follow dies after
    // proactiveMaxBroadcasts broadcasts. The adverts put a gradient one hop
    // further out for it to follow, so there is a distance that only diffusion
    // reaches. Find it by trend, not by a number: some distance works with it
    // and not without, and at none is it slower.
    int gained = 0;
    for (int hops = 2; hops <= 8; ++hops) {
        const double with = routeByProactiveAnts(hops, true);
        const double without = routeByProactiveAnts(hops, false);
        CHECK(with >= 0.0 || without < 0.0);
        if (without >= 0.0) CHECK(with <= without);
        if (with >= 0.0) CHECK(with > 20.0);  // not before the destination joined
        if (with >= 0.0 && (without < 0.0 || with < without)) ++gained;
    }
    CHECK(gained > 0);
}

// --- evaporation is a safety net (ADR-0012) ------------------------------------

struct Churned {
    int delivered;
    std::uint64_t control;
    std::size_t entries;
};
Churned churn(bool enableEvaporation) {
    Config cfg;
    cfg.enableEvaporation = enableEvaporation;
    constexpr int kWidth = 6;
    constexpr int kNodes = 24;
    Testbench tb(kNodes, cfg);
    grid(tb, kWidth, kNodes / kWidth);
    cbr(tb, 0, kNodes - 1, 0.25, 120.0);
    // Every 4 s another horizontal link goes down, for 7 s.
    for (int k = 0; k < 25; ++k) {
        const int a = (k % 4) * kWidth + (k * 2) % 5;
        tb.at(6.0 + 4.0 * k, [&tb, a] { tb.linkDown(a, a + 1); });
        tb.at(13.0 + 4.0 * k, [&tb, a] { tb.linkUp(a, a + 1); });
    }
    tb.runUntil(121.0);
    Churned out{tb.dataDelivered, tb.controlSent(), 0};
    for (int i = 0; i < kNodes; ++i)
        out.entries = std::max(out.entries, tb.node(i).table().numEntries());
    return out;
}

void testNoEvaporationStaysSane() {
    const Churned on = churn(true);
    const Churned off = churn(false);
    // Link failures, not aging, take dead routes away, so without it the
    // network still delivers (within 10 %) for about the same traffic (half
    // as much again would be routes being chased).
    CHECK(on.delivered > 400);  // of 478 sent
    CHECK(off.delivered * 10 >= on.delivered * 9);
    CHECK(off.control * 2 <= on.control * 3);
    // The one destination of the session and up to 4 neighbours a node: the
    // table cannot grow past destinations x neighbours, regular and virtual.
    CHECK(off.entries <= 2 * 24 * 4);
}

}  // namespace

int main() {
    testRepairReplacesFlood();
    testNoteWaitsForRepair();
    testKnownAlternateNeedsNoFlood();
    testPartitionStaysBounded();
    testDiffusionExtendsReach();
    testNoEvaporationStaysSane();
    return RUN_TESTS();
}
