// TMPDIR=/tmp CHROMIUM=/path/to/chromium node tests/seedlight-hardware.cjs /path/to/seedlight.wasm [--all-frames]
// Use a local Playwright installation. No server, screenshots or image files.
const assert = require('node:assert/strict')
const fs = require('node:fs')
const path = require('node:path')
const { pathToFileURL } = require('node:url')

const flags = [
    '--enable-gpu', '--use-gl=angle', '--use-angle=vulkan', '--enable-features=Vulkan',
    '--disable-vulkan-surface', '--ignore-gpu-blocklist', '--disable-software-rasterizer',
    '--disable-dev-shm-usage', '--disable-gpu-shader-disk-cache', '--disable-background-networking',
    '--disable-breakpad', '--no-first-run', '--host-resolver-rules=MAP * ~NOTFOUND'
]

function isolate() {
    assert.ok(process.env.TMPDIR && path.isAbsolute(process.env.TMPDIR), 'Set TMPDIR explicitly')
    const tmp = fs.realpathSync(process.env.TMPDIR)
    const root = fs.realpathSync(fs.mkdtempSync(path.join(tmp, 'seedlight-hardware-')))
    assert.equal(path.dirname(root), tmp)
    Object.assign(process.env, {
        HOME: root, TMPDIR: root, TMP: root, TEMP: root, XDG_RUNTIME_DIR: root,
        XDG_CONFIG_HOME: path.join(root, 'config'), XDG_CACHE_HOME: path.join(root, 'cache'),
        XDG_DATA_HOME: path.join(root, 'data'), XDG_STATE_HOME: path.join(root, 'state')
    })
    for (const key of ['DISPLAY', 'WAYLAND_DISPLAY', 'DBUS_SESSION_BUS_ADDRESS', 'CHROME_CONFIG_HOME'])
        delete process.env[key]
    return root
}

// Read immediately after the real draws, before presentation discards the buffer.
function observe() {
    const gl = WebGL2RenderingContext.prototype
    const floor = gl.drawArrays
    const scene = gl.drawElementsInstanced
    const samples = new Map()
    const stats = window.probe = { draws: 0, errors: [], phase: 'initial' }
    function read(g, name) {
        const size = g.drawingBufferWidth * g.drawingBufferHeight * 4
        const pixels = samples.get(name) || new Uint8Array(size)
        if (!size || pixels.length !== size) throw Error('Invalid framebuffer size')
        g.readPixels(0, 0, g.drawingBufferWidth, g.drawingBufferHeight, g.RGBA, g.UNSIGNED_BYTE, pixels)
        samples.set(name, pixels)
    }
    stats.releaseFilm = () => {
        for (const name of ['film', 'alternate', 'reference']) samples.delete(name)
    }
    stats.compare = (a, b) => {
        const before = samples.get(a), after = samples.get(b)
        if (!before || !after || before.length !== after.length) throw Error('Missing or resized frame: ' + a + ', ' + b)
        let changed = 0, warm = 0, different = 0
        for (let i = 0; i < before.length; i += 4) {
            const r = after[i] - before[i]
            const g = after[i+1] - before[i+1]
            const blue = after[i+2] - before[i+2]
            if (r || g || blue) ++different
            if (Math.max(Math.abs(r), Math.abs(g), Math.abs(blue)) >= 8) ++changed
            if (r >= 8 && r > g && g > blue) ++warm
        }
        return { different, changed, warm }
    }
    gl.drawArrays = function (...args) {
        floor.apply(this, args)
        if (stats.phase !== 'live' || stats.lit) return
        const program = this.getParameter(this.CURRENT_PROGRAM)
        const root = this.getUniform(program, this.getUniformLocation(program, 'rootGlow'))
        if (Math.round(root[0] * 100) !== -38) return
        const stage = root[3] === 0 ? 'near' : root[3] === 1 ? 'lit' : null
        if (stage && !stats[stage]) {
            stats[stage] = Array.from(root)
            read(this, stage + '-floor')
            stats.pending = stage
        }
    }
    gl.drawElementsInstanced = function (...args) {
        scene.apply(this, args)
        ++stats.draws
        if (args[1] * args[4] !== 2160 * 3 || this.isContextLost()) stats.errors.push('Invalid scene draw')
        if (stats.phase === 'live') {
            if (stats.pending) read(this, stats.pending)
            stats.pending = null
        } else {
            read(this, stats.phase)
        }
        // Leave GL errors for the page's own drawing check.
    }
}

