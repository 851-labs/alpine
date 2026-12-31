# Effects after rollback

Collect event IDs without playing effects during [replay](simulation.md).
Here command 40 advances state 40 to 41. A [native handle](native-client.md) labels that step 41. Use the same convention for both lists. Give each effect a stable ID within
that command, such as a fixed emitter slot. Avoid numbering by arrival
order since an omitted effect could renumber its neighbors.

Pass two complete lists for the same replay interval to
`sim.reconcile_events(predicted,revised,limit)?`. Each list must be
strictly increasing by command, then ID. For example, with a limit of 3
and commands 40 through 41, each tuple below is an `EventId` in
`(command, id, kind)` order.

| List | Events |
| --- | --- |
| Predicted | (40,1,3), (40,3,5), (40,4,6) |
| Revised | (40,2,4), (40,3,5), (41,1,3) |
| Retired | (40,1,3), (40,4,6) |
| Added | (40,2,4), (41,1,3) |

After replay and comparison succeed, cancel or fade the retired effects,
play the added ones and keep the revised list as the next baseline.
The sound at (40,3) keeps playing. To replace an effect with a different
kind, assign a different ID. The caller owns payloads and playback handles.

Each input and each output list is bounded by `limit` events. Comparison
takes linear time. A limit violation, duplicate key, ordering error or
changed kind for a shared key returns `sim.EventError` with the offending
command, ID and reason. No partial changes escape. Keep the previous
baseline on failure. An empty revision retires every predicted event
in the supplied interval, so exclude commands outside the replay.
