// The page in a real browser: headless Chrome, driven over its DevTools
// protocol, against devsim serving the page from the firmware's own copy.
//
// Every control is used and checked against what the agent port then says;
// a file is uploaded through the page and compared byte for byte; the page's
// colours must all be grays and its headings Bebas Neue; after commands, a
// reload must still be answered 304 (the browser kept its copy); with the network turned off from the page, the page says the
// DEV isn't answering and comes back when the network does. Any script error
// or console error fails it. A screenshot is left in build/page.png.
//
// Reads BIOS 1.8 and Wizards Lab from AC6502-EMULATOR (EMULATOR, as test/devsim).
// Needs Google Chrome (CHROME names another).
import { spawn, execFileSync } from 'node:child_process'
import { existsSync, mkdirSync, mkdtempSync, readFileSync, writeFileSync, copyFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const root = resolve(here, '../..')
const tools = resolve(root, '../../Tools/bench')
const emulator = resolve(process.env.EMULATOR ?? resolve(root, '../../../../NodeJS/AC6502-EMULATOR'))
const bios = join(emulator, 'src/renderer/public/roms/BIOS.bin')
const cart = join(emulator, 'src/tests/fixtures/WizardsLab.crt')
const { openChrome, CHROME } = await import(join(here, 'chrome.mjs'))
for (const [what, path] of [['AC6502-EMULATOR', bios], ['Chrome', CHROME]]) {
  if (!existsSync(path)) {
    console.log(`${what} is not at ${path}, so the page was NOT tested.`)
    process.exit(1)
  }
}
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))

let failures = 0, checks = 0
const check = (ok, what) => {
  checks++
  if (!ok) {
    failures++
    console.log(`FAIL: ${what}`)
  }
}

// devsim, serving a fresh card, in real time.
const work = mkdtempSync(join(tmpdir(), 'dbc-page-'))
const sd = join(work, 'sd'), ports = join(work, 'ports')
for (const f of ['ROMs', 'Carts', 'Programs']) mkdirSync(join(sd, f), { recursive: true })
copyFileSync(bios, join(sd, 'ROMs/BIOS.bin'))
copyFileSync(cart, join(sd, 'Carts/WizardsLab.crt'))
execFileSync(join(root, 'devsim/build.sh'))
const devsim = spawn(join(root, 'devsim/build/devsim'), ['--sd', sd, '--serve', ports], { stdio: ['ignore', 'ignore', 'inherit'] })
let exited = null
devsim.on('exit', (code) => { exited = code })
for (let i = 0; i < 200 && !existsSync(join(ports, 'net')); i++) await sleep(50)
process.env.DEV_PORTS = ports
const { DevAgent, DevNet } = await import(join(tools, 'lib/dev.mjs'))
const net = DevNet.open()
const url = `http://${readFileSync(join(ports, 'net'), 'utf8').trim()}/`

// Chrome, headless, and its DevTools protocol.
const tab = await openChrome(join(work, 'chrome'))
const { cdp, js, until, text, click, problems, statuses } = tab
const message = () => text('message')

