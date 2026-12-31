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
runs the process and storage checks with native admission. On Linux the
original 17 checks also passed with Node absent from the command search path.
`make crew-native-demo` admits the four film checks using native Blood.
The checks themselves still use Node to load Seedlight.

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
  backoff in seconds. The wait budget applies to retries, excluding time
  inside a contended lock or in-flight policy call. No strict FIFO order.
- The launcher writes JSON events to stderr, including every blocking
  dimension in `reasons`. A child inherits its own stdout and stderr.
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
counts. The host serializes pool admissions separately from the lock for
publishing reservations and inspecting leases. Cooperating writers can
also invoke the policy independently under their own directory locks.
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
