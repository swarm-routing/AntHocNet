// SPDX-License-Identifier: MIT OR GPL-2.0-only
// Copyright (C) 2026 Daniel Henrique Joppi

// Item 05a — hello-timeout neighbour detection (ADR-0008 detector A): the
// portable, simulator-agnostic liveness path and the only detector NS-3 has.
// A neighbour not heard from within helloInterval*allowedHelloLoss is expired
// on the maintenance tick and its pheromone removed.
//
// LinkFail notification and bounded repair (criteria 2-4) land with item 05b's
// wire pass; this file covers detection.
#include "anthocnet/core/ant_router_logic.h"
#include "anthocnet/core/config.h"
#include "test_support.h"

#include <random>

using namespace anthocnet::core;
using anthocnet::test::FakeClock;
using anthocnet::test::ScriptedRng;

int main() {
    Config cfg;  // helloInterval = 1.0, allowedHelloLoss = 2 -> maxIdle = 2.0

    // 1. A silent neighbour is expired after maxIdle, along with its pheromone.
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(/*addr*/ 0, cfg, clock, rng);
        router.learnNeighbor(5);
        CHECK_EQ(router.table().numNeighbors(), static_cast<std::size_t>(1));

        clock.advance(cfg.helloInterval * cfg.allowedHelloLoss + 0.1);
        router.onMaintenanceTick();
        CHECK_EQ(router.table().numNeighbors(), static_cast<std::size_t>(0));
        CHECK_NEAR(router.table().getPheromoneRegular(5, 5), 0.0, 1e-12);
    }

    // 2. A neighbour heard from within the window survives the tick.
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(/*addr*/ 0, cfg, clock, rng);
        router.learnNeighbor(5);

        clock.advance(cfg.helloInterval);  // < maxIdle
        router.onMaintenanceTick();
        CHECK_EQ(router.table().numNeighbors(), static_cast<std::size_t>(1));
    }

    // 3. Reception refreshes last-seen, deferring expiry.
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(/*addr*/ 0, cfg, clock, rng);
        router.learnNeighbor(5);

        clock.advance(1.5);
        router.learnNeighbor(5);  // refresh
        clock.advance(1.0);       // 1.0 since refresh < maxIdle
        router.onMaintenanceTick();
        CHECK_EQ(router.table().numNeighbors(), static_cast<std::size_t>(1));

        clock.advance(cfg.helloInterval * cfg.allowedHelloLoss + 0.1);
        router.onMaintenanceTick();
        CHECK_EQ(router.table().numNeighbors(), static_cast<std::size_t>(0));
    }

    // 3b. A backward ant with an unknown previous hop (relayed below the
    // protocol, #1420) lays its route over a live neighbour, but neither keeps
    // that neighbour alive nor brings it back once it expired.
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(/*addr*/ 0, cfg, clock, rng);
        router.learnNeighbor(5);
        auto relayed = [&](std::uint32_t seq, NodeAddress prevHop) {
            AntMessage back;
            back.type = AntType::Reactive;
            back.direction = AntDirection::Down;
            back.src = 9;
            back.dst = 0;
            back.seqNum = seq;
            back.visited.push(0);
            back.history.push(9, 0.01);
            back.history.push(5, 0.01);
            return router.onReceiveAnt(back, prevHop);
        };
        clock.advance(cfg.helloInterval);
        CHECK(relayed(1, kInvalidAddress).at(0).action == RouteAction::Deliver);
        CHECK(router.table().getPheromoneRegular(9, 5) > 0.0);

        clock.advance(cfg.helloInterval * cfg.allowedHelloLoss - 0.5);
        router.onMaintenanceTick();
        CHECK_EQ(router.table().numNeighbors(), static_cast<std::size_t>(0));
        CHECK(relayed(2, kInvalidAddress).at(0).action == RouteAction::Drop);
        CHECK_EQ(router.table().numNeighbors(), static_cast<std::size_t>(0));
        CHECK_NEAR(router.table().getPheromoneRegular(9, 5), 0.0, 1e-12);

        CHECK(relayed(3, 5).at(0).action == RouteAction::Deliver);  // heard from 5 itself
        CHECK_EQ(router.table().numNeighbors(), static_cast<std::size_t>(1));
    }

    // 4. Losing the only path to a dest emits a LinkFail notification (new best 0).
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(/*addr*/ 0, cfg, clock, rng);
        router.learnNeighbor(5);
        router.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 5, 0.8);

        clock.advance(cfg.helloInterval * cfg.allowedHelloLoss + 0.1);
        auto decs = router.onMaintenanceTick();
        bool found = false;
        for (const RouteDecision& d : decs) {
            if (d.action == RouteAction::Broadcast && d.message->type == AntType::LinkFail) {
                for (const HelloDest& a : d.message->helloDests) {
                    if (a.node == 9) {
                        found = true;
                        CHECK_NEAR(a.pheromone, 0.0, 1e-12);
                    }
                }
            }
        }
        CHECK(found);
    }

    // 5. A node receiving a LinkFail that costs it its only path propagates it;
    //    one with a surviving better path absorbs it.
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(/*addr*/ 0, cfg, clock, rng);
        router.table().setPheromoneRegular(9, 5, 0.8);  // only path to 9 via 5

        AntMessage note;
        note.type = AntType::LinkFail;
        note.direction = AntDirection::Up;
        note.src = 5;
        note.seqNum = 1;
        note.broadcastBudget = 2;
        note.helloDests = {{9, 0.0}};

        auto decs = router.onReceiveAnt(note, /*prevHop*/ 5);
        CHECK_EQ(decs.size(), static_cast<std::size_t>(1));
        CHECK(decs[0].action == RouteAction::Broadcast);
        CHECK(decs[0].message->type == AntType::LinkFail);
        CHECK_NEAR(router.table().getPheromoneRegular(9, 5), 0.0, 1e-12);
        // Issue #20: the re-broadcast is counted as a propagation, not an origin.
        CHECK_EQ(router.linkfailPropagations(), static_cast<std::uint64_t>(1));
        CHECK_EQ(router.linkfailBudgetDrops(), static_cast<std::uint64_t>(0));

        // Same situation but the inherited budget is exhausted: the propagation
        // is suppressed and counted as a budget drop.
        router.table().setPheromoneRegular(9, 5, 0.8);
        AntMessage spent = note;
        spent.seqNum = 2;
        spent.broadcastBudget = 0;
        auto decs2 = router.onReceiveAnt(spent, /*prevHop*/ 5);
        bool rebroadcast = false;
        for (const auto& d : decs2) {
            if (d.action == RouteAction::Broadcast) rebroadcast = true;
        }
        CHECK(!rebroadcast);
        CHECK_EQ(router.linkfailPropagations(), static_cast<std::uint64_t>(1));
        CHECK_EQ(router.linkfailBudgetDrops(), static_cast<std::uint64_t>(1));
    }
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(/*addr*/ 0, cfg, clock, rng);
        router.table().setPheromoneRegular(9, 5, 0.3);  // reporter's (worse) path
        router.table().setPheromoneRegular(9, 6, 0.9);  // a better surviving path

        AntMessage note;
        note.type = AntType::LinkFail;
        note.direction = AntDirection::Up;
        note.src = 5;
        note.seqNum = 1;
        note.broadcastBudget = 2;
        note.helloDests = {{9, 0.0}};

        auto decs = router.onReceiveAnt(note, /*prevHop*/ 5);
        CHECK(decs.empty());  // best path (via 6) intact -> absorbed
    }

    // 6. A repair ant with broadcastBudget = 2 is broadcast at most twice across
    //    nodes (no route anywhere), then dropped on the third.
    {
        AntMessage rep;
        rep.type = AntType::Repair;
        rep.direction = AntDirection::Up;
        rep.src = 3;
        rep.dst = 99;
        rep.seqNum = 1;
        rep.broadcastBudget = 2;
        rep.visited = anthocnet::test::path({{3, 0.0}});

        auto step = [&](const AntMessage& ant, NodeAddress addr, NodeAddress prevHop) {
            FakeClock clock;
            ScriptedRng rng({0.5});
            AntRouterLogic node(addr, cfg, clock, rng);
            return node.onReceiveAnt(ant, prevHop);
        };

        auto d1 = step(rep, 11, 3);
        CHECK_EQ(d1.size(), static_cast<std::size_t>(1));
        CHECK(d1[0].action == RouteAction::Broadcast);
        CHECK_EQ(d1[0].message->broadcastBudget, 1);

        auto d2 = step(*d1[0].message, 12, 11);
        CHECK(d2[0].action == RouteAction::Broadcast);
        CHECK_EQ(d2[0].message->broadcastBudget, 0);

        auto d3 = step(*d2[0].message, 13, 12);
        CHECK(d3[0].action == RouteAction::Drop);
    }

    // 7. reportTxFailure (detector D): once the consecutive-failure threshold is
    //    reached, losing the data next hop prunes it, emits a LinkFail
    //    notification, and broadcasts a counted bounded Repair ant toward the
    //    failed data destination (no alternate path survives).
    {
        Config cfg1 = cfg;
        cfg1.txFailureThreshold = 1;  // act on the first failure
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(/*addr*/ 0, cfg1, clock, rng);
        router.learnNeighbor(5);
        router.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 5, 0.8);

        auto decs = router.reportTxFailure(/*next*/ 5, /*dataDest*/ 9);

        bool linkFail = false, repair = false;
        for (const RouteDecision& d : decs) {
            if (d.action != RouteAction::Broadcast) continue;
            if (d.message->type == AntType::LinkFail) linkFail = true;
            if (d.message->type == AntType::Repair) {
                repair = true;
                CHECK_EQ(d.message->dst, static_cast<NodeAddress>(9));
                CHECK_EQ(d.message->broadcastBudget, cfg1.repairMaxBroadcasts - 1);
            }
        }
        CHECK(linkFail);
        CHECK(repair);
        CHECK_EQ(router.antsSent(AntType::Repair), static_cast<std::uint64_t>(1));
        CHECK_NEAR(router.table().getPheromoneRegular(9, 5), 0.0, 1e-12);
    }

    // 8. reportTxFailure for a failed *ant* (no dataDest) cleans up but sends no
    //    repair ant.
    {
        Config cfg1 = cfg;
        cfg1.txFailureThreshold = 1;
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(/*addr*/ 0, cfg1, clock, rng);
        router.learnNeighbor(5);

        auto decs = router.reportTxFailure(/*next*/ 5);
        for (const RouteDecision& d : decs) {
            CHECK(!d.message || d.message->type != AntType::Repair);
        }
        CHECK_EQ(router.antsSent(AntType::Repair), static_cast<std::uint64_t>(0));
        CHECK_EQ(router.table().numNeighbors(), static_cast<std::size_t>(0));
    }

    // 9. Debounce (issue #19): failures below the threshold do NOT evict, and a
    //    reception in between resets the streak so transient drops are absorbed.
    {
        Config cfg3 = cfg;
        cfg3.txFailureThreshold = 3;
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(/*addr*/ 0, cfg3, clock, rng);
        router.learnNeighbor(5);

        CHECK(router.reportTxFailure(5, 9).empty());  // 1
        CHECK(router.reportTxFailure(5, 9).empty());  // 2 (still < 3)
        CHECK_EQ(router.table().numNeighbors(), static_cast<std::size_t>(1));

        router.learnNeighbor(5);                      // reception resets the streak
        CHECK(router.reportTxFailure(5, 9).empty());  // 1 again
        CHECK(router.reportTxFailure(5, 9).empty());  // 2
        CHECK_EQ(router.table().numNeighbors(), static_cast<std::size_t>(1));

        router.reportTxFailure(5, 9);  // 3 -> evict
        CHECK_EQ(router.table().numNeighbors(), static_cast<std::size_t>(0));
    }

    // 10. Repair guard ([1] §3.5 "no other path available"): if a route to the
    //     destination survives via another neighbour, no repair ant is sent.
    {
        Config cfg1 = cfg;
        cfg1.txFailureThreshold = 1;
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(/*addr*/ 0, cfg1, clock, rng);
        router.learnNeighbor(5);
        router.learnNeighbor(6);
        router.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 5, 0.8);
        router.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 6, 0.5);  // alternate

        router.reportTxFailure(/*next*/ 5, /*dataDest*/ 9);  // lose 5, but 6 remains
        CHECK_EQ(router.antsSent(AntType::Repair), static_cast<std::uint64_t>(0));
        CHECK(router.table().getPheromoneRegular(9, 6) > 0.0);  // alternate intact
    }

    // 11. Repair wait/discard ([1] §3.5, D6): a repair that gets no backward
    //     ant within repairWaitFactor × the lost path's delay estimate makes
    //     the maintenance tick emit DiscardPending for the destination plus a
    //     LinkFail notification.
    {
        Config cfg1 = cfg;
        cfg1.txFailureThreshold = 1;
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(/*addr*/ 0, cfg1, clock, rng);
        router.learnNeighbor(5);
        router.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 5, 0.8);

        router.reportTxFailure(/*next*/ 5, /*dataDest*/ 9);  // launches the repair
        CHECK_EQ(router.antsSent(AntType::Repair), static_cast<std::uint64_t>(1));
        CHECK_EQ(router.repairDiscards(), static_cast<std::uint64_t>(0));

        // Before the deadline (5 × 1/0.8 = 6.25 s) nothing fires.
        clock.advance(1.0);
        for (const RouteDecision& d : router.onMaintenanceTick()) {
            CHECK(d.action != RouteAction::DiscardPending);
        }
        CHECK_EQ(router.repairDiscards(), static_cast<std::uint64_t>(0));

        // Past the deadline, still no route: discard + notify.
        clock.advance(cfg1.repairWaitFactor / 0.8);
        bool discard = false, notified = false;
        for (const RouteDecision& d : router.onMaintenanceTick()) {
            if (d.action == RouteAction::DiscardPending) {
                discard = true;
                CHECK_EQ(d.nextHop, static_cast<NodeAddress>(9));
            }
            if (d.action == RouteAction::Broadcast && d.message->type == AntType::LinkFail) {
                for (const HelloDest& a : d.message->helloDests) {
                    if (a.node == 9) {
                        notified = true;
                        CHECK_NEAR(a.pheromone, 0.0, 1e-12);
                    }
                }
            }
        }
        CHECK(discard);
        CHECK(notified);
        // #215: the discard is counted in the core, so the drop cause "repair
        // discard" is available to both adapters without either of them
        // re-deriving it from the decision stream.
        CHECK_EQ(router.repairDiscards(), static_cast<std::uint64_t>(1));

        // The deadline is one-shot: a later tick does not re-fire it.
        clock.advance(1.0);
        for (const RouteDecision& d : router.onMaintenanceTick()) {
            CHECK(d.action != RouteAction::DiscardPending);
        }
        CHECK_EQ(router.repairDiscards(), static_cast<std::uint64_t>(1));  // #215: not re-counted
    }

    // 12. A backward ant from the destination within the window cancels the
    //     pending discard (the repair succeeded).
    {
        Config cfg1 = cfg;
        cfg1.txFailureThreshold = 1;
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(/*addr*/ 0, cfg1, clock, rng);
        router.learnNeighbor(5);
        router.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 5, 0.8);
        router.reportTxFailure(/*next*/ 5, /*dataDest*/ 9);

        AntMessage back;  // backward repair ant retracing 9 -> 0
        back.type = AntType::Repair;
        back.direction = AntDirection::Down;
        back.src = 9;
        back.dst = 0;
        back.seqNum = 7;
        back.visited = anthocnet::test::path({{0, 0.0}});
        back.history = anthocnet::test::path({{9, 0.05}});
        auto decs = router.onReceiveAnt(back, /*prevHop*/ 9);
        CHECK_EQ(decs.size(), static_cast<std::size_t>(1));
        CHECK(decs[0].action == RouteAction::Deliver);  // route to 9 restored

        clock.advance(cfg1.repairWaitFactor / 0.8 + 1.0);  // well past the deadline
        for (const RouteDecision& d : router.onMaintenanceTick()) {
            CHECK(d.action != RouteAction::DiscardPending);
        }
        // #215: a repair that succeeded is not a drop cause.
        CHECK_EQ(router.repairDiscards(), static_cast<std::uint64_t>(0));
    }

    // 12b. One with an unknown previous hop and no path at all (malformed,
    // #1420) proves nothing: the repair stays pending and runs out.
    {
        Config cfg1 = cfg;
        cfg1.txFailureThreshold = 1;
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(/*addr*/ 0, cfg1, clock, rng);
        router.learnNeighbor(5);
        router.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 5, 0.8);
        router.reportTxFailure(/*next*/ 5, /*dataDest*/ 9);

        AntMessage back;
        back.type = AntType::Repair;
        back.direction = AntDirection::Down;
        back.src = 9;
        back.dst = 0;
        back.seqNum = 7;
        CHECK(router.onReceiveAnt(back, kInvalidAddress).at(0).action == RouteAction::Drop);

        clock.advance(cfg1.repairWaitFactor / 0.8 + 1.0);
        router.onMaintenanceTick();
        CHECK_EQ(router.repairDiscards(), static_cast<std::uint64_t>(1));
    }

    // 13. A route restored by other means (reactive ant, diffusion) also
    //     defuses the deadline: it lapses without a discard or notification.
    {
        Config cfg1 = cfg;
        cfg1.txFailureThreshold = 1;
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(/*addr*/ 0, cfg1, clock, rng);
        router.learnNeighbor(5);
        router.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 5, 0.8);
        router.reportTxFailure(/*next*/ 5, /*dataDest*/ 9);

        router.table().setPheromoneRegular(9, 6, 0.5);  // route reappeared via 6
        clock.advance(cfg1.repairWaitFactor / 0.8 + 1.0);
        CHECK(router.onMaintenanceTick().empty());
    }

    // 14. Issue #20: per-destination origin cooldown — a flapping link does not
    //     re-originate a LinkFail for the same destination within
    //     linkfailNotifyInterval; it resumes once the window elapses.
    {
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(/*addr*/ 0, cfg, clock, rng);  // interval = 1.0 default
        auto hasLinkFail = [](const std::vector<RouteDecision>& decs) {
            for (const RouteDecision& d : decs) {
                if (d.action == RouteAction::Broadcast && d.message->type == AntType::LinkFail)
                    return true;
            }
            return false;
        };

        router.table().setPheromoneRegular(9, 5, 0.8);
        CHECK(hasLinkFail(router.reportNeighborLoss(5)));  // first loss notifies

        router.table().setPheromoneRegular(9, 5, 0.8);  // flap: route re-forms
        clock.advance(0.4);                             // inside the window
        CHECK(!hasLinkFail(router.reportNeighborLoss(5)));
        CHECK_EQ(router.linkfailOriginsSuppressed(), static_cast<std::uint64_t>(1));

        router.table().setPheromoneRegular(9, 5, 0.8);    // flap again
        clock.advance(cfg.linkfailNotifyInterval + 0.1);  // window elapsed
        CHECK(hasLinkFail(router.reportNeighborLoss(5)));

        // interval = 0 disables the cooldown entirely.
        Config cfg0 = cfg;
        cfg0.linkfailNotifyInterval = 0.0;
        FakeClock clock0;
        ScriptedRng rng0({0.5});
        AntRouterLogic router0(/*addr*/ 0, cfg0, clock0, rng0);
        router0.table().setPheromoneRegular(9, 5, 0.8);
        CHECK(hasLinkFail(router0.reportNeighborLoss(5)));
        router0.table().setPheromoneRegular(9, 5, 0.8);
        CHECK(hasLinkFail(router0.reportNeighborLoss(5)));  // immediate repeat allowed
        CHECK_EQ(router0.linkfailOriginsSuppressed(), static_cast<std::uint64_t>(0));
    }

    // 15. #96 multipath churn bound: with multipath on, losing the best hop
    //     while a usable alternate next-hop survives originates NO LinkFail
    //     (the alternate carries the data); losing the last path still does.
    //     A received LinkFail is likewise absorbed, not re-flooded, when an
    //     alternate survives. Gate off keeps the pre-#96 notifications.
    {
        Config mp = cfg;
        mp.enableMultipath = true;
        auto hasLinkFail = [](const std::vector<RouteDecision>& decs) {
            for (const RouteDecision& d : decs) {
                if (d.action == RouteAction::Broadcast && d.message->type == AntType::LinkFail)
                    return true;
            }
            return false;
        };

        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(/*addr*/ 0, mp, clock, rng);
        router.table().setPheromoneRegular(9, 5, 0.8);      // best path via 5
        router.table().setPheromoneRegular(9, 6, 0.5);      // usable alternate via 6
        CHECK(!hasLinkFail(router.reportNeighborLoss(5)));  // alternate -> suppressed
        CHECK_EQ(router.linkfailOriginsSuppressed(), static_cast<std::uint64_t>(1));

        clock.advance(mp.linkfailNotifyInterval + 0.1);    // outside the #20 cooldown
        CHECK(hasLinkFail(router.reportNeighborLoss(6)));  // last path -> notify

        // Gate off, same topology: losing the best hop notifies (pre-#96).
        Config sp = cfg;
        sp.enableMultipath = false;
        FakeClock clockOff;
        ScriptedRng rngOff({0.5});
        AntRouterLogic routerOff(/*addr*/ 0, sp, clockOff, rngOff);
        routerOff.table().setPheromoneRegular(9, 5, 0.8);
        routerOff.table().setPheromoneRegular(9, 6, 0.5);
        CHECK(hasLinkFail(routerOff.reportNeighborLoss(5)));

        // Propagation side: a LinkFail that degrades our best but leaves a
        // usable alternate is applied yet absorbed with multipath on.
        FakeClock clockP;
        ScriptedRng rngP({0.5});
        AntRouterLogic routerP(/*addr*/ 0, mp, clockP, rngP);
        routerP.table().setPheromoneRegular(9, 5, 0.8);  // best via reporter 5
        routerP.table().setPheromoneRegular(9, 6, 0.5);  // alternate via 6

        AntMessage note;
        note.type = AntType::LinkFail;
        note.direction = AntDirection::Up;
        note.src = 5;
        note.seqNum = 1;
        note.broadcastBudget = 2;
        note.helloDests = {{9, 0.0}};
        auto decs = routerP.onReceiveAnt(note, /*prevHop*/ 5);
        CHECK(!hasLinkFail(decs));  // absorbed: 6 still carries the data
        CHECK_NEAR(routerP.table().getPheromoneRegular(9, 5), 0.0, 1e-12);  // applied

        // Losing the alternate too (a second note, now the last path) re-floods.
        AntMessage note2 = note;
        note2.src = 6;
        note2.seqNum = 2;
        auto decs2 = routerP.onReceiveAnt(note2, /*prevHop*/ 6);
        CHECK(hasLinkFail(decs2));
    }

    // 16. #1465 Config::deferRepairNote: the note for a destination under local
    //     repair waits for the repair's outcome ([1] §3.4); every other lost
    //     destination is advertised at once. Off, the note goes out with the
    //     repair ant.
    {
        auto noted = [](const std::vector<RouteDecision>& decs, NodeAddress dest) {
            for (const RouteDecision& d : decs) {
                if (d.action != RouteAction::Broadcast || d.message->type != AntType::LinkFail)
                    continue;
                for (const HelloDest& a : d.message->helloDests) {
                    if (a.node == dest) return true;
                }
            }
            return false;
        };
        for (const bool defer : {false, true}) {
            Config cfgD = cfg;
            cfgD.txFailureThreshold = 1;
            cfgD.deferRepairNote = defer;
            FakeClock clock;
            ScriptedRng rng({0.5});
            AntRouterLogic router(/*addr*/ 0, cfgD, clock, rng);
            router.learnNeighbor(5);
            router.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 5, 0.8);
            router.table().setPheromoneRegular(/*dest*/ 8, /*neighbor*/ 5, 0.8);

            const auto broke = router.reportTxFailure(/*next*/ 5, /*dataDest*/ 9);
            CHECK_EQ(router.antsSent(AntType::Repair), static_cast<std::uint64_t>(1));
            CHECK_EQ(noted(broke, 9), !defer);
            CHECK(noted(broke, 8));

            // A second break inside reactiveRetryInterval starts no repair, so
            // nothing is left to wait for.
            router.learnNeighbor(6);
            router.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 6, 0.8);
            clock.advance(0.1);
            const auto again = router.reportTxFailure(/*next*/ 6, /*dataDest*/ 9);
            CHECK_EQ(router.antsSent(AntType::Repair), static_cast<std::uint64_t>(1));
            CHECK_EQ(noted(again, 9), defer);  // off: held back by the #20 cooldown
        }

        // A failed repair sends the note it held back, once: the break did not
        // start the #20 cooldown.
        Config cfgF = cfg;
        cfgF.txFailureThreshold = 1;
        cfgF.deferRepairNote = true;
        FakeClock clock;
        ScriptedRng rng({0.5});
        AntRouterLogic router(/*addr*/ 0, cfgF, clock, rng);
        router.learnNeighbor(5);
        router.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 5, 4.0);
        CHECK(!noted(router.reportTxFailure(/*next*/ 5, /*dataDest*/ 9), 9));
        clock.advance(cfgF.repairWaitFactor / 4.0 + 0.01);  // well inside the cooldown
        CHECK(noted(router.onMaintenanceTick(), 9));
        CHECK(!noted(router.onMaintenanceTick(), 9));

        // A repair that worked sends none.
        router.learnNeighbor(5);
        router.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 5, 4.0);
        clock.advance(cfgF.reactiveRetryInterval);
        CHECK(!noted(router.reportTxFailure(/*next*/ 5, /*dataDest*/ 9), 9));
        router.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 6, 4.0);
        clock.advance(cfgF.repairWaitFactor / 4.0 + 0.01);
        CHECK(!noted(router.onMaintenanceTick(), 9));

        // A backward ant whose deposit leaves the route below the usable
        // threshold has repaired nothing: the note stays due. (With the
        // default threshold no path is slow enough for that.)
        {
            Config cfgW = cfgF;
            cfgW.minPheromone = 1.0;
            FakeClock clockW;
            AntRouterLogic weak(/*addr*/ 0, cfgW, clockW, rng);
            weak.learnNeighbor(5);
            weak.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 5, 4.0);
            CHECK(!noted(weak.reportTxFailure(/*next*/ 5, /*dataDest*/ 9), 9));
            clockW.advance(0.5);
            AntMessage back;
            back.type = AntType::Repair;
            back.direction = AntDirection::Down;
            back.src = 9;
            back.dst = 0;
            back.seqNum = 1;
            back.visited.push(0, 10.0);
            back.history.push(6, 10.0);
            weak.onReceiveAnt(back, /*prevHop*/ 6);
            CHECK(weak.table().bestRegular(9) > 0.0);
            CHECK(weak.table().bestRegular(9) <= cfgW.minPheromone);
            // The ant ended the wait, so nothing is discarded, as with the
            // switch off; only the note is left.
            const auto due = weak.onMaintenanceTick();
            CHECK(noted(due, 9));
            for (const RouteDecision& d : due) CHECK(d.action != RouteAction::DiscardPending);

            // A later outage inside reactiveRetryInterval starts no repair. Its
            // packets are not discarded at the first repair's deadline.
            FakeClock clockL;
            AntRouterLogic later(/*addr*/ 0, cfgW, clockL, rng);
            later.learnNeighbor(5);
            later.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 5, 4.0);
            later.reportTxFailure(/*next*/ 5, /*dataDest*/ 9);
            clockL.advance(0.1);
            later.onReceiveAnt(back, /*prevHop*/ 6);
            later.learnNeighbor(7);
            later.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 7, 4.0);
            clockL.advance(0.1);
            CHECK(noted(later.reportTxFailure(/*next*/ 7, /*dataDest*/ 9), 9));
            CHECK_EQ(later.antsSent(AntType::Repair), static_cast<std::uint64_t>(1));
            clockL.advance(cfgW.repairWaitFactor / 4.0);
            for (const RouteDecision& d : later.onMaintenanceTick()) {
                CHECK(d.action != RouteAction::DiscardPending);
                CHECK(d.action != RouteAction::Broadcast ||
                      d.message->type != AntType::LinkFail);  // said at the break
            }
        }

        // The #20 cooldown delays the note of a second failed repair; it does
        // not swallow it, and two notes stay linkfailNotifyInterval apart.
        {
            FakeClock clockC;
            AntRouterLogic late(/*addr*/ 0, cfgF, clockC, rng);
            late.learnNeighbor(5);
            late.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 5, 2.0);
            late.reportTxFailure(/*next*/ 5, /*dataDest*/ 9);
            clockC.advance(cfgF.repairWaitFactor / 2.0 + 0.01);
            CHECK(noted(late.onMaintenanceTick(), 9));
            const double sentAt = clockC.now();

            late.learnNeighbor(6);
            late.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 6, 4.0);
            clockC.advance(cfgF.reactiveRetryInterval);
            CHECK(!noted(late.reportTxFailure(/*next*/ 6, /*dataDest*/ 9), 9));
            clockC.advance(cfgF.repairWaitFactor / 4.0 + 0.01);
            CHECK(!noted(late.onMaintenanceTick(), 9));  // failed, but too soon
            clockC.advance(sentAt + cfgF.linkfailNotifyInterval - 0.01 - clockC.now());
            CHECK(!noted(late.onMaintenanceTick(), 9));
            clockC.advance(0.02);
            CHECK(noted(late.onMaintenanceTick(), 9));
            clockC.advance(cfgF.linkfailNotifyInterval + 0.01);
            CHECK(!noted(late.onMaintenanceTick(), 9));  // once
        }

        // A backward ant that restores a usable route cancels the held-back note
        // at once: a later loss of that route is told by its own note only.
        {
            FakeClock clockB;
            AntRouterLogic back(/*addr*/ 0, cfgF, clockB, rng);
            back.learnNeighbor(5);
            back.table().setPheromoneRegular(/*dest*/ 9, /*neighbor*/ 5, 4.0);
            CHECK(!noted(back.reportTxFailure(/*next*/ 5, /*dataDest*/ 9), 9));
            AntMessage ant;
            ant.type = AntType::Repair;
            ant.direction = AntDirection::Down;
            ant.src = 9;
            ant.dst = 0;
            ant.seqNum = 1;
            ant.visited.push(0, 1.0);
            ant.history.push(6, 1.0);
            back.onReceiveAnt(ant, /*prevHop*/ 6);
            CHECK(back.table().bestRegular(9) > cfgF.minPheromone);
            AntMessage loss;
            loss.type = AntType::LinkFail;
            loss.direction = AntDirection::Up;
            loss.src = 6;
            loss.seqNum = 1;
            loss.broadcastBudget = 2;
            loss.helloDests = {{9, 0.0}};
            CHECK(noted(back.onReceiveAnt(loss, /*prevHop*/ 6), 9));
            CHECK(!noted(back.onMaintenanceTick(), 9));
        }

        // Over random histories of breaks, returning routes, weak backward ants
        // and ticks, two notes for one destination are never closer than
        // linkfailNotifyInterval, with the switch on or off.
        for (const bool defer : {false, true}) {
            Config cfgR = cfgF;
            cfgR.minPheromone = 1.0;
            cfgR.deferRepairNote = defer;
            std::mt19937 gen(1465);
            auto draw = [&gen](unsigned n) { return static_cast<unsigned>(gen() % n); };
            int notes = 0;
            for (int history = 0; history < 200; ++history) {
                FakeClock clockR;
                AntRouterLogic any(/*addr*/ 0, cfgR, clockR, rng);
                double last[2] = {-1e9, -1e9};
                for (int step = 0; step < 200; ++step) {
                    const unsigned dest = 8 + draw(2);
                    const unsigned via = 5 + draw(2);
                    const unsigned event = draw(6);
                    clockR.advance(0.1 * draw(8));
                    std::vector<RouteDecision> decs;
                    if (event == 0) {
                        any.learnNeighbor(via);
                        any.table().setPheromoneRegular(dest, via, 2.0 + draw(4));
                    } else if (event == 1) {
                        decs = any.reportTxFailure(via, dest);
                    } else if (event == 2) {
                        AntMessage back;
                        back.type = AntType::Repair;
                        back.direction = AntDirection::Down;
                        back.src = dest;
                        back.dst = 0;
                        back.seqNum = static_cast<std::uint32_t>(step + 1);
                        back.visited.push(0, 10.0);
                        back.history.push(via, 10.0);
                        decs = any.onReceiveAnt(back, via);
                    } else {
                        decs = any.onMaintenanceTick();
                    }
                    for (const unsigned d : {8U, 9U}) {
                        if (!noted(decs, d)) continue;
                        CHECK(clockR.now() - last[d - 8] >= cfgR.linkfailNotifyInterval);
                        last[d - 8] = clockR.now();
                        ++notes;
                    }
                }
            }
            CHECK(notes > 200);
        }
    }

    return RUN_TESTS();
}