try {
  await sleep(1500)   // BIOS 1.8 to its prompt
  await cdp('Page.navigate', { url })
  check(await until(`document.getElementById('state').textContent === 'Running'`), 'the page never showed Running')
  check(await until(`document.querySelectorAll('#files .file:not(.empty)').length === 1`), 'the ROM list')
  check(await until(`document.querySelectorAll('#io button.solid').length === 8`), 'the I/O switches')
  check(statuses[0] === 200, `the page's first load: ${statuses[0]}`)
  check((await text('rom')) === 'BIOS.bin' && (await text('sd')) === 'Present' && (await text('network')).startsWith('127.0.0.1:'),
    'the System panel')
  check(await js(`document.querySelector('#files .file.loaded .name').textContent === 'BIOS.bin'`), 'the loaded ROM marked')

  // The theme: Bebas Neue for headings and buttons, and nothing but grays.
  check(await js(`document.fonts.check('26px "Bebas Neue"') && getComputedStyle(document.querySelector('h1')).fontFamily.startsWith('"Bebas Neue"')
    && getComputedStyle(document.querySelector('.btn')).fontFamily.startsWith('"Bebas Neue"')`), 'Bebas Neue not used')
  const colours = await js(`(() => {
    const seen = new Set()
    for (const el of document.querySelectorAll('*')) {
      const s = getComputedStyle(el)
      for (const c of [s.color, s.backgroundColor, s.borderTopColor, s.borderLeftColor, s.boxShadow]) {
        for (const m of c.matchAll(/rgba?\\(([^)]*)\\)/g)) seen.add(m[1])
      }
    }
    return [...seen]
  })()`)
  const notGray = colours.filter((c) => { const [r, g, b] = c.split(',').map(Number); return !(r === g && g === b) })
  check(notGray.length === 0, `colours that aren't gray: ${notGray.join(' | ')}`)

  // Run, stop, step, tick, as the agent port then sees them.
  await click('#stop')
  check(await until(`document.getElementById('state').textContent === 'Stopped'`), 'Stop')
  check((await net.command('info')).running === false, 'Stop, as the agent port sees it')
  const pc = (await net.command('registers')).registers.pc
  await click('#step')
  check(await until(`document.getElementById('message').textContent.startsWith('Stepped')`), `Step: ${await message()}`)
  check((await net.command('registers')).registers.pc !== pc, 'Step moved nothing')
  await click('#tick')
  check(await until(`document.getElementById('message').textContent.startsWith('One cycle')`), `Tick: ${await message()}`)
  await click('[data-view=log]')
  check(await until(`document.querySelectorAll('#log tr').length >= 2`), 'the log')
  await click('[data-view=memory]')
  await click('#run')
  check(await until(`document.getElementById('state').textContent === 'Running'`), 'Run')

  // The clock: the list, and the buttons.
  await js(`(() => { const s = document.getElementById('clock'); s.value = '1000'; s.dispatchEvent(new Event('change')) })()`)
  check(await until(`document.getElementById('message').textContent === 'Clock: 1 kHz.'`), `the clock list: ${await message()}`)
  check((await net.command('clock')).frequency === 1000, 'the clock list, as the agent port sees it')
  await click('#faster')
  check(await until(`document.getElementById('message').textContent === 'Clock: 2 kHz.'`), 'Clock +')
  await js(`(() => { const s = document.getElementById('clock'); s.value = '1000000'; s.dispatchEvent(new Event('change')) })()`)
  check(await until(`document.getElementById('clock').value === '1000000'`), 'back to 1 MHz')

  // The I/O switches.
  await click('#io button[data-word=gpio][data-how=bus]')
  check(await until(`document.querySelector('#io button[data-word=gpio][data-how=bus]').classList.contains('solid')`), 'GPIO to the bus')
  check((await net.command('switches')).switches.gpio === 'bus', 'GPIO to the bus, as the agent port sees it')
  check(readFileSync(join(sd, 'Settings.ini'), 'utf8').includes('GPIO Card = bus'), 'the switch saved')
  await click('#io button[data-word=gpio][data-how=internal]')
  check(await until(`document.querySelector('#io button[data-word=gpio][data-how=internal]').classList.contains('solid')`), 'GPIO back')

  // Memory: the ROM, byte for byte.
  await js(`[...document.querySelectorAll('#jumps .chip')].find((c) => c.textContent.startsWith('ROM')).click()`)
  check(await until(`document.querySelector('#dump div') && document.querySelector('#dump div').textContent.startsWith('$A000')`), 'the ROM page')
  const romFile = readFileSync(bios)
  const want = [...romFile.subarray(0x2000, 0x2010)].map((b) => b.toString(16).toUpperCase().padStart(2, '0'))
  const shown = (await js(`document.querySelector('#dump div').textContent`)).slice(7).trim().split(/\s+/).slice(0, 16)
  check(shown.join() === want.join(), `the ROM at $A000: ${shown.join(' ')}`)
  await js(`(() => { const a = document.getElementById('address'); a.value = '9C00'; a.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter' })) })()`)
  check(await until(`document.querySelector('#dump div').textContent.startsWith('$9C00  -- --')`), 'an I/O window shown as --')

  // Storage: a cart loaded and unloaded; a program uploaded.
  await click('[data-folder=carts]')
  check(await until(`[...document.querySelectorAll('#files .name')].some((n) => n.textContent === 'WizardsLab.crt')`), 'the cart list')
  await click('#files .file:not(.empty) button')
  check(await until(`document.getElementById('cart').textContent.startsWith('WizardsLab.crt')`), `a cart loaded: ${await message()}`)
  check(!(await js(`document.getElementById('unload-cart').hidden`)), 'the Unload button')
  await click('#unload-cart')
  check(await until(`document.getElementById('cart').textContent === 'None'`), 'the cart unloaded')
  await click('[data-folder=programs]')
  const program = Buffer.from(Array.from({ length: 1000 }, (_, i) => (i * 7 + 3) & 0xff))
  const programPath = join(work, 'PAGE.BIN')
  writeFileSync(programPath, program)
  const doc = await cdp('DOM.getDocument')
  const input = await cdp('DOM.querySelector', { nodeId: doc.root.nodeId, selector: '#upload-file' })
  await cdp('DOM.setFileInputFiles', { nodeId: input.nodeId, files: [programPath] })
  check(await until(`document.getElementById('message').textContent.startsWith('Uploaded')`, 10000), `the upload: ${await message()}`)
  check(existsSync(join(sd, 'Programs/PAGE.BIN')) && Buffer.compare(readFileSync(join(sd, 'Programs/PAGE.BIN')), program) === 0,
    'the uploaded file, byte for byte')
  check(await until(`[...document.querySelectorAll('#files .name')].some((n) => n.textContent === 'PAGE.BIN')`), 'the upload listed')
  await click('#selftest')
  check(await until(`!document.getElementById('selftest-report').hidden && document.getElementById('selftest-report').textContent.startsWith('Cycles: ')`, 8000),
    `Self Test: ${await message()}`)
  await click('#snapshot')
  check(await until(`document.getElementById('message').textContent.startsWith('RAM saved to /Snapshots/')`), 'Snapshot')

  // A reload: the browser's copy, revalidated.
  await cdp('Page.reload')
  check(await until(`document.getElementById('state') && document.getElementById('state').textContent === 'Running'`), 'after a reload')
  check(statuses.at(-1) === 304, `the reload wasn't answered 304 (the browser kept no copy): ${statuses.join()}`)
  await cdp('Page.reload')
  await until(`document.getElementById('state').textContent === 'Running'`)
  check(statuses.join() === '200,304,304', `three loads, the first 200 and then 304s: ${statuses.join()}`)

  // A screenshot, for people to look at.
  await sleep(300)
  const shot = await cdp('Page.captureScreenshot', { format: 'png', captureBeyondViewport: true })
  mkdirSync(join(here, 'build'), { recursive: true })
  writeFileSync(join(here, 'build/page.png'), Buffer.from(shot.data, 'base64'))

  // The network off from the page: it says so, and comes back with it.
  await js(`window.confirm = () => true`)
  await click('#network-off')
  check(await until(`document.getElementById('message').textContent.includes('isn\\u2019t answering')`, 6000), `the page with the network off: ${await message()}`)
  const agent = DevAgent.open()
  const on = await agent.command('network on')
  agent.close()
  check(on.ok && on.network.on, 'network on from the agent port')
  check(await until(`document.getElementById('message').className === '' && document.getElementById('state').textContent === 'Running'`, 8000),
    `the page back with the network: ${await message()}`)
  // The failed requests while it was off are the browser's own errors, not the page's.
  const own = problems.filter((p) => !p.includes('net::ERR_CONNECTION_REFUSED') && !p.includes('Failed to load resource'))
  check(own.length === 0, `errors in the page:\n  ${own.join('\n  ')}`)
} catch (error) {
  failures++
  console.log(`FAIL: ${error.message}`)
} finally {
  tab.close()
  devsim.kill('SIGINT')
  for (let i = 0; i < 40 && exited === null; i++) await sleep(50)
}
check(exited === 0, `devsim ended with ${exited}`)
console.log(`page: ${checks} checks, ${failures} failures`)
process.exit(failures ? 1 : 0)
