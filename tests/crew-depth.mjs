// node tests/crew-depth.mjs /absolute/admit /absolute/crew.wasm
// Synthetic policy snapshots only. No pool, filesystem walk or worker launch.
import assert from 'node:assert/strict'
import { spawnSync } from 'node:child_process'
import { readFileSync } from 'node:fs'
import { isAbsolute } from 'node:path'
import { fileURLToPath } from 'node:url'

const [native, wasm] = process.argv.slice(2)
assert.ok(native && wasm && isAbsolute(native) && isAbsolute(wasm), 'expected absolute paths')
const bridge = fileURLToPath(new URL('../tools/crew-policy.mjs', import.meta.url))
const bytes = readFileSync(wasm)
const { instance: { exports: api } } = await WebAssembly.instantiate(bytes, {})
api.__wasm_call_ctors?.()
const capacity = 21 + 257 * 11
const ptr = api.blood_alloc(capacity * 8, 16) >>> 0
assert.ok(ptr)

function snapshot(depth, change) {
    const row = (state, since, lo, hi, cpu, ram, scratch, background = 0) =>
        [state, since, background, lo, cpu, ram, 0, 0, 0, scratch, hi]
    // Promotion at 300. Of 500 spare CPU units, 200 already went to a refill.
    // RAM and scratch each leave exactly 100 for the final sibling.
    const rows = [
        row(1, 50, 1, 3, 1100, 50, 50),
        row(1, 350, 4, 4, 200, 50, 50),
        row(change === 'cancel' ? 2 : 0, 100, 5, 7, 1500, 200, 200, 1),
        row(0, 400, 7, 7, 100, 10, 10),
        row(0, 410, 8, 8, 301, 10, 10)
    ]
    // Mix live output conflicts, excessive resource demands and cancelled rows.
    while (rows.length < depth - 1) {
        const i = rows.length
        const key = 10 + i
        const since = 420 + i
        rows.push([
            row(0, since, 2, 2, 10, 1, 1),
            row(0, since, key, key, 100, 101, 1),
            row(0, since, key, key, 100, 1, 101),
            row(2, since, key, key, 10, 1, 1)
        ][i % 4])
    }
    rows.push(row(0, 950, 8, 8, 300, 100, 100))
    const fixed = [0, Number(change === 'ram'), 0, 0, 0, 100 + Number(change === 'retained')]
    return [1000, 200, 2000, 400, 0, 0, 0, 500, 0, 0, 0, 0, 0, 0, ...fixed, ...rows.flat()]
}

const clock = process.hrtime.bigint
let nodeStarts = 1
function processTime(exe, args, input, expected, label) {
    const options = {input, encoding: 'utf8', timeout: 5000, maxBuffer: 16384}
    const begin = clock()
    const result = spawnSync(exe, args, options)
    const elapsed = Number(clock() - begin)
    if (result.error) throw result.error
    const rejected = expected === -1 && exe === native
    assert.equal(result.status, rejected ? 64 : 0, label + ' ' + result.stderr)
    if (!rejected) assert.equal(result.stdout.trim(), String(expected), label)
    return elapsed
}

function compare(depth, change, expected, repeats) {
    const words = snapshot(depth, change)
    assert.equal(words.length, 20 + 11 * depth)
    const args = ['--choose-ranges', ...words.map(String)]
    const input = [-11, ...words]
    const data = new DataView(api.memory.buffer, ptr, input.length * 8)
    input.forEach((value, i) => data.setBigInt64(8 * i, BigInt(value), true))
    const choose = () => api.crew_choose(ptr, input.length)
    const label = depth + ' rows, ' + change
    assert.equal(choose(), expected, label + ' Wasm warmup')
    const nativeTimes = [], bridgeTimes = [], loadedTimes = []
    for (let i = 0; i < repeats; ++i) {
        nativeTimes.push(processTime(native, args, undefined, expected, label + ' native'))
        assert.ok(++nodeStarts <= 50)
        bridgeTimes.push(processTime(process.execPath, [bridge, ...args], bytes, expected, label + ' bridge'))
        const begin = clock()
        const answer = choose()
        loadedTimes.push(Number(clock() - begin))
        assert.equal(answer, expected, label + ' loaded Wasm')
    }
    return [nativeTimes, bridgeTimes, loadedTimes]
}

function summary(ns) {
    ns.sort((a, b) => a - b)
    const rank = p => ns[Math.ceil(p * ns.length) - 1] / 1000
    return {median: rank(.5), p95: rank(.95)}
}

const results = []
for (const depth of [16, 64, 128, 255, 256]) {
    const [nativeProcess, nodeProcess, wasmCall] = compare(depth, 'backfill', depth, 5)
    compare(depth, 'cancel', 4, 1)
    compare(depth, 'ram', 0, 1)
    compare(depth, 'retained', 0, 1)
    results.push({synthetic: true, depth, nativeProcess: summary(nativeProcess),
        nodeBridgeProcess: summary(nodeProcess), loadedWasmCall: summary(wasmCall)})
}
compare(257, 'invalid', -1, 1)
console.log(JSON.stringify({synthetic: true, units: 'us', timedCase: 'backfill',
    repeats: 5, tail: 'nearest-rank p95 equals sample maximum',
    processScope: 'spawn through exit including policy and stdio',
    loadedScope: 'warmed export call with input already in memory',
    nodeStarts, rejectedDepth: 257, results}))
