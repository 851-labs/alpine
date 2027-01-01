// node tests/seedlight-playback.cjs [path/to/seedlight.wasm]
const assert = require('node:assert/strict')
const path = require('node:path')
const { pathToFileURL } = require('node:url')
const { chromium } = require('playwright')

// Observe actual sources and their audio clock without replacing playback.
function observe() {
    const tracks = window.tracks = []
    const start = AudioBufferSourceNode.prototype.start
    AudioBufferSourceNode.prototype.start = function (...args) {
        const when = args[0] ?? this.context.currentTime
        const result = start.apply(this, args)
        if (this.buffer.length === 1920) {
            window.cue = this.buffer.getChannelData(0).slice()
        } else {
            const track = {source: this, offset: args[1] ?? 0, when, ended: false}
            this.addEventListener('ended', () => { track.ended = true })
            tracks.push(track)
        }
        return result
    }
}

async function exercise(page) {
    page.setDefaultTimeout(10000)
    await page.addInitScript(observe)
    await page.goto(pathToFileURL(path.resolve(__dirname, '../examples/seedlight/play.html')).href)
    assert.equal(await page.evaluate(() => navigator.onLine), false)
    await page.locator('input[type=file]').setInputFiles(
        path.resolve(process.argv[2] || 'build/seedlight/seedlight.wasm'))
    await page.locator('#start').click()
    await page.waitForFunction(() => document.querySelector('#start').textContent === 'Pause')
    await page.keyboard.down('ArrowRight')
    await page.waitForFunction(() => document.querySelector('output').dataset.x === '-38')
    await page.keyboard.up('ArrowRight')
    await page.keyboard.press('Space')
    await page.waitForFunction(() => window.cue && document.querySelector('output').dataset.glow === '1')

    const film = page.locator('#film')
    const button = page.locator('#playFilm')
    const game = () => page.locator('output').evaluate(el => ({...el.dataset}))
    const shot = () => page.locator('#shot').evaluate(el => ({...el.dataset}))
    const seek = frame => page.locator('#frame').evaluate((el, value) => {
        el.value = String(value)
        el.dispatchEvent(new Event('input'))
    }, frame)
    const label = text => page.waitForFunction(expected =>
        document.querySelector('#playFilm').textContent.trim() === expected, text)
    let count = 0
    async function play(frame) {
        await button.click()
        await page.waitForFunction(n => window.tracks.length >= n, ++count)
        const offset = await page.evaluate(() => window.tracks.at(-1).offset)
        if (frame !== undefined) assert.ok(Math.abs(offset * 48000 - frame * 2000) <= 1,
            `frame ${frame} started at ${offset}s`)
        // At 239 the entire remaining track may finish before the next poll.
        if (frame !== 239) await label('Pause film')
        return offset
    }
    async function stopped(text = 'Play film') {
        await page.waitForFunction(() => window.tracks.every(t => t.ended), null, {timeout: 3000})
        assert.equal(await page.evaluate(() => window.tracks.length), count)
        if (text) await label(text)
    }

    await film.check()
    const frozen = await game()
    assert.equal(frozen.cues, '1')
    await button.waitFor({state: 'visible'})
    await label('Play film')
    // Cancel two pending resumes before either async continuation can start a source.
    await page.evaluate(() => {
        const play = document.querySelector('#playFilm')
        play.click()
        play.click()
        play.click()
        document.querySelector('#frame').dispatchEvent(new Event('input'))
    })
    await label('Play film')
    await page.locator('#cut').fill('0')
    assert.equal(await button.isDisabled(), true)
    await page.locator('#cut').fill('96')
    assert.equal(await button.isEnabled(), true)
    await seek(60)
    assert.deepEqual(await shot(), {frame: '60', cut: '96'})
    await play(60)
    // Pause inside a frame after contact. Poll the audio clock so scheduling
    // jitter cannot turn an arbitrary sleep into a frame-boundary test.
    await page.waitForFunction(() => {
        const t = window.tracks[0]
        const display = document.querySelector('#shot').dataset
        const position = t.offset + t.source.context.currentTime - t.when
        const phase = (position * 24) % 1
        if (!(+display.frame > 72 && display.cut === '96' && phase > .35 && phase < .65)) return false
        const button = document.querySelector('#playFilm')
        if (button.disabled) return false
        window.pausedAt = position
        button.click()
        return true
    }, null, {polling: 5})
    await stopped()
    const paused = await shot()
    assert.ok(+paused.frame > 72 && +paused.frame < 239)
    const audio = await page.evaluate(() => {
        const b = window.tracks[0].source.buffer
        const pcm = b.getChannelData(0)
        const mismatch = pcm.findIndex((sample, i) => sample !==
            (i >= 144000 && i < 145920 ? window.cue[i - 144000] : 0))
        return [b.numberOfChannels, b.length, b.sampleRate, pcm.findIndex(x => x !== 0), mismatch]
    })
    assert.deepEqual(audio.slice(0, 3), [1, 480000, 48000])
    assert.ok(audio[3] >= 144000 && audio[3] < 145920)
    assert.equal(audio[4], -1, 'first sample differing from the game cue or surrounding silence')
    assert.deepEqual(await shot(), paused)
    const resumed = await play()
    const position = await page.evaluate(() => window.pausedAt)
    assert.ok(Math.abs(resumed - position) < .01, `paused at ${position}s, resumed at ${resumed}s`)
    assert.ok(Math.abs(resumed * 24 - Math.round(resumed * 24)) > .05)
    await page.waitForFunction(f => +document.querySelector('#shot').dataset.frame > f, +paused.frame)

    await seek(100)
    await stopped()
    assert.deepEqual(await shot(), {frame: '100', cut: '96'})
    await play(100)
    await page.locator('#cut').fill('108')
    await stopped()
    const edited = await shot()
    assert.equal(edited.cut, '108')
    assert.ok(+edited.frame >= 100)

    await seek(239)
    await label('Play film')
    await play(239)
    await stopped('Replay film')
    assert.deepEqual(await shot(), {frame: '239', cut: '108'})
    await play(0)
    await page.waitForFunction(() => {
        const {frame, cut} = document.querySelector('#shot').dataset
        return +frame > 0 && +frame < 72 && cut === '108'
    })
    assert.deepEqual(await game(), frozen)
    await film.uncheck()
    await stopped(null)
    assert.deepEqual(await shot(), {})
    await page.waitForFunction(t => +document.querySelector('output').dataset.tick > t, +frozen.tick)
    const live = await game()
    for (const key of ['x', 'z', 'contact', 'glow', 'cues']) assert.equal(live[key], frozen[key], key)

    // A paused game must stay paused even though the movie needed a running clock.
    await page.locator('#start').click()
    await page.waitForFunction(() => document.querySelector('#start').textContent === 'Resume')
    const pausedGame = await game()
    await film.check()
    await seek(72)
    // Pause during the 40 ms cue. Arm the check in the same browser task
    // as the click so a round trip to the test driver cannot miss the sound.
    const midCue = await page.evaluate(async () => {
        const button = document.querySelector('#playFilm')
        const before = window.tracks.length
        button.click()
        const deadline = performance.now() + 3000
        while (performance.now() < deadline) {
            await new Promise(resolve => setTimeout(resolve, 1))
            const t = window.tracks[before]
            if (!t) continue
            const seconds = t.source.context.currentTime - t.when
            if (seconds < .005) continue
            button.click()
            return [t.offset, seconds, t.source.context.currentTime - t.when]
        }
        throw Error('Film clock did not advance')
    })
    ++count
    await stopped()
    assert.equal(midCue[0], 3)
    assert.ok(midCue[1] < .04, 'missed the live cue at ' + midCue[1] + 's')
    assert.deepEqual(await shot(), {frame: '72', cut: '108'})
    const offset = await play()
    const sample = Math.round(offset * 48000)
    assert.ok(sample > 144000 && sample < 145920, 'expected a partial cue at ' + sample)
    // The browser may have advanced a render quantum during the click.
    const first = 144000 + Math.round(midCue[1] * 48000)
    const last = 144000 + Math.round(midCue[2] * 48000)
    assert.ok(sample >= first && sample <= last, 'resume sample outside pause interval')
    console.log('Resumed at film sample', sample, 'of cue [144000, 145920)')
    await page.waitForFunction(() => +document.querySelector('#shot').dataset.frame > 73)
    await film.uncheck()
    await stopped(null)
    assert.equal(await page.locator('#start').textContent(), 'Resume')
    assert.deepEqual(await game(), pausedGame)
}

async function main() {
    const browser = await chromium.launch({headless: true, args: ['--use-angle=swiftshader']})
    try {
        const context = await browser.newContext({offline: true, serviceWorkers: 'block', acceptDownloads: false})
        const page = await context.newPage()
        const errors = []
        page.on('pageerror', e => errors.push(e.message))
        context.on('request', r => { if (!r.url().startsWith('file:')) errors.push(r.url()) })
        await exercise(page)
        assert.deepEqual(errors, [])
        console.log('Offline Chromium film playback passed', browser.version())
    } finally {
        await browser.close()
    }
}

main().catch(error => {
    console.error(error)
    process.exitCode = 1
})
