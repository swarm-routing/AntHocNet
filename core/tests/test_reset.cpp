// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: MIT OR GPL-2.0-only

// #974 — AntRouterLogic::reset(), what a node that was switched off forgets.
//
// A router that lived a while and was reset must decide exactly as one that was
// never used: the same random life is given to both, and every decision, ant and
// table size compared. Only the sequence counter goes on.
#include "anthocnet/core/ant_message_codec.h"
#include "anthocnet/core/ant_router_logic.h"
#include "anthocnet/core/config.h"
#include "test_support.h"

#include <cstdint>
#include <functional>
#include <random>
#include <string>
#include <utility>
#include <vector>

using namespace anthocnet::core;
using anthocnet::test::FakeClock;

namespace {

constexpr NodeAddress kSelf = 1;
constexpr NodeAddress kNodes = 7;  // others are 2..kNodes

class LcgRng : public IRng {
public:
    explicit LcgRng(unsigned seed) : gen_(seed) {}
    double uniform() override { return static_cast<double>(gen_()) / 2147483648.0; }
    int uniformInt(int n) override { return n <= 0 ? 0 : static_cast<int>(gen_() % n); }

private:
    std::minstd_rand gen_;
};

class Standing : public IKinematics {
public:
    bool self(Kinematics& out) const override {
        out = Kinematics{0, 0, 0, 1, 0, 0};
        return true;
    }
};

// Asks for `then` at the first event, or at the first lost neighbour.
class Watcher : public IRouterObserver {
public:
    std::function<void()> then;
    bool onlyLoss = false;
    void onAntSent(AntType, AntDirection, bool) override { fire(); }
    void onAntReceived(AntType, AntDirection) override { fire(); }
    void onRouteChanged(NodeAddress, NodeAddress, bool available) override {
        if (onlyLoss && !available) fire(true);
        fire();
    }
    void onDataDecision(NodeAddress, RouteAction) override { fire(); }
    void onStateSize(std::uint32_t, std::uint32_t) override { fire(); }

private:
    void fire(bool loss = false) {
        if (then && onlyLoss == loss) std::exchange(then, nullptr)();
    }
};

std::string bytes(const AntMessage& m) {
    const std::vector<std::uint8_t> b = codec::serialize(m);
    return std::string(b.begin(), b.end());
}

std::string text(const std::vector<RouteDecision>& ds) {
    std::string s;
    for (const RouteDecision& d : ds) {
        s += std::to_string(static_cast<int>(d.action)) + ":" + std::to_string(d.nextHop) + ";";
        if (d.message) s += bytes(*d.message);
    }
    return s;
}

// One step of a node's life, the same for every router given equal `dice`.
std::string step(AntRouterLogic& r, FakeClock& clock, std::minstd_rand& dice) {
    clock.advance(0.02 * static_cast<double>(dice() % 8));
    const auto node = [&dice] { return static_cast<NodeAddress>(2 + dice() % (kNodes - 1)); };
    const NodeAddress a = node(), b = node(), prev = node();
    std::vector<RouteDecision> out;
    switch (dice() % 12) {
        case 10:  // as the adapter does for a point-to-point peer (#204)
            dice() % 3 ? r.learnNeighbor(prev) : r.loseNeighbor(prev);
            return text(r.reportNeighborLoss(a));
        case 0:
            return text(r.onMaintenanceTick());
        case 1:
            return bytes(r.createHelloAnt());
        case 2: {
            r.noteDataSession(a);
            std::string s;
            for (const AntMessage& m : r.createProactiveAnts()) s += bytes(m);
            return s;
        }
        case 3:
            r.onDataPacket(a, kInvalidAddress, out);
            return text(out);
        case 4:
            r.onPendingData(a, out);
            return text(out);
        case 5:
            return text(r.reportTxFailure(prev, a));
        case 6:
        case 7: {
            AntMessage m;
            m.type = AntType::Hello;
            m.src = prev;
            m.seqNum = static_cast<std::uint32_t>(dice() % 40);
            m.timeStart = clock.now();
            m.helloDests = {{a, 5.0 + static_cast<double>(dice() % 50)}, {b, 3.0}};
            m.hasKinematics = true;
            m.kinematics = Kinematics{static_cast<double>(dice() % 280), 0, 0, 9, 0, 0};
            return text(r.onReceiveAnt(m, prev));
        }
        case 8: {
            AntMessage m;
            m.type = AntType::LinkFail;
            m.src = prev;
            m.seqNum = static_cast<std::uint32_t>(dice() % 40);
            m.broadcastBudget = 2;
            m.helloDests = {{a, 0.0}};
            return text(r.onReceiveAnt(m, prev));
        }
        case 9: {  // a forward ant, for this node or for another
            AntMessage m;
            m.type = dice() % 2 ? AntType::Reactive : AntType::Repair;
            m.src = a;
            m.dst = dice() % 2 ? kSelf : b;
            m.seqNum = static_cast<std::uint32_t>(dice() % 4);
            m.broadcastBudget = 3;
            m.lifeAnt = 5.0;
            m.timeStart = clock.now() - 0.01;
            m.visited.push(a, 0.0);
            if (prev != a) m.visited.push(prev, 0.005);
            return text(r.onReceiveAnt(m, prev));
        }
        default: {  // a backward ant that brings a route to `a` through `prev`
            AntMessage m;
            m.type = AntType::Reactive;
            m.direction = AntDirection::Down;
            m.src = a;
            m.dst = kSelf;
            m.seqNum = static_cast<std::uint32_t>(dice() % 40);
            m.history.push(a, 0.002 * static_cast<double>(1 + dice() % 9));
            for (NodeAddress far = 20; far < 20 + static_cast<int>(dice() % 4); ++far) {
                m.history.push(far, 0.002);
            }
            if (prev != a) m.history.push(prev, 0.002);
            return text(r.onReceiveAnt(m, prev));
        }
    }
}

// Every mechanism that keeps state is on.
Config everything(bool multipath) {
    Config c;
    c.enableMultipath = multipath;
    c.enableRetryBudget = true;
    c.enableAdaptiveEvaporation = true;
    c.enableDirectedReactive = true;
    c.shareKinematics = true;
    c.enableLinkLifetime = true;
    c.enableQuietMode = true;
    c.deferRepairNote = true;
    c.hopCountAlpha = 0.5;
    return c;
}

/// A second life of `old`, from now on, against the first of a new router; how
/// many of its steps had something to compare.
int sameAsNew(AntRouterLogic& old, LcgRng& rngOld, FakeClock& clock, const IKinematics& here,
              unsigned seed) {
    LcgRng rngNew(0);
    AntRouterLogic fresh(kSelf, old.config(), clock, rngNew);
    fresh.setKinematics(&here);
    fresh.reset();  // decay counts from now, not from time 0
    // The old counter goes on; bring the new router's to the same number.
    const std::uint32_t seq = old.createHelloAnt().seqNum;
    CHECK(seq > 0);
    while (fresh.createHelloAnt().seqNum < seq) {
    }

    const Time now = clock.now();
    rngOld = LcgRng(seed + 7);
    rngNew = LcgRng(seed + 7);
    std::minstd_rand diceOld(seed + 1000), diceNew(seed + 1000);
    std::vector<std::string> a, b;
    for (int i = 0; i < 100; ++i) a.push_back(step(old, clock, diceOld));
    clock.set(now);
    for (int i = 0; i < 100; ++i) b.push_back(step(fresh, clock, diceNew));
    CHECK(a == b);
    CHECK_EQ(old.table().numEntries(), fresh.table().numEntries());
    int said = 0;
    for (const std::string& s : a) said += !s.empty();
    return said;
}

// After a reset the router is as new.
void resetIsAsNew(const IKinematics& here) {
    int compared = 0;
    for (unsigned seed = 1; seed <= 300; ++seed) {
        const Config cfg = everything(seed % 2 == 0);
        FakeClock clock;
        LcgRng rngOld(seed);
        AntRouterLogic old(kSelf, cfg, clock, rngOld);
        old.setKinematics(&here);
        std::minstd_rand past(seed);
        for (int i = 0; i < 150; ++i) step(old, clock, past);
        const std::uint32_t seq = old.createHelloAnt().seqNum;
        const std::uint64_t sent = old.controlPacketsSent();
        old.reset();
        CHECK_EQ(old.table().numEntries(), 0u);
        CHECK(old.table().neighbors().empty());
        CHECK(old.activeDestinations().empty());
        CHECK_EQ(old.controlPacketsSent(), sent);        // the counters describe the run
        CHECK_EQ(old.createHelloAnt().seqNum, seq + 1);  // the neighbours know the old ones

        compared += sameAsNew(old, rngOld, clock, here, seed);
    }
    CHECK(compared > 10000);  // the comparison had something to compare
}

// From an observer, in the middle of any call: the call finishes on the old
// tables, and the router is as new when it returns.
void resetFromObserver(const IKinematics& here) {
    int asked = 0;
    for (unsigned seed = 1; seed <= 300; ++seed) {
        FakeClock clock;
        LcgRng rng(seed);
        AntRouterLogic r(kSelf, everything(false), clock, rng);
        r.setKinematics(&here);
        Watcher watcher;
        r.setObserver(&watcher);
        std::minstd_rand dice(seed);
        for (int i = 0; i < 100; ++i) step(r, clock, dice);
        bool reset = false;
        watcher.onlyLoss = seed % 2 == 0;
        watcher.then = [&] {
            r.reset();
            reset = true;
        };
        for (int i = 0; i < 200 && !reset; ++i) step(r, clock, dice);
        if (!reset) continue;
        ++asked;
        CHECK_EQ(r.table().numEntries(), 0u);
        r.setObserver(nullptr);
        sameAsNew(r, rng, clock, here, seed);
    }
    CHECK(asked > 200);
}

// What the lives above rarely meet, on one route: 9 through 2.
struct Route {
    FakeClock clock;
    LcgRng rng{1};
    AntRouterLogic r{kSelf, Config{}, clock, rng};
    Route() { clock.set(5.0); }
    void learn() {
        AntMessage back;
        back.type = AntType::Reactive;
        back.direction = AntDirection::Down;
        back.src = 9;
        back.dst = kSelf;
        back.seqNum = static_cast<std::uint32_t>(clock.now() * 1000);
        back.history.push(9, 0.002);
        back.history.push(2, 0.002);
        r.onReceiveAnt(back, 2);
    }
    int breakLink() {  // the repair ants sent
        int n = 0;
        for (int i = 0; i < Config{}.txFailureThreshold; ++i) {
            n += ants(r.reportTxFailure(2, 9), AntType::Repair);
        }
        return n;
    }
    static int ants(const std::vector<RouteDecision>& ds, AntType type) {
        int n = 0;
        for (const RouteDecision& d : ds) n += d.message && d.message->type == type;
        return n;
    }
};

// A repair ant waits a retry interval after the last one for the same
// destination, but not after one of the old life; and the old life's repair has
// no packets left to discard.
void repairsStartAnew() {
    for (bool reset : {false, true}) {
        Route x;
        x.learn();
        CHECK_EQ(x.breakLink(), 1);
        if (reset) x.r.reset();
        x.clock.advance(0.9);
        std::size_t discards = 0;
        for (const RouteDecision& d : x.r.onMaintenanceTick()) {
            discards += d.action == RouteAction::DiscardPending;
        }
        CHECK_EQ(discards, reset ? 0u : 1u);
        x.learn();
        CHECK_EQ(x.breakLink(), reset ? 1 : 0);
    }
}

// Reset by the observer of a neighbour that fell silent: the tick notes its
// link-failure message as sent, which must not silence the new life's.
void resetInsideTick() {
    for (bool reset : {false, true}) {
        Route x;
        Watcher watcher;
        x.r.setObserver(&watcher);
        x.learn();
        x.clock.advance(3.0);
        watcher.onlyLoss = true;
        if (reset) watcher.then = [&x] { x.r.reset(); };
        CHECK_EQ(Route::ants(x.r.onMaintenanceTick(), AntType::LinkFail), 1);
        x.learn();
        CHECK_EQ(Route::ants(x.r.reportNeighborLoss(2), AntType::LinkFail), reset ? 1 : 0);
    }
}

// Reset by the observer of a data packet without a route: the discovery it
// starts must not hold back the new life's.
void resetInsideDataDecision() {
    for (bool reset : {false, true}) {
        Route x;
        Watcher watcher;
        x.r.setObserver(&watcher);
        if (reset) watcher.then = [&x] { x.r.reset(); };
        std::vector<RouteDecision> out;
        x.r.onDataPacket(9, kInvalidAddress, out);
        CHECK_EQ(Route::ants(out, AntType::Reactive), 1);
        x.r.onDataPacket(9, kInvalidAddress, out);
        CHECK_EQ(Route::ants(out, AntType::Reactive), reset ? 1 : 0);
    }
}

}  // namespace

int main() {
    const Standing here;
    resetIsAsNew(here);
    resetFromObserver(here);
    repairsStartAnew();
    resetInsideTick();
    resetInsideDataDecision();
    return RUN_TESTS();
}
