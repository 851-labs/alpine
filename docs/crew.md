# Crew · run independent jobs together

Use one private local pool per team. Agents share a compiled input, launch
commands in separate working directories and see which resources are busy.
The [Blood policy](../examples/crew/main.blood) decides which requests fit.
The [host](../tools/crew.py) owns OS locks and process lifetimes.

## Try a real edit

Use a local POSIX filesystem with advisory locks, atomic hard links,
Python 3.11+, Node and the [Seedlight build tools](seedlight.md).
Run these from the repository root on a machine with free build capacity.
Point `OUT` and `TMPDIR` at approved locations. Use the same `OUT` for
the two commands. Only one owner builds the modules.

```sh
make crew-test
make crew-demo
```

[The demo](../tests/crew-demo.py) submits four film cuts to a two-slot pool.
Each worker reads the same verified Wasm inode and compares all 240 frame
packets against the original cut. It checks which cameras changed, hashes
every packet and compares each job to its serial run. Times include command
and runtime startup, verification and scratch retirement. Compilation and
initial publication are excluded. The byte count estimates file copies
avoided if four workers would otherwise each have staged one copy. Each
WebAssembly instance still uses its own memory.

## Use native Blood for admission

On a Linux host with Blood 0.0.25 and a native linker, run
`make crew-native`. In the example below replace
`--policy build/crew/crew.wasm` with `--native-policy build/crew/admit`.
The native pool runs without Node or a Wasm compiler. Pick an executable
filesystem for the pool and initialize it with a trusted executable built
on the same platform. The pool pins an owner-executable, read-only copy
by digest. A later build at the original path cannot change that decision
program. Existing Wasm pools keep their original runtime.

Both paths call the same [Blood decision](../examples/crew/main.blood).
The [native CLI](../examples/crew/native/main.blood) takes 24 separate
decimal arguments, prints the mask and exits successfully even when a
request is blocked. Invalid input exits 64. The host maps a blocked verdict
to a wait or exit 75. The native policy still relies on the Python host
for OS locks, process groups, live measurements and file handling.

`make crew-native-test` uses both toolchains for differential checks
including exact quantities above 2⁵³ and signed 64-bit boundaries. It
also runs the fair queue replay and the process and storage checks with
native admission. On Linux the
original 17 checks also passed with Node absent from the command search path.
`make crew-native-demo` admits the four film checks using native Blood.
The checks themselves still use Node to load Seedlight.

## Claim a turn with competing processes

Opt in once when creating a fresh private pool. The launcher keeps classic
first-fit retries when you omit `--fair-ms`. Use the same version of the
launcher and its policy in every process that shares a pool.

```sh
make crew-native
pool=$(mktemp -d "${TMPDIR:-/tmp}/crew.XXXXXXXX")
results=$(mktemp -d "${TMPDIR:-/tmp}/outputs.XXXXXXXX")
mkdir "$results/blue" "$results/green"
alpine_crew() { python3 -B tools/crew.py --root "$pool" "$@"; }
alpine_crew init --native-policy build/crew/admit --fair-ms 500 \
    --limit 2000,256000000,0,0,0,65536 --retained "$results"
alpine_crew run --need 2000,128000000,0,0,0,1024 --background --wait 10 \
    --output "$results/blue" -- python3 -B -c 'import os; print(os.environ["ALPINE_OUTPUT"])'
alpine_crew status
```

A second caller can target `green` in the same pool. Declare an existing
real output directory outside the pool with `--output` in either mode. The
worker gets its absolute path as `ALPINE_OUTPUT`. Equal paths, parents and
descendants exclude each other. Siblings remain independent. Crew does
not create or discard these folders. Include them under `--retained` to
charge their logical bytes. Keep the paths stable and avoid links, bind
aliases and other pools writing the same files. These are cooperative
claims on declared paths. Workers can still write elsewhere.

In a fair pool, `--fair-ms 0` protects eligible requests immediately.
`--background` gives way to foreground work until the grace period ends.
Use a positive `--wait` to keep a place. A zero wait tries once and can
grant a different caller its turn before returning 75. If available space
worsens during initial selection, Crew discards the stale choice. A caller
with time left can poll again. A zero-wait caller can therefore get 75
even when a fresh check would still fit. Waiting plus
active rows are bounded at 256. Workers run outside the lock.

1. The launcher locks a unique ticket. It stores time, output identity
   and requested resources. Commands and environment stay in the launcher.
2. Under one pool lock, a contender asks Blood which ticket to serve,
   checks live bytes and free space again and publishes a worker lease
   or renames another launcher's ticket into a charged grant. The inode
   lock survives that rename. No contender can spend the same opening.
3. Only the original launcher can pick up its grant. It rechecks the
   charged snapshot, deadline and output identity before exchanging the
   ticket for an inherited worker lease under the same lock. Extra
   retained data can revoke the grant with exit 75.
4. Expiry or cancellation releases priority. A dead launcher's unlocked
   ticket is recoverable on the next scan. A surviving worker keeps its
   lease. A paused launcher can hold a grant until its wait deadline.

