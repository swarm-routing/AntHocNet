# ADR-0030: The security profile: a trust weight at next-hop selection, two tags per ant, a per-transmitter replay window

- **Status:** Accepted by the maintainer on 2026-12-26
  ([the decision](https://github.com/swarm-routing/AntHocNet/issues/1078#issuecomment-8081136855)),
  with two tags per ant and no swarm-core envelope. Phase 0 of
  [#302](https://github.com/swarm-routing/AntHocNet/issues/302)
  ([#1078](https://github.com/swarm-routing/AntHocNet/issues/1078)), targeted
  at **v3.0.0**; no code yet.
- **Date:** 2026-12-25
- **Builds on:**
  - [ADR-0020](0020-security-is-a-default-off-profile.md): one implementation, default off, byte-identical when off;
  - [ADR-0006](0006-on-wire-protocol-version.md): one version byte, no negotiation;
  - [ADR-0009](0009-backward-ants-carry-path-not-state.md): the wire carries the path, nodes compute pheromone;
  - [ADR-0019](0019-network-families-change-the-evaluation-not-the-protocol.md): no per-family protocol defaults;
  - the org's [ADR-0008](https://github.com/swarm-routing/.github/blob/main/docs/adr/0008-routing-security-one-threat-model-and-default-off-profiles.md) (accepted 2026-12-04): threat model T-C, key model K-C, wire answer W-C, items 1 to 8;
  - the org's [ADR-0006](https://github.com/swarm-routing/.github/blob/main/docs/adr/0006-one-wire-format-rule-and-a-daemon-only-envelope.md): the shared envelope is on the daemon's socket only.

## Context

ADR-0020 decided *that* security is a default-off profile and left three things
to this ADR: where trust enters, how an ant is authenticated, and what stops a
replay. The org's ADR-0008 has since fixed the threat model, the key model, the
acceptance rule and the cost model for every protocol. This ADR records those
for AntHocNet without reopening them, and decides the rest.

It supersedes two parts of #302's text: the "pre-shared group key" (now one key
pair per identity) and the bytes-only cost accounting (now delay plus bytes).

**The conflict to resolve.** ADR-0006 has one canonical layout and drops any
other version byte. Authenticated ants need more bytes, so golden rule 4 asks
for a bump. But the off path must send today's bytes, version byte included.

**Facts of the current code that shape the answers:**

- **A forward ant changes at every hop.** Each forwarder appends itself and its
  hop time to `visited` and may decrement `broadcastBudget`. The first 31 bytes
  of the frame (`version` to `lifeAnt`) never change after origination.
- **A backward ant's path never changes.** Each relay moves the last entry of
  `visited` to the end of `history`, so `visited` followed by `history`
  reversed is the same list at every hop. Only a link-quality metric (SINR,
  energy) rewrites the hop times in it (ADR-0024).
- **The transmitter of every ant is readable from the ant:** `src` for a hello
  or a LinkFail (neither is ever forwarded; a propagated LinkFail is a new ant
  from the propagating node), the last `visited` entry for a forward ant, the
  last `history` entry for a backward ant.
- **`(src, seqNum)` deduplication is not a replay check.** With multipath on
  (the default), several copies of one reactive forward ant are accepted on
  purpose. Other ants are remembered in a FIFO of `maxHistory` entries, so an
  old one becomes acceptable again, and a node that never heard it accepts it
  at any age.
- **Selection already has a per-neighbour weight.** `PheromoneTable::setLinkWeights`
  multiplies a neighbour's pheromone at next-hop choice only (link lifetime,
  #574); with no map set the arithmetic is unchanged.
- **The ns-3 adapter acts on a received ant around the core call.** `RecvControl`
  records peer names from a hello before the core sees it, and flushes the
  pending queue on any backward ant whatever the core decided. `AntHeader`
  writes and reads the layout itself and ignores the version byte on read.

## Decision

### 1. Threat model: ADR-0008's T-C

An **outsider** holds no valid key; it hears, injects, replays and relays within
radio range. An **insider** is a compromised member holding its own identity's
key; it may lie in what it signs, drop what it forwards, and collude.

| Attack | Class | Attacker lives in | Answered in v3.0.0 by |
|---|---|---|---|
| Blackhole, grayhole ([Marti et al.](https://doi.org/10.1145/345910.345955)) | insider | swarm-routing/sim-tools#127 (agnostic) | trust layer (#1231) |
| Forgery, route attraction: no key | outsider | #1332 (AntHocNet-specific) | authentication (#1232) |
| Forgery, route attraction: in its own messages | insider | #1332 | not answered; see "What this does not stop" |
| Replay | outsider | #1332 | replay window on top of authentication (#1232) |
| Flooding DoS | either | swarm-routing/sim-tools#307 | not claimed |
| Wormhole | outsider pair | swarm-routing/sim-tools#37 | none; #564, v3.3.0 |
| Rushing | either | swarm-routing/sim-tools#37 | none; #564, v3.3.0 |
| Sybil, fabricated identities | outsider | swarm-routing/sim-tools#37 | not claimed until #564 measures it, though a fabricated identity holds no key and fails verification |
| Sybil, stolen identities | insider | swarm-routing/sim-tools#37 | none; #564, v3.3.0 |
| Coordinated pheromone poisoning | colluding insiders | #601 | none; #564, v3.3.0 |

Out of scope, as in ADR-0008: jamming and the physical layer, capture of a node
beyond its key, traffic analysis, attacks on key distribution, attackers on
hosts that are not ns-3. Data packets are not authenticated: this profile
protects routing control.

### 2. Key model: ADR-0008's K-C

- One identity key pair per node, identity being its `NodeAddress`,
  distributed before the run. No online authority, no revocation in a run.
- An insider holds its own key. Stolen identities are modelled by giving the
  attacker the captured nodes' keys.
- **No cryptography runs in `core/`.** The tags are on the wire at their real
  size; whether one verifies is the answer of a port (section 6).
- In an evaluation the adapter hands out keys at setup: each node's
  authenticator can sign for the identities whose keys that node holds, and
  verify for all. In ns-3 it is a **model authenticator**: a tag is a
  deterministic function of the run seed, the signer and the covered bytes. It
  draws from no random stream, so switching the profile on moves no other draw.

### 3. The trust seam: a weight at next-hop selection, not `ILinkMetric`

**Decided against ADR-0020's stated preference.** Trust enters where #574's link
weight does, as a per-neighbour multiplier inside the pheromone term of next-hop
selection:

```
p(n, d)  is proportional to  ( w_life(n) * w_trust(n, d) * tau(n, d) ) ^ beta
```

Why not `ILinkMetric`:

- **It cannot see the neighbour.** `LinkObservation` holds path aggregates.
  `HopSignals` describes one link, but is read only by metrics that price links;
  the default `ClassicMetric` never reads it. Trust there would mean
  changing the metric, and so routing, with no attacker present.
- **It would put trust on the wire.** A hop cost is written into the ant's path
  and read by every node upstream. One node's opinion becomes everyone's input:
  a way to slander an honest node, and an uncovered field in the signed path.
- **It acts too late.** A blackhole forwards ants honestly and acknowledges
  every data frame, so its pheromone stays high and no failure is detected. A
  deposit-time penalty has to wear down the old value one ant at a time; a
  selection weight applies to the next packet.

What the selection weight must satisfy (the formula itself, and the values of
`TrustWeight`, `TrustThreshold` and `TrustDecay`, are pre-registered on #1231):

1. `w_trust` is in `[floor, 1]`, with `floor > 0`. A distrusted neighbour that
   is the only route is still used, the rule link lifetime already follows. A
   false accusation then costs a detour, never a partition.
2. No evidence means 1, exactly. Trust decays towards 1 without new evidence.
3. It is 1 when the neighbour **is** the destination: nothing is forwarded.
4. It applies to data and to ants, so sampling moves away from a dropper too.
5. It is local. The pheromone tables, hello adverts and LinkFail values stay
   unweighted, and nothing about trust is sent. `EnableSecurity` does
   not change the wire format.
6. With `EnableSecurity` off no weight is set, and the arithmetic is today's.

### 4. The authenticated layout

**Two version bytes, one body, one accepted version per node.**

| `EnableAntAuth` | Version byte | Frame |
|---|---|---|
| off (default) | `0x04`, today's `kWireVersion` | today's frame, byte for byte |
| on | `0x05`, a new constant `kAuthWireVersion` | the same body, then a mandatory authentication section |

- **How this keeps ADR-0006.** There is one body layout, defined once, and one
  documented page. The version byte still says exactly how to read the frame. A
  node accepts one version, fixed at construction by `EnableAntAuth`, and drops
  the other in O(1): no negotiation, no fallback, no translation. An outsider
  cannot strip the section and send the ant as `0x04`, because an
  authenticating node drops `0x04`.
- **How this keeps the off path.** `kWireVersion` does not move, and the plain
  encoder emits what it emits today, version byte included.
- **The version rule from here on.** Version values stay one monotonic counter
  across both frames, never reused. A later change to the body changes both
  frames, so it takes the next two values. Golden rule 4's checklist applies to
  each.

The section is the last thing in the frame, after the optional kinematics
section of a hello. `T` is the tag size, fixed by `authScheme`:

| Offset in section | Field | Type | Bytes | Meaning |
|---:|---|---|---:|---|
| 0 | `authTag` | `u8` | 1 | `0x41` (`'A'`), the section's marker |
| 1 | `authScheme` | `u8` | 1 | `0x01`: Ed25519, `T` = 64 ([RFC 8032](https://doi.org/10.17487/RFC8032)). `0x00` is invalid. A new value needs a row here and in `docs/wire-format.md` |
| 2 | `authFlags` | `u8` | 1 | bit 0: `originTag` covers the path's hop times. Any other bit set rejects the frame |
| 3 | `hopSeq` | `u32` | 4 | the transmitter's frame counter, for the replay window. A broadcast sent on several interfaces is one frame per interface, each with its own value |
| 7 | `originTag` | bytes | 0 or `T` | the originator's tag. Present exactly on Reactive, Proactive and Repair ants; absent on Hello and LinkFail |
| 7 or 7 + `T` | `hopTag` | bytes | `T` | the transmitter's tag, always present and always last |

**What each tag covers:**

- **`originTag`**, signed once by `src` and carried unchanged:
  1. the domain byte `0x01`, then `authScheme` and `authFlags`;
  2. frame bytes 0 to 30: `version`, `type`, `direction`, `src`, `dst`,
     `seqNum`, `timeStart`, `lifeAnt`;
  3. on a backward ant only, the whole path `P`, which is `visited` followed by
     `history` reversed: its length as `u16`, then each entry's `node` (`i32`),
     with its `time` (`f64`) when bit 0 of `authFlags` is set.
- **`hopTag`**, signed afresh for each frame a transmitter sends, so once per
  interface on a broadcast: the domain byte `0x02`, then
  every frame byte before `hopTag`.

All values are encoded as in the frame. The domain byte keeps one tag from
being presented as the other. `authFlags` bit 0 is set on a backward ant when
the metric does not price links, and is 0 otherwise. A receiver drops a
backward ant whose bit is not the one its own metric gives, and any other ant
with the bit set.

**Why two tags.** `originTag` alone leaves `visited` and `broadcastBudget` open:
an outsider could capture a genuine forward ant, rewrite its path to look short,
and send it on. `hopTag` closes that, since only a member can put an accepted
frame on the air. `hopTag` alone would let any member invent an ant from another
identity. A hello and a LinkFail travel one hop, so one tag over the whole frame
does both jobs.

**Size.** The section is 7 + `T` = **71 bytes** on a hello or LinkFail and
7 + 2`T` = **135 bytes** on the other ants, whatever the path length. The
smallest ant grows from 41 to 112 or 176 bytes, the largest accepted frame from
3234 to 3344. This is large next to the body, and it is the profile's main
risk against the benign condition of section 7.

**Decoding.** After `helloDests[]`, a `0x05` frame holds exactly the section, or
on a hello exactly a kinematics section and then the section. Any other
remaining length, a wrong marker, an unknown scheme or an undefined flag rejects
the frame.

### 5. Freshness and the receive order

Two checks, both on covered fields:

- **Age.** An ant is dropped when `now - timeStart` is negative or above
  `antAuthMaxAge`. This bounds a replay to a node that never heard the original.
  Provisional default 2 s, the neighbour-liveness window (`helloInterval` ×
  `allowedHelloLoss`), so a replayed hello extends a dead neighbour by at most
  about one window. It assumes a shared clock, which the simulator gives and
  the transit-time hop cost already assumes; a deployment would need loose
  synchronisation.
- **Window.** Keyed on the **transmitter**, over `hopSeq`: the highest value
  accepted and a 64-bit map of it and the 63 values below it, the scheme and default size of
  [RFC 4303](https://doi.org/10.17487/RFC4303). A value already marked, or 64 or
  more below the highest, is dropped.

The key is `(transmitter, hopSeq)` and not `(src, seqNum)` for two reasons. The
copies of one reactive ant that multipath accepts come in different frames, so
each keeps its own `hopSeq`. And one transmitter's frames arrive nearly in
order, so 64 is enough, while ants of one originator can overtake each other
across the network.

**Bound (golden rule 5).** At most `antAuthMaxPeers` transmitters (default
1024). An entry is freed once nothing was accepted from that transmitter for
`antAuthMaxAge`: the age check then rejects every frame it recorded. When the
table is full of live entries, an ant from a new transmitter is dropped. Only
verified frames create entries, so an outsider cannot fill it.

**Receive order.** Any failure drops the ant with no state changed:

1. Decode, with the version check first.
2. Structure: the ant names its transmitter. On every ant but a hello, that name
   equals the adapter's `prevHop`, or `prevHop` is a link address bound to it
   (multi-interface nodes, below). A hello passes with any `prevHop`: it is what
   makes the binding. A backward ant's last `visited` entry is this node.
3. Age.
4. For ants under strict deduplication, except a hello: already in the
   `(src, seqNum)` history? A read-only look, which saves the verification of a
   known duplicate. A hello is not relayed, so a second copy means a second link
   to the same peer, and that link needs its own binding.
5. Replay window, read-only.
6. Verify `hopTag`, then `originTag` when present.
7. Record `hopSeq`; on a hello whose `prevHop` is not its `src`, bind `prevHop`
   to `src`. Then run today's `onReceiveAnt` unchanged; it drops a hello's second
   copy as a duplicate, so the routing effects happen once.

**The link-address binding.** A peer heard over an interface other than its first
has a link address that differs from its canonical `src`. Its first hello there
is verified under `src`'s key like any other, and only step 7 makes the binding,
so an unverified hello binds nothing. Until then other ants from that address are
dropped at step 2. The core holds the bindings, at most `antAuthMaxPeers`. The
latest verified hello from an address wins. The core reports each verified hello
to the adapter, a second copy included, and the adapter then records the peer
route.

A binding lapses after one neighbour-liveness window without a renewal, and at
once when its interface goes down. Two things renew it: a verified hello from
that address, and, on the ticks `P2pHelloEvery` skips, the adapter vouching for
the peers of a point-to-point interface that is up, as it already does for their
liveness. So a throttled link keeps its bindings between hellos, and the
throttle's own condition (a failed link takes its interface down) still ends
them. The adapter vouches only for peers it recorded from a verified hello.

A live relay that repeats a peer's hello at once can bind its own address to that
peer: this is the wormhole that "What this does not stop" lists (#564).

So neighbour learning, deduplication, the multipath filter and the pheromone
tables never see an unverified ant. The adapter must hold to the same rule: the
peer-name records and the pending-queue flush in `RecvControl` move behind the
core's acceptance when `EnableAntAuth` is on, and its `AntHeader` must check the
version and reject malformed input instead of trusting it.

`EnableAntAuth` on with no authenticator injected is a configuration error at
start, never a silent fall back to plain ants.

### 6. Three ports, no AntHocNet type

They start in AntHocNet's `core/` and move to swarm-core when a second protocol
uses them (ADR-0008 item 7). `NodeAddress` and `Time` are swarm-core's. A sketch
that fixes the signatures' content, not their final names:

```cpp
/// How far this node trusts a neighbour to forward. 1 = no evidence against it.
class ITrustProvider {
public:
    virtual ~ITrustProvider() = default;
    virtual double trust(NodeAddress neighbor, Time now) const = 0;  // [0, 1]
};

/// Signs as this node; verifies as anyone. Holds the keys; core/ never does.
class IMessageAuthenticator {
public:
    virtual ~IMessageAuthenticator() = default;
    virtual std::uint8_t scheme() const = 0;
    virtual std::size_t tagSize() const = 0;  // constant for the run
    /// False when this node holds no key for `signer`.
    virtual bool sign(NodeAddress signer, std::span<const std::uint8_t> covered,
                      std::span<std::uint8_t> tag) = 0;
    virtual bool verify(NodeAddress signer, std::span<const std::uint8_t> covered,
                        std::span<const std::uint8_t> tag) const = 0;
};

enum class CryptoOp : std::uint8_t { Sign, Verify, Hash };

/// Told of each operation core/ asks for, failed verifications included.
class ICryptoCost {
public:
    virtual ~ICryptoCost() = default;
    virtual void onOperation(CryptoOp op, std::uint8_t scheme,
                             std::size_t coveredBytes, bool ok) = 0;
};
```

The core turns `trust()` into `w_trust` and applies the destination rule, so the
port stays free of routing. What feeds the trust value (overheard forwarding on
Wi-Fi, delivery feedback on point-to-point links) is #1231's port, under the
same constraint.

**Cost.** swarm-routing/sim-tools#16's model charges what `ICryptoCost` reports:
each node is a serial CPU, a FIFO with a service time per operation measured on
stated hardware. So that a route is never usable before the work that proves it
is done, receiving has two parts:

1. **Check** (steps 1 to 6 of section 5), when the CPU reaches the ant. It
   changes no state and reports its operations.
2. **Apply** (step 7), once those operations are served. Neighbour, window,
   pheromone and peer-route changes and the queue flush all happen then, at that
   time on `IClock`, so a transit-time hop cost includes the verification it
   waited for. A failed ant is dropped, but its operations are still served.

The CPU is serial, so no other ant is checked between the two parts, and two
copies of one frame cannot both pass the window. Frames that Apply produces, and
the node's own ants, are held until their signatures are served. With no cost
model both parts run in the same event. The bytes are charged by being on the
air. With `EnableAntAuth` off nothing is reported and nothing is delayed.
`##CONFIG##` records the scheme, `T`, the delay table, and whether CPU energy is
counted.

### 7. Switches, and how each phase is judged

`EnableSecurity` (trust) and `EnableAntAuth` (tags and window) are independent,
and both default to **off**. Trust alone does not change the wire format.

Each mechanism is accepted on ADR-0008 item 4, on paired runs of at least 20
seeds read by the readers' verdicts:

1. **Under the attacks it claims** in section 1, on against off reads IMPROVED
   on delivery, the paired CI excluding zero.
2. **With no attacker**, on against off reads NOISE on delivery in every network
   family AntHocNet runs in, with control bytes and the cost model's delay
   reported beside it.
3. **Off is byte-identical** to the build before the change (the determinism
   check, golden rule 8).

If the 71 or 135 bytes break condition 2 in some family, the profile is not
accepted as it stands. The remedy is a new scheme row or a new ADR, never a
per-family default (ADR-0019).

The profile is an **extension**. `docs/fidelity.md` says so, and no fidelity
claim cites a run with either switch on (ADR-0020 constraint 4).

### 8. The authenticated layout does not use swarm-core's envelope

**Decided by the maintainer on 2026-12-26** ([decision](https://github.com/swarm-routing/AntHocNet/issues/1078#issuecomment-8081136855),
which also answers item 1c of
[#1253](https://github.com/swarm-routing/AntHocNet/issues/1253)): AntHocNet keeps
its own codec, which does **not** adopt the envelope, for plain or for
authenticated ants. Reasons:

- **It is not on the wire in ns-3** (org ADR-0006 decision 4), and published
  numbers come from ns-3 only. A defence there could not be measured. ADR-0008
  already rejects authentication that lives only in the envelope.
- **Adopting it in the codec would break the off path.** Four bytes in front of
  every ant change every default frame, by 9.8 % on the smallest.
- **It adds nothing here.** Its job is to tell protocols apart on a shared
  socket. In the ant, the version byte already separates the two frames.

swarm-routingd wraps a `0x05` ant as it wraps a `0x04` one, bytes unchanged. The
envelope's `flags` stay undefined, so no ant is ever authenticated twice.

## What this does not stop

Stated so no result claims more than was built:

- **An insider lying in transit.** A member on the path can alter the forward
  ant's earlier hop times or drop entries before the destination signs the path.
  Stopping that takes a tag per hop, as
  [BeeSec](https://doi.org/10.1145/1276958.1276973) does, so size and
  verification work grow with the path. Once the destination has signed, a relay
  can no longer change the path; under a link-quality metric it can still change
  the times. #599 and #601 hold the follow-up.
- **An insider lying about itself:** inflated adverts, false hop times, a false
  position (ADR-0025).
- **A live relay.** A frame relayed at once to a node that did not hear it passes
  both freshness checks: that is a wormhole (#564).
- **Verification load.** An outsider can make neighbours verify junk. The cost
  model makes that visible; this ADR does not limit it.
- **Second-hand attraction.** A node with a distrusted neighbour still advertises
  its unweighted best pheromone, so others may route towards it.

## Alternatives considered

- **Trust in `ILinkMetric`.** Rejected in section 3.
- **Weight 0 below the trust threshold.** Rejected: one false accusation could
  cut a node off with no attacker present.
- **One version for both, `0x05` with an optional section** (as the kinematics
  section did at `0x04`). Rejected: every default frame's version byte changes,
  so the off path is not byte-identical, and a stripped section looks like a
  valid plain ant.
- **Replace `0x04` by a new `kWireVersion` everywhere.** Rejected for the first
  of those reasons.
- **A flag in the `type` or `direction` byte.** Rejected: the version byte exists
  to say how to read a frame, and is checked first.
- **`originTag` only,** #302's "HMAC over the immutable fields". Rejected: see
  "Why two tags".
- **A tag per hop.** Not for v3.0.0: see "What this does not stop".
- **A hash chain for the mutable part,** as
  [SAODV](https://doi.org/10.1145/570681.570682) uses for its hop count.
  Rejected: it protects a counter that only grows by one, not a list of measured
  times.
- **A symmetric key.** A group key was superseded by K-C; pairwise tags need one
  tag per receiver on a broadcast ant.
- **A replay window on `(src, seqNum)`.** Rejected: it would drop the copies
  multipath accepts by design.

## Consequences

- #1231, #1232 and #1332 can start. #1231 needs no wire
  change, so it does not wait for #1232.
- ADR-0020 records the trust-seam outcome. ADR-0006's bump rule and ADR-0020's
  constraint 3 are amended to the two-version rule of section 4. Golden rule 4
  and `docs/wire-format.md` get it with #1232's code.
- `tools/checks/check-wire-doc.py` compares one version today; #1232 extends it
  to both constants.
- The codec tests, the ns-3 suite and the fuzz corpus cover both versions, each
  rejecting the other.
- Every ant costs up to 135 more bytes and two signatures with the profile on,
  and a broadcast one `hopTag` signature per interface.
  That is a result to publish, not a detail to hide.
