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
console.log('Seedlight Wasm exports passed, %d bytes, zero imports', bytes.length)
