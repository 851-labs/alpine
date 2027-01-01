// Synthetic minute-by-minute replay. No host scheduling or elapsed-time claims.
// node tests/crew-fair.mjs /absolute/admit /absolute/crew.wasm
import assert from 'node:assert/strict'
import { spawnSync } from 'node:child_process'
import { readFileSync } from 'node:fs'
import { isAbsolute } from 'node:path'

const [admit, wasm] = process.argv.slice(2)
assert.ok(admit && wasm && isAbsolute(admit) && isAbsolute(wasm), 'expected absolute native and Wasm paths')
const { instance: { exports: api } } = await WebAssembly.instantiate(readFileSync(wasm), {})
api.__wasm_call_ctors?.()
const minute = 60000
const grace = 2
const horizon = 18
const limits = [2000, 400, 2, 600, 1000, 2000]
const zero = [0, 0, 0, 0, 0, 0]

function job(name, arrival, duration, cpu = 1000, key = 0, priority = 0) {
    return { name, arrival, duration, key, priority, need: [cpu, 0, 0, 0, 0, 0] }
}

// The first core opens at the grace boundary. A refill there would
// overlap the second release and keep the two-core request waiting.
const traces = [{
    name: 'staggered CPU releases', target: 'two cores', oldWait: 10, fairWait: 3,
    jobs: [
        job('left', 0, 3), job('right', 0, 4), job('two cores', 1, 1, 2000),
        ...Array.from({length: 7}, (_, i) => job('refill ' + i, 3 + i, 2))
    ]
}]
// All contenders need the same output. One core stays free throughout.
// A normal arrival wins at minute 2, then the low request ages at 3.
for (const wait of [11, 14]) {
    traces.push({
        name: 'shared output, ' + wait + ' minute control wait',
        target: 'low', oldWait: wait, fairWait: 2,
        jobs: [
            job('owner', 0, 2, 1000, 7), job('low', 1, 1, 1000, 7, 1),
            ...Array.from({length: wait - 1}, (_, i) => job('normal ' + i, 2 + i, 1, 1000, 7))
        ]
    })
}

const capacity = 21 + 11 * 256
const ptr = api.blood_alloc(8 * capacity, 16) >>> 0
assert.ok(ptr, 'cannot allocate replay rows')
let calls = 0

function choose(now, rows, where) {
    const words = [now * minute, grace * minute, ...limits, ...zero, ...zero]
    for (const j of rows) {
        words.push(Number(j.start !== undefined), (j.start ?? j.arrival) * minute,
            j.priority, j.key, ...j.need)
    }
    const answer = compare(words, where)
    const extended = [...words.slice(0, 20)]
    for (let i = 20; i < words.length; i += 10) {
        extended.push(...words.slice(i, i + 10), words[i + 3])
    }
    assert.equal(compare(extended, where + ' (ranges)', false, true), answer)
    return answer
}

function compare(words, where, invalid = false, ranges = false) {
    ++calls
    const input = ranges ? [-11, ...words] : words
    assert.ok(input.length <= capacity)
    const data = new DataView(api.memory.buffer, ptr, 8 * input.length)
    input.forEach((word, i) => data.setBigInt64(i * 8, BigInt(word), true))
    const index = api.crew_choose(ptr, input.length)
    const native = spawnSync(admit, [ranges ? '--choose-ranges' : '--choose', ...words.map(String)],
        { encoding: 'utf8', timeout: 5000, maxBuffer: 16384 })
    if (native.error) throw native.error
    if (invalid) {
        assert.equal(native.status, 64, where)
        assert.equal(index, -1, where)
        return
    }
    assert.equal(native.status, 0, where + ' ' + native.stderr)
    assert.equal(native.stdout.trim(), String(index), where + ' native/Wasm mismatch')
    assert.ok(index >= 0 && index <= (words.length - 20) / (ranges ? 11 : 10), where + ' invalid choice ' + index)
    return index
}

function fits(candidate, running) {
    if (candidate.start !== undefined) return false
    if (candidate.key && running.some(j => j.key === candidate.key)) return false
    return limits.every((limit, i) =>
        running.reduce((sum, j) => sum + j.need[i], candidate.need[i]) <= limit)
}

