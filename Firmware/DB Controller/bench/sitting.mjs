#!/usr/bin/env node
// The DEV Board's three sittings at the bench, a script each: every step the
// tools can do, done and checked; every step that needs a person, a scope or
// a power switch, asked for, with the answer logged.
//
//   node bench/sitting.mjs 1|2|3 --session NAME --setup FILE   on the board, logged in Bench/LOG.md
//   node bench/sitting.mjs 1|2|3 --devsim                      against devsim, every test card in it
//
//   1  the Teensy alone (selftest, PHI2), then each card on the bus: the GPIO
//      Card's 65C22, the video card, the sound card, the COB Memory Card; RDY;
//      slow clocks; all of them for --minutes (60)
//   2  Ethernet: the CPU with the cable out, in, and flooded; 100,000 commands,
//      each checked (--commands), then a command a second for --hours (24),
//      with the page open in two browsers; 6502.local
//   3  the bench test on the release build: the keyboard and joystick, a file
//      kept across a power-off, the time kept across one, all 512 KB of the RAM
//      Card, a flat cart and a banked one, a switch kept across a power-off, a
//      run driven from the menu, the agent port and the network
//
// Options: --yes answers every question "skipped" (a dry run); --address ADDR
// is the board's network address (6502.local unless given); --banked-cart FILE
// a banked cart to send (BankedDemo-512K is built from 6502-ASM when it's
// there); --output-board: the video and the sound chip are on one board (the
// VCS Output Board), fitted at the video step; --emulator DIR 6502-EMULATOR (for BIOS 1.8 and Wizards Lab with
// --devsim, and the ROM file the checks compare against).
//
// With --devsim, devsim serves a fresh card with a 65C22 at IO 6 and the COB
// Memory Card on the bus as well as the video and sound test cards; a power-off
// is devsim stopped and started again on the same card; the steps for a
// person, a scope or a cable are passed over and say so; the run is logged in
// a scratch folder unless --log-dir says where. It runs from start to finish
// in a few minutes, which is how the script itself is tested before the board.
import { execFileSync, spawn } from 'node:child_process'
import { existsSync, mkdirSync, mkdtempSync, readFileSync, writeFileSync, copyFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { createInterface } from 'node:readline/promises'
import { fileURLToPath } from 'node:url'
import { lookup } from 'node:dns/promises'

const here = dirname(fileURLToPath(import.meta.url))
const firmware = resolve(here, '..')
const repo = resolve(firmware, '../..')
const tools = join(repo, 'Tools/bench')
const { DevAgent, DevNet, devPorts, crc32 } = await import(join(tools, 'lib/dev.mjs'))
const { Ace } = await import(join(tools, 'lib/ace.mjs'))
const { Session } = await import(join(tools, 'lib/benchlog.mjs'))

const argv = process.argv.slice(2)
const flag = (name) => argv.includes(name)
const option = (name, fallback) => {
  const i = argv.indexOf(name)
  return i >= 0 && i + 1 < argv.length ? argv[i + 1] : fallback
}
const SITTING = Number(argv[0])
if (![1, 2, 3].includes(SITTING)) {
  console.error('sitting.mjs 1|2|3 [--devsim] [--session NAME --setup FILE] (the top of this file says more)')
  process.exit(2)
}
const DEVSIM = flag('--devsim')
const ASK_NOTHING = DEVSIM || flag('--yes')
const OUTPUT_BOARD = flag('--output-board')
const emulator = resolve(option('--emulator', process.env.EMULATOR ?? join(repo, '../../NodeJS/6502-EMULATOR')))
const asmRepo = resolve(option('--asm', join(repo, '../../Assembly/6502-ASM')))
const biosFile = join(emulator, 'src/renderer/public/roms/BIOS.bin')
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const MINUTES = Number(option('--minutes', DEVSIM ? '1' : '60'))
const COMMANDS = Number(option('--commands', DEVSIM ? '2000' : '100000'))
const HOURS = Number(option('--hours', DEVSIM ? '0.01' : '24'))

// --- The run's record: each step's result, and the lines printed. ---

const results = []
const lines = []
function say(text) {
  console.log(text)
  lines.push(text)
}
function record(id, title, status, detail = '') {
  results.push({ id, title, status, detail })
  say(`  ${status.toUpperCase().padEnd(6)} ${detail}`)
}

// --- The board, or devsim standing in for it. ---

const work = mkdtempSync(join(tmpdir(), `dev-sitting${SITTING}-`))
let devsim = null, devsimExit = null, sd = null, ports = null
const devsimBinary = join(firmware, 'devsim/build/devsim')

async function startDevsim() {
  devsimExit = null
  devsim = spawn(devsimBinary, ['--sd', sd, '--serve', ports, '--via', '--memory-card', biosFile], { stdio: ['ignore', 'ignore', 'inherit'] })
  devsim.on('exit', (code) => { devsimExit = code })
  for (let i = 0; i < 200 && !existsSync(join(ports, 'net')); i++) await sleep(50)
}
async function stopDevsim() {
  if (!devsim) return
  devsim.kill('SIGINT')
  for (let i = 0; i < 100 && devsimExit === null; i++) await sleep(50)
  devsim = null
  try { execFileSync('rm', ['-f', join(ports, 'net')]) } catch {}
}

if (DEVSIM) {
  if (!existsSync(biosFile)) {
    console.error(`6502-EMULATOR isn't at ${emulator}: --devsim needs its BIOS 1.8 and Wizards Lab. Give --emulator DIR.`)
    process.exit(1)
  }
  execFileSync(join(firmware, 'devsim/build.sh'))
  sd = join(work, 'sd')
  ports = join(work, 'ports')
  for (const f of ['ROMs', 'Carts', 'Programs']) mkdirSync(join(sd, f), { recursive: true })
  copyFileSync(biosFile, join(sd, 'ROMs/BIOS.bin'))
  copyFileSync(join(emulator, 'src/tests/fixtures/WizardsLab.crt'), join(sd, 'Carts/WizardsLab.crt'))
  process.env.DEV_PORTS = ports
  await startDevsim()
}

let agent = null, ace = null
function openPorts() {
  agent = DevAgent.open()
  ace = Ace.open(DEVSIM ? undefined : devPorts()?.console)
}
function closePorts() {
  agent?.close()
  ace?.close()
  agent = ace = null
}
openPorts()
const address = () => (DEVSIM ? readFileSync(join(ports, 'net'), 'utf8').trim() : option('--address', '6502.local'))
let net = null
const network = () => (net ??= DevNet.open(address()))

// A question for the person at the bench: y, n, or s (skip), and a note.
const rl = ASK_NOTHING ? null : createInterface({ input: process.stdin, output: process.stdout })
async function ask(question, why = 'a person at the bench') {
  if (ASK_NOTHING) return { status: 'skip', detail: DEVSIM ? `devsim: ${why} does this on the board` : 'skipped (--yes)' }
  const answer = (await rl.question(`\n  ${question}\n  Passed? y / n / s(kip), then a note: `)).trim()
  const status = /^y/i.test(answer) ? 'pass' : /^n/i.test(answer) ? 'fail' : 'skip'
  return { status, detail: answer.replace(/^[yns]\w*\s*/i, '') || (status === 'skip' ? 'skipped' : '') }
}
// Something only a person can do, then Enter: on devsim, done here if it can be.
async function doThen(instruction, onDevsim) {
  if (DEVSIM) return onDevsim ? onDevsim() : undefined
  if (ASK_NOTHING) return undefined
  await rl.question(`\n  ${instruction}\n  Press Enter when done. `)
}

// A power-off: on the board, by hand; on devsim, devsim stopped and started.
// The DEV Board has no power switch: its USB cable is its power, so the ports
// close first and open again once it is back.
async function powerCycle(work = 'Wait five seconds.') {
  closePorts()
  net?.close()
  net = null
  if (DEVSIM) {
    await stopDevsim()
    await sleep(500)
    await startDevsim()
  } else {
    await doThen(`Unplug the DEV Board's USB cable, its power. ${work} Then plug it back in.`)
    for (let i = 0; i < 60 && !devPorts(); i++) await sleep(500)
  }
  await sleep(4000)   // the BIOS to its prompt
  openPorts()
}
// A card fitted or taken off: never with the power on. On devsim (its cards
// are always there) and with --yes, nothing to do.
async function fitCard(instruction) {
  if (DEVSIM || ASK_NOTHING) return
  await powerCycle(instruction)
}

// A switch changed and the machine reset, so the BIOS sets up what is in the
// window now (a card switched in mid-run is one it never set up), then BASIC
// at its prompt again.
async function switchAndReset(name, how) {
  await agent.must(`switch ${name} ${how}`)
  await agent.must('reset')
  await sleep(3000)
  if (!(await basicReady(30000))) throw new Error(`with ${name} on ${how === 'bus' ? 'the bus' : 'the stand-in'}, BASIC never reached its prompt`)
}

// A line typed at BASIC that doesn't come back to finish a line (RUN, LOAD):
// typed alone, with BASIC's output on the serial port (IO_MODE, $0306, at 1)
// until the console shows `until`, then back on the screen.
async function typeAndWait(line, until, timeoutMs) {
  await ace.type('POKE 774,1\r')
  await sleep(300)
  ace.drain()
  await ace.type(`${line}\r`)
  try {
    return await ace.waitFor(until, timeoutMs)
  } finally {
    await ace.type('POKE 774,0\r')
    await sleep(300)
  }
}

// BASIC at its prompt, the serial mirror on.
async function basicReady(timeoutMs = 20000) {
  const until = Date.now() + timeoutMs
  for (;;) {
    try {
      if (String(await ace.value('6*7')).trim() === '42') return true
    } catch {}
    if (Date.now() > until) return false
    await sleep(1000)
  }
}

// A program from bench/programs, built, sent to the card, loaded and run
// with SYS; its results block read back once `done` is $A5.
const build = join(firmware, 'bench/build')
function buildProgram(name) {
  mkdirSync(build, { recursive: true })
  const lib = join(tools, 'lib')
  execFileSync('cl65', ['-t', 'none', '-C', join(lib, 'prg.cfg'), '--asm-include-dir', lib, '-g',
    '-Ln', join(build, `${name}.lbl`), '-o', join(build, `${name}.prg`), join(here, 'programs', `${name}.asm`)])
  const labels = {}
  for (const l of readFileSync(join(build, `${name}.lbl`), 'utf8').split('\n')) {
    const m = l.match(/^al ([0-9A-F]+) \.(\w+)/)
    if (m) labels[m[2]] = parseInt(m[1], 16)
  }
  return { data: readFileSync(join(build, `${name}.prg`)), labels }
}
async function runProgram(name, { timeoutMs = 120000, onStarted } = {}) {
  const { data, labels } = buildProgram(name)
  const file = `${name.toUpperCase()}.PRG`
  await agent.upload(data, `/Programs/${file}`)
  await agent.must(`load program ${file}`)
  await ace.type('SYS 2060\r')
  const until = Date.now() + timeoutMs
  let startedAt = null
  for (;;) {
    if (onStarted && startedAt === null && labels.started !== undefined) {
      const s = await agent.command(`read ${labels.started} 1`)
      if (s.bytes === 'A5') startedAt = (await agent.command('registers')).registers.cycles
    }
    const d = await agent.command(`read ${labels.done} 1`)
    if (d.bytes === 'A5') break
    if (Date.now() > until) throw new Error(`${name} didn't finish in ${timeoutMs / 1000} s`)
    await sleep(20)
  }
  const doneAt = (await agent.command('registers')).registers.cycles
  const size = labels.done - labels.results + 1
  const r = await agent.command(`read ${labels.results} ${size}`)
  const bytes = Buffer.from(r.bytes, 'hex')
  const at = (label, n = 1) => (n === 2 ? bytes.readUInt16LE(labels[label] - labels.results) : bytes[labels[label] - labels.results])
  return { at, startedAt, doneAt }
}

const rom = existsSync(biosFile) ? readFileSync(biosFile) : null

// --- The steps. ---

async function step(id, title, body) {
  say(`\n${id}. ${title}`)
  try {
    const r = await body()
    if (r) record(id, title, r.status, r.detail)
  } catch (error) {
    record(id, title, 'fail', error.message)
  }
}

async function selftest(label) {
  const r = (await agent.must('selftest', 30000)).selftest
  return { r, text: `${label}${r.cycles.toLocaleString()} cycles/s, CPU ${(r.cpuShare * 100).toFixed(1)}%, ${r.moves} moved, lead ≥ ${r.lowestLead}, PHI2 ${r.phi2Phase ?? '-'} clocks off${r.problems.length ? '; ' + r.problems.join('; ') : ''}` }
}

async function sitting1() {
  say('Sitting 1: the Teensy, then the bus with real cards')
  await step('1.1', "selftest's report", async () => {
    const { r, text } = await selftest('')
    const serious = r.problems.filter((p) => !/Storage\.bin|SD card/.test(p))
    return { status: serious.length || r.lateIdles || r.lateLatches ? 'fail' : 'pass', detail: text }
  })
  await step('1.2', 'PHI2 on the scope at 1 MHz: the period, the high time, the spread', () =>
    ask('Scope PHI2 (pin 13, or the bus): 1.000 µs period, 50% high, steady.', 'the scope'))
  await step('1.3', "The margins: where a read's byte is taken, the latest the address goes out", () =>
    ask('Scope an external read (IO 8): the address settles before PHI2 rises, the byte is taken before it falls. Note the margins in lib/bus/timing.h if they move.', 'the scope'))
  await step('1.4', 'RWB and the data pins at each turn-round; set-up and hold; RESB low from power-on', () =>
    ask('Scope RWB against D0 at a write after a read, and RESB from power-on: low before anything else moves.', 'the scope'))

  await step('1.5', "GPIO Card (65C22) at IO 6, its stand-in off: every register 100,000 times, timer 1's count", async () => {
    await fitCard('Fit the GPIO Card on the Backplane, its J2 shunt beside $9400 (IO 6).')
    let p
    try {
      await switchAndReset('gpio', 'bus')
      p = await runProgram('dev-via', { timeoutMs: 180000 })
    } finally {
      await switchAndReset('gpio', 'internal')
    }
    const misses = p.at('misses', 2), passes = p.at('passes', 2), timing = p.at('timingMisses', 2), diff = p.at('lastDiff'), ifr = p.at('ifr')
    const ok = misses === 0 && passes === 80 && timing === 0 && (ifr & 0x40) !== 0
    return { status: ok ? 'pass' : 'fail', detail: `${passes} passes of 5 registers x 256 values, ${misses} read back wrong; timer 1 read 8 cycles apart 256 times, ${timing} not 8 (the last ${diff}); IFR $${ifr.toString(16)}` }
  })
  await step('1.6', 'Video card at IO 8: VRAM written and read back, the frame rate', async () => {
    await fitCard(OUTPUT_BOARD ? 'Fit the VCS Output Board on the Backplane: J7 shunts beside $9800 (IO 7) and $9C00 (IO 8), J6 on IRQB, JP1 cut.' : 'Fit the VGA Card at IO 8.')
    if (!(await basicReady())) throw new Error('BASIC is not at its prompt')
    const p = await runProgram('dev-vdp', { timeoutMs: 120000, onStarted: true })
    const misses = p.at('misses', 2)
    const hz = p.startedAt !== null ? 120 / ((p.doneAt - p.startedAt) / 1e6) : NaN
    await agent.must('reset')
    await sleep(3000)
    const ok = misses === 0 && ((hz > 58 && hz < 62) || (hz > 48.5 && hz < 51.5))
    const picture = ok ? await ask('The BIOS screen is back after the reset, clean.', 'a person looking at the screen') : null
    return { status: ok && picture?.status !== 'fail' ? 'pass' : 'fail', detail: `16 KB of VRAM, ${misses} bytes wrong; ${hz.toFixed(2)} frames a second${picture ? '; ' + picture.detail : ''}` }
  })
  await step('1.7', 'Sound card at IO 7: OSC3, and a scale by ear', async () => {
    if (!OUTPUT_BOARD) await fitCard('Fit the Sound Card at IO 7, with an amplified speaker on its AUDIO jack.')
    if (!(await basicReady())) throw new Error('BASIC is not at its prompt')
    const p = await runProgram('dev-sid', { timeoutMs: 60000 })
    const changes = p.at('changes', 2)
    const heard = await ask('A scale, C to C, played once, each note clean.', 'a person listening')
    const ok = changes > 50 && heard.status !== 'fail'
    return { status: ok ? 'pass' : 'fail', detail: `OSC3 moved ${changes} times in 256 reads; ${heard.detail}` }
  })
  await step('1.8', 'COB Memory Card: RAM off, ROM off, both', async () => {
    await fitCard('Fit the COB Memory Card, with the BIOS on its EEPROM.')
    const notes = []
    let errors = NaN, romOk = false
    try {
      // RAM off: the BIOS runs from the card's RAM, and BASIC writes and reads
      // back $2000-$7EFF, above itself (EhBASIC's lines are short: a program).
      await switchAndReset('ram', 'bus')
      await ace.query('NEW', 10000)
      await ace.type('10 E=0:FORA=8192TO32511:B=(A+INT(A/256))AND255:POKEA,B:E=E-(PEEK(A)<>B):NEXT\r')
      await ace.type('20 PRINT "ERRORS";E\r')
      errors = Number((await typeAndWait('RUN', /ERRORS\s*(-?\d+)/, 600000))[1])
      notes.push(`RAM off: the BIOS ran from the card's RAM; $2000-$7EFF written and read back, ${errors} wrong`)
      await ace.query('NEW', 10000)
      // ROM off as well: the BIOS from the card's EEPROM.
      await switchAndReset('rom', 'bus')
      romOk = true
      const vector = Number(await ace.value('PEEK(65532)+256*PEEK(65533)'))
      notes.push(`ROM and RAM off: the BIOS from the card's EEPROM, reset vector $${vector.toString(16)}`)
      await switchAndReset('ram', 'internal')
      notes.push('ROM off alone: the prompt')
    } catch (error) {
      notes.push(error.message)
      romOk = false
    } finally {
      await agent.must('switch ram internal')
      await switchAndReset('rom', 'internal')
    }
    const ok = errors === 0 && romOk
    return { status: ok ? 'pass' : 'fail', detail: notes.join('; ') }
  })
  await step('1.9', 'RDY: pulled low by hand on an external read and an external write', () =>
    ask('Hold RDY low (a wire to GND on the Backplane) while BASIC runs a loop reading and writing IO 8: the core waits, PHI2 does not stop; let go and it goes on.', 'a person with a wire'))
  await step('1.10', 'Slow clocks: 500 kHz down to 1 Hz, Run, Stop and Step', async () => {
    const notes = []
    let ok = true
    for (const hz of [500000, 100000, 10000, 1000, 100, 10, 1]) {
      await agent.must(`clock ${hz}`)
      const a = (await agent.must('registers')).registers.cycles
      const t = Date.now()
      await sleep(hz >= 100 ? 1000 : 3000)
      const b = (await agent.must('registers')).registers.cycles
      const rate = (b - a) / ((Date.now() - t) / 1000)
      const near = hz >= 100 ? Math.abs(rate - hz) / hz < 0.1 : Math.abs(rate - hz) <= 2
      await agent.must('stop')
      const s = await agent.must('tick', 10000)
      await agent.must('run')
      if (!near || !s.cycles.length) ok = false
      notes.push(`${hz} Hz: ${Math.round(rate)}/s${near ? '' : ' (off)'}`)
    }
    await agent.must('clock 1000000')
    const scope = await ask('Through those speeds, PHI2 was the only thing on the scope that changed rate.', 'the scope')
    return { status: ok && scope.status !== 'fail' ? 'pass' : 'fail', detail: notes.join(', ') + (scope.detail ? '; ' + scope.detail : '') }
  })
  await step('1.11', `All the cards on the Backplane, the BIOS at its prompt, for ${MINUTES} minutes`, async () => {
    await fitCard(`Fit every card: GPIO, ${OUTPUT_BOARD ? 'the VCS Output Board' : 'VGA, Sound'} and Memory.`)
    const until = Date.now() + MINUTES * 60000
    let rounds = 0, bad = 0
    while (Date.now() < until) {
      const v = String(await ace.value(`${rounds}*7+1`).catch(() => 'x')).trim()
      if (v !== String(rounds * 7 + 1)) bad++
      rounds++
      await sleep(Math.min(60000, Math.max(1000, until - Date.now())))
    }
    const { r, text } = await selftest('then ')
    const screen = await ask('The screen showed the prompt throughout, clean.', 'a person looking at the screen')
    const ok = bad === 0 && !r.lateIdles && !r.lateLatches && screen.status !== 'fail'
    return { status: ok ? 'pass' : 'fail', detail: `BASIC answered ${rounds - bad} of ${rounds} times; ${text}` }
  })
}

async function sitting2() {
  say('Sitting 2: Ethernet, and the page')
  const timed = async (label) => {
    const { r, text } = await selftest(`${label}: `)
    return { r, text }
  }
  await step('2.1', 'The CPU, with the cable out, in, and with commands as fast as they go', async () => {
    const notes = []
    await doThen('Pull the Ethernet cable out.', async () => agent.must('network off'))
    const out = await timed('cable out')
    notes.push(out.text)
    await doThen('Put the Ethernet cable back.', async () => agent.must('network on'))
    if (DEVSIM) await sleep(1500)
    const inn = await timed('cable in')
    notes.push(inn.text)
    // a flood from four clients while selftest measures
    let flooding = true, sent = 0
    const flood = async () => { const n = DevNet.open(address()); while (flooding) { await n.command('registers').catch(() => {}); sent++ } }
    const floods = [flood(), flood(), flood(), flood()]
    await sleep(500)
    const busy = await timed('commands flooding')
    flooding = false
    await Promise.all(floods)
    notes.push(`${busy.text} (${sent} commands)`)
    const same = [out, inn, busy].every((t) => t.r.cycles > 0.99 * t.r.frequency * t.r.millis / 1000 && !t.r.lateIdles)
    const scope = await ask('PHI2 on the scope at 1 MHz: unchanged through all three.', 'the scope')
    return { status: same && scope.status !== 'fail' ? 'pass' : 'fail', detail: notes.join('; ') }
  })
  await step('2.2', `${COMMANDS.toLocaleString()} commands over the network, each checked, with the page open in two browsers`, async () => {
    const { openChrome } = await import(join(firmware, 'test/net/chrome.mjs'))
    const tabs = []
    for (let i = 0; i < 2; i++) {
      const tab = await openChrome(join(work, `chrome-${i}`))
      await tab.cdp('Page.navigate', { url: `http://${address()}/` })
      if (!(await tab.until(`document.getElementById('state').textContent === 'Running'`, 15000))) throw new Error(`browser ${i} never showed the page`)
      tabs.push(tab)
    }
    const romStart = Math.max(0x10000 - rom.length, 0xA000)
    let done = 0, ok = 0, wrong = 0, lost = 0
    const worker = async () => {
      const n = DevNet.open(address())
      while (done < COMMANDS) {
        done++
        const at = romStart + Math.floor(Math.random() * (0x10000 - romStart - 64)), count = 1 + Math.floor(Math.random() * 64)
        const want = rom.subarray(at - (0x10000 - rom.length), at - (0x10000 - rom.length) + count).toString('hex').toUpperCase()
        try {
          const a = await n.command(`read ${at} ${count}`, 20000)
          if (a.ok && a.bytes === want) ok++
          else wrong++
        } catch { lost++ }
      }
    }
    await Promise.all([worker(), worker(), worker(), worker()])
    const pages = []
    for (const [i, tab] of tabs.entries()) {
      pages.push((await tab.until(`document.getElementById('state').textContent === 'Running' && document.getElementById('message').className === ''`, 5000)) && !tab.problems.length)
      tab.close()
    }
    const pass = wrong === 0 && lost === 0 && pages.every(Boolean)
    return { status: pass ? 'pass' : 'fail', detail: `${ok} right, ${wrong} wrong, ${lost} lost; the two pages ${pages.every(Boolean) ? 'fine' : 'not fine'} at the end` }
  })
  await step('2.3', `A command a second for ${HOURS} hours, the cable pulled and put back on the way`, async () => {
    const until = Date.now() + HOURS * 3600000
    let n = 0, failed = 0, pulled = false
    const before = (await agent.must('info')).network
    while (Date.now() < until) {
      const a = await network().command('registers', 10000).catch(() => null)
      n++
      if (!a?.ok) failed++
      if (!pulled && Date.now() > until - HOURS * 1800000) {
        pulled = true
        if (!DEVSIM) {
          await doThen('Pull the Ethernet cable for ten seconds, then put it back.')
          await sleep(15000)
        }
      }
      await sleep(1000)
    }
    const { r, text } = await selftest('then ')
    const after = (await agent.must('info')).network
    const ok = (DEVSIM ? failed === 0 : failed <= 30) && after.listening && !r.lateIdles
    return { status: ok ? 'pass' : 'fail', detail: `${n - failed} of ${n} answered (${failed} not, the cable out among them); answered ${after.answered - before.answered}, dropped ${after.dropped - before.dropped}; ${text}` }
  })
  await step('2.4', '6502.local', async () => {
    if (DEVSIM) return { status: 'skip', detail: 'devsim: mDNS is the board\'s' }
    const { address: ip } = await lookup('6502.local', { family: 4 })
    const a = await DevNet.open(ip).command('info')
    return { status: a.ok ? 'pass' : 'fail', detail: `6502.local is ${ip}` }
  })
}

async function sitting3() {
  say('Sitting 3: the bench test, on the release build')
  await step('3.1', 'It boots, and reads a USB keyboard and a joystick', async () => {
    const booted = await basicReady(30000)
    const keys = await ask('Type PRINT 6*7 on the USB keyboard: 42 on the screen. Then 10 ?PEEK(37888):GOTO 10, RUN, and move the joystick: the number changes with it.', 'a person with a keyboard and a joystick')
    return { status: booted && keys.status !== 'fail' ? (keys.status === 'skip' ? 'skip' : 'pass') : 'fail', detail: `${booted ? 'BASIC at its prompt' : 'no prompt'}; ${keys.detail}` }
  })
  await step('3.2', 'A file on the Storage Card, read back after a power-off', async () => {
    if (!(await basicReady())) throw new Error('BASIC is not at its prompt')
    await ace.query('NEW', 10000)
    await ace.type('10 PRINT "KEPT ACROSS";" A POWER-OFF"\r')
    await typeAndWait('SAVE "DEVTEST"', 'OK', 30000)
    await powerCycle()
    if (!(await basicReady(30000))) throw new Error('no prompt after the power-off')
    await typeAndWait('LOAD "DEVTEST"', 'OK', 30000)
    const out = await typeAndWait('RUN', 'KEPT ACROSS A POWER-OFF', 10000).catch(() => null)
    return { status: out ? 'pass' : 'fail', detail: out ? 'saved, the power off and on, loaded, and RUN printed it' : 'RUN didn\'t print it' }
  })
  await step('3.3', 'The time kept across a power-off, on the battery', async () => {
    const a = (await agent.must('info')).time
    const t = Date.now()
    await powerCycle()
    const b = (await agent.must('info')).time
    const drift = (b - a) - (Date.now() - t) / 1000
    return { status: Math.abs(drift) <= 3 ? 'pass' : 'fail', detail: `the clock moved ${b - a} s across ${((Date.now() - t) / 1000).toFixed(0)} s; ${drift.toFixed(1)} s off` }
  })
  await step('3.4', "All 512 KB of the RAM Card's banks", async () => {
    if (!(await basicReady())) throw new Error('BASIC is not at its prompt')
    mkdirSync(build, { recursive: true })
    execFileSync('ca65', ['-o', join(build, 'ramcard.o'), join(firmware, 'test/devsim/programs/ramcard.s')])
    execFileSync('ld65', ['-C', join(firmware, 'test/devsim/programs/program.cfg'), '-o', join(build, 'ramcard.bin'), join(build, 'ramcard.o')])
    await agent.upload(readFileSync(join(build, 'ramcard.bin')), '/Programs/RAMCARD.BIN')
    await agent.must('load program RAMCARD.BIN')
    const said = await typeAndWait('SYS 2048', /RAMCARD (OK|BAD)/, 180000).catch(() => null)
    return { status: said && /OK/.test(String(said)) ? 'pass' : 'fail', detail: said ? String(said).match(/RAMCARD (OK|BAD)/)[0] : 'no answer in 3 minutes' }
  })
  await step('3.5', 'A flat cart and a banked one, from the SD card, picture and sound right', async () => {
    const notes = []
    let ok = true
    const carts = (await agent.must('list carts')).files
    const flat = carts.find((f) => /WizardsLab/i.test(f)) ?? carts[0]
    let banked = option('--banked-cart')
    if (!banked && existsSync(join(asmRepo, 'BankedDemo/BankedDemo.asm'))) {
      mkdirSync(build, { recursive: true })
      execFileSync('ca65', ['-D', 'FLASH', '-o', join(build, 'BankedDemo.o'), 'BankedDemo.asm'], { cwd: join(asmRepo, 'BankedDemo') })
      execFileSync('ld65', ['-C', join(asmRepo, '6502-512K.cfg'), '-o', join(build, 'BankedDemo-512K.crt'), join(build, 'BankedDemo.o')])
      banked = join(build, 'BankedDemo-512K.crt')
    }
    if (banked) await agent.upload(readFileSync(banked), '/Carts/BankedDemo-512K.crt')
    for (const [kind, name] of [['flat', flat], ['banked', banked ? 'BankedDemo-512K.crt' : null]]) {
      if (!name) { notes.push(`no ${kind} cart`); ok = false; continue }
      const loaded = await agent.must(`load cart ${name}`)
      await agent.must('reset')
      await sleep(3000)
      // The cart running: a flat cart's own code fetched from $C000 up, in one
      // of a few looks at the last 64 cycles; a banked cart (BankedDemo waits
      // for a key between banks) on to its next bank when A is typed.
      let moving = false
      if (kind === 'banked') {
        const before = (await agent.must('info')).cart
        await ace.type('A')
        await sleep(2000)
        const after = (await agent.must('info')).cart
        moving = before !== after
      } else {
        for (let look = 0; look < 10 && !moving; look++) {
          const log = (await agent.must('log 64')).cycles
          moving = log.some((c) => c.sync && c.address >= 0xC000)
          await sleep(100)
        }
      }
      const looked = await ask(`The ${kind} cart (${name}) runs: its picture right, its sound right${kind === 'banked' ? ', and a key (A) shows the next bank' : ''}.`, 'a person watching and listening')
      if (!moving || looked.status === 'fail') ok = false
      const now = (await agent.must('info')).cart
      notes.push(`${now}: ${moving ? (kind === 'banked' ? 'on to the next bank at a key' : 'its code running') : 'not seen running'}${looked.detail ? ', ' + looked.detail : ''}`)
    }
    await agent.must('unload')
    await agent.must('reset')
    return { status: ok ? 'pass' : 'fail', detail: notes.join('; ') }
  })
  await step('3.6', 'A stand-in switched off for a real card, the setting kept across a power-off', async () => {
    await fitCard('Fit the GPIO Card at IO 6.')
    await agent.must('switch gpio bus')
    await powerCycle()
    const kept = (await agent.must('switches')).switches.gpio === 'bus'
    await switchAndReset('gpio', 'internal')
    return { status: kept ? 'pass' : 'fail', detail: kept ? 'IO 6 on the bus after the power-off; put back' : 'the switch was lost' }
  })
  await step('3.7', 'The menu, the agent port and the network each drive a run', async () => {
    const notes = []
    const ports = DEVSIM ? { menu: join(process.env.DEV_PORTS, 'menu') } : devPorts()
    const { DevPort } = await import(join(tools, 'lib/dev.mjs'))
    const menu = new DevPort(ports.menu)
    menu.write('r')
    await sleep(800)
    const stoppedByMenu = (await agent.must('info')).running === false
    menu.write('r')
    await sleep(800)
    const runByMenu = (await agent.must('info')).running === true
    menu.close()
    notes.push(`the menu: ${stoppedByMenu && runByMenu ? 'stopped and ran it' : 'didn\'t'}`)
    const viaAgent = (await agent.must('stop')).running === false && (await agent.must('run')).running === true
    notes.push(`the agent port: ${viaAgent ? 'stopped and ran it' : 'didn\'t'}`)
    const viaNet = (await network().must('stop')).running === false && (await network().must('run')).running === true
    notes.push(`the network: ${viaNet ? 'stopped and ran it' : 'didn\'t'}`)
    return { status: stoppedByMenu && runByMenu && viaAgent && viaNet ? 'pass' : 'fail', detail: notes.join('; ') }
  })
}

// --- The run, and its log. ---

const started = new Date()
let session = null
if (!DEVSIM || argv.includes('--session')) {
  const logDir = option('--log-dir', DEVSIM ? join(work, 'Bench') : undefined)
  session = new Session(`sitting${SITTING}`, [...(logDir && !argv.includes('--log-dir') ? ['--log-dir', logDir] : []), ...argv])
}
try {
  if (SITTING === 1) await sitting1()
  if (SITTING === 2) await sitting2()
  if (SITTING === 3) await sitting3()
} finally {
  closePorts()
  net?.close()
  rl?.close()
  await stopDevsim()
}
const counts = { pass: 0, fail: 0, skip: 0 }
for (const r of results) counts[r.status] = (counts[r.status] ?? 0) + 1
say(`\nSitting ${SITTING}${DEVSIM ? ' against devsim' : ''}: ${counts.pass} passed, ${counts.fail} failed, ${counts.skip} skipped`)
const summary = { sitting: SITTING, devsim: DEVSIM, clean: counts.fail === 0, steps: results, counts }
const logDir = session?.dir ?? join(work, 'Bench')
mkdirSync(logDir, { recursive: true })
const base = session ? session.base(`sitting${SITTING}`, started) : join(logDir, `sitting${SITTING}`)
writeFileSync(`${base}.txt`, lines.join('\n') + '\n')
writeFileSync(`${base}.json`, JSON.stringify(summary, null, 2) + '\n')
session?.addRun({ name: `sitting${SITTING}`, started, summary, files: [`${base}.txt`, `${base}.json`] })
say(`The record: ${base}.txt`)
process.exit(counts.fail ? 1 : 0)