`status` counts unclaimed tickets in `waiting` and includes `handoffs` in
`active` and `used` exactly once. `queued` identifies the ticket and
`start.wait_ms` measures local admission through worker launch. A fair
`blocked` event can report `queue`, `pool`, `queue-full`, `capacity-changed`
or `deadline`.
The wait deadline includes polling for the pool lock. Filesystem calls
and a policy invocation already in flight can still delay return.
No background scheduler runs. Another caller or a polling waiter must
request the next decision.

## Inspect admission contention

Add `--timing` to `run` to receive a final JSON `timing` event on stderr.
Times are cumulative wall nanoseconds for this launcher. They overlap.

| Field | Scope |
| --- | --- |
| `admission_ns` | From policy lookup through returning a lease or refusal, including retries and sleeps |
| `lock_wait_ns`, `lock_hold_ns` | Waiting for and holding the pool lock during admission |
| `serial_wait_ns`, `serial_hold_ns` | Classic mode's separate admission lock, including nested pool operations |
| `scan_ns`, `scans` | Time and count of queue, lease and scratch scans during admission |
| `policy_ns`, `policy_calls` | Native or one-shot invocation through result, including startup. Warm mode counts requests through replies |
| `bridge_starts`, `bridge_start_ns`, `bridge_stop_ns` | Linux Wasm policy starts, time to ready and separate warm shutdown time |
| `wait_reuses` | Repeated polls answered by an unchanged Blood wait |
| `worker_ns` | Spawning and supervising the child through exit, including any input delay |

The scan and policy times in fair mode are **inside** the pool hold.
Warm startup and shutdown are outside that lock.
Classic policy calls are inside the separate admission lock. Final cleanup
is outside the timed sections. The workload below also times useful work
inside the child, after any input delay.

### Load the Wasm policy once per launcher

On Linux, use `run --warm-wasm` in a fair pool initialized with `--policy`.
Use the same pool for ordinary and warm launchers. The flag belongs to
one command. It requires a pool without `--reuse-waits`. Classic and
native pools reject the flag. Ordinary launchers still start Node per call.

```sh
make crew
pool=$(mktemp -d "${TMPDIR:-/tmp}/crew.XXXXXXXX")
alpine_crew() { python3 -B tools/crew.py --root "$pool" "$@"; }
alpine_crew init --policy build/crew/crew.wasm --fair-ms 500 \
    --limit 2000,400000000,0,0,0,65536
alpine_crew run --warm-wasm --timing --wait 10 --need 1000,180000000,0,0,0,8192 \
    -- python3 -B -c 'print("admitted")'
```