// Existing Crew admits individual requests by fit. Model an unfavorable
// poll order, giving the latest arrival the first chance at each release.
// Hold the identical exclusive output lock under both policies.
function newestFit(rows, running) {
    const used = zero.map((_, i) => running.reduce((sum, j) => sum + j.need[i], 0))
    for (let i = rows.length - 1; i >= 0; --i) {
        const j = rows[i]
        if (j.start !== undefined || (j.key && running.some(r => r.key === j.key))) continue
        const words = [...limits, ...zero, ...used, ...j.need]
        const data = new DataView(api.memory.buffer, ptr, 8 * words.length)
        words.forEach((word, n) => data.setBigInt64(n * 8, BigInt(word), true))
        if (api.crew_blocked(ptr, words.length) === 0) return i + 1
    }
    return 0
}

function replay(trace, fair) {
    const jobs = trace.jobs.map(j => ({...j}))
    // Both policies see the same submissions and service lengths. Finish
    // before polling at each minute, then admit until no further grant.
    for (let now = 0; now < horizon; ++now) {
        const rows = jobs.filter(j => j.arrival <= now && (j.end === undefined || j.end > now))
        for (;;) {
            const running = rows.filter(j => j.start !== undefined)
            const where = trace.name + ' minute ' + now + ' running ' + running.map(j => j.name)
            const fit = j => fits(j, running)
            const index = fair ? choose(now, rows, where) : newestFit(rows, running)
            if (!index) {
                // Exactly one intentional idle opening in these fixtures.
                if (rows.some(fit)) {
                    assert.ok(fair && trace.target === 'two cores' && now === 3,
                        where + ' missed a feasible grant')
                }
                break
            }
            const selected = rows[index - 1]
            assert.ok(fit(selected), where + ' infeasible grant ' + selected.name)
            selected.start = now
            selected.end = now + selected.duration
        }
    }
    const finished = jobs.filter(j => j.end <= horizon)
    const work = list => list.reduce((sum, j) => sum + j.duration * j.need[0] / 1000, 0)
    const waits = Object.fromEntries(jobs.map(j => [j.name, j.start - j.arrival]))
    const target = jobs.find(j => j.name === trace.target)
    const label = trace.name + (fair ? ' fair' : ' control')
    assert.equal(waits[target.name], fair ? trace.fairWait : trace.oldWait, label)
    assert.equal(finished.length, jobs.length, label + ' unfinished jobs')
    assert.equal(work(finished), work(jobs), label + ' missing work')
    if (fair) {
        assert.ok(jobs.some(j => j.arrival > target.start), label + ' arrivals ended too soon')
        if (target.key) assert.equal(waits['normal 0'], 0, label + ' before grace')
        else assert.equal(waits['refill 0'], 2, label + ' protected opening')
    }
    const early = finished.filter(j => j.end <= 10)
    const serviceAt10 = jobs.reduce((sum, j) => sum +
        Math.max(0, Math.min(j.end, 10) - j.start) * j.need[0] / 1000, 0)
    const otherWait = Math.max(...jobs.filter(j => j !== target).map(j => waits[j.name]))
    if (trace.target === 'two cores') {
        assert.deepEqual([early.length, work(early), serviceAt10], fair ? [7, 17, 19] : [8, 19, 20])
    } else {
        assert.deepEqual([early.length, work(early), serviceAt10], [9, 10, 10])
    }
    return {targetWaitMinutes: waits[target.name], maxOtherWaitMinutes: otherWait,
        finishedJobsAt10: early.length, completedCoreMinutesAt10: work(early),
        servedCoreMinutesAt10: serviceAt10, finishedJobs: finished.length,
        finishedCoreMinutes: work(finished), lastFinishMinute: Math.max(...finished.map(j => j.end))}
}

