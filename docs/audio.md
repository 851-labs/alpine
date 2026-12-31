# Mix gameplay sound effects headlessly

Run `make taps-test taps`. [Taps](../examples/taps/main.blood) generates one
short impact from noise, schedules it on the left, twice in the center
and on the right, then writes one second of stereo PCM. The middle sounds
overlap. The file is raw signed 16-bit little-endian PCM at 48 kHz with
left then right samples, four bytes per frame. It has no header. To wrap
it for a player without using an audio device, run

```sh
ffmpeg -f s16le -ar 48000 -ac 2 -i build/taps/effects.s16le -c:a pcm_s16le build/taps/effects.wav
```

Set a separate `OUT` for concurrent jobs. The executable writes only PCM
to stdout, so a host can also read `build/taps/taps` through a pipe.

## Drive the mixer from a game

Add [blood/audio](../blood/audio) to the Blood workspace and
`Dep { name: "audio" }` to the game package. In a function that handles
`audio.Invalid`, supply a mono clip at your chosen output rate.

```blood
let mix=audio.mixer(8)?
let hit=mix.add(mono)?
let queued=mix.play(hit,120,32768,16384)
let block=Vec.filled<u8>(4*800,0)
let rendered=mix.render(mut block)
```

Check both booleans. The first 120 frames of this single-voice example
are silent. Left gain is unity and right gain is half. There are 800
frames per 60 Hz tick at 48 kHz. At other rates use
`audio.frames(step,rate,hz)?` for an exact integer frame count. Start at
step zero and count every output step, even across a gameplay restart.

- Construct a mixer with 1 to 256 simultaneous voices. Add nonempty mono
  PCM with an even byte length. Each clip is decoded once and retains its
  numeric ID when the bank grows. Keep IDs with their owning mixer.
- `play` takes a clip ID, delay in output frames and two integer gains from
  0 through 32768. A delayed voice immediately occupies a slot. A bad ID,
  excessive gain or full pool returns false without displacing another
  sound. Let the game choose how to handle that refusal.
- `render` replaces the whole output, writing silence for idle frames. A
  byte count indivisible by four fails without changing output or playback.
  Each channel sums voices in 64-bit integers, divides once toward zero
  and clamps to signed 16 bits. Splitting a block at any frame leaves the
  same samples if no new commands intervene.
- `stop_all()` cancels active and delayed sounds while keeping the bank.
  For network correction, schedule confirmed events or use the added
  events from [event reconciliation](../blood/sim/events.blood). Replaying
  an entire prediction history can duplicate one-shot sounds. Samples
  already sent to a device cannot be withdrawn.

Keep one owner for the mixer. Load assets before playback and reuse the
output buffer. The package does no file or device I/O, resampling, format
conversion from compressed assets, spatial simulation or automatic event
deduplication. Host playback, latency and device scheduling require
separate validation.
