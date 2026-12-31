# Release recovery over loopback UDP

Run `make replication-radio` from the repository root. The [Blood trial](../examples/circuit/radio)
uses two nonblocking IPv4 sockets in one headless process. Both bind to
`127.0.0.1` on port zero. Each transfer checks the source address and payload
and waits up to 500 ms for receipt. Unexpected socket loss fails the trial.

The script controls loss and order before sending. Each delivered packet gets
an immediate [replica acknowledgement](commands.md) over the reverse UDP path.

| Tick | Action before UDP | Commands taken in order | Acknowledgement |
| --- | --- | --- | --- |
| 1 | Send press | 1 | 1 |
| 2 | Discard release | — | — |
| 3 | Hold next press | — | — |
| 4 | Send held button state with history | 2, 3, 4 | 4 |
| 5 | Send delayed packet 3 | — | 4 again |

Tick 5 only drains the delayed packet. The receiver must see the release
and second press in packet 4 before packet 3 arrives. It checks every
sequence and button byte, rejects extra applications and checks that the
final acknowledgement leaves the sender unchanged.

Expected JSON for the current encoding follows. Byte counts include only
UDP payloads that crossed the sockets, including the delayed packet and
repeated acknowledgement. The two schedule counters describe scripted events.

```json
{"transport":"udp-loopback","dropped_before_send":1,"reordered_before_send":1,"command_bytes":27,"feedback_bytes":12,"applied":4,"releases_recovered":1}
```

## When the release is the last input

Run `make replication-tail` to invoke the same executable with `--tail`.
The trial acknowledges a press at tick 1 and discards the release at tick 2
before sending it. No more commands are generated in that round.

| Tick | Client | Server |
| --- | --- | --- |
| 3–4 | Idle | Press remains held |
| 5 | Retry the original release bytes over UDP | Apply sequence 2 once and discard its acknowledgement before sending |
| 6–7 | Idle | Button remains released |
| 8 | Retry the same bytes and process the reply | Buffer and apply nothing, acknowledge 2 again over UDP |

The test checks that `resend()` now reports no pending commands. It keeps
both sockets and viewer 1, creates new endpoints for session 2 and settles
a fresh press. The old release arrives over UDP exactly when sequence 2 is
due. The inbox must reject the session, stay at 1 and then accept the new
round’s held input at 2.

Expected output for `--tail` follows.

```json
{"transport":"udp-loopback","releases_dropped":1,"acks_dropped":1,"retries":2,"releases_applied":1,"duplicates":1,"retired":true,"old_rejected":true,"fresh_sequence":2}
```

### Reuse the retry loop

Track the newest issued sequence and the highest cumulative acknowledgement
for each [command route](commands.md). Call `send` once per new input.
While the newest sequence is outstanding, schedule `resend()` on idle
simulation ticks. This trial allows two attempts spaced three ticks apart.
The retry clock needs no sleeps. Choose a retry limit and timeout action
for your game.

Apply only commands returned by `take()`. Once a sequence has settled,
return `feedback()` even when `receive()` adds zero commands. Stop retrying
when feedback covers the newest input. Reset the timer and both endpoints
with a fresh session on each round change.
