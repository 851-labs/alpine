// A one-shot Wasm ABI bridge. Keep quantities as signed 64-bit integers.
import { readFileSync } from "node:fs"
const ranges = process.argv[2] === "--choose-ranges"
const queue = ranges || process.argv[2] === "--choose"
const words = process.argv.slice(queue ? 3 : 2).map(BigInt)
if (ranges) words.unshift(-11n)
if (words.some(n => n < -(1n << 63n) || n > (1n << 63n) - 1n))
    throw RangeError("expected signed 64-bit quantities")
const { instance: { exports: api } } = await WebAssembly.instantiate(readFileSync(0), {})
api.__wasm_call_ctors?.()
const ptr = api.blood_alloc(8 * words.length, 16) >>> 0
if (!ptr) throw Error("cannot allocate admission inputs")
const data = new DataView(api.memory.buffer, ptr)
words.forEach((x, i) => data.setBigInt64(i * 8, x, true))
const decide = queue ? api.crew_choose : api.crew_blocked
console.log(decide(ptr, words.length))
