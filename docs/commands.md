# Redundant command datagrams

Run `make replication-inputs` for a deterministic [pilot input trial](../examples/circuit/inputs).
Run `make replica-test` for the packet, conflict and session tests.

The client sends a short history with each command. If a release is lost,
the next command can still carry the release, even if the button has already
been pressed again. The game chooses how to handle inputs missing beyond
the history window.

## Connect your input loop

Use one `replica.Route` per viewer and round. Give each new round or reconnect
a fresh positive session ID and create both endpoints again. Viewer IDs are
positive and the route budget is 16–1200 bytes. The application authenticates
the peer and decides which route it may use.

```blood
let route=replica.Route{viewer:1,session:2}
let client=route.command_sender()?
let server=route.command_inbox()?
let press=client.send(1,[1])?
let release=client.send(2,[0])?
// Drop the release packet. The next packet still carries it.
let later=client.send(3,[7])?
assert server.receive(press)?==1
assert server.receive(later)?==2
assert server.take()==Option.Some(replica.Command{seq:1,bytes:[1]})
assert server.take()==Option.Some(replica.Command{seq:2,bytes:[0]})
assert client.feedback(server.feedback()?)?
```

- Call `send(seq,move bytes)` once per new command. Start at 1 and advance
  by one through 4294967295. A failed send leaves the sequence available.
  Each payload is 1–64 opaque bytes. The newest command must fit. The
  sender includes up to seven consecutive unacknowledged predecessors,
  stopping at the first that would exceed the budget. During silence,
  `resend()` rebuilds the window and fails if nothing is pending.
- `receive(data)` returns the number newly buffered. It accepts up to 32
  sequences ahead of `sequence()`, initially zero. A malformed packet or a
  byte conflict with a buffered command or one of the last 32 settled
  sequences rejects the whole packet. Matching duplicates, skipped inputs
  and older history add nothing.
- `take()` consumes only the next contiguous command. It returns `.None`
  at a gap or when empty. The game owns validation, timing and fallback.
  Loss beyond the redundancy window can leave a permanent gap. Only the
  game can call `skip_through(seq)` to advance across missing sequences,
  inclusive. It cannot cross a buffered command or rewind. A packet too
  far ahead must be resent after the server advances.
- Once `sequence()` is positive, send `server.feedback()?` back to the
  client, including on retries. It acknowledges all taken or skipped
  sequences through that number. `client.feedback(data)` returns false
  for stale acknowledgements and rejects acknowledgements beyond the
  last send. Skip only through sequences the game knows were issued.

## Reproduce the loss case

The example generates 180 commands per pilot at 60 Hz. All twelve pilots
steer and hold a boost. It drops each packet sent on a release and delays,
duplicates or drops other packets on a fixed schedule. Each sequence
and payload is compared against the expected tape. The 36 missed releases
all arrived in the next packet. A separate loss of ten consecutive packets
forced the game to supply neutral input on three ticks. The receiver
stopped at that gap until the example explicitly skipped those ticks.

The native trial emitted 18,387 command bytes and 8,924 feedback bytes,
including dropped datagrams. These are simulated payload counts. The
[UDP loopback trial](live.md) measures the separate snapshot channel.
Games can use either channel independently with their own transport.

## Wire format

Use the [snapshot codec](replication.md) unsigned canonical base-128 integers
and route header. Each datagram contains exactly one message.

| Kind | Fields after the kind byte |
| --- | --- |
| 4 | viewer, session, newest sequence, count (1–8), then length and raw bytes for each command in descending sequence order |
| 5 | viewer, session, settled sequence |

For viewer 1 and session 2, after acknowledging sequence 1, sending
`[0]` at 2 and `[255,0]` at 3 produces `[4,1,2,3,2,2,255,0,1,0]` at 3.
Taking through 3 produces feedback `[5,1,2,3]`.
