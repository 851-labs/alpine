# Replicate a game over your transport

For actual sockets, run `make replication-live` to [measure twelve client
processes over loopback UDP](live.md). For a deterministic simulation use

```sh
make replication
```

[Circuit](../examples/circuit) runs a 12-pilot courier race at 20 fixed ticks
per second. Each pilot has a 25 m radar on a 120 m ring. Faster pilots
overtake, charge through gates and fire three moving bolts per delivery.
The server projects a different list of pilots and bolts for every viewer.
Only the owner receives the energy field. The executable prints one JSON
report and fails if any accepted frame disagrees with its projection.

Use `make replica-test` to check just the codec and recovery. Run
`make replication-test` to include the race, visibility and field bounds.
Use a separate `OUT` per job, for example `make OUT=build/race replication`.
The executable at `build/race/replication/circuit` runs without a server,
socket, editor or GPU. Repeated runs have identical inputs and output.

For player input in the other direction, [recover commands across lost packets](commands.md) with a separate command sequence and acknowledgement.

## Connect a game

Add [blood/replica](../blood/replica) to the Blood workspace and declare
`Dep { name: "replica" }` in your game package. Create one sender on the
server and one receiver on the client for each authorized stream. Construct
both from the same route. The transport identifies the peer. Never accept
a client's choice of whose view to send.

```blood
let route=replica.Route{viewer:4,session:8,budget:1200}
let server=route.sender()?
let client=route.receiver()?

// Server tick. Supply only fields and entities this player may see.
let packet=server.send(1,[replica.Row{id:1,fields:[1,-2,3]}])?

// Deliver packet.bytes over your transport, preserving packet boundaries.
let receipt=client.receive(packet.bytes)?
if receipt.applied {
    let frame=client.view()?
    // Replace the visible state with frame.rows at frame.seq.
}

// Return receipt.feedback even on duplicates and missing bases.
let advanced=server.feedback(receipt.feedback)?
```

