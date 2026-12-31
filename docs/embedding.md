# Pin Alpine in a native host

Record a full tested commit in the host's dependency lock or submodule. Keep the checkout read-only. Use a separate binary directory for each agent, target toolchain and concurrently running configuration. One checkout can serve all of them.

## CMake 3.20 or newer

For a submodule pinned at `vendor/alpine`, add these lines after defining the host target.

```cmake
add_subdirectory(vendor/alpine EXCLUDE_FROM_ALL)
target_link_libraries(host PRIVATE Alpine::Core)
```

Alternatively, pass the locked Git SHA as `ALPINE_REVISION` in the parent project and replace the first line with this block.

```cmake
include(FetchContent)
if(NOT ALPINE_REVISION MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "Supply the full Alpine commit ID")
endif()
string(LENGTH "${ALPINE_REVISION}" revision_length)
if(NOT revision_length EQUAL 40)
    message(FATAL_ERROR "Expected a 40-character commit ID")
endif()
FetchContent_Declare(alpine
    GIT_REPOSITORY https://github.com/851-labs/alpine.git
    GIT_TAG "${ALPINE_REVISION}")
FetchContent_MakeAvailable(alpine)
```

For an offline SDK, run these commands from the pinned checkout.

```sh
cmake -S . -B build/sdk
cmake --install build/sdk --prefix "$PWD/build/prefix"
```

Set the host's `CMAKE_PREFIX_PATH` to the installed prefix, then use `find_package(Alpine CONFIG REQUIRED)` and the same link line. The installed tree can move. For other build systems, expose `include/` and enable C++17. The core headers have no graphics, Blood, or platform link dependencies.

## Add a Blood package

For per-client prediction and staged command replay, use the [native client library](native-client.md). Its generated C header takes opaque caller-owned storage and plain data.

```cmake
alpine_add_blood(motion_rt rules/motion)
target_link_libraries(host PRIVATE motion_rt)
```

Include `<motion_rt.h>`. The target owns its generated include path and release archive under the calling binary directory's `alpine-blood/motion_rt/`. Use a distinct lowercase target per package, unique exported C names, and a separate folder per team. Only the team owning a package needs to edit its Blood files. Source additions and removals are tracked. Dependencies outside the package directory require explicit host build rules.

The optional helper needs Bash, Blood 0.0.25 and a native static archive target supported by that compiler. Select the compiler with `-DALPINE_BLOOD=/absolute/path/to/blood`. For cross builds set the CMake variable `ALPINE_BLOOD_TARGET` to the matching Blood target. For platforms with a separate rules toolchain, link that toolchain's outputs directly alongside `Alpine::Core`. The X11 example is Linux-specific. The consumer test covers Linux GCC and Clang.

## Keep jobs independent

- Set `TMPDIR` to an existing directory supporting private permissions. Each tool creates and removes its own child there. On shared filesystems that force public modes, select a private local temporary directory before building.
- Use `make OUT=build/agent-a test` for the Make workflow. Use a different OUT per simultaneous job and avoid spaces in Make output names. For CMake, use distinct `-B` paths. Reuse each job's directory for incremental builds.
- Run `SECOND_CXX=clang++ bash tools/consumer-test.sh` with Ninja to test two consumers at once. It runs the embedded and relocated SDK forms, links two Blood packages in each, replays the same simulation, checks unchanged rebuilds, and verifies temporary cleanup.

## Choose how to handle a Blood trap

Use the generated C function directly when the host owns recovery. A refused
entry returns a zero sentinel. A successful export can also return zero.
Read the **matching runtime's** trap code immediately on the calling thread,
before any other Blood call. C++17 hosts can use the header-only
[`try_blood`](../include/alpine/blood.hpp) helper. It needs no exceptions.

```cpp
#include <alpine/blood.hpp>
#include <alpine_collision.h>

const auto result = alpine::try_blood<alpine_collision_last_trap_code>(
    alpine_collision_floor, 0.5, -1.0, 0.5, 0.0, 0.0);
if (!result) {
    // Record result.trap and discard this call's output.
} else {
    // result.value == 0.0 here. Contact at the start is a valid hit.
}
```

