# Adaptive playout delay

Create one estimator beside each [playout buffer](playout.md). Use the
same integer units for both clocks and all three settings. For example,
with snapshots every four render ticks, start with one snapshot interval
of delay, allow up to two, and release one tick per accepted snapshot.

```blood
let buffer=replica.playout(8)
let timing=replica.adaptive_delay(4,8,1)?
```

On each applied view, record its local receipt time alongside its
authoritative source time. The two clocks can have different origins.

```blood
if buffer.push(source,receiver.view()?)? {
    let accepted=timing.observe(source,received)
}
```

Read `timing.delay()` on each draw. Subtract it from the estimated current
**source** time. Wait until subtraction is safe and history covers the
target. Clamp the target to at least the last displayed source position
to avoid rewinding when delay grows. Sample with `buffer.sample(target)`.
During a hold the displayed position is the newest frame's source time.
Keep enough history for the maximum delay within the buffer's 32 frames.

- Choose the minimum to cover normal delivery and interpolation. The
  estimator measures extra transit time above the fastest arrival so far.
  It cannot estimate clock offset or absolute network latency.
- The first observation starts at the minimum. Extra delay rises immediately
  up to the maximum and falls by at most `decay` per accepted observation.
  Equal bounds give fixed delay. Reversed bounds or zero decay raise a fault.
- Duplicate or older source times and backward receive times return false
  without changing state. Equal receive times are valid. A lost frame
  lengthens both intervals equally on a steady link. No update occurs
  during silence, so a sudden outage can still stall playback.
- Reset both objects on reconnect or clock reset. The clocks must advance
  at the same rate. Sustained drift can look like growing latency.

## Repeat the comparison

Run `make replica-test`. The [two-burst test](../blood/replica/delay_tests.blood)
feeds one buffer at source times 0, 4, 8 and so on. Frames at 16, 24,
32, 40 and again 48 ticks later arrive three ticks late. Both displays
sample after arrivals on ticks 4 through 103. Position equals source time,
so a repeated position counts as a stall, including deliberate holds.
Mean age includes those holds.

| Policy | Expected mean displayed age (ticks) | Expected stalls |
| --- | ---: | ---: |
| Fixed at 4 | 4.24 | 16 |
| Adaptive from 4 to 8 | 5.38 | 12 |

The test checks integer age totals over 100 samples. It also checks that
the requested delay reaches 7 in each burst and returns to 4 by ticks
52 and 100 respectively.
