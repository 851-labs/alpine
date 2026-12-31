# Authoritative multiplayer in Blood

```sh
make multiplayer
```

This single local check needs GNU Make 4.3+, Bash and Blood 0.0.25 on Linux. It builds [Arena](../examples/arena) and runs a foreground Blood server with two concurrent client processes. The operating system assigns a free loopback port. The server stops after 50 ticks. The final JSON report includes the shared board, six rejected messages, a successful reconnect and a visibility check. No deployment or external service is involved.

## How the sample works

Two drones need to reach station 3. Each client knows its own charge. Both see the drones' positions and the power status. The server computes all movement, battery use and scoring. A command is a request to move one station. It cannot set a player's identity, position or charge.

[The process test](../examples/arena/demo.blood) reads the actual listener port from the server's ready line. [One client](../examples/arena/client.blood) sends malformed JSON, a bad direction, a command too far in the future, a skipped sequence number and a late command. It then disconnects after acceptance and resumes a reserved seat. Resending sequence one must fail. Both clients must finish with three applied commands, identical public boards and exactly their own battery values. An additional [projection test](../examples/arena/game_tests.blood) changes a hidden value and checks that the other player's encoded snapshot does not change.

Use `make multiplayer-test` for focused tests and `make multiplayer-build` for just the executable. To run separate processes manually, start `build/multiplayer/arena server` and run `build/multiplayer/arena client` in each of two other terminals. A scripted client drives three steps right and exits with its own report. Add `--moves RRLR` as the final option for a different tape. The server binds 127.0.0.1:7777 by default. The flags are `server --bind IP --port N [--ticks N]` and `client --host IP --port N`. Use numeric addresses. A server port of zero requests an ephemeral port. A positive tick limit gives a clean exit with a stopped event. Otherwise the foreground process runs until interrupted.

## Test client response under delay

Run `make multiplayer-latency` for a second three-process scenario with real time spent in both delivery queues. [Predict local movement and interpolate remote snapshots](prediction.md) with the same room, protocol and movement rules.

## Use an existing transport

Run `make replication-live` for [one UDP server and twelve client processes](live.md), including measured recovery after a blackout. The socket adapter lives entirely in the example.

[Replicate a filtered view per player](replication.md) with the independent Blood `replica` package. Run `make replication` for a deterministic 12-player trial with dropped, duplicated and reordered datagrams. Keep Arena’s `net.serve` for the built-in TCP path.

## Integrate your game

See the [hosting guide](hosting.md) for a private remote playtest or a persistent Linux service. For a second rule set, compare Arena with [Auction](../examples/auction/README.md). Both use `net.serve`. Auction keeps a bid private until the other player commits.

Add [net](../blood/net) and [sim](../blood/sim) to a Blood workspace with your own package. Declare `Dep { name: "net" }` in the game package. The repository helper stages flat packages in a fresh private compiler workspace. For example, the Arena build calls `bash tools/blood.sh examples/arena build/multiplayer arena exe blood/net blood/sim`. For independent jobs select distinct `OUT` directories. A forced `make -B multiplayer-build` creates a fresh database and cache under `TMPDIR` and replaces the executable only after compilation.

The entire game contract is visible in [game.blood](../examples/arena/game.blood). Own three functions and your types. The server has no knowledge of movement, physics, number of turns or which fields are public.

| Function | Signature | Responsibility |
| --- | --- | --- |
| Decode | `(State,u64,std.json.Value) -> Result<Move,str>` | Parse with `net.parse<Move>`. Reject invalid requests using a public reason. The ID comes from the server. |
| Step | `(State,u64,[net.Presence],[net.Command<Move>]) -> State` | Compute one authoritative tick. Resolve conflicts and recheck effects against the latest state. |
| View | `(State,u64) -> std.json.Value` | Return `net.value` of an explicit per-player projection. Only that projection is sent. |

```blood
let config = net.Config{players:2}
let room = net.room<State,Move>(config,State{})
net.serve(mut room,decode,step,visible)?
```

The caller provides `std.sys.Host`. A server needs Net, Random, Clock and Stdio. Handle `net.Fault` and `std.sys.IoError`. Use the same room's `join`, `submit`, `advance`, `snapshot` and `leave` directly in deterministic tests, using distinct test-only resume values. A join reserves a seat immediately, so decode must handle commands before the first step. Initialize the game's player record from the roster in step. The transport waits for a tick before projecting the new seat.

Player IDs start at one. The corresponding roster index is `player-1`. Each presence indicates joined, online and generation. A disconnected seat remains joined during its grace interval, preserving accepted work. On expiry the engine discards its pending commands. A different occupant advances the generation. Reset game-owned state on expiry or a generation change. The server steps continuously through a [fixed-step clock](simulation.md). It orders same-tick commands by player ID, regardless of message order. A turn-based game can hold its turn until the required commands have arrived.

## Version 1 protocol

One UTF-8 JSON object per line over TCP. Arena uses 20 Hz, two seats, a 12-tick scheduling window and 200 ticks of reconnect grace. These are configurable in `net.Config`. This first transport is for trusted local sessions. It has no transport encryption, account identity, persistent session store or host failover. Keep the listener on loopback for the local checks.

```json
{"kind":"join"}
{"kind":"input","seq":1,"tick":0,"data":{"dx":1}}
```

- `welcome` returns a seat, a private in-memory resume value in `token`, the last accepted `seq` and the last `applied` sequence. To reconnect after disconnect, send `join` with that token. The next welcome rotates it. Keep it out of logs, public state, screenshots and replay tapes.
- The next sequence starts at one and increases by one. Positive target N contributes to snapshot N. Zero or omitted means the next tick. In [sim.History](simulation.md) that interval begins at N minus one. One player can schedule at most one command per tick in strictly increasing order. Invalid inputs never consume a sequence. Late inputs are rejected. The server does not rewind the whole room.
- `accepted` identifies the scheduled tick. A later `snapshot` contains the authoritative tick, per-connection sequence counters and projected `data`. Applied means the rule received the command. The game decides whether its effect was still valid. Watch for intervening snapshots while awaiting acknowledgements.
- `error` carries a reason. Bounds include 4,096 input bytes, 16,384 reply bytes per line and 65,536 queued output bytes per peer. Malformed JSON can be retried. Invalid UTF-8, oversized lines and output overflow disconnect the affected peer. Unjoined connections expire after five seconds of simulation.
- `net.connect`, `Client.send` and `Client.receive` provide the client side. Close the owned connection with `defer net.Client.close(move client)`. The sample performs a scripted reconnect. General clients should retain unacknowledged commands, reconcile using the returned counters, and avoid replaying an already accepted sequence.

The current implementation sends full projections and polls nonblocking sockets. The process proof measures correctness on one Linux machine. It makes no internet latency or maximum player-count claim.
