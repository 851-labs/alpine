// A one-shot Wasm ABI bridge. Keep quantities as signed 64-bit integers.
import { readFileSync } from "node:fs"
const words = process.argv.slice(2).map(BigInt)
if (words.some(n => n < -(1n << 63n) || n > (1n << 63n) - 1n))
    throw RangeError("expected signed 64-bit quantities")
const { instance: { exports: api } } = await WebAssembly.instantiate(readFileSync(0), {})
api.__wasm_call_ctors?.()
const ptr = api.blood_alloc(8 * words.length, 16) >>> 0
if (!ptr) throw Error("cannot allocate admission inputs")
const data = new DataView(api.memory.buffer, ptr)
words.forEach((x, i) => data.setBigInt64(i * 8, x, true))
console.log(api.crew_blocked(ptr, words.length))
