# Persistent native prediction handles

Run `make native-client` with Blood 0.0.25, GNU Make 4.3+, Bash and a C++17 compiler. This builds a [Blood library](../blood/client), links its generated C interface into a [native client test](../tests/client.cpp) and prints one JSON result. No socket, service or display is required. Use `make native-client-build` for just `build/client/alpine_client.h` and `alpine_client.a`.

## Adopt one client

Give each client one zeroed `uint64_t` array of the size returned by `alpine_client_words`. Keep it alive until leave. This array is the opaque handle. The caller owns its memory. Alpine keeps no pointer to it or global client registry. The game owns input encoding, movement queries, the rule and network transport. Alpine owns the command window and the live and staged states.

This C example records a single step of a meter. In a game, keep the array across calls and substitute your rule for the addition.

```c
#include "alpine_client.h"
#include <stdlib.h>

int main(void) {
    uint64_t s = 5, input = 2, after = s + input, current = 0;
    size_t n = alpine_client_words(120, 1, 1);
    uint64_t *h = calloc(n, sizeof *h);
    if (!n || !h) return 1;
    int ok = alpine_client_create(h, n, 7, 120, 1, 0, &s, 1)
          && alpine_client_step(h, n, 7, 0, 1, &input, 1, &after, 1)
          && alpine_client_read(h, n, 7, 0, &current, 1)
          && current == 7;
    int closed = alpine_client_destroy(h, n, 7);
    free(h);
    return !(ok && closed);
}
```

For CMake, pin the source as in [embedding](embedding.md), then call `alpine_add_blood(alpine_client vendor/alpine/blood/client)` and link your target with `target_link_libraries(host PRIVATE alpine_client)`. Rebuild the archive and generated header together for each toolchain.

## Correct a command

All slices are pointer and length pairs measured in 64-bit words. Use distinct buffers for mutable outputs. Each operation takes the handle slice and the local session number first. Use a fresh nonzero number for each lifetime in the same storage. Every call except `words` and `next` returns 1 for success or 0 for refusal. On zero check `alpine_client_last_trap_code()` immediately on the calling thread. See the generated header for the runtime hooks.

1. At join call `create` with capacity, input width, completed command count and initial state. Supply the same dimensions used for `words(capacity, state_width, input_width)`. Read branch 0 for live state. Compute one step and pass branch 0, the next command number, input and resulting state to `step`.
2. On authority for completed command N, call `rebase` with N and the snapshot. N may jump across several commands if the authority processed or deliberately skipped the entire prefix. Server frames and client commands have independent clocks. Check snapshot freshness in the host. If N is outside the retained window, obtain a fresh baseline.
3. Call `next` with an input-sized output. On 1, read branch 1, recompute movement and contact with the staged state, and call `step` on branch 1 with the next command number, revised input and resulting state. Repeat in live order. The same input remains available until a successful step. On 0, stop and check the error.
4. On 2 from `next`, call `commit` and install staged host movement. This also covers N equal to the present. Until commit, branch 0 remains readable and frozen. If anything fails, `cancel` and discard staged host movement. An incomplete commit is refused.
5. On round or seat change use `reset` with the old session, fresh session, completed count and a new state. It discards both histories. On leave call `destroy` before releasing storage. The old session cannot mutate a rejoined client with a fresh number.

`info` writes four words in order, oldest retained command boundary, present, staging flag and staged cursor (present when idle). `step` accepts exactly the cursor plus one. Use one owner per handle and serialize its calls. Separate clients may operate in parallel. Keep handles private to the process and library version. Never transmit their storage.

Capacity is 1 to 65,536 commands. State and input each occupy 1 to 4,096 words. The total cannot exceed 4,194,304 words. Invalid dimensions return zero from `words`. The two fixed buffers allow commit without copying live history. Only the current state and retained commands are stored per branch. For typed Blood histories with arbitrary intermediate state reads, use [incremental replay](replay.md).
