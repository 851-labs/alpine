// Run against a locally installed Playwright Chromium. No game server or images.
const { chromium } = require('playwright')
const assert = require('node:assert/strict')
const path = require('node:path')
const { pathToFileURL } = require('node:url')

// Instrument real draw and audio calls without changing their arguments or results.
function observe() {
    const metrics = window.metrics = {
        draws: 0, visible: 0, pops: 0, peak: 0, positions: new Set(), poses: new Set()
    }
    const gl = WebGL2RenderingContext.prototype
    const upload = gl.bufferSubData
    gl.bufferSubData = function (...args) {
        const buffer = args[2]
        if (buffer instanceof Float32Array && buffer.length === 288) {
            metrics.positions.add(buffer[12])       // coat X
            metrics.poses.add(buffer[4 * 16 + 4])  // leaf rotation
        }
        return upload.apply(this, args)
    }
    const draw = gl.drawElementsInstanced
    gl.drawElementsInstanced = function (...args) {
        if (++metrics.draws % 5 !== 1) return draw.apply(this, args)
        const query = this.createQuery()
        this.beginQuery(this.ANY_SAMPLES_PASSED, query)
        draw.apply(this, args)
        this.endQuery(this.ANY_SAMPLES_PASSED)
        metrics.triangles = args[1] * args[4] / 3
        const poll = () => {
            if (!this.getQueryParameter(query, this.QUERY_RESULT_AVAILABLE)) {
                requestAnimationFrame(poll)
                return
            }
            if (this.getQueryParameter(query, this.QUERY_RESULT)) ++metrics.visible
            this.deleteQuery(query)
        }
        requestAnimationFrame(poll)
    }
    const start = AudioBufferSourceNode.prototype.start
    AudioBufferSourceNode.prototype.start = function (...args) {
        ++metrics.pops
        metrics.samples = this.buffer.length
        metrics.rate = this.buffer.sampleRate
        const analyser = this.context.createAnalyser()
        analyser.fftSize = 8192
        this.connect(analyser)
        const values = new Float32Array(analyser.fftSize)
        const measure = () => {
            analyser.getFloatTimeDomainData(values)
            for (const value of values) metrics.peak = Math.max(metrics.peak, Math.abs(value))
            if (!metrics.peak) requestAnimationFrame(measure)
        }
        const result = start.apply(this, args)
        requestAnimationFrame(measure)
        return result
    }
}

async function exercise(page) {
    const html = path.resolve(__dirname, '../examples/seedlight/play.html')
    const file = path.resolve(process.argv[2] || 'build/seedlight/seedlight.wasm')
    const read = () => page.locator('output').evaluate(o => ({...o.dataset}))
    const start = page.locator('#start')
    page.setDefaultTimeout(10000)
    await page.addInitScript(observe)
    await page.goto(pathToFileURL(html).href)
    assert.equal(await page.evaluate(() => navigator.onLine), false)
    await page.locator('input[type=file]').setInputFiles(file)
    await page.waitForFunction(() => !document.querySelector('button').disabled ||
        !document.querySelector('input[type=file]').value)
    assert.ok(await start.isEnabled(), await page.locator('#status').innerText())
    await start.click()
    await page.waitForFunction(() => document.querySelector('button').textContent === 'Pause')

    await page.keyboard.down('ArrowRight')
    await page.waitForFunction(() => document.querySelector('output').dataset.x === '-38')
    const blocked = Number((await read()).tick)
    await page.waitForFunction(t => Number(document.querySelector('output').dataset.tick) > t + 5, blocked)
    await page.keyboard.up('ArrowRight')
    assert.equal((await read()).x, '-38')
    assert.equal((await read()).cues, '0')

    await page.keyboard.down('Space')
    await page.waitForFunction(() => document.querySelector('output').dataset.glow === '1')
    await page.keyboard.up('Space')
    assert.equal((await read()).cues, '1')
    await page.waitForFunction(() => window.metrics.peak > 0 && window.metrics.visible > 0)
    // Editing a cut must freeze the running simulation and clear stale
    // metadata when the requested edit is invalid.
    if (await page.locator('#film').isVisible()) {
        const film = page.locator('#film')
        const shot = page.locator('#shot')
        const cut = page.locator('#cut')
        await film.check()
        const frozen = await read()
        await page.locator('#frame').evaluate(el => {
            el.value = '100'
            el.dispatchEvent(new Event('input'))
        })
        const displayed = () => shot.evaluate(el => ({...el.dataset}))
        assert.deepEqual(await displayed(), {frame:'100', cut:'96'})
        await cut.fill('0')
        assert.deepEqual(await displayed(), {})
        assert.equal(await shot.textContent(), '')
        assert.match(await page.locator('#status').textContent(), /1 to 239/)
        await cut.fill('108')
        assert.deepEqual(await displayed(), {frame:'100', cut:'108'})
        assert.deepEqual(await read(), frozen)
        await film.uncheck()
        assert.deepEqual(await displayed(), {})
        assert.ok(await page.evaluate(() => document.activeElement === document.querySelector('canvas')))
        await page.waitForFunction(t => +document.querySelector('output').dataset.tick > t, +frozen.tick)
        assert.equal((await read()).cues, '1')
    }
    await page.keyboard.down('ArrowDown')
    await page.waitForFunction(() => Number(document.querySelector('output').dataset.z) > 28)
    await page.keyboard.up('ArrowDown')
    await start.click()
    await page.waitForFunction(() => document.querySelector('button').textContent === 'Resume')
    const paused = await read()
    await page.waitForTimeout(120)
    assert.deepEqual(await read(), paused)
    await start.click()
    await page.waitForFunction(() => document.querySelector('button').textContent === 'Pause')
    await page.keyboard.press('r')
    await page.waitForFunction(() => document.querySelector('output').dataset.contact === '0')
    const reset = await read()
    assert.deepEqual([reset.x, reset.z, reset.glow, reset.cues], ['-120', '24', '0', '0'])
    const metrics = await page.evaluate(() => {
        const {positions, poses, ...rest} = window.metrics
        const gl = document.querySelector('canvas').getContext('webgl2')
        const ext = gl.getExtension('WEBGL_debug_renderer_info')
        return {...rest, positions: positions.size, poses: poses.size, error: gl.getError(),
            renderer: ext ? gl.getParameter(ext.UNMASKED_RENDERER_WEBGL) : 'unknown'}
    })
    assert.equal(metrics.error, 0)
    assert.equal(metrics.triangles, 2160)
    assert.ok(metrics.positions > 2 && metrics.poses > 2)
    assert.equal(metrics.pops, 1)
    assert.equal(metrics.samples, 1920)
    assert.equal(metrics.rate, 48000)
    return metrics
}

async function main() {
    const browser = await chromium.launch({headless: true, args: ['--use-angle=swiftshader']})
    try {
        const context = await browser.newContext({offline: true, serviceWorkers: 'block', acceptDownloads: false})
        const page = await context.newPage()
        const errors = []
        page.on('pageerror', e => errors.push(e.message))
        page.on('request', r => { if (!r.url().startsWith('file:')) errors.push(r.url()) })
        const metrics = await exercise(page)
        assert.deepEqual(errors, [])
        console.log('Offline Chromium', browser.version(), metrics)
    } finally {
        await browser.close()
    }
}

main().catch(error => {
    console.error(error)
    process.exitCode = 1
})