async function film(page, allFrames) {
    const film = page.locator('#film')
    const state = () => page.locator('[data-tick][data-contact]').evaluate(o => ({...o.dataset}))
    const before = await state()
    assert.deepEqual([before.x, before.z, before.contact, before.glow], ['-120', '24', '0', '0'])
    assert.equal(await page.locator('#cut').inputValue(), '96')
    await page.evaluate(() => { window.probe.phase = 'film' })
    await film.check()
    const comparisons = await page.evaluate(all => {
        const probe = window.probe
        const slider = document.querySelector('#frame')
        const boundary = document.querySelector('#cut')
        const shot = document.querySelector('#shot')
        if (slider.disabled || boundary.disabled) throw Error('Disabled film controls')
        // The UI draws synchronously. Commit both values with one input event.
        function seek(frame, cut, slot) {
            const draws = probe.draws
            probe.phase = slot
            slider.value = String(frame)
            boundary.value = String(cut)
            const control = cut === 96 ? slider : boundary
            control.dispatchEvent(new Event('input', {bubbles: true}))
            if (probe.draws !== draws + 1 || shot.dataset.frame !== String(frame) ||
                shot.dataset.cut !== String(cut) || probe.errors.length)
                throw Error('Expected one displayed draw at frame ' + frame + ', cut ' + cut)
        }

        const summary = { pairs: 0, identical: 0, visible: 0, minChanged: Infinity }
        const frames = all ? Array.from({length: 240}, (_, i) => 239 - i) : [72, 96, 108]
        // Keep only a pair and the first endpoint of the 72/108 motion check.
        const reference = all ? 108 : 72
        for (const frame of frames) {
            const slot = frame === reference ? 'reference' : 'film'
            seek(frame, 96, slot)
            seek(frame, 108, 'alternate')
            const delta = probe.compare(slot, 'alternate')
            ++summary.pairs
            if (frame >= 96 && frame < 108) {
                if (delta.changed <= 500)
                    throw Error('Weak cut at frame ' + frame + ': ' + delta.changed + ' visible pixels')
                ++summary.visible
                summary.minChanged = Math.min(summary.minChanged, delta.changed)
            } else {
                if (delta.different !== 0)
                    throw Error('Unexpected cut at frame ' + frame + ': ' + delta.different + ' RGB pixels')
                ++summary.identical
            }
            if (frame === 72 || frame === 96 || frame === 108) summary['at' + frame] = delta
            if (frame === (all ? 72 : 108)) summary.advance = probe.compare('reference', slot)
        }
        probe.releaseFilm()
        return summary
    }, allFrames)
    console.log('Film RGB pixel deltas', comparisons)
    assert.equal(comparisons.pairs, allFrames ? 240 : 3)
    assert.equal(comparisons.identical, allFrames ? 228 : 2)
    assert.equal(comparisons.visible, allFrames ? 12 : 1)
    assert.ok(comparisons.advance.changed > 500)
    assert.deepEqual(await state(), before)
    const draws = await page.evaluate(() => {
        window.probe.phase = 'restored'
        return window.probe.draws
    })
    await film.uncheck()
    await page.waitForFunction(n => window.probe.draws > n, draws)
    assert.deepEqual(await state(), before)
    assert.equal(await page.evaluate(() => window.probe.compare('initial', 'restored').different), 0)
}

