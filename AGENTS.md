# Working on Alpine

Build one headless game engine and 3D authoring toolkit in Blood. An agent should be
able to edit one part of a game, run it and inspect the result while other agents
work on the same scene.

- Alpine is public. Keep secrets, local paths and private game assets, code and
  captures out of commits. Reproduce downstream bugs with a small public example.
- Write new engine code and repository tools in Blood. The
  [README](README.md) tracks the remaining C++ and Python. During migration,
  replay identical inputs through both implementations, compare state at each
  tick and preserve the [native interfaces](docs/embedding.md) used by games.
- Support a complete run from the command line without a window or editor.
  Report the inputs, seed and first failing tick so another agent can reproduce
  the problem.
- Update the example and its docs when you change a command, output field or
  file format.

## Work in parallel

- Give every independent edit or review one owner. Keep a queue of useful
  checks, reserve their **combined** peak with the host, and leave headroom
  for unrelated work. Use measured CPU time against the process quota,
  working memory and pressure, device utilization, VRAM and both disks.
  Respect the host's admission and storage rules even when a project fits.
- See [Crew](docs/crew.md) for local process reservations, private scratch
  and read-only, content-addressed inputs. Run `make crew-test` for changes
  to admission or storage and `make crew-demo` for serial vs concurrent
  film edits. Use `make crew-native-test` for changes to the native policy
  or its Wasm boundary. Check fair claims with `make crew-mixed` on two
  approved CPU slots. Separate fake time from real wait and report the cost
  to other jobs. Compare outputs before timings. Never run filler work or
  disguise contention as a performance result.
- Count retained data alongside new work. Test private job limits even when
  the pool fits. Report reservations, measured peaks and enforced limits
  separately. Preserve failed output for owner review. A polling interval
  cannot guarantee that short-lived files stay within budget.

- Check `git status` first. Agree on shared names, units and interfaces. Commit
  only your files. Remove your own worktree with `git worktree remove PATH`
  once its work is on main. Leave other agents’ worktrees and builds alone.
- Use a distinct `OUT` per concurrent job, such as `make OUT=build/rig atelier`,
  or a separate CMake `-B` directory. Reuse it between edits. Write previews and
  generated assets outside source directories.
- Keep TCP transport, seats and command acknowledgements in [net](blood/net), fixed steps
  and replay in [sim](blood/sim), transport-independent snapshot compression
  and recovery in [replica](blood/replica), and game-specific state, validation and
  visibility in the example. Use loopback port zero for concurrent tests.
- Reusable modeling, rigging, animation and rendering belong in
  [Atelier](blood/atelier). Use [kit](blood/kit) for measured solid assemblies. Keep game rules, art and tuning in `examples/<game>/`.
  Make discovers each example’s `scene.mk` automatically.
- Split assets into `*.part.json` files. Give each joint, track, mesh and
  material one owner. Resolve references by name. Report both files on a
  conflict. Check that reversing assembly order gives the same result and a
  failed edit preserves the last good output. See [Beacon](docs/beacon.md)
  and [parallel gameplay rules](docs/features.md).

## Check your change

Run from the repository root with GNU Make 4.3+, Bash and Blood 0.0.25.
Use a `TMPDIR` that supports private directories. See the [build notes](docs/embedding.md)
for native dependencies. Pick the checks that cover your change.