Keep both endpoints alive between ticks. Send the next projection without
waiting for feedback. The actual delivery loops are in
[Circuit's Peer.step](../examples/circuit/main.blood).

- Project from the authoritative world **before** encoding. Quantize game
  values into signed 32-bit fields with agreed units and order. Use 1–32
  fields per row and up to 128 rows, sorted by strictly increasing, nonzero
  32-bit entity ID. An empty view clears all rows. See
  [project](../examples/circuit/world.blood) and the
  [packet privacy test](../examples/circuit/privacy_tests.blood).
- Send a strictly increasing sequence from 1 through 4,294,967,295. It may
  skip values. The example uses simulation ticks. A snapshot acknowledgement
  says which projection arrived. Carry the last processed **input** in your
  own state separately for [prediction](prediction.md).
- Use nonzero 32-bit viewer and session IDs. Allocate a fresh session and
  fresh endpoints before wraparound, on a round reset, or when a seat
  changes hands. Bind the route to your transport's authenticated peer.
  The codec provides no authentication, integrity, encryption or schema
  negotiation. Pin both endpoints together.
- Choose a payload budget of 16–1,200 bytes after allowing for your
  transport headers. Every full view must fit so recovery always works.
  Oversized views fail without advancing history. Reduce interest or split
  independent groups into separate routes. There is no fragmentation.
- A sender keeps 32 projected frames. It computes a full encoding and, if
  possible, a delta from the newest acknowledged frame still retained. It
  sends the shorter one. `packet.base==0` identifies a full view.
  `packet.full_bytes` measures the same projection without a baseline.
- A receiver also keeps 32 frames. `trim()` retains just the latest frame.
  Missing bases return `need_full` and a request for a fresh snapshot.
  Late feedback cannot undo a newer request. If feedback stops entirely,
  the sender switches to full views as soon as its base ages out.
- `receive` can acknowledge an old packet without applying it. It skips
  the record body for stale or unusable bases. A malformed applicable
  snapshot raises `replica.Fault.Invalid` before committing any rows.
  Validate game-specific ranges separately. Read the latest view only
  after the first applied snapshot.

## Keep important rows under a hard cap

Use `make replication-budget` to rerun the same impairment schedule
with a **48-byte** payload limit. [Circuit's ranking](../examples/circuit/priority.blood)
keeps the owner first, then nearby pilots and bolts by distance around
the track. Equal distances use stable entity ID. Filter out private and
out-of-range state before sorting by gameplay importance.

```blood
let route=replica.Route{viewer:4,session:8,budget:48}
let server=route.sender()?
let fit=route.fit(127,ranked,1)?
let packet=server.send(127,move fit.rows)?
```

The last argument gives the number of leading rows that must fit. If
they exceed the limit, selection fails and leaves sender history alone.
A successful result takes the longest prefix that will fit as a full
snapshot, up to 128 rows. Alpine never skips an expensive row to backfill
with cheaper, lower-priority entities. It validates every ID and width,
including omitted rows. It then returns the selected rows sorted by ID,
the number omitted and the exact full-view size. Previously visible rows
outside the new selection disappear on the receiver.

Use the same route and sequence for selection and sending. Sequence and
ID encodings have variable widths. A view that fits at tick 127 can cost
one more byte at tick 128. Selection uses the codec directly and can
measure several prefixes. Games whose full views already fit can send
directly to avoid this work.

In ten identical runs the cap affected 4,204 of 5,040 views and omitted
16,870 of 45,708 candidate rows. Every view retained its owner and at
least four more rows. The largest snapshot was 48 bytes. Average payload
per player was 739 bytes/s down and 76 bytes/s up. All 12 reached their
prioritized finish views within three ticks. This reduction includes
sending fewer entities. Compare against the 227,798 full-view bytes for
the **same selected rows** when measuring compression alone.

## Measure the link

The deterministic trial sends 420 snapshots per recipient. The first 400
advance the race. The last 20 keep sending the finish state through the
same impaired queues. Each direction drops every seventh send with a
per-link offset. Delays cycle from one to five ticks and every nineteenth
surviving scheduled index adds a copy two ticks later. Reordering counts
arrivals older than the highest send index already delivered, including
late copies. Both directions also drop all sends during ticks 121–160.
At tick 280 each receiver discards older bases.

On Linux x86-64 with Blood 0.0.25 the release build produced these counts.

| Measurement over 21 simulated seconds | Result |
| --- | ---: |
| Snapshots sent across all 12 views | 5,040 |
| Deltas chosen | 4,776 |
| Full snapshots alone, same integer codec | 331,735 bytes |
| Selected snapshots | 250,166 bytes |
| All feedback, including repair requests | 19,313 bytes |
| Largest snapshot | 87 bytes |
| Down / up per player per second, rounded down | 992 / 76 bytes |
| Dropped snapshots / feedback packets | 1,130 / 617 |
| Out-of-order arrivals down / up | 2,192 / 1,774 |
| Exact projections applied | 1,824 |
| Worst first new view after blackout / cache trim | 5 / 5 ticks |
| Clients reaching the exact finish view | 12 of 12 within 3 ticks |

This saves 24.6% of downstream payload and 18.8% even counting feedback
against full snapshots alone. The regression floor is 15% including
feedback. Loss counts include the blackout. Every sent byte counts, even
if dropped. Injected copies add no sender traffic. Rates exclude transport
headers, inputs and other game traffic. These are in-process datagram
measurements for this workload. Use your own visibility, timing and packet
overhead before budgeting a live session.

## Packet layout

Version one uses tags 1 (snapshot), 2 (acknowledgement) and 3 (missing
base). All three carry viewer, session and sequence as unsigned base-128
integers, least significant group first. Snapshot records follow a base
sequence. A zero token ends the packet. The
[golden byte test](../blood/replica/stream_tests.blood) pins a full view,
a delta and an acknowledgement.

For each record the token is `1 + (id - last_id - 1) * 64 + op`. IDs
start relative to zero. Operation zero removes an entity. Values 1–32
give the width of a complete row. Values 33–62 encode a changed-field
mask plus 32. Operation 63 takes a separate mask. Each set bit supplies
a signed change relative to the base, lowest field first. Both absolute
values and changes use zigzag encoding. The
[codec](../blood/replica/codec.blood) uses wider intermediate values to
support differences between the signed 32-bit extremes.
