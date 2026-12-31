// node tests/seedlight-pcm.mjs path/to/seedlight.wasm
import assert from 'node:assert/strict'
import { readFile } from 'node:fs/promises'

const { instance } = await WebAssembly.instantiate(await readFile(process.argv[2]), {})
const api = instance.exports
api.__wasm_call_ctors?.()
assert.equal(typeof api.seedlight_film_audio, 'function')
assert.equal(typeof api.seedlight_pop, 'function')

const samples = 48000 / 24
const popLength = 1920
const popPtr = api.blood_alloc(4 * popLength, 16) >>> 0
assert.ok(popPtr)
new Float32Array(api.memory.buffer, popPtr, popLength).fill(NaN)
assert.equal(api.seedlight_pop(popPtr, popLength), popLength)
const pop = new Float32Array(api.memory.buffer, popPtr, popLength).slice()
assert.ok(pop.every(Number.isFinite) && pop.some(x => x > 0) && pop.some(x => x < 0))

// Compare exact float bits, including the 80 samples of silence after the pop.
const contact = new Uint32Array(samples)
contact.set(new Uint32Array(pop.buffer))
const silence = new Uint32Array(samples)

// Guard both ends, keep the destination aligned and refresh views after Wasm calls.
const guard = 4
const words = samples + 2 * guard
const base = api.blood_alloc(4 * words, 16) >>> 0
assert.ok(base)
const ptr = base + 4 * guard
const view = () => new Uint32Array(api.memory.buffer, base, words)
const sentinel = 0x7fc01234
const untouched = word => word === sentinel

for (const [frame, cut, count] of [
    [240, 96, samples], [72, 0, samples], [72, 240, samples],
    [72, 96, 0], [72, 96, samples - 1], [72, 96, samples + 1]
]) {
    const label = `invalid frame=${frame} cut=${cut} count=${count}`
    view().fill(sentinel)
    assert.equal(api.seedlight_film_audio(frame, cut, ptr, count), -1, label)
    assert.ok(view().every(untouched), label + ' modified memory')
}

for (let frame = 239; frame >= 0; --frame) {
    const expected = frame === 72 ? contact : silence
    for (const cut of [96, 108]) {
        const label = `frame=${frame} cut=${cut}`
        view().fill(sentinel)
        const start = api.seedlight_film_audio(frame, cut, ptr, samples)
        assert.equal(start, frame * samples, label + ' start sample')
        const data = view()
        assert.ok(data.subarray(0, guard).every(untouched), label + ' underrun')
        assert.ok(data.subarray(guard + samples).every(untouched), label + ' overrun')
        for (let i = 0; i < samples; ++i) {
            if (data[guard + i] !== expected[i])
                assert.fail(`${label} PCM mismatch at absolute sample ${start + i}`)
        }
    }
}
console.log('PASS Seedlight film PCM, 240 reverse seeks per cut, exact pop at sample 144000')
