# Animation track keys

For a single-frame correction between existing keys, [make a sampled tick
editable](key-edit.md) without changing playback at other ticks.

Each joint track needs at least one key. Ticks must increase strictly in
array order. The first tick may be later than zero. A single key holds
its pose for the whole animation.

This valid `wave.part.json` can use a wrist joint defined in another part.

```json
{"tracks":[{"joint":"wrist","keys":[{"tick":0},{"tick":8},{"tick":12}]}]}
```

Changing the last tick to 8 gives two keys at the same tick.

```json
{"tracks":[{"joint":"wrist","keys":[{"tick":0},{"tick":8},{"tick":8}]}]}
```

Atelier checks the keys when it loads the part. Key indices start at zero,
so key 2 is the third entry.

```text
wave.part.json: track wrist key 2 tick 8 must be greater than previous tick 8
```

Merge the two poses into one key or give the last key a later tick.
Validation of an in-memory asset uses `asset` in place of the file path.