The [launcher](../tools/crew_session.py) starts one private Node child
before taking the pool lock. Startup counts toward a positive wait
deadline. Submission order begins when a ticket enters the pool.
[Budget for one Node process per waiter](#budget-for-waiting-launchers-on-linux).
A single decision can still pay startup and shutdown costs.

The [bridge](../tools/crew-policy.mjs) instantiates the pinned Blood
module once. It overwrites the input for each new request. Each policy
call sends the current snapshot to Blood for selection or pickup.
Decision, validation and publication still use the pool lock. There is
no shared service. Use the trusted, stateless Crew policy. A different
module could retain mutable state between calls.

Each reply echoes a fresh request ID. Missing, out-of-order or malformed
replies fail closed. The launcher closes the pipe, checks child exit
and reaps the process before starting any worker. An abnormal exit
or trailing data prevents launch and releases the unused lease. A
dead launcher closes its pipe, so an idle bridge sees EOF. The bridge
never inherits a ticket, lease or pool lock. Protocol failures return
64, deadline expiry 75 and TERM cancellation 143. Each exchange also
has a ten-second safety timeout.

Run `make crew-session-test` for Linux lifecycle and changing-input tests.
Run `make crew-startup` to compare the two adapters on the same
[Seedlight trace](#reproduce-the-measurements). To reuse existing builds
instead, run these commands with absolute paths.

```sh
out="$PWD/build"
CREW_TEST_WARM=1 CREW_NATIVE= CREW_POLICY="$out/crew/crew.wasm" PYTHONPATH="$PWD/tests" \
    python3 -B -m unittest -v test_crew_session test_crew_late
python3 -B tests/crew-contention.py --wasm "$out/crew/crew.wasm" \
    --seedlight "$out/seedlight/seedlight.wasm" --compare-startup
```

#### Launcher startup measurements

Both modes call the same Blood code. The comparison changes
how long Node keeps the instance loaded. Both modes use zero grace and
make fresh decisions on every poll. Neither reuses wait answers.

On Linux, `bridge_starts` counts policy processes.
`bridge_start_ns` measures launch through instance readiness. The
one-shot bridge reports readiness after argument parsing and allocation
using the host monotonic clock. The warm launcher waits for a ready
reply before acquiring the lock. `bridge_stop_ns` measures separate
warm shutdown. One-shot `policy_ns` includes startup and process exit.
Warm `policy_ns` measures requests through replies. Both policy timers run
inside the lock. Compare batch times to account for all these costs.

Here are four alternating pairs on a shared Linux machine with the
final exit and reply checks. Each pair of values is **median / observed
maximum** in milliseconds except counts. Batch time runs from the
owner's submission through every launcher exit. Individual job waits
include launcher startup. Remaining times and counts sum the five
launchers in each batch before summarizing. The times overlap.

| Metric | Node per call | Warm launcher |
| --- | ---: | ---: |
| Whole batch | 3343.7 / 3370.8 | 2993.4 / 3074.9 |
| Late arrival wait | 780.1 / 1010 | 436.7 / 469.5 |
| Two-slot edit wait | 2465.4 / 2547.1 | 2118.3 / 2154.9 |
| Nested writer wait | 1928.7 / 1999 | 1872.5 / 1891.3 |
| Sibling wait | 717.5 / 830.1 | 620.1 / 647.8 |
| Owner wait | 336.1 / 465.4 | 369.1 / 416.7 |
| Pool lock wait | 1057.4 / 1299.8 | 15.5 / 31.2 |
| Pool lock hold | 1917.8 / 1979.8 | 295.9 / 302.2 |
| Scan time | 84.2 / 90.7 | 144.5 / 152.7 |
| Bridge startup | 1447.8 / 1500.4 | 271.3 / 292.6 |
| Policy calls including one-shot startup | 1770.9 / 1832 | 43.4 / 51.6 |
| Separate shutdown | 0 / 0 | 37.7 / 45 |
| Cut checks and result writes | 843.4 / 878 | 812.7 / 825.1 |
| Fresh decisions (count) | 23.5 / 25 | 42.5 / 43 |
| Node policy starts (count) | 23.5 / 25 | 5 / 5 |

| Round | Order as run | Batch ms | Late wait ms | Policy starts | Decisions |
| ---: | --- | ---: | ---: | ---: | ---: |
| 1 | Per call | 3360 | 1010 | 25 | 25 |
| 1 | Warm | 2926 | 439 | 5 | 43 |
| 2 | Warm | 3051 | 413 | 5 | 39 |
| 2 | Per call | 3371 | 629 | 20 | 20 |
| 3 | Per call | 3277 | 625 | 23 | 23 |
| 3 | Warm | 3075 | 470 | 5 | 42 |
| 4 | Warm | 2935 | 434 | 5 | 43 |
| 4 | Per call | 3327 | 931 | 24 | 24 |


Each batch completed five jobs on two slots. All 48 results for cuts
80, 88, 96, 108, 112 and 120 matched by cut, with 192 bytes of digests
retained per pool. The aggregate SHA-256 was
`900a1737cd093011e397b35e5de7b9d99d47ed5e636f70e0099b5a5f6389290d`.
The sibling started before the owner finished in every batch. The
nested writer waited. These are packet checks without rendering.

The warm batches and late waits were shorter in all four pairs.
The first job's median wait **rose** from 336 to 369 ms. Launchers
had time to poll more often, with 47.5 versus 30 median scans per
batch and more total scan time. The owner also waits for a scripted
input, and worker times vary. Four pairs on one shared host cannot
predict a speedup for other workloads. Keep this option for repeated
admission calls when there is memory for the waiting Node processes.

### Budget for waiting launchers on Linux

`make crew-memory` measures a private two-slot pool. It needs Linux
`/proc` access to its own children. The same probe can use existing modules.

```sh
out="$PWD/build"
python3 -B tests/crew-memory.py "$out/crew/crew.wasm" "$out/seedlight/seedlight.wasm"
```

A [standalone sampler](../tests/crew-memory.py) first measures a
launcher and its gate worker holding both slots. It submits one, two
or four real jobs. After every launcher reports that it is blocked,
the probe samples one second of waiting, then lets the worker exit.
The inputs, two-slot limit, zero promotion delay and release condition
match within each pair. Ordinary fair goes first in round one and warm
goes first in round two. Neither mode reuses a wait answer.

Task 0 is the [game replay](../tests/seedlight-wasm.mjs), including
120 simulation steps and the contact at tick 57. Tasks 84 and
108 are [film edits](../tests/seedlight-shot.mjs), each comparing 240
packets to cut 96. One waiter checks the game in round one and film
in round two. Two waiters check the game and cut 108. Four run both,
a second game check and cut 84. All read one immutable object.

#### What counts against memory

Read the memory arrays as **PSS, private and summed RSS in KiB**.
Linux `smaps_rollup` divides shared pages among their users for
proportional set size (PSS). Private is `Private_Clean` plus
`Private_Dirty`. Summed resident set size (RSS) counts a page in
each process mapping it. Sharing can change even when a process makes
no allocations. None of these numbers is a memory limit.

- `jobs_median` and `jobs_peak` cover the submitted launchers and
  their children, including transient Node processes. While blocked,
  **all of this is outside the workers' RAM requests**.
- `pool_median` and `pool_peak` also include the gate launcher and
  gate worker. `added` subtracts the holder-only median from the full
  blocked pool median. This captures changes in sharing with the gate.
- `outside_peak` includes all launchers and policy bridges, excluding
  worker PIDs from Crew's start events. `working_peak` covers submitted
  jobs only, during samples with at least one live Seedlight worker.
  The sampler itself, setup commands and unrelated processes are excluded.

`bridges` gives the median and largest observed policy process count.
The sampler enumerates the launchers' children before reading memory
and checks parent IDs. In this fixture only launchers spawn children.
Sum the readings within each sweep, then take the median and maximum
of each column separately. The target interval is 20 ms. Reads are
sequential. Short processes can escape a sweep. `gone` counts reads
lost to exits. Peaks are observed samples, never guaranteed ceilings.

#### Two paired rounds

These results used two CPU slots on a shared x86-64 Linux host with
Python 3.12.3 and Node 24.19.0. Memory columns are **MiB**. PSS,
private and RSS are medians for the waiting jobs alone. Added PSS
uses the gate baseline above. Wait peak and work peak are sampled
PSS for submitted jobs. Drain is the time in milliseconds from
releasing the gate through noticing the last exit, including polling.

| Round | Mode | Waiters | PSS | Private | RSS | Added PSS | Wait peak | Work peak | Drain ms |
| ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | fair | 1 | 13.9 | 13.5 | 18.5 | 13.7 | 38.5 | 44.1 | 243 |
| 1 | warm | 1 | 37.9 | 37.4 | 44.2 | 37.8 | 37.9 | 45.9 | 251 |
| 1 | fair | 2 | 37.8 | 37.0 | 48.8 | 37.6 | 52.8 | 76.0 | 409 |
| 1 | warm | 2 | 60.8 | 45.1 | 88.4 | 60.7 | 65.2 | 71.7 | 349 |
| 1 | fair | 4 | 68.6 | 67.3 | 89.4 | 68.3 | 79.1 | 100.9 | 732 |
| 1 | warm | 4 | 106.4 | 90.2 | 176.7 | 106.1 | 110.6 | 122.1 | 615 |
| 2 | warm | 1 | 37.9 | 37.4 | 44.2 | 37.8 | 37.9 | 49.1 | 309 |
| 2 | fair | 1 | 13.9 | 13.5 | 18.5 | 13.8 | 38.5 | 49.4 | 224 |
| 2 | warm | 2 | 60.8 | 45.1 | 88.3 | 60.6 | 63.6 | 77.3 | 433 |
| 2 | fair | 2 | 37.4 | 36.6 | 48.4 | 37.2 | 52.4 | 61.7 | 385 |
| 2 | warm | 4 | 106.4 | 90.3 | 176.8 | 106.2 | 110.3 | 121.3 | 502 |
| 2 | fair | 4 | 67.6 | 66.4 | 88.2 | 67.4 | 79.2 | 97.2 | 816 |

All 14 game replays passed across 12 batches. All 14 film digests
matched by cut. The two edits produced distinct digests. Each blocked
window had 50 sweeps. Thirteen process readings disappeared during
those 600 sweeps, all in ordinary fair mode. The gate alone used
about 17.8 MiB PSS. Ordinary launchers shared the lock so their
one-shot policy processes ran one at a time. Each warm waiter kept
its own Node process alive. At depth four the highest observed PSS
outside worker requests was 93.4 MiB in ordinary mode and 124.3 MiB
warm across all phases, including the gate launcher. Do not add
peaks from different sweeps.

Two further trials each queued a game and film job behind the gate.
Cancelling the game returned 143. The remaining film request expired
at its 2.6 s deadline with code 75. Neither worker started. Median
waiting PSS went from 40.2 to 13.9 MiB in ordinary mode and 60.8 to
40.6 MiB warm. After expiry only the gate tree remained. After every
trial, the standalone child subreaper found no descendants and Crew
reported zero active leases, waiters, handoffs and charges.

**Choosing a mode.** Keep ordinary admission for a single waiter
or when memory is tight. With two waiters the drain results split.
At four, warm admission added 38–39 MiB of median waiting PSS
over ordinary admission. Both four-job drains were shorter with
the warm option.
For a small queue that polls frequently, consider `--warm-wasm` if
you can budget for those processes alongside your workers. Check
[whole batches](#launcher-startup-measurements) on your workload.
Two rounds with controlled waits cannot establish a general cutoff
or predict costs for a large pool.

### Reuse unchanged waits

In a new private pool, add `--reuse-waits` alongside `init --fair-ms 0`
or any other promotion delay. Both classic retries and ordinary fair
pools retain their existing decision frequency.

Each launcher can remember **one wait**, exclusively for its pinned
policy. Every poll still scans. Reuse requires identical effective limits,
reserves, fixed charges, ordered rows, ticket identities and output
eligibility. A promotion of any waiting row, including a foreground job,
invalidates the answer. So do a clock regression, an incomplete scan
or a changed snapshot. This relies on [Crew's Blood selector](../examples/crew/queue.blood)
reading time only at promotion boundaries. Leave reuse off for a policy
with other time dependencies.

Grants are never reused. A fresh decision still runs under the lock
and a positive selection still requires a second scan. If retained usage
rises or free space falls during pickup, the launcher asks Blood once
more about the updated charges. An unsafe or repeatedly worsening result
returns 75. An expired fair request also returns 75 if its lease or
artifact lookup took it past the deadline before spawning. This guards
the decision to spawn. The OS controls when the child gets CPU time.

### Reproduce the measurements

Run `make crew-contention` on two available CPU slots. To use existing
binaries, run these from the source root with an absolute build directory.

```sh
out="$PWD/build"
python3 -B tests/crew-contention.py --native "$out/crew/admit" --seedlight "$out/seedlight/seedlight.wasm"
python3 -B tests/crew-contention.py --wasm "$out/crew/crew.wasm" --seedlight "$out/seedlight/seedlight.wasm"
node tests/crew-depth.mjs "$out/crew/admit" "$out/crew/crew.wasm"
```

[The Linux trace](../tests/crew-contention.py) rotates classic, fair and
fair with reuse over three rounds per adapter. Both fair modes use zero
grace. The Wasm adapter starts Node per policy call. Both adapters use the
same Seedlight Wasm film module for work. Omitting `--seedlight` selects
a smaller hash fixture, outside the measurements below.

After an owner starts, submit a writer in its subtree, a two-slot edit
at 150 ms and a sibling at 400 ms. Release 32,768 bytes of external
scratch at 950 ms, submit a late arrival at 1,100 ms and deliver the
owner's input at 1,600 ms. Only the owner waits on an input pipe. The
two-slot job checks two cuts concurrently. Its RAM request plus the
owner's exceeds the pool limit. The sibling can proceed when disk
pressure clears. This exercises more than pure CPU contention.

All **18 traces** on a shared Linux machine completed five jobs and six
distinct cuts apiece. All 108 cut results matched the first checked trace
by cut. Each [edit check](../tests/seedlight-shot.mjs) compares 240
packets against cut 96, verifying the expected camera changes and
unchanged scene data. The six digests retained **192 bytes** per pool.
Each trace shared one immutable input inode across workers. The sibling
started before the owner finished in all 18 traces. The nested writer
never overlapped the owner's work. These are packet checks without
rendering.

Each pair is the **median / observed maximum** of three runs, in ms
except counts. Aggregate metrics sum over the five launchers in a run
before summarizing. Concurrent work overlaps. Wall time runs from
first submission through launcher exits, excluding pool setup.

| Mode | Wall | Pool lock wait | Pool lock hold | Scan time | Policy incl. startup | Work inside workers |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Native classic | 3217 / 3276 | 0.1 / 0.1 | 81 / 87 | 69 / 74 | 34 / 48 | 786 / 817 |
| Native fair | 2957 / 2979 | 10.5 / 61.3 | 404 / 420 | 156 / 157 | 143 / 154 | 815 / 869 |
| Native reuse | 3033 / 3126 | 40.9 / 76.3 | 314 / 330 | 161 / 161 | 58 / 59 | 807 / 811 |
| Node classic | 3591 / 3596 | 0.1 / 0.2 | 85 / 86 | 69 / 72 | 828 / 839 | 750 / 783 |
| Node fair | 3258 / 3319 | 945.7 / 974.6 | 1858 / 1944 | 77 / 79 | 1727 / 1798 | 864 / 920 |
| Node reuse | 3334 / 3416 | 750.7 / 1107.8 | 1617 / 1837 | 102 / 103 | 1450 / 1678 | 853 / 859 |

| Mode | Policy calls | Reused waits | Nested wait | Two-slot wait | Sibling wait | Late wait |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Native classic | 11 / 12 | 0 / 0 | 2031 / 2155 | 2361 / 2390 | 625 / 683 | 390 / 441 |
| Native fair | 46 / 47 | 0 / 0 | 1907 / 1924 | 2147 / 2189 | 631 / 644 | 391 / 472 |
| Native reuse | 19 / 20 | 22 / 25 | 1880 / 1895 | 2155 / 2174 | 587 / 641 | 404 / 435 |
| Node classic | 12 / 12 | 0 / 0 | 2152 / 2683 | 2766 / 2788 | 745 / 751 | 635 / 640 |
| Node fair | 21 / 22 | 0 / 0 | 1956 / 2050 | 2401 / 2503 | 687 / 696 | 619 / 668 |
| Node reuse | 19 / 22 | 7 / 10 | 2003 / 2008 | 2447 / 2514 | 650 / 835 | 567 / 1030 |

Job waits include launcher startup through entry into the child.
In classic mode the additional serial lock contributed 1.3 / 4.1 ms of wait
and 115.7 / 137.5 ms of hold with native admission. With Node it contributed
194.4 / 304.8 ms of wait and 924.6 / 929.7 ms of hold.

Reuse reduced median fair lock hold for both adapters. **Ordinary fair
finished sooner at the median** by about 76 ms in both comparisons.
The worst observed late wait with Node increased from 668 to 1,030 ms
with reuse. Reuse saves process invocations on stable waits. It still
pays for scans and may poll more often. These are small samples with
controlled timing, insufficient to predict throughput or tail latency.

### Check synthetic queue depth

`make crew-depth` runs [synthetic snapshots](../tests/crew-depth.mjs),
including cancellation, nested outputs, safe backfill and changes in
RAM and retained bytes. The native process, Node bridge and loaded Wasm
export agreed through 256 rows and rejected 257. Only the backfill
case is timed below. Values are **median / maximum microseconds** for
five calls per depth. Process times include startup and standard I/O.
The loaded export uses prefilled memory after a warmup call.

| Rows | Native process | Node process | Loaded Wasm call |
| ---: | ---: | ---: | ---: |
| 16 | 5199 / 8256 | 69547 / 75318 | 36 / 3247 |
| 64 | 3407 / 3832 | 55820 / 61375 | 58 / 59 |
| 128 | 4395 / 4992 | 76107 / 77187 | 111 / 1209 |
| 255 | 5279 / 11262 | 76788 / 92652 | 141 / 305 |
| 256 | 5552 / 5687 | 76882 / 79733 | 197 / 279 |

These timings exclude locks, scans and workers. The default launcher
starts the bridge on each uncached Wasm call. No 256-process pool was run.

## Choose work at a job boundary

The [Blood selector](../examples/crew/queue.blood) is opt-in. It makes a
decision about a queue snapshot without starting jobs, acquiring locks or
executing a command. Run the native and Wasm
[replays](../tests/crew-fair.mjs) together with `make crew-fair-test`.
The tests advance a fake clock without sleeping.

Foreground work goes first until a background request reaches the caller's
grace period. Promoted jobs compete by original submission time. Equal
times within a class keep input order. The clock keeps running when a
request cannot use its output or needs a resource that is unavailable.

When an aged request fits except for CPU held by running jobs, Crew
protects the openings it needs. For example, a four-core request in a
six-core pool leaves a two-core allowance for other work. All running jobs
started since promotion count against that **same** allowance. Each
additional start must also fit beside the protected job in every other
dimension and use a different output. No running job is preempted.

A busy output, missing GPU, insufficient memory or disk, external block
or request larger than the pool after fixed charges cannot hold an opening.
Crew looks for the next eligible request instead. Cancel or refuse a
pending offer and select again at the same timestamp to release priority.
Forward progress depends on genuine blockers clearing, older workers
finishing and the caller offering each boundary to the selector.

### Submit a snapshot

Call `crew.choose(words)` from Blood or `crew_choose` with a slice of
nonnegative signed 64-bit integers in Wasm. For the native CLI use
`admit --choose` followed by decimal words. The Node bridge accepts
the same arguments with the Wasm module on stdin. Keep the six resource
columns in [launcher order](#use-the-launcher).

| Words | Meaning |
| --- | --- |
| 0–1 | Current monotonic time and promotion delay, both in milliseconds |
| 2–7 | Limits |
| 8–13 | Reserved headroom |
| 14–19 | Fixed usage including other teams' reservations and retained scratch |
| Each following group of 10 | State, timestamp, background flag, output key, six resource quantities |

Provide up to 256 rows. Use state 0 for waiting, 1 for running, 2 for
cancelled, 3 for refused and 4 for an external dependency. Use submission
time for waiting rows and actual start time for running rows. No future
times. Set the background flag to 0 or 1. Use the same positive key for
every alias of an exclusive output directory and 0 for independent
private outputs. A running row can represent a held output alone.
Charge resources just once, either as fixed usage or in running rows.

The result is a **one-based row number**, 0 to wait or −1 for invalid
input (native exit 64). Before starting the selected job, recheck
capacity, private limits and output ownership under the host lock.
Record each successful claim as running and refresh the snapshot before
selecting again. Keep cancelled running work charged until its owner
actually releases it. The host owns canonical paths, private directories,
live usage checks and enforcement.

For directory trees, use native `--choose-ranges` or prefix the Wasm
`crew_choose` input with **−11** before the header. In Blood call
`crew.choose_ranges` directly without the prefix. Each row gains a final
word. The old output key and this word now give the inclusive first and
last directory indices. Use 0 and 0 for no output. Sort unique paths by
component and assign indices from 1. The last index of a parent includes
all declared descendants. Overlap checks apply both to active owners
and to an aged request while CPU drains. The original ten-word form
still accepts exact 64-bit keys.

### Compare scheduling rules

These are synthetic minutes with a two-minute grace period. The control
calls the existing `crew_blocked` fit check in an unfavorable polling order
where the newest arrival tries first. Both runs use the same submissions,
service times, output exclusion and two-core limit. The control illustrates
a possible interleaving. It does not predict typical wait times.

| Trace | Target wait, control → fair | Longest other wait, control → fair | Last finish, control → fair | Completed by minute 18 in both runs |
| --- | ---: | ---: | ---: | ---: |
| Staggered one-core releases | 10 → 3 | 0 → 2 | 12 → 13 | 10 jobs, 23 core-minutes |
| Shorter output queue | 11 → 2 | 0 → 1 | 13 → 13 | 12 jobs, 13 core-minutes |
| Longer output queue | 14 → 2 | 0 → 1 | 16 → 16 | 15 jobs, 16 core-minutes |

The two-core job arrives at minute 1. Crew leaves one core idle from
minute 3 to 4 and starts the job at the second release. At minute 10
the control has completed eight jobs worth 19 core-minutes and the fair
run seven worth 17. Including work still in progress, they have used
20 and 19 core-minutes respectively. In the output traces one core stays
free. A new foreground request wins at minute 2 and the waiting background
request wins at minute 3 despite another arrival.

## Measure real processes

Run `make crew-mixed` with two available CPU slots on Linux. For the RAM
control use `python3 -B tests/crew-mixed.py "$PWD/build/crew/admit" --ram-blocker`.
Adjust the binary path for a custom `OUT`.

[The comparison](../tests/crew-mixed.py) starts one reader, a two-slot
request and three later one-slot readers. Five real workers per policy
hash six 128 KiB shards from one pinned input in each pool. The two-slot
worker uses two threads. The producer controls submission times and when
each worker gets its shard numbers on stdin. The fair pool uses zero
grace. Both modes request 64 MB of RAM per slot. CPU slots and memory
are declared reservations, separate from measured utilization.

One bounded native Linux run per condition on a shared machine gave these
**wall times in milliseconds**. Wait runs from submission through the
worker's first timestamp, including startup. Elapsed time runs from first
submission through all launcher exits. The last three waits are in
submission order.

| Pool RAM | Rule | Two-slot wait | Three later waits | Elapsed | Matching jobs | Retained bytes |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 256 MB | Classic | 2991 | 257 / 302 / 448 | 3562 | 5/5 | 192 |
| 256 MB | Fair | 2197 | 2119 / 1570 / 1241 | 3152 | 5/5 | 192 |
| 160 MB | Classic | 2989 | 262 / 313 / 479 | 3526 | 5/5 | 192 |
| 160 MB | Fair | 2881 | 269 / 336 / 440 | 3345 | 5/5 | 192 |

At 256 MB the older job took the next opening ahead of all three later
arrivals. They waited longer. At 160 MB the first reader left only 96 MB
available. The older job needed 128 MB, so other readers could proceed.
All pools ended with zero active and waiting jobs. Retained bytes are
the six checked digests at final inspection, before the fixture exits.
Timing varies with host load, startup and the controlled release schedule.
These observations establish the ordering and its costs for this trace.
They do not establish a general speed advantage.

## Use the launcher

Initialize once in an empty, owner-only, real directory. Use an absolute,
physical path without symlinks. Use only trusted modules and commands.
The following pool keeps half a core and 256 MB of RAM free for other work.

```sh
pool=$(mktemp -d "${TMPDIR:-/tmp}/crew.XXXXXXXX")
pool=$(cd "$pool" && pwd -P)
alpine_crew() { python3 -B tools/crew.py --root "$pool" "$@"; }
alpine_crew init --policy build/crew/crew.wasm \
    --limit 2500,1056000000,1,4000000000,500000000,1000000000 \
    --reserve 500,256000000,0,0,0,0 --min-free 2000000000
key=$(alpine_crew put build/seedlight/seedlight.wasm)
alpine_crew run --read "$key" --need 1000,160000000,0,0,0,65536 --wait 10 \
    -- node "$PWD/tests/seedlight-shot.mjs" --shared 108
alpine_crew status
```

Share the pool path and digest. A second agent can run the last two
commands with another cut. Supply absolute paths to scripts since each
worker starts in its own scratch directory. The six columns always mean
CPU millicores, working RAM bytes, GPU slots, VRAM bytes, shared write
bytes and private scratch bytes. A slot is a unit of concurrency agreed by
the team. One slot can mean exclusive use of a device. Set limits from the
host allowance and include subprocess peaks. Reserve room for the host,
coordination and work outside this pool. Set a free-space floor for the
pool filesystem in bytes. In-flight scratch reservations are conservatively
charged against current free space even if partially written.

- `run` normally returns the worker exit code. Invalid requests return 64. Busy
  requests return 75 immediately by default. `--wait` enables bounded
  backoff in seconds. Classic mode budgets retries, excluding time
  inside a contended lock or in-flight policy call. It has no FIFO guarantee.
- The launcher writes JSON events to stderr. Classic mode lists blocking
  dimensions or an occupied output in `reasons`. A child inherits its own stdout and stderr.
  Use `status` to read active counts and charged totals, including retained
  scratch. A retained event calls for owner inspection.
- `put` publishes a read-only SHA-256 snapshot. `--read` verifies it and
  supplies `ALPINE_ARTIFACT`. To edit just one file, use
  `alpine_crew edit "$key" "$new_path"` with a fresh destination in a private
  directory. Linked parents and occupied destinations are refused. Edit
  that private copy and publish the new digest separately. Keep the store
  private. Read-only mode is cooperative for processes of the same owner.
- `ALPINE_SCRATCH`, `TMPDIR`, `TMP` and `TEMP` point at disposable scratch.
  Keep its hidden ownership marker. Configure tool-specific caches explicitly.
  Put durable results outside scratch and verify them **before the worker
  exits**. No command collects the object store or removes source assets.

## Budget scratch per worker

The last field of `--need` is also the private job limit in bytes. For
pre-existing output, give `init` the optional `--retained "$kept"` flag
with a real directory outside the pool. Crew remeasures it on each scan
and never writes to it or collects it. Keep that directory in place.
Use separate trees for unrelated pools.

- **Reservation.** `status.scratch.reserved_bytes` sums active promises.
  A worker can read its own limit from `ALPINE_SCRATCH_BYTES`.
- **Measurement.** `status.scratch.active_bytes` and `retained_bytes` show
  sampled file lengths. `used[5]` charges retained bytes plus the larger
  of each live reservation and its measured bytes. A missing root, changed
  marker or incomplete walk appears in `scratch.incomplete` and blocks new
  admissions, even a zero-scratch request. The free-space floor applies too.
- **Response.** Each launcher checks its own directory at startup, after
  waits of up to 50 ms and after worker exit. A measured excess emits
  `overrun` with `limit_bytes` and `measured_bytes`. A failed walk emits
  `unmeasured`. Either stops that worker's process group if still running
  and returns **125**, even with spare pool capacity. `finish` reports
  the child `code`, launcher `result`, `scratch_peak_bytes` (highest
  launcher sample), `scratch_final_bytes` and `scratch_limit_bytes`.
  A failed final measurement has a null final value.

Only the launcher stops its own worker. Other processes charge what they
see at admission or status time. When a launcher dies the inherited lease
still protects and charges a surviving worker, but its watchdog is gone.

### Reject short bursts before writing

A temporary file can appear and disappear between samples. In one Linux
test an unguarded worker wrote and removed 809 bytes in under a millisecond.
Its reservation was 600 bytes, its sampled peak was zero and it exited
successfully. For cooperating Python producers, put Alpine's absolute
`tools` directory on the worker's `PYTHONPATH` and use the host helper
for every new file in the same scratch directory.

```python
from crew import write_scratch

try:
    tile = write_scratch("tile.bin", payload)  # payload is bytes
except BufferError:
    # No file was created. The scheduler can split the task.
    tile = None
```

The helper locks just this job's directory, measures, asks the pinned
Blood policy about the projected size, then creates a fresh file
exclusively. It refuses occupied names, subpaths and the owner marker.
A job must handle refusals. Two simultaneous 400-byte requests against
600 bytes admit one writer. Another 200 bytes fit. One more byte fails.
The lock covers cooperating calls through close. If a producer still
holds that lock after the worker exits, cleanup leaves the directory and
reservation in place. Other writers can bypass the lock. Use filesystem
quotas or an equivalent host boundary when arbitrary processes must never
exceed a byte limit.

Each walk counts regular file lengths once per device and inode within
that tree. Shared hard links in separate trees are charged in each.
Symlinks, directory sizes, allocation overhead, open unlinked data and
writes outside scratch are excluded. Files can change during a walk.

## Failure boundaries

The portable Blood function accepts 24 signed 64-bit words in four rows
of six. Pass limits, headroom, active charges and the request. A bit per
column identifies all shortages. A negative result rejects malformed data.
For Wasm the [Node bridge](../tools/crew-policy.mjs) uses BigInt to preserve byte
counts. Classic admission serializes policy calls separately from lease
inspection. Fair admission holds the pool lock through a decision and
its publication. Slow one-shot startup can delay other contenders.
Cooperating writers can also invoke the policy independently under
their own directory locks.
No broker or network service is required.

The worker inherits a locked descriptor. If the launcher dies, a live worker
still holds its reservation. After the final holder exits, the next admission,
completion or status check can reclaim it. Send TERM or INT to the launcher
to cancel its process group. Use foreground workers that preserve the lease
descriptor and wait for their children. Detached work and tools that close
the lease can escape this model. A crash during initial staging may leave an
unpublished draft requiring owner review.

Crew removes verified disposable scratch on success. Failed, cancelled
or orphaned jobs keep nonempty scratch, including zero-length results.
Inspect the reported lease and corresponding work directory before any
manual recovery. Obtain owner approval and verify all valuable outputs.
A released directory containing just its intact empty marker can be
collected on the next scan. Crew never automatically evicts retained
outputs to make room. A changed root, missing marker, nested mount or
excessive traversal blocks admission pending review. Linux checks mount
IDs through procfs. Each tree walk checks at most 4096 entries and limits
depth to 32. Use a trusted private pool without external edits to worker
directories. Upgrade launchers together while the pool is idle.

This first host has been tested on Linux. Only scratch is sampled per job.
It does not enforce OS quotas, sample live system utilization, isolate
hostile processes, select physical GPUs or meter persistent output.
Reserve the **combined** envelope through the host first. Include object
publication, immutable inputs, temporary staging and durable storage in
that outer budget. Keep bulk writes paused whenever required by the host.
See the [roadmap](roadmap.md) for native adapters and remaining work.
