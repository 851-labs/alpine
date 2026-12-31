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
