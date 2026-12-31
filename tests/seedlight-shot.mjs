// Compare actual Wasm packets, taking a snapshot before the next call.
import assert from "node:assert/strict"
import { createHash } from "node:crypto"
import { stat, readFile } from "node:fs/promises"

const modulePath = process.argv[2] === "--shared" ? process.env.ALPINE_ARTIFACT : process.argv[2]
const { instance } = await WebAssembly.instantiate(await readFile(modulePath), {})
const api = instance.exports
api.__wasm_call_ctors?.()
assert.equal(typeof api.seedlight_shot, "function")
const words = 24 + 16 * 18
const ptr = api.blood_alloc(4 * (words + 1), 16) >>> 0
assert.ok(ptr)
const view = () => new Float32Array(api.memory.buffer, ptr, words + 1)

function shot(frame, cut) {
    view().fill(NaN)
    assert.equal(api.seedlight_shot(frame, cut, ptr, words), 18, `frame ${frame} cut ${cut}`)
    const data = view().slice(0, words)
    assert.ok(Number.isNaN(view()[words]))
    assert.ok(data.every(Number.isFinite))
    assert.deepEqual([...data.subarray(20, 24)], [Math.fround(.32), 0, 0, 0])
    // The camera must center the midpoint between the gardener and the lamp.
    const x = (data[16] + data[20]) / 2
    for (const row of [0, 1])
        assert.ok(Math.abs(data[row]*x + data[row+4]*.54 + data[row+12]) < 1e-5)
    return new Uint32Array(data.buffer)
}

for (const [frame, cut, length] of [[240,96,words], [0,0,words], [0,240,words],
                                    [72,96,words-1], [72,96,words+1]]) {
    view().fill(17)
    assert.equal(api.seedlight_shot(frame, cut, ptr, length), -1)
    assert.ok(view().every(x => x === 17))
}

const cut = Number(process.argv[3] ?? 108)
assert.ok(Number.isInteger(cut) && cut > 0 && cut < 240)
const packets = createHash("sha256")
const changed = []
for (let frame = 0; frame < 240; ++frame) {
    const a = shot(frame, 96)
    const b = shot(frame, cut)
    packets.update(b)
    assert.deepEqual(a.subarray(16), b.subarray(16), `scene changed at ${frame}`)
    if (a.subarray(0, 16).some((word, i) => word !== b[i])) changed.push(frame)
}
assert.deepEqual(changed, Array.from({length: Math.abs(cut-96)}, (_, i) => Math.min(96,cut)+i))
if (process.argv[2] === "--shared") {
    const inode = (await stat(modulePath, {bigint:true})).ino.toString()
    console.log(JSON.stringify({cut, inode, digest:packets.digest("hex")}))
} else {
    console.log("PASS Seedlight 240 frames, camera changed only on", changed.length, "frames")
}