A true result means there was no runtime trap. Still interpret normal
refusals using the export's own contract. The helper also accepts functions
returning records or `void`. For `void` only `trap` is present. Saved codes
survive later calls. No mutable state is rolled back. If the host must
discard a tick, use scratch state and commit only after success.

In C, store the return value, then store the result of the matching
`*_last_trap_code()` on the next line. For a library without a runtime
prefix the function is `blood_last_trap_code`. If a message is needed, copy
`*_last_trap_msg()` before reentering Blood.

Keep the raw generated header available. A wrapper that throws on every trap
removes the call site's choice. Give the throwing wrapper a separate name or
bind the raw function pointer before defining a wrapper macro. Never pass a
throwing wrapper to `try_blood`, which is `noexcept`.

### Bind before applying a wrapper policy

An object-like macro replaces even `&export_name`. Passing the resulting
throwing function to `try_blood` can terminate the process if it throws.
Its C++ type may be identical to the raw pointer's. Bind each export
immediately after including the generated header and before any macros.

```cpp
inline constexpr auto shift =
    alpine::bind_blood<parcel_rt_last_trap_code>(&alpine_parcel_shift);
// The host may define its checked aliases after this point.
auto result = shift(&packet);
```

Use a separate stable name such as `shift` at the call site. Token pasting
through a second macro may expand the export name first. For a legacy
throwing wrapper, add an extra defaulted tag parameter. Ordinary calls
still work, but its function pointer now requires the tag. See
[Dispatch](../examples/dispatch/authority.cpp) and run
`make dispatch-test dispatch dispatch-binding-test` for the positive
example and a compile-only rejection. A same-signature wrapper cannot be
detected automatically. Keep both the raw export and runtime accessor
free of throwing wrappers.

### Recover an ordered event

Dispatch gives each authority its own queue. Keep the complete input,
ID and original tick in order. Copy the value state into a private candidate,
call each export against it and check each trap immediately. Publish and
remove the event only after the last call succeeds. A legitimate zero award
during a cooldown still consumes an event. A sequence refusal needs an
explicit host decision. Retrying malformed input forever can block play.

On a recoverable trap, stop processing that queue for the tick. Next tick
retry its front before later inputs. Using the new tick for the old event
changes the cooldown. The example traps each export independently, including
a failure after the balance changed in scratch. Both paths catch up with a
clean run one tick later. In production bound the queue and the retry budget,
apply backpressure and isolate an authority on persistent failure.

A shallow copy of a pointer still aliases live state. Stage all writable
buffers separately and defer irreversible effects until commit. This pattern
assumes pure rules and one owner for the state. It cannot undo I/O, shared
writes, or a process crash.

Run `make blood-call` to check a real entry trap, another thread's call,
a normal refusal and a valid zero. The test passes a null pointer with a
nonzero length only to exercise the generated slice guard.

## Check a record with fixed arrays

Run `make parcel-test parcel` to link [Parcel](../examples/parcel/main.blood)
with a [native caller](../tests/parcel.cpp). The example rotates three
records and four signed integers across the C boundary by value and via
a mutable pointer. All fields are checked after each of 12 rotations.
The host reports record size, alignment, field offsets and strides in bytes.

Use `decltype(Record::field)` to check the declared array type including its
extent. An array passed to a function can decay to a pointer. Check each
element record too. Replacing three eight-byte slots and four integers
with two slots and six integers preserves the 48-byte total while moving
the integer array from byte 32 to 24. Parcel rejects both incorrect counts
and the wrong offset during host compilation.

These checks exercise the generated header and the linked target. They
do not describe hidden return pointers, register allocation or compiler
lowering on another platform. Rebuild the pair and run the probe on
each target that consumes the ABI.

For a machine-readable comparison of lowered signatures on Linux x86-64,
see [Callcheck](callcheck.md). The optional LLVM adapter stays out of games.
