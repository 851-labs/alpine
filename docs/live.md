# One server and twelve UDP clients on loopback

```sh
make replication-live
```

Run from the checkout with GNU Make 4.3+, Bash and Blood 0.0.25.
This builds [Circuit's socket example](../examples/circuit/udp) and runs
one headless server. The server launches twelve copies of the executable
as clients. All thirteen processes bind separate IPv4 UDP sockets on
127.0.0.1 with OS-assigned ports. No service, external host or configuration
is needed. A successful run prints one JSON report and exits.

Use `make replication-live-build` to compile once and then run
`build/replication/race` directly. Use `make OUT=build/second replication-live`
for an independent build. Use `make replication-live-test` for the
scheduler, game and packet tests. Neither the scheduler nor the transport
is part of the [replica library](replication.md).

## What goes through the socket

The server assigns one seat to each child. Parent-child pipes carry
readiness (PID, seat and bound port) and a final verdict. All snapshots
and feedback travel as binary UDP datagrams. The server checks for
distinct PIDs and ports. It routes feedback by the registered endpoint.
The client accepts datagrams from the server's address only. This is a
local test harness. Bind seats to authenticated peers in a deployed game.

1. The server advances [the race](../examples/circuit/world.blood) at
   20 Hz. It projects visible pilots, bolts and owner-only energy before
   passing each view to a separate `replica.Sender`.
2. The example withholds every seventh outgoing datagram with a per-player
   offset and all sends at ticks 41–80. Queues delay surviving packets by
   12–118 ms, so earlier packets sometimes arrive later. On the return path
   the server receives real UDP feedback, then discards every seventh
   packet and delays the others before passing them to the sender.
   These disruptions are deliberate application behavior on loopback.
3. Each client reconstructs frames from received bytes. After each accepted
   sequence it independently evaluates the expected view and compares
   every row, including the absence of energy on rivals. The oracle never
   feeds the decoder. Clients trim their baseline cache once at or after
   tick 104 to exercise missing-base repair requests.
4. Every sender must choose a full frame at tick 81 after the 40-send
   blackout. The server measures the time from scheduling that tick to
   processing each client's first acknowledgement for sequence 81 or
   later, including both queues. It repeats the timing at tick 140 when
   the race freezes. The server continues sending through the same
   impaired path for another 20 ticks, then allows 350 ms to drain.
5. Each client needs a correct post-outage frame, checked rival fields
   and an exact finish projection. The server sends a one-byte stop to
   each client, checks every process exit and reconciles byte totals on
   both ends. Failure exits nonzero. Children have bounded lifetimes
   and the parent cleans up its own outstanding children on error.

## Checking playout on receipt

Each client pushes only applied decoder frames into its own
[playout buffer](playout.md), using sequence × 50 ms as source time.
On receipt it probes halfway between consecutive accepted frames. This
checks source-time sampling without running a wall-clock render loop.

- `playout_samples` counts verified midpoint brackets across clients.
  Each must contain exactly the IDs visible at both endpoints. Both rows
  must match that viewer’s projections, including owner-only energy.
- `playout_rival_pairs` counts rival pilot pairs checked in those brackets.
- `playout_cuts` counts verified blackout resets. The gap exceeds the
  2,000 ms limit. After recovery, both the last pre-outage timestamp and
  the gap midpoint must return no sample.

Each client must report one cut and check rivals. Its first frame and
the first frame after the cut contribute no midpoint, so the total
`playout_samples` must equal `verified_views` minus 24. These counters
travel in the final pipe report and add no UDP bytes.

## Measured on local UDP

Five consecutive Linux x86-64 release runs on one machine gave these
per-run results. Times use the server's monotonic clock. Both timing rows
measure the slowest of the twelve clients in each run, rounded up to ms.

| Measurement | Range across five runs |
| --- | ---: |
| Elapsed through drain | 8,350–8,351 ms |
| Snapshots scheduled / sent | 1,920 / 1,233 |
| Withheld snapshots / feedback discarded after receipt | 687 / 177 |
| Outgoing datagrams overtaken / reverse datagrams overtaken | 197 / 236–239 |
| Sent snapshot payload | 45,741–45,803 bytes |
| Sent feedback payload | 5,272 bytes |
| Full encoding of the same sent views | 81,013 bytes |
| Down / up per client per second | 456–457 / 52 bytes |
| Checked views / rival rows | 1,023–1,024 / 4,541–4,545 |
| Missing-base requests | 12–13 |
| Post-blackout acknowledgement | 188–191 ms |
| Finish acknowledgement | 187–189 ms |
| Final private views matched | 12 of 12 |

The median was 45,761 snapshot bytes. Including feedback, delivery used
about 37% fewer payload bytes than full snapshots alone. The comparison
re-encodes exactly those views, without sending a second stream. Rates
round down and include the blackout and drain in the denominator. The
12 stop bytes are reported separately. Counts exclude IP and UDP headers,
pipes and any game inputs. Unexpected kernel loss fails the byte audit.
This measures a controlled local workload. Internet latency and bandwidth
depend on the host, network and game.

## Keep the game's transport

Use [the endpoint](../examples/circuit/udp/endpoint.blood) and
[server](../examples/circuit/udp/server.blood) as one adapter. Replace
`send_to` and `recv_from` with your transport's message send and receive.
Keep packet boundaries, route identity and per-client histories. Pass
`receipt.feedback` back even when the view stays unchanged. A sender's
`confirmed()` returns the currently selected acknowledged sequence, or
zero while waiting for a fresh baseline. A snapshot ACK does not certify
that the server has processed a particular game input.

For repeatable **simulation** without sockets, use `make replication`
or `make replication-budget`. Those run a different 420-send schedule
with logical time and injected duplicates. Their rates and recovery
figures are documented [separately](replication.md#measure-the-link).
