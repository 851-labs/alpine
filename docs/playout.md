# Sampling remote snapshots

Run `make replication-playout` for a deterministic Circuit trial. Viewer 1
tracks pilot 2 around the 1,200 dm ring. The trial feeds projected frames
directly into playout. It needs no sockets, wall clock or random seed.

Both displays use the same five-frame delay at 60 Hz. Source tick `t` at
20 Hz has sequence `t+1`, source time `3*t` and arrival time
`3*t + t%3` in render frames. Lose ticks where `t%11 == 10`. Sample
source times 0 through 599 after processing arrivals. Holding takes the
left endpoint. Smoothing advances only the track position, wrapping
forward at the finish line.

The JSON report counts received and lost snapshots, samples and stationary
steps (`*_stalls`). Each `*_peak_third_dm` is the largest forward step
in thirds of a decimetre over 599 transitions. Constant motion would give
5 per step. A late successor can still cause a hold and a catch-up step.
The trial requires fewer stalls and a smaller peak with smoothing.
In the native example 18 lost snapshots left 418 stationary steps with
holding and 18 with interpolation. The largest step fell from 30 to 15
thirds of a decimetre. These are simulated results at equal delay.

## Using the buffer

Create `replica.playout(max_gap)` per receiver. Choose integer source time
units fine enough for rendering. After an applied receipt, call
`buffer.push(source_time, receiver.view()?)?`. Use authoritative sample
time, independent of packet arrival. Both sequence and time must increase.
Duplicate or late input returns false without changing history. Invalid
sequences or malformed new rows raise a replica fault.

Call `buffer.sample(target)` with the game's estimate of server time minus
its chosen delay. The result is an owned optional bracket. Use
`elapsed / span` between each pair's `before` and `after` rows. Widen
before doing arithmetic. Use the left value for discrete fields. Exact
samples and holds return identical endpoints, equal sequence numbers and
a fraction of 0/1. Sampling leaves the buffer and simulation unchanged.

- Retain at most 32 validated frames. A gap greater than `max_gap` starts
  fresh. Before the oldest frame or more than `max_gap` past the newest,
  sampling returns None. Clear the remote display then. Zero permits only
  exact samples.
- Replace the displayed set on every sample. New IDs wait until their
  source time. Missing IDs and changed field counts retire immediately
  from all history, including on budget omission. Same-width changes in
  meaning or permissions require a new ID or fresh buffer. Previously
  returned samples belong to the caller and cannot be revoked.
- Use generation-specific IDs for reused objects, especially across loss.
  Check game teleport markers before interpolating. Hold the old pose until
  the cut or reset the buffer for an immediate scene change.
- On reconnect or viewer change, discard the buffer and create a receiver
  with the new route. Only push that receiver's applied views. A Frame
  carries no session identity and cannot reject foreign traffic on its own.

Use [adaptive delay](delay.md) to increase the buffer during bursts of jitter and release it on steadier arrivals.