| Changed area | Check |
| --- | --- |
| [Seedlight in a browser](docs/seedlight.md) | `make seedlight-wasm` for the linked exports, then `node tests/seedlight-browser.cjs` with an existing Playwright Chromium for live input, drawing and sound. Use the [hardware check](docs/seedlight.md) for rendered edits |
| [Playable buildings](docs/lantern.md) | `make lantern-test` for swept collision and glass, `make lantern-proof` for edits, `make lantern` for the replay and `make lantern-play` for controls |
| [Prisms and sloping joints](docs/eaves.md) | `make eaves-test` for geometry and shading, `make eaves-proof` for local edits and fit, `make eaves-draft` for a preview, `make eaves-capture` for motion |
| [Modular buildings](docs/workshop.md) | `make workshop-test` for geometry and ray queries, `make workshop-proof` for independent edits and failed joins, `make workshop-draft` to preview, `make workshop-capture` for motion |
| [Doorway lighting](docs/dial.md) | `make dial-test dial` for local highlights, occlusion, outdoor parity and transition checks. Use `make dial-capture` for the walk |
| [Thin windows](docs/pane.md) | `make pane-test` for shading, `make pane` for light and visibility controls, `make pane-capture` for the moving comparison |
| [Material transfer](docs/nook.md#check-the-files-going-into-a-renderer) | `make transfer-test` for byte checks and color decoding, `make nook-transfer` for the actual wood maps |
| [Repeating finishes](docs/nook.md) | `make nook-test` for wrap and motion, `make nook-compare` for six-metre panels, `make nook` for two lighting angles and `make nook-capture` for the window sweep |
| [Stylized surface shading and maps](docs/glint.md) | `make glint-test` for lighting, detail and color space, `make glint` for the gallery, `make glint-wood` for one material and `make glint-capture` for the moving camera |
| [Gameplay cameras and directional shadows](docs/camera.md) | `make atelier-test` for projection, depth, clipping and light visibility |
| Asset library, sockets or gear | `make atelier-test` for quick edits, then `make beacon beacon-kits` |
| [Face landmarks](docs/face.md) and [JSON takes](docs/facecheck.md) | `make facecheck-test facecheck` for point targets, paired skin evaluations, [painted iris drift](docs/iris.md) and normalized eyelid travel via files or stdin. Use `make atelier-test` for rigid head motion and drift |
| [Skin weight diagnostics](docs/validation.md) | `make atelier-test` for invalid parts, then `make piper` for a multi-part model |
| [Animation track validation](docs/tracks.md) and [sampled keys](docs/key-edit.md) | `make atelier-test` for key order and edit equivalence, then `make beacon` for a complete character |
| [Spawn selection](docs/spawn.md) | `make sim-test` for order, occupancy, ties and coordinate limits |
| [Rollback effects](docs/events.md) | `make sim-test` checks event order, identities, limits and repeat corrections |
| [Foot placement across rigs](docs/footing.md) | `make footing-test` for markers, rolling targets and stance medians, `make footing` for two rigs and injected contact faults, `make stride-footing` for a baked character |
| [Leg posing and garment motion](docs/stride.md) | `make stride-test` for leg and ribbon helpers, `make stride` for the full motion check, `make stride-capture` for the comparison clip |
| Skinning, seams or motion | `make piper` and `make piper-section` |
| [Metal frame data](docs/metal.md) | `make pennant-test pennant` for CPU checks, then `make pennant-metal` on an isolated Mac for GPU readback |
| [Streaming shadow and lit passes](docs/runner.md#stream-two-passes) | `make runner-test runner-ground` on CPU. Use `make runner-ground-metal` for the separate two-pass hardware check |
| [Gameplay sound effects](docs/audio.md) | `make taps-test taps` for mixer tests and a one-second stereo PCM fixture |
| [Directional light projection and moving casters](docs/camera.md#sharing-a-light-projection) | `make runner-test runner-light` for the CPU reference and four captures |
| [Indexed draw lists and frame slots](docs/runner.md#stream-indexed-sections) | `make runner-test runner-stream` for CPU checks. Use `make runner-stream-metal` for the separate three-slot hardware check |
| [Packed character skinning](docs/runner.md) | `make runner-test runner` for CPU conformance or `make runner-cycle` for all 24 frames. Use `make runner-metal` for four GPU captures and a fifth draw with modified inputs on an isolated Mac |
| [Fixed steps, history or input correction](docs/simulation.md) | `make sim-test` during edits, then `make parity` against native Orbit |
| [Multiplayer](docs/multiplayer.md), transport or game views | `make multiplayer-test` for room and wire tests, `make multiplayer` for the separate-process demo |
| [Prediction and interpolation](docs/prediction.md) | `make multiplayer-test` for deterministic replay, `make multiplayer-latency` for timed clients, `make multiplayer-capture` for a replay and `make auction` for a second game |
| [UDP loopback](docs/live.md) | `make replication-live-test` for the schedule and packet tests, `make replication-live` for wall time, byte counts and per-player checks across 13 processes |
| [Remote snapshot sampling](docs/playout.md) | `make replica-test` for visibility and expiry, `make replication-playout` for loss and jitter |
| [Redundant inputs](docs/commands.md) | `make replica-test` for packet handling, `make replication-inputs` for release recovery and explicit skips, `make replication-radio` for [two UDP sockets](docs/radio.md), `make replication-tail` for the final release across a round reset |
| [Snapshot replication](docs/replication.md) | `make replica-test` for packet checks, `make replication-test` for game views, `make replication` for the 12-player traffic and recovery trial and `make replication-budget` for a 48-byte limit |
| [Native client handles](docs/native-client.md) | `make native-client` links the generated C ABI and exercises simultaneous clients, correction, reset and rejoin |
| Crosswind game, replay or bundle | `make crosswind` for every single-input delay, `make crosswind-recovery` for the comparison clip |
| Native simulation, collision or rasterizer | `make core` |
| [Compiler call comparison](docs/callcheck.md) | `make callcheck-test callcheck` for Linux x86-64 Blood and Clang export layouts with LLVM 18 |
| [Ordered recovery](docs/embedding.md#recover-an-ordered-event) | `make dispatch-test dispatch dispatch-binding-test` for staged results, FIFO retry, original ticks and wrong-wrapper rejection |
| [Native Blood calls](docs/embedding.md#choose-how-to-handle-a-blood-trap) | `make blood-call` for trap recovery and `make parcel-test parcel` for fixed array layout and calls |
| [Shared collision queries](docs/queries.md) | `make queries-test queries core` for Blood, concurrent readers and native parity |
| Orbit rules or native bindings | `make rules` during edits, then `make test` |
| Feature ownership and composition | `make plan`, `make relay` and `make demo` |
| 3D traversal or character movement | `make tideway` or `make skyferry` |
| Installed SDK or CMake integration | `bash tools/consumer-test.sh` |

Build once. For data edits, rerun just the preview and the checks. These commands
render the lantern at tick 60 and check its transfer across 131 frames.

```sh
make atelier
tool=build/atelier/atelier
"$tool" preview examples/beacon/parts build/atelier/look.ppm 60 18
"$tool" audit examples/beacon/parts 131
```

- Keep a regression test that fails on the old behavior.
- For [Piper](docs/piper.md), `measure`
  determines whether the fit passes. `section` can render a failing pose.
  For [Crosswind](docs/crosswind.md), a valid losing run exits zero. Check
  `complete` and `first_miss`.
- Inspect real frames for visual changes and a full clip for motion. Compare
  the same camera and ticks before and after. `make screenshot-test` checks
  committed images. `make screenshots` regenerates them.
- Report performance with the machine, workload and median edit-to-preview
  time. Separate compile time from warm edits. Verify which unrelated inputs
  and outputs stayed untouched.

## Writing Blood

Follow the [Blood style guide](https://github.com/anomalyco/blood/blob/HEAD/docs/style.md).
Check the installed API with `blood map` and `blood show`.

- Use searchable domain names and explicit units such as `yaw_degrees` and
  `edit_us`. Prefer the standard library and typed errors.
- Borrow by default. Use `move` to transfer ownership and `.clone()` for a
  second owner.
- Advance simulation on fixed ticks. Sampling a pose or rendering a frame
  must leave simulation state and replay results unchanged.
- Reserve stdout for the requested report or byte stream. Send diagnostics to
  stderr. Identify invalid inputs by file, part and field where available.

## Sharing disk space

- Leads pass these rules on to every helper. Check the host's volume budget
  before large jobs and during long ones. Allow for concurrent builds, temporary
  files and captures. Defer large writes if the host reports low space.
- Link immutable game inputs into new task directories one file at a time.
  Never write through a hard link, symlink or linked parent directory. Before
  editing, privately copy only the file that will change and atomically replace
  the local link with that copy. Generators must follow the same rule.
- Save and verify the selected outputs in a durable location. Once no job or
  reference needs the working directory, remove your own finished task folder.
  Respect active cleanup holds. Keep sources, final artwork, releases, saves,
  unique work, and any directory in use by another agent.

## Games and films have equal priority

Follow the [engine roadmap](docs/roadmap.md). Keep its owners, gaps, tests
and evidence current as capabilities change.

- Build a full modern engine for native macOS, Linux, Windows and other
  targets, and for games running locally in a real browser without a game
  server. Share Blood gameplay and scene code. Verify each host separately
  with live input, hardware presentation, audio, saves and replay.
- Make complete original 3D animated shorts possible entirely in Alpine
  code, from modeling and rigging through acting, lighting, editing, sound
  and final frames. No mandatory external editor or opaque source assets.
- Share models, animation sampling and render inputs across both paths.
  The [Seedlight](examples/seedlight) tests start with `make atelier-test`,
  `make seedlight-test` and `make seedlight-inspect`. Test seeks and edits
  against untouched shots and report first differences by stable ID.
- Name non-Blood dependencies and remaining gaps. Track planned, built,
  executed and reviewed work separately. Require real target runs before
  claiming platform support and real motion before claiming visual parity.
