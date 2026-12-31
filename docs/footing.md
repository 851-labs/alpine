# Check foot placement from any rig

Run from a checkout with Blood 0.0.25, GNU Make and Bash.

```sh
make footing
tool=build/footing/footing
"$tool" emit compact-pivot | "$tool" check -
"$tool" check run.json turn.json landing.json
```

Build once with `make footing-build` if the example is unnecessary.
Use `make footing-test` for unit tests. The executable reads poses and
prints measurements. It leaves the input untouched. No mesh, texture,
skeleton naming convention or editor is required.

## Export the minimum

Write one JSON file per take. Here the coordinates and limits are metres.
A planted marker travels with a platform, then lifts into free motion.

```json
{
  "version": 1,
  "name": "platform",
  "limits": {"slide": 0.01, "hover": 0.01, "sink": 0.01, "correction": 0.04},
  "samples": [
    {"tick": 0, "foot": "left", "mode": "plant", "point": [0,0,0], "target": [0,0,0], "raw": [0,0.01,0]},
    {"tick": 1, "foot": "left", "mode": "plant", "point": [0.2,0,0], "target": [0.2,0,0], "raw": [0.2,0.01,0]},
    {"tick": 2, "foot": "left", "mode": "free", "point": [0.3,0.1,0], "raw": [0.3,0.1,0]}
  ]
}
```

1. Transform a local point on the sole, toe or heel through the evaluated
   joint and actor transforms. Include locomotion and root motion exactly
   once. For an in-place run, move the ground reference with the belt.
   Export the result as `point`. Use a stable `foot` name for each marker.
2. Derive `target` from the intended contact. For a stationary plant use
   the touchdown anchor. For a moving support, store the anchor in support
   space and transform it back each tick. Deriving a new target from the
   solved point every tick would hide drift.
3. Use one space and distance unit throughout. Supply an outward surface
   `normal` for slopes or alternate up axes. The checker normalizes it.
   The default is [0,1,0]. Sort samples by nondecreasing integer tick.
   A marker can appear only once per tick.
4. To measure correction, record `raw` at the same tick and marker before
   the adjustment. Set `limits.correction` to the largest allowed change.
   Without paired poses, omit that limit. The report then shows zero
   correction checks. No conclusion about overcorrection is possible.

### Match live and replay samples

Keep `tick` as the frame index for a replay. Add an optional `source_tick`
to each marker to record the simulation tick that supplied the pose. For
example, replay frames 3 and 4 can both carry `"source_tick":80`. Use the
same simulation clock in the live export. Only `tick` controls ordering,
marker uniqueness and stance boundaries.

When any sample supplies `source_tick`, each metric in `check` and in the
`report` of `profile` includes `source_tick` for the worst sample and
`first_source_tick` for the first failure. Each comes from the exact
`tick` and `foot` pair. A missing sample clock or absent event gives
`null`. Zero is a valid clock value. Use unsigned 64-bit integers. Omit
the field throughout to retain the original report format.

### Declare intent explicitly

| Mode | Checks | Example |
| --- | --- | --- |
| `plant` | Tangential distance to target, hover and sink | Support foot in a run or the toe at the center of a turn |
| `slide` | Hover and sink only | A heel sweeping a deliberate arc on the ground |
| `free` | No contact test, target optional | Swing, airborne jump or a heel lifted during a pivot |

An enabled correction limit applies to every mode, including free
movement. It compares the solved and unadjusted positions **at the same
tick**. Large intended travel between frames is unrestricted. During
a jump, mark the actual liftoff and landing contacts explicitly. Include
the compression after landing. Use a separate marker if the contact
changes from toe to heel, or carry the target across the sole as below.

### Allow the sole to roll

Keep the same marker name throughout the stance. Seed the target at
touchdown, then apply the support's motion. Evaluate **both** the old
contact point and the new one in the **current** boot pose. Carry only
the difference parallel to the ground into the next target.

```blood
let previous_now=boot.point(old_local)
let current_now=boot.point(new_local)
target=stance.carry(target,previous_now,current_now,normal)?
```

Export `current_now` as the plant point and save `new_local` for the
next tick. Using last tick's world point for `previous_now` would carry
the character's translation into the target and hide real drag. Reset
on a new touchdown. The [moving slope test](../blood/stance/roll_tests.blood)
switches contact twice. A fixed marker would report 200 mm of false slide.
The carried reference removes it and still detects injected 25 mm drag
or 15 mm lift. The game chooses contact intent and local markers. No
correction is applied by this helper.

### Find a single bad stance

```sh
tool=build/footing/footing
"$tool" emit compact-run | "$tool" profile -
"$tool" profile run.json turn.json landing.json
```

`profile` takes the same input and exit codes as `check`. Each line has
the unchanged `report`, `typical` medians over all planted samples and a
`stances` array in first-sample order. Each stance identifies a foot,
inclusive tick range and count. Its slide, hover and sink metrics each
include median, worst and number over the corresponding limit. An even
number of samples uses the mean of the middle two. A gap or nonplant
tick ends that foot's stance. Intentional slides still count toward
the original hover and sink checks. They do not enter plant medians.
With no plants, `typical` is null and `stances` is empty.

The Blood equivalents are [stance.profile](../blood/stance/profile.blood)
and [stance.carry](../blood/stance/roll.blood). Add both `stance` and
`atelier` to the calling package's dependencies.

## Interpret the report

`check` writes one JSON object per file. Exit 0 means every take passed,
1 means a metric exceeded its limit, and 2 means invalid input or I/O.
Use `-` to read one take from standard input. A take must include at
least one ground sample. The checker does not infer missing samples or
guess the character's stance schedule. Check the coverage counts against
the intended take. The CLI rejects duplicate or unknown fields on the
take, its limits and each sample. For example, spelling `correction` as
`corection` would otherwise turn off the correction check. Keep extra
exporter metadata outside the take.

For displacement `d = point - target` and unit normal `n`, hover is the
positive part of `dot(d,n)` and sink is the opposite part. Slide measures
the length of the remaining tangent vector. Each metric includes the
number checked, failures, first failing tick and marker, and worst value
with its tick and marker. Read first-failure fields only when `failed > 0`.
Limits are inclusive. Use authored tolerances appropriate to your units.

Use [the Blood API](../blood/atelier/contacts.blood) directly with
`take.check()?` for a loaded `atelier.ContactTake`. The
[fixture exporter](../examples/footing/fixtures.blood) transforms local
sole markers using `Asset.pose` and `Pose.point` before and after a small
pelvis correction. It produces two original rigs with different link
lengths and marker offsets. Each has a run, a 90-degree pivot and a jump
with landing. `make footing` requires all six clean takes to pass and
reproduces four failures by changing individual measurements. Run
`make stride-footing` for an [export from a complete baked character](stride.md#send-the-baked-poses-through-footing).

See [suggesting plant windows](spans.md) to find stable intervals in sampled heel and toe motion before marking intent.