// Counterfactual decisions at t=5. An externally held output has a running
// owner. Fixed usage (such as another team's allocation) is never drained.
function checkBoundaries() {
    const row = (cpu, {state = 0, since = 5, key = 0, extra = zero.slice(1)} = {}) =>
        [state, since * minute, 0, key, cpu, ...extra]
    const first = row(2000, {since: 0, key: 7})
    const small = row(1000)
    const held = row(1000, {state: 1, since: 0})
    const check = (label, expected, rows, cap = limits, reserve = zero, fixed = zero) => {
        const words = [5 * minute, grace * minute, ...cap, ...reserve, ...fixed, ...rows.flat()]
        assert.equal(compare(words, label), expected, label)
    }

    const sameOutput = row(1000, {key: 7})
    check('protect the first opening', 0, [first, held, small])
    check('tentative offer', 1, [first, sameOutput])
    for (const state of [2, 3, 4]) {
        const inactive = [state, ...first.slice(1)]
        check('release CPU priority ' + state, 3, [inactive, held, small])
        check('release output priority ' + state, 2, [inactive, sameOutput])
    }
    check('same output occupied', 4, [first, row(0, {state: 1, key: 7}), row(1000, {key: 7}), small])
    check('age survives release', 3, [small, row(1000, {key: 7}), first])
    check('stable tie', 1, [small, small])
    const key = 1n << 53n
    check('distinct 64-bit keys', 3, [row(0, {state: 1, key}), row(1, {key}), row(1, {key: key + 1n})])
    const max = (1n << 63n) - 1n
    check('no wrap on active usage', 0,
        [row(max, {state: 1}), row(1, {state: 1}), small], [max, ...zero.slice(1)])
    check('last eligible row', 256, [...Array(255).fill(row(1, {state: 4})), small])
    const ranges = (label, rows, expected) => {
        const words = [5 * minute, grace * minute, ...limits, ...zero, ...zero, ...rows.flat()]
        const actual = compare(words, label, expected < 0, true)
        if (expected >= 0) assert.equal(actual, expected, label)
    }
    const owner = [...held, 0]
    const parent = [...row(1500, {since: 1, key: 1}), 3]
    const child = [...row(100, {key: 2}), 2]
    const peer = [...row(100, {key: 4}), 4]
    ranges('protect subtree on drain', [owner, parent, child, peer], 4)
    ranges('protect child against ancestor', [owner, [...parent.slice(0, 3), 2, ...parent.slice(4, 10), 2],
        [...row(100, {key: 1}), 3], peer], 4)
    ranges('active child blocks parent only', [[1, ...child.slice(1)], parent, peer], 3)
    ranges('invalid output interval', [[...small, 1]], -1)
    ranges('reversed output interval', [[...row(10, {key: 5}), 4]], -1)
    ranges('full range queue', [...Array(255).fill([...row(1, {state: 4}), 0]), peer], 256)
    const header = [5 * minute, grace * minute, ...limits, ...zero, ...zero]
    compare([...header, ...small, 0], 'truncated final row', true)
    compare([...header, ...small, ...row(1, {since: 6})], 'future arrival', true)
    compare([...header, ...small, ...row(1, {state: 5})], 'unknown state', true)
    check('impossible CPU request', 2, [row(2001, {since: 0}), small])
    check('other team keeps its core', 2, [first, small], limits, zero, [1000, ...zero.slice(1)])
    check('fixed load exceeds limit', 0, [small], limits, zero, [2001, ...zero.slice(1)])

    // Six cores, four protected. Only two one-core jobs may enter after
    // promotion, even as the original workers release their cores.
    const cap = [6000, ...limits.slice(1)]
    const large = row(4000, {since: 0, key: 7, extra: [300, 2, 500, 900, 1900]})
    const late = row(1000, {state: 1, since: 2})
    check('safe backfill', 3, [large, row(4000, {state: 1, since: 0}), small], cap)
    check('remaining spare', 4, [large, row(3000, {state: 1, since: 0}), late, small], cap)
    check('no third refill', 0, [large, held, late, late, small], cap)
    check('post-blocker excess', 0, [large, late, late, late, small], cap)
    check('older job gets drained capacity', 1, [large, late, late, small], cap)
    check('backfill cannot take output', 4,
        [large, row(3000, {state: 1, since: 0}), row(1000, {key: 7}), small], cap)
    for (let d = 0; d < 6; ++d) {
        const unit = zero.map((_, i) => Number(i === d))
        const over = [0, 0, 0, 0, ...unit.map(x => x * 2)]
        const exact = [0, 5 * minute, 0, 0, ...unit]
        check('headroom and fixed usage ' + d, 2, [over, exact],
            unit.map(x => x * 3), unit, unit)
        if (d === 0) continue
        const claim = [0, 0, 0, 0, 2000, ...unit.slice(1)]
        const busy = [1, 0, 0, 0, 0, ...unit.slice(1)]
        check('non-CPU blocker allows other work ' + d, 3, [claim, busy, small],
            [2000, ...unit.slice(1)])
        const excess = row(1000)
        excess[4 + d] = cap[d] - large[4 + d] + 1
        check('backfill cannot take reserved dimension ' + d, 4,
            [large, row(3000, {state: 1, since: 0}), excess, small], cap)
    }
}

checkBoundaries()

const results = traces.map(trace => ({
    name: trace.name, target: trace.target,
    newestFitFirst: replay(trace, false), nativeAndWasm: replay(trace, true)
}))
console.log(JSON.stringify({synthetic: true, horizonMinutes: horizon, graceMinutes: grace,
    nativeWasmDecisions: calls, results}, null, 2))
