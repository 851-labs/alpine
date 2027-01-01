// One-shot ABI by default. A private pipe session accepts only Crew's
// admission and range-selection snapshots, always as little-endian i64s.
import { readFileSync, readSync, writeSync } from "node:fs"

async function load(bytes) {
    const { instance: { exports: api } } = await WebAssembly.instantiate(bytes, {})
    api.__wasm_call_ctors?.()
    return api
}

function allocate(api, size) {
    const ptr = api.blood_alloc(size, 16) >>> 0
    if (!ptr) throw Error("cannot allocate admission inputs")
    return ptr
}

function receive(buffer) {
    let n = 0
    while (n < buffer.length) {
        const got = readSync(0, buffer, n, buffer.length - n)
        if (!got) {
            if (!n) return false
            throw Error("short policy frame")
        }
        n += got
    }
    return true
}

async function session() {
    // Eight opaque cookie bytes, then u32 payload bytes or i32 reply.
    const header = Buffer.alloc(12)
    const reply = result => {
        if (!Number.isInteger(result) || result < -2147483648 || result > 2147483647)
            throw Error("expected signed i32 policy result")
        header.writeInt32LE(result, 8)
        if (writeSync(1, header) !== header.length) throw Error("short policy reply")
    }
    if (!receive(header)) return
    const module = Buffer.alloc(header.readUInt32LE(8))
    if (!receive(module)) throw Error("missing policy")
    const api = await load(module)
    const max = 8 * (21 + 256 * 11)
    const ptr = allocate(api, max)
    reply(0)
    while (receive(header)) {
        const size = header.readUInt32LE(8)
        const fit = size === 24 * 8
        if (!fit && (size < 21*8 || size > max || (size - 21*8) % (11*8)))
            throw Error("invalid policy frame")
        // Memory can grow between decisions. Rebind the view every time.
        const data = Buffer.from(api.memory.buffer, ptr, size)
        if (!receive(data)) throw Error("missing snapshot")
        if (!fit && data.readBigInt64LE() !== -11n) throw Error("expected range snapshot")
        const decide = fit ? api.crew_blocked : api.crew_choose
        reply(decide(ptr, size / 8))
    }
}

if (process.argv[2] === "--session") {
    await session()
} else {
    const clock = process.argv[2] === "--clock"
    const args = process.argv.slice(clock ? 3 : 2)
    const ranges = args[0] === "--choose-ranges"
    const queue = ranges || args[0] === "--choose"
    const words = args.slice(queue ? 1 : 0).map(BigInt)
    if (ranges) words.unshift(-11n)
    if (words.some(n => n < -(1n << 63n) || n > (1n << 63n) - 1n))
        throw RangeError("expected signed 64-bit quantities")
    const api = await load(readFileSync(0))
    const ptr = allocate(api, 8 * words.length)
    const ready = clock ? process.hrtime.bigint() : 0n
    const data = new DataView(api.memory.buffer, ptr)
    words.forEach((x, i) => data.setBigInt64(i * 8, x, true))
    const decide = queue ? api.crew_choose : api.crew_blocked
    const result = decide(ptr, words.length)
    console.log(clock ? `${result} ${ready}` : result)
}
