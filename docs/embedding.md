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