async function live(page) {
    await page.evaluate(() => { window.probe.phase = 'live' })
    await page.locator('#start').click()
    await page.waitForFunction(() => document.querySelector('#start').textContent === 'Pause')
    await page.keyboard.down('ArrowRight')
    await page.waitForFunction(() => window.probe.near && document.querySelector('[data-contact]').dataset.x === '-38')
    await page.keyboard.up('ArrowRight')
    await page.keyboard.down('Space')
    await page.waitForFunction(() => window.probe.lit && document.querySelector('[data-contact]').dataset.glow === '1')
    await page.keyboard.up('Space')
    const result = await page.evaluate(() => {
        const p = window.probe
        return {
            state: {...document.querySelector('[data-contact]').dataset},
            near: p.near, lit: p.lit, motion: p.compare('restored', 'near'),
            floor: p.compare('near-floor', 'lit-floor'), scene: p.compare('near', 'lit'),
            draws: p.draws, errors: p.errors
        }
    })
    console.log('Live RGB pixel deltas and contact', result)
    const { state, near, lit, motion, floor, scene } = result
    assert.ok(+state.contact > 0 && +state.tick >= +state.contact && state.cues === '1')
    assert.deepEqual(near.slice(0, 3), lit.slice(0, 3))
    assert.ok(motion.changed > 500 && floor.warm > 500 && scene.warm > 500)
    assert.deepEqual(result.errors, [])
    assert.equal(await page.evaluate(() => document.querySelector('canvas').getContext('webgl2').getError()), 0)
}

async function main() {
    assert.ok(process.argv[2] && process.env.CHROMIUM, 'Supply CHROMIUM and the Wasm path')
    const allFrames = process.argv[3] === '--all-frames'
    assert.equal(process.argv.length, allFrames ? 4 : 3, 'Expected a Wasm path followed by optional --all-frames')
    const wasm = fs.realpathSync(process.argv[2])
    const executablePath = fs.realpathSync(process.env.CHROMIUM)
    const root = isolate()
    console.log('Hardware probe', { flags })
    const { chromium } = require('playwright')
    const context = await chromium.launchPersistentContext(path.join(root, 'profile'), {
        executablePath, headless: true, offline: true, serviceWorkers: 'block',
        acceptDownloads: false, args: flags, timeout: 12000
    })
    try {
        console.log('Chromium', context.browser()?.version())
        const page = context.pages()[0]
        page.setDefaultTimeout(8000)
        const errors = []
        page.on('pageerror', error => errors.push(error.message))
        page.on('request', request => { if (!request.url().startsWith('file:')) errors.push(request.url()) })
        await page.addInitScript(observe)
        await page.goto(pathToFileURL(path.resolve(__dirname, '../examples/seedlight/play.html')).href)
        assert.equal(await page.evaluate(() => navigator.onLine), false)
        await page.locator('input[type=file]').setInputFiles(wasm)
        await page.waitForFunction(() => window.probe.draws || !document.querySelector('input[type=file]').disabled)
        const renderer = await page.evaluate(() => {
            const gl = document.querySelector('canvas').getContext('webgl2')
            const ext = gl?.getExtension('WEBGL_debug_renderer_info')
            return ext ? gl.getParameter(ext.UNMASKED_RENDERER_WEBGL) : ''
        })
        console.log('WebGL2', renderer)
        assert.ok(renderer && !/swiftshader|llvmpipe|softpipe|software|swrast|basic render|\bwarp\b|lavapipe|\bcpu\b/i.test(renderer),
            'Hardware renderer required: ' + renderer)
        assert.equal(await page.locator('canvas').count(), 1)
        assert.ok(await page.locator('#start').isEnabled(), await page.locator('#status').innerText())
        await film(page, allFrames)
        await live(page)
        assert.deepEqual(errors, [])
        console.log('PASS Seedlight hardware')
    } finally {
        await context.close()
    }
}

main().catch(error => { console.error(error); process.exitCode = 1 })
