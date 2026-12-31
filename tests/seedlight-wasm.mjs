// Test the delivered module, including the export names a browser actually sees.
import assert from 'node:assert/strict'
import { readFile } from 'node:fs/promises'

const bytes = await readFile(process.argv[2])
const module = await WebAssembly.compile(bytes)
assert.deepEqual(WebAssembly.Module.imports(module), [])
const { exports: api } = await WebAssembly.instantiate(module, {})
api.__wasm_call_ctors?.()
for (const name of ['seedlight_replay', 'seedlight_frame']) {
    assert.equal(typeof api[name], 'function', 'missing export ' + name)
}
assert.equal(api.seedlight_replay(), 18)
assert.equal(api.seedlight_frame(72, 96), 1440003, 'touch on shot one')
assert.equal(api.seedlight_frame(96, 96), 1920004, 'cut to shot two')
assert.equal(api.seedlight_frame(96, 108), 1920002, 'delayed cut')
assert.equal(api.seedlight_frame(240, 96), -1, 'past end')
assert.equal(api.seedlight_frame(0, 0), -1, 'empty first shot')
assert.equal(api.seedlight_replay(), 18, 'seek must not perturb replay')

// Exercise the actual slice ABI. Memory can grow during any call.
function span(Type, count) {
    const p = api.blood_alloc(count * Type.BYTES_PER_ELEMENT, 16) >>> 0
    assert.ok(p)
    return {args: [p, count], read: () => new Type(api.memory.buffer, p, count)}
}
const state = span(Int32Array, 4)
const frame = span(Float32Array, 312)
const pcm = span(Float32Array, 1920)
const xyz = span(Float32Array, 267)
const indices = span(Uint16Array, 360)
assert.equal(api.seedlight_mesh(...xyz.args, ...indices.args), 360)
assert.ok(xyz.read().every(Number.isFinite) && indices.read().every(i => i < 89))
assert.equal(api.seedlight_pop(...pcm.args), 1920)
assert.ok(pcm.read().some(x => x > 0) && pcm.read().some(x => x < 0))
assert.equal(api.seedlight_step(...state.args, 32), 0)
assert.equal(api.seedlight_view(...state.args, ...frame.args), 18)
assert.equal(api.seedlight_step(...state.args, 64), -1)
assert.deepEqual([...state.read()], [0, -120, 24, 0])
for (let tick = 1; tick <= 120; ++tick) {
    assert.equal(api.seedlight_step(...state.args, 18), Number(tick === 57), 'cue tick ' + tick)
    assert.equal(api.seedlight_view(...state.args, ...frame.args), 18)
    assert.equal(state.read()[0], tick)
    assert.ok(frame.read().every(Number.isFinite))
    if (tick === 57) assert.equal(frame.read()[19], 0)
}
assert.equal(frame.read()[19], 1)
assert.equal(state.read()[3], 57)
// At contact 54 the earliest possible reach started on tick 30.
for (const [x,z] of [[-120,24],[-44,0],[-60,12]]) {
    const before = [115,x,z,54]
    state.read().set(before)
    assert.equal(api.seedlight_step(...state.args, 0), -1)
    assert.deepEqual([...state.read()], before)
}
state.read().set([115,-62,0,54])
assert.equal(api.seedlight_step(...state.args, 0), 0)
assert.deepEqual([...state.read()], [116,-62,0,54])
console.log('Seedlight Wasm exports passed, %d bytes, zero imports', bytes.length)
