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
//   2  Ethernet: dev-scope timed at every clock speed (`counts`: selftest's
//      measures, read without holding the ports), the cable out, in, and
//      flooded with commands; 100,000 commands, each checked (--commands), with
//      the cable pulled once; a command a second for --hours (0.1), the network
//      switched off and on, then a DHCP renewal forced, both with the page
//      loaded over and over in two browsers; 6502.local and its _http._tcp; the
//      CPU check again with the page. Two pulls by hand, both near the start
//   3  the bench test on the release build, cut down to what 1 and 2 hadn't
//      shown: a USB keyboard and an Xbox controller, a flat cart and a banked
//      one (picture, sound and speed), one power-off keeping the clock, a file
//      and a switch, the clock across a reset, and 512 KB uploads
//
// Options: --yes answers every question "skipped" (a dry run); --address ADDR
// is the board's network address (the one its agent port gives, unless
// given; 6502.local for sitting 3); --banked-cart FILE
// a banked cart to send (BankedDemo-512K is built from AC6502-ASM when it's
// there); --output-board: the video and the sound chip are on one board (the
// VCS Output Board), fitted at the video step; --emulator DIR AC6502-EMULATOR (for BIOS 1.8 and Wizards Lab with
// --devsim, and the ROM file the checks compare against).
//
// --from STEP and --to STEP run only the steps from one to the other (1.5, say),
// a sitting taken up again where it stopped. A step that needs a card an
// earlier step fitted asks for it when it is the first run.
// --fitted: the cards the steps ask for are already on the Backplane, so no
// power-off is asked for to fit one.
// --answers FILE: each question's answer is the next line added to FILE (y, n
// or s, then a note), for a sitting run in the background while someone else
// relays what the person at the bench says; --say speaks every question and
// instruction aloud, for the person at the bench.
// --quiet MS: a program run by a step is left alone for MS before the script asks the board whether it has
// finished, so the polling over USB isn't part of the test.
// --scope HOST: the DS1054Z on the network, its CH1 on PHI2. 1.10 measures PHI2
// at each slow clock with it (bench/scope.py), rather than asking.
// --scope-archive DIR: the folder the scope's captures are saved in. They are
// bulk, kept off the repository, so there is no default: --scope needs it.
//
// On the guarded release (devboard_guard) each step is watched by its guard: a
// reset or a watchdog warning during a step fails it, with the guard's record;
// late batches and moved cycles are noted. A board found in safe mode is
// started again, so the next step can run.
//
// With --devsim, devsim serves a fresh card with a 65C22 at IO 6 and the COB
// Memory Card on the bus as well as the video and sound test cards; a power-off
// is devsim stopped and started again on the same card; the steps for a
// person, a scope or a cable are passed over and say so; the run is logged in
// a scratch folder unless --log-dir says where. It runs from start to finish
// in a few minutes, which is how the script itself is tested before the board.
import { execFile, execFileSync, spawn } from 'node:child_process'
import { existsSync, mkdirSync, mkdtempSync, readFileSync, writeFileSync, copyFileSync } from 'node:fs'
import { homedir, tmpdir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { createInterface } from 'node:readline/promises'
import { fileURLToPath } from 'node:url'
import { lookup } from 'node:dns/promises'

const here = dirname(fileURLToPath(import.meta.url))
const firmware = resolve(here, '..')
const repo = resolve(firmware, '../..')
const tools = resolve(process.env.FORGE ?? join(repo, '../AC6502-FORGE'), 'bench')
const { DevAgent, DevNet, devPorts, crc32 } = await import(join(firmware, 'tools/dev.mjs'))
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
const emulator = resolve(option('--emulator', process.env.EMULATOR ?? join(repo, '../AC6502-EMULATOR')))
const asmRepo = resolve(option('--asm', join(repo, '../AC6502-ASM')))
const biosFile = join(emulator, 'src/renderer/public/roms/BIOS.bin')
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const MINUTES = Number(option('--minutes', DEVSIM ? '1' : '60'))
const COMMANDS = Number(option('--commands', DEVSIM ? '2000' : '100000'))
const HOURS = Number(option('--hours', DEVSIM ? '0.01' : '0.1'))   // a few minutes: no day's soak (the owner, 2026-12-08)
const FITTED = flag('--fitted')
const ANSWERS = option('--answers')
const SAY = flag('--say')
const SCOPE = option('--scope')
const SCOPE_ARCHIVE = option('--scope-archive')
if (SCOPE && !SCOPE_ARCHIVE) {
  console.error('--scope needs --scope-archive DIR: the folder to save the scope\'s captures in, off the repository')
  process.exit(2)
}
const QUIET_MS = Number(option('--quiet', '0'))

// Each sitting's steps, in order: --from and --to name one of them.
const STEPS = {
  1: ['1.1', '1.2', '1.3', '1.4', '1.5', '1.6', '1.7', '1.8', '1.9', '1.10', '1.11'],
  2: ['2.1', '2.2', '2.3', '2.4', '2.5'],
  3: ['3.1', '3.2', '3.3', '3.4'],
}[SITTING]
const FROM = option('--from', STEPS[0])
const TO = option('--to', STEPS[STEPS.length - 1])
for (const [name, id] of [['--from', FROM], ['--to', TO]]) {
  if (!STEPS.includes(id)) {
    console.error(`${name} ${id}: sitting ${SITTING}'s steps are ${STEPS.join(', ')}`)
    process.exit(2)
  }
}
if (STEPS.indexOf(FROM) > STEPS.indexOf(TO)) {
  console.error(`--from ${FROM} comes after --to ${TO}`)
  process.exit(2)
}
const inRange = (id) => STEPS.indexOf(id) >= STEPS.indexOf(FROM) && STEPS.indexOf(id) <= STEPS.indexOf(TO)
const PART = FROM !== STEPS[0] || TO !== STEPS[STEPS.length - 1]

// --- The run's record: each step's result, and the lines printed. ---

const results = []
const lines = []
function say(text) {
  console.log(text)
  lines.push(text)
}
function record(id, title, status, detail = '', data) {
  results.push({ id, title, status, detail, ...(data ? { data } : {}) })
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
    console.error(`AC6502-EMULATOR isn't at ${emulator}: --devsim needs its BIOS 1.8 and Wizards Lab. Give --emulator DIR.`)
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

// A question for the person at the bench: y, n, or s (skip), and a note. The
// answer is typed here, or with --answers is the next line added to that file.
const rl = ASK_NOTHING || ANSWERS ? null : createInterface({ input: process.stdin, output: process.stdout })
const completeLines = () => (existsSync(ANSWERS) ? readFileSync(ANSWERS, 'utf8').split('\n').slice(0, -1) : [])
let answersRead = ANSWERS ? completeLines().length : 0   // lines already there answer nothing
function speak(text) {
  if (!SAY) return
  try { spawn('say', [text.replace(/\$/g, '')], { stdio: 'ignore', detached: true }).unref() } catch {}
}
async function hear(prompt) {
  say(prompt)
  speak(prompt.split('\n').map((l) => l.trim()).filter(Boolean)[0] ?? '')
  if (!ANSWERS) return rl.question('  > ')
  for (;;) {
    const got = completeLines()
    if (got.length > answersRead) {
      const answer = got[answersRead++]
      say(`  > ${answer}`)
      return answer
    }
    await sleep(500)
  }
}
async function ask(question, why = 'a person at the bench') {
  if (ASK_NOTHING) return { status: 'skip', detail: DEVSIM ? `devsim: ${why} does this on the board` : 'skipped (--yes)' }
  const answer = (await hear(`\n  ${question}\n  Passed? y / n / s(kip), then a note:`)).trim()
  const status = /^y/i.test(answer) ? 'pass' : /^n/i.test(answer) ? 'fail' : 'skip'
  return { status, detail: answer.replace(/^[yns]\w*\s*/i, '') || (status === 'skip' ? 'skipped' : '') }
}
// Something only a person can do, then Enter (or any line, with --answers): on
// devsim, done here if it can be.
async function doThen(instruction, onDevsim) {
  if (DEVSIM) return onDevsim ? onDevsim() : undefined
  if (ASK_NOTHING) return undefined
  await hear(`\n  ${instruction}\n  Press Enter${ANSWERS ? ' (any line)' : ''} when done.`)
}

// A power-off: on the board, by hand; on devsim, devsim stopped and started.
// The DEV Board has no power switch: its USB cable is its power, so the ports
// close first and open again once it is back.
let poweredOff = false   // a power-off this step asked for: the guard's new boot is no fault
async function powerCycle(work = 'Wait five seconds.') {
  poweredOff = true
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
// are always there) and with --yes, nothing to do; with --fitted, it's there.
async function fitCard(instruction) {
  if (DEVSIM || ASK_NOTHING) return
  if (FITTED) {
    say(`  Already on the Backplane (--fitted): ${instruction}`)
    return
  }
  await powerCycle(instruction)
}
const OUTPUT_BOARD_FIT = "Plug the VCS Output Board's ribbon into the DEV Board's J5, nothing in J4, no Backplane (the owner: the Backplane with its cards, or the Output Board, never both): its J7 shunts beside $9800 (IO 7) and $9C00 (IO 8), J6 on IRQB, JP1 cut. A VGA monitor on its video, an amplified speaker on its AUDIO jack."

// The guarded release's guard (devboard_guard answers `guard`); null from any
// other firmware, or devsim. After a reset the ports are opened again.
async function guardNow() {
  if (DEVSIM) return null
  for (let attempt = 0; attempt < 2; attempt++) {
    try {
      const g = await agent.command('guard', 5000)
      return g.ok && g.fw === 'dbc-guard' ? g : null
    } catch {
      // The board reset (its USB came and went), or is resetting: open the ports again.
      closePorts()
      for (let i = 0; i < 60 && !devPorts(); i++) await sleep(500)
      await sleep(2000)
      try { openPorts() } catch { return null }
    }
  }
  return null
}
// What the guard saw between two of its answers: a reset or a warning (either
// fails the step), late batches, slow seconds and moved cycles. A board left in
// safe mode is started again and the BIOS waited for.
async function guardSince(before) {
  if (!before) return null
  const after = await guardNow()
  if (!after) return { failed: true, text: 'the guard stopped answering' }
  const notes = []
  let failed = false
  if (after.boots !== before.boots && poweredOff && after.reason === 'power' && after.mode === 'normal') {
    notes.push('powered off and on, as asked')
  } else if (after.boots !== before.boots) {
    failed = true
    const w = after.lastWarning
    notes.push(`the board reset (${after.reason}), into ${after.mode} mode` +
      (w ? `; the warning: ${w.exc === 0 ? 'loop()' : w.exc === 138 ? `a batch, ${w.batchUs} us in` : `exception ${w.exc}`} at PC 0x${w.pc.toString(16)}` : ''))
  } else {
    if (after.warnings > before.warnings) { failed = true; notes.push(`${after.warnings - before.warnings} watchdog warning(s)`) }
    if (after.lates > before.lates) {
      const list = (await agent.command('lates', 5000).catch(() => null))?.lates ?? []
      const fresh = list.slice(-Math.min(after.lates - before.lates, list.length))
      notes.push(`${after.lates - before.lates} late batch(es)${fresh.length ? `, up to ${Math.max(...fresh.map((l) => l.us))} us` : ''}`)
    }
    if (after.slowSeconds > before.slowSeconds) notes.push(`${after.slowSeconds - before.slowSeconds} slow second(s)`)
    if (after.moves > before.moves) notes.push(`${(after.moves - before.moves).toLocaleString()} moved cycles`)
  }
  if (after.mode === 'safe') {
    await agent.command('start', 5000).catch(() => {})
    await sleep(8000)
    await guardNow()
    notes.push((await basicReady(30000)) ? 'started again, BASIC at its prompt' : 'started again, but BASIC never reached its prompt')
  }
  return { failed, text: notes.length ? `guard: ${notes.join(', ')}` : 'guard: nothing' }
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
// dev-memtest, assembled at $1E00: its bytes, and where its mask and error count are.
function memTest() {
  mkdirSync(build, { recursive: true })
  execFileSync('ca65', ['-o', join(build, 'dev-memtest.o'), '-l', join(build, 'dev-memtest.lst'), join(here, 'programs', 'dev-memtest.asm')])
  execFileSync('ld65', ['-t', 'none', '-o', join(build, 'dev-memtest.bin'), join(build, 'dev-memtest.o')])
  const bytes = readFileSync(join(build, 'dev-memtest.bin'))
  const at = (name) => {
    const m = readFileSync(join(build, 'dev-memtest.lst'), 'utf8').match(new RegExp(`^([0-9A-F]{6})\\s+1\\s+(?:[0-9A-F]{2}\\s+)*\\s*${name}:`, 'm'))
    if (!m) throw new Error(`dev-memtest.lst has no ${name}`)
    return parseInt(m[1], 16)
  }
  return { bytes, start: 0x1e00, mask: at('mask'), errors: at('errors') }
}
async function runProgram(name, { timeoutMs = 120000, onStarted } = {}) {
  const { data, labels } = buildProgram(name)
  const file = `${name.toUpperCase()}.PRG`
  try {
    await agent.upload(data, `/Programs/${file}`)
  } catch (error) {   // once, on 2026-12-08, uploads broke on the agent port: a second try, noted
    say(`  the upload of ${file} broke (${error.message}): again`)
    await sleep(1000)
    await agent.upload(data, `/Programs/${file}`)
  }
  await agent.must(`load program ${file}`)
  await ace.type('SYS 2060\r')
  // --quiet MS: nothing sent to the board for MS after the program starts, so the test's own polling over USB
  // isn't part of what it measures (2026-12-08, 1.5's timer)
  if (QUIET_MS) await sleep(QUIET_MS)
  const until = Date.now() + timeoutMs
  let startedAt = null, startedWall = null
  for (;;) {
    if (onStarted && startedAt === null && labels.started !== undefined) {
      const s = await agent.command(`read ${labels.started} 1`)
      if (s.bytes === 'A5') {
        startedWall = Date.now()
        startedAt = (await agent.command('registers')).registers.cycles
      }
    }
    const d = await agent.command(`read ${labels.done} 1`)
    if (d.bytes === 'A5') break
    if (Date.now() > until) throw new Error(`${name} didn't finish in ${timeoutMs / 1000} s`)
    await sleep(onStarted && startedAt !== null ? 2 : 20)
  }
  const doneWall = Date.now()
  const doneAt = (await agent.command('registers')).registers.cycles
  const size = labels.done - labels.results + 1
  const r = await agent.command(`read ${labels.results} ${size}`)
  const bytes = Buffer.from(r.bytes, 'hex')
  const at = (label, n = 1) => (n === 2 ? bytes.readUInt16LE(labels[label] - labels.results) : bytes[labels[label] - labels.results])
  const atOffset = (label, i) => bytes[labels[label] - labels.results + i]
  return { at, atOffset, startedAt, doneAt, startedWall, doneWall }
}

const rom = existsSync(biosFile) ? readFileSync(biosFile) : null

// bench/scope.py on the DS1054Z at --scope: its answer; scopeAsync's while the bench does something else.
const scopePython = process.env.SCOPE_PYTHON ?? join(homedir(), '.venvs/scope/bin/python')
function scope(...args) {
  const out = JSON.parse(execFileSync(scopePython, [join(here, 'scope.py'), '--host', SCOPE, ...args], { encoding: 'utf8', timeout: 300000, maxBuffer: 16 << 20 }))
  if (out.error) throw new Error(`scope.py: ${out.error}`)
  return out
}
function scopeAsync(...args) {
  return new Promise((resolve, reject) => execFile(scopePython, [join(here, 'scope.py'), '--host', SCOPE, ...args],
    { encoding: 'utf8', timeout: 400000, maxBuffer: 16 << 20 }, (error, stdout) => (error ? reject(error) : resolve(JSON.parse(stdout)))))
}

// --- The steps. ---

async function step(id, title, body) {
  if (!inRange(id)) return
  say(`\n${id}. ${title}`)
  poweredOff = false
  const before = await guardNow()
  let r
  try {
    r = await body()
  } catch (error) {
    r = { status: 'fail', detail: error.message }
  }
  const guard = await guardSince(before)
  if (r || guard?.failed) {
    const status = guard?.failed ? 'fail' : r.status
    record(id, title, status, [r?.detail, guard?.text].filter(Boolean).join('; '), r?.data)
  }
}

async function selftest(label) {
  const r = (await agent.must('selftest', 30000)).selftest
  return { r, text: `${label}${r.cycles.toLocaleString()} cycles/s, CPU ${(r.cpuShare * 100).toFixed(1)}%, ${r.moves} moved, lead ≥ ${r.lowestLead}, PHI2 ${r.phi2Phase ?? '-'} clocks off${r.problems.length ? '; ' + r.problems.join('; ') : ''}` }
}

// --- The scope's steps (--scope): dev-scope's pattern on the bus, captured once and shared. ---

const ns = (s) => (s ? (s.min === s.max ? `${s.min} ns` : `${s.min}-${s.max} ns (median ${s.median})`) : '-')
const scopeArchive = SCOPE_ARCHIVE && resolve(SCOPE_ARCHIVE)
const stamp = new Date().toISOString().replace(/[:.]/g, '-').slice(0, 19)
function saveTo(kind) {
  mkdirSync(scopeArchive, { recursive: true })
  return join(scopeArchive, `${stamp}-${kind}.npz`)
}
// dev-scope runs for ever with the GPIO Card's stand-in off; a reset ends it.
async function startPattern() {
  await switchAndReset('gpio', 'bus')
  const { data } = buildProgram('dev-scope')
  await agent.upload(data, '/Programs/DEV-SCOPE.PRG')
  await agent.must('load program DEV-SCOPE.PRG')
  await ace.type('SYS 2060\r')
  await sleep(1000)
}
async function stopPattern() {
  await agent.must('reset')
  await sleep(3000)
  await switchAndReset('gpio', 'internal')
}
let busCapture = null, scopeSelftest = null
async function scopeBus() {
  if (busCapture) return busCapture
  await startPattern()
  try {
    busCapture = scope('bus', '--save', saveTo('bus'))
    scopeSelftest = (await agent.must('selftest', 30000)).selftest
  } finally {
    await stopPattern()
  }
  if (!busCapture.captured) {
    const why = busCapture.why
    busCapture = null
    throw new Error(`the bus not captured: ${why}`)
  }
  return busCapture
}

async function sitting1() {
  say('Sitting 1: the Teensy, then the bus with real cards')
  await step('1.1', "selftest's report", async () => {
    const { r, text } = await selftest('')
    const serious = r.problems.filter((p) => !/Storage\.bin|SD card/.test(p))
    return { status: serious.length || r.lateIdles || r.lateLatches ? 'fail' : 'pass', detail: text, data: { selftest: r } }
  })
  await step('1.2', 'PHI2 on the scope at 1 MHz: the period, the high time, the spread', async () => {
    if (!SCOPE) return ask('Scope PHI2 (pin 13, or the bus): 1.000 µs period, 50% high, steady.', 'the scope')
    const b = await scopeBus()
    const p = b.phi2
    const ok = p.periods.min >= 995 && p.periods.max <= 1005 && p.high.min >= 490 && p.high.max <= 510
    return { status: ok ? 'pass' : 'fail', detail: `at J7, ${p.periods.n.toLocaleString()} periods at ${b.sampleNs} ns a sample: ${ns(p.periods)}; high ${ns(p.high)}; ${p.bottom} to ${p.top} V`, data: { phi2: p } }
  })
  await step('1.3', "The margins: where a read's byte is taken, the latest the address goes out", async () => {
    if (!SCOPE) return ask('Scope an external read (IO 8): the address settles before PHI2 rises, the byte is taken before it falls. Note the margins in lib/bus/timing.h if they move.', 'the scope')
    const b = await scopeBus()
    const r = b.reads
    // The byte is taken 50 clocks (83 ns) before PHI2 falls. The 65C22 is read with D0 going up and down over
    // what the bus held; each card's D0 has to be there and steady by the latch, with at least a W65C02S's
    // read set-up (tDSR, 10 ns) to spare. The video and sound cards are each read over a held 0 and a held 1:
    // reading anything but what was held shows the card driving D0. The address goes out at least BUS_SETUP
    // (50 clocks, 83 ns) before PHI2 rises, by design.
    const timed = (c) => c.edge && c.latchMargin.min >= 10 && c.changedAfter === 0
    const viaOk = r.viaUp.n > 0 && r.viaUp.ones === r.viaUp.n && r.viaDown.ones === 0 && timed(r.viaUp) && timed(r.viaDown)
    const cardOk = (c) => c.n > 0 && c.differFromHeld > 0 && timed(c)
    const setupOk = b.address.setup && b.address.setup.min >= 75
    const st = scopeSelftest
    const ok = viaOk && cardOk(r.vdp) && cardOk(r.sid) && setupOk && st && !st.lateIdles && !st.lateLatches
    const volts = (c) => `${c.voltsHigh ?? '-'} V high, ${c.voltsLow ?? '-'} V low at the latch`
    const edge = (c) => (c.edge ? `D0 moved ${ns(c.edge)} after PHI2 rose, ${c.latchMargin.min} ns or more before the byte is taken${c.changedAfter ? `, ${c.changedAfter} changed again` : ''}` : 'no D0 edge to time')
    const each = [
      `the 65C22: read up ${r.viaUp.ones}/${r.viaUp.n} high, ${edge(r.viaUp)}; read down ${r.viaDown.n - r.viaDown.ones}/${r.viaDown.n} low, ${edge(r.viaDown)}; ${volts(r.viaUp)}`,
      `the pico9918: ${r.vdp.differFromHeld} of ${r.vdp.n} reads not what the bus held (over 0: ${r.vdpOver0.ones} high of ${r.vdpOver0.n}; over 1: ${r.vdpOver1.ones} of ${r.vdpOver1.n}), ${edge(r.vdp)}; ${volts(r.vdp)}`,
      `the ARMSID: ${r.sid.differFromHeld} of ${r.sid.n} not what was held (over 0: ${r.sidOver0.ones} high of ${r.sidOver0.n}; over 1: ${r.sidOver1.ones} of ${r.sidOver1.n}), ${edge(r.sid)}; ${volts(r.sid)}`,
    ]
    return {
      status: ok ? 'pass' : 'fail',
      detail: `${b.externals.toLocaleString()} external cycles in ${b.passes.toLocaleString()} passes of dev-scope (${b.unplaced} out of place); ` +
        `the address (A14) out ${ns(b.address.out)} after PHI2 fell, ${ns(b.address.setup)} before it rose; ${each.join('; ')}; ` +
        (st ? `selftest under the pattern: ${st.externals.toLocaleString()} externals, ${st.moves.toLocaleString()} moved, CPU ${(st.cpuShare * 100).toFixed(1)}%, late idles ${st.lateIdles}, late bytes ${st.lateLatches}` : 'no selftest'),
      data: { address: b.address, reads: r, selftest: st },
    }
  })
  await step('1.4', 'RWB and the data pins at each turn-round; set-up and hold; RESB low from power-on', async () => {
    if (!SCOPE) return ask('Scope RWB against D0 at a write after a read, and RESB from power-on: low before anything else moves.', 'the scope')
    const b = await scopeBus()
    const w = b.writes
    const notes = [`writes: RWB low ${ns(w.rwbSetup)} before PHI2 rose, high ${ns(w.rwbHold)} after it fell; ` +
      `the byte on D0 ${ns(w.dataAfterRwbLow)} after RWB fell, ${ns(w.dataSetup)} before PHI2 fell, held ${ns(w.dataHold)} after; ` +
      `the address held ${ns(b.address.hold)} after PHI2 fell (the W65C02S: tAH and tDHW 10 ns, tADS 30 ns)`]
    // The W65C02S's figures, which the cards are built for: hold 10 ns, write data held 10 ns; a W65C22's RWB
    // set-up (tACW) 10 ns.
    let ok = b.address.hold?.min >= 10 && w.rwbHold?.min >= 10 && w.rwbSetup?.min >= 10 && w.dataSetup?.min >= 10 && w.dataAfterRwbLow?.min >= 0
    const data = { address: b.address, writes: w }
    // The order of RWB and the data pins at each turn-round shows on the bus as the byte arriving after RWB
    // falls (above). Whether the Teensy lets go of its pins before U5 drives them is on U5's other side, which
    // isn't probed: the code turns them in the safe order, and devsim's board model checks it (rule FIGHT).
    // RESB from power-on, against PHI2: armed and read in one connection, in the background, while the power is off.
    await doThen('Move CH3 from J7 pin 13 (RWB) to J7 pin 3 (RESB).')
    const resb = scopeAsync('poweron', '--save', saveTo('poweron'))
    await sleep(6000)   // arming takes about 3 s
    await powerCycle('Wait five seconds.')
    const on = await resb
    data.poweron = on
    const onOk = on.captured && on.resbHighBeforeRelease === 0 && on.phi2FirstEdgeMs !== null && on.releaseMs !== null && on.phi2FirstEdgeMs < on.releaseMs
    notes.push(on.captured
      ? `power-on: at the window's start PHI2 ${on.startVolts.phi2} V and RESB ${on.startVolts.resb} V; PHI2 started at ${on.phi2FirstEdgeMs} ms, RESB at most ${on.resbMaxBeforeRelease} V until it was released at ${on.releaseMs} ms (${on.resbHighBeforeRelease} samples over 2 V before)`
      : `the power-on not captured: ${on.why}`)
    ok = ok && onOk
    return { status: ok ? 'pass' : 'fail', detail: notes.join('; '), data }
  })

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
    const offs = Array.from({ length: Math.min(p.at('offCount'), 8) }, (_, i) => p.atOffset('offs', i))   // the first 8 counts not 8
    const ok = misses === 0 && passes === 80 && timing === 0 && (ifr & 0x40) !== 0
    return { status: ok ? 'pass' : 'fail', detail: `${passes} passes of 5 registers x 256 values, ${misses} read back wrong; timer 1 read 8 cycles apart 256 times, ${timing} not 8${offs.length ? ` (${offs.join(', ')}${timing > offs.length ? ', ...' : ''})` : ''}, the last ${diff}; IFR $${ifr.toString(16)}` }
  })
  await step('1.6', 'Video card at IO 8: VRAM written and read back, the frame rate', async () => {
    await fitCard(OUTPUT_BOARD ? OUTPUT_BOARD_FIT : 'Fit the VGA Card at IO 8.')
    if (!(await basicReady())) throw new Error('BASIC is not at its prompt')
    const p = await runProgram('dev-vdp', { timeoutMs: 120000, onStarted: true })
    const misses = p.at('misses', 2)
    // 120 frames timed by this Mac's clock (to a few ms in 2 s): the 6502's own count of cycles leaves out the
    // periods its accesses were moved by (2026-12-08: 71.4 by that count, with 357,000 moved), so it is beside it
    const hz = p.startedWall !== null ? 120 / ((p.doneWall - p.startedWall) / 1000) : NaN
    const byCycles = p.startedAt !== null ? 120 / ((p.doneAt - p.startedAt) / 1e6) : NaN
    await agent.must('reset')
    await sleep(3000)
    const ok = misses === 0 && ((hz > 58 && hz < 62) || (hz > 48.5 && hz < 51.5))
    const picture = ok ? await ask('The BIOS screen is back after the reset, clean.', 'a person looking at the screen') : null
    return { status: ok && picture?.status !== 'fail' ? 'pass' : 'fail', detail: `16 KB of VRAM, ${misses} bytes wrong; ${hz.toFixed(2)} frames a second (by the 6502's cycles ${byCycles.toFixed(2)})${picture ? '; ' + picture.detail : ''}` }
  })
  await step('1.7', 'Sound card at IO 7: OSC3, and a scale by ear', async () => {
    // The Output Board was fitted at 1.6, unless this sitting starts here.
    if (!OUTPUT_BOARD) await fitCard('Fit the Sound Card at IO 7, with an amplified speaker on its AUDIO jack.')
    else if (FROM === '1.7') await fitCard(OUTPUT_BOARD_FIT)
    if (!(await basicReady())) throw new Error('BASIC is not at its prompt')
    // The scale plays once, about 2 s, a few seconds after this: only once the person is listening.
    await doThen('Ready to listen? The scale, C to C, plays once, about 4 s, a few seconds after you say so.')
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
      // RAM off: the BIOS runs from the card's RAM, and dev-memtest writes and
      // reads back $2000-$7EFF, above BASIC, twice (its pattern, then inverted).
      // It is POKEd in through BASIC: `load program` writes the DEV's own RAM.
      // (A loop in BASIC took over ten minutes at 1 MHz.)
      await switchAndReset('ram', 'bus')
      await ace.query('NEW', 10000)
      const test = memTest()
      await ace.poke(test.start, test.bytes)
      const back = Buffer.from(await ace.peek(test.start, test.bytes.length))
      if (!back.equals(test.bytes)) throw new Error("dev-memtest didn't read back as POKEd, through the card's RAM")
      errors = 0
      for (const mask of [0, 255]) {
        await ace.query(`POKE ${test.errors},0:POKE ${test.errors + 1},0:POKE ${test.mask},${mask}:SYS ${test.start}`, 30000)
        errors += await ace.value(`PEEK(${test.errors})+256*PEEK(${test.errors + 1})`)
      }
      notes.push(`RAM off: the BIOS ran from the card's RAM; $2000-$7EFF written and read back twice (a pattern, then inverted), ${errors} wrong`)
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
  await step('1.9', 'RDY: pulled low by hand on an external read and an external write', async () => {
    const question = 'Hold RDY low (a wire to GND on the Backplane) while BASIC runs a loop writing and reading IO 7: the core waits, PHI2 does not stop; let go and it goes on.'
    if (DEVSIM || ASK_NOTHING) return ask(question, 'a person with a wire')
    // The loop: the sound chip's volume written 0 and OSC3 read, over and over
    // (IO 7, always the bus; nothing on the screen moves). The 6502's PC is
    // sampled while RDY is held and after: held, it stays on the one access.
    if (!(await basicReady())) throw new Error('BASIC is not at its prompt')
    await ace.query('NEW', 10000)
    await ace.type('10 POKE 38936,0:A=PEEK(38939):GOTO 10\r')
    await ace.type('RUN\r')
    await sleep(1000)
    const sample = async (seconds) => {
      const pcs = new Set()
      let cycles = null
      for (const until = Date.now() + seconds * 1000; Date.now() < until; ) {
        const r = (await agent.must('registers')).registers
        pcs.add(r.pc)
        cycles ??= r.cycles
        await sleep(200)
      }
      const r = (await agent.must('registers')).registers
      return { pcs: pcs.size, cycles: r.cycles - cycles }
    }
    const running = await sample(2)
    await doThen('Hold RDY low now (J7 pin 9 to GND, pin 1) and keep it there; the script samples for 5 s once you say so.')
    const held = await sample(5)
    // PHI2 on the scope while RDY is still held: three readings, two of them 1 MHz to count as running (one
    // reading of 0 Hz on 2026-12-08 came while the scope read 1 MHz three times out of three with RDY free)
    const readings = SCOPE ? [0, 1, 2].map(() => scope('freq', 'CHAN1', '1000000').freq ?? 0) : []
    const phi2 = SCOPE ? { freq: readings.filter((f) => Math.abs(f - 1e6) < 1e4).length >= 2 ? 1e6 : 0, readings } : null
    await doThen('Let RDY go.')
    await sleep(1000)
    const after = await sample(2)
    await agent.must('reset')
    await sleep(3000)
    await basicReady(30000)
    const heard = await ask(question, 'a person with a wire')
    const ok = running.pcs > 1 && held.pcs === 1 && after.pcs > 1 && (!phi2 || Math.abs(phi2.freq - 1e6) < 1e4) && heard.status !== 'fail'
    return {
      status: ok ? 'pass' : 'fail',
      detail: `the PC took ${running.pcs} values in 2 s running, ${held.pcs} in 5 s with RDY held, ${after.pcs} in 2 s after; ` +
        `cycles counted ${running.cycles.toLocaleString()}, ${held.cycles.toLocaleString()}, ${after.cycles.toLocaleString()}` +
        `${phi2 ? `; PHI2 on the scope while held: ${phi2.readings.map((f) => `${(f / 1e6).toFixed(4)} MHz`).join(', ')}` : ''}; ${heard.detail}`,
    }
  })
  await step('1.10', 'Slow clocks: 500 kHz down to 1 Hz, Run, Stop and Step', async () => {
    const notes = []
    let ok = true
    const seen = []
    try {
      for (const hz of [500000, 100000, 10000, 1000, 100, 10, 1]) {
        await agent.must(`clock ${hz}`)
        const a = (await agent.must('registers')).registers.cycles
        const t = Date.now()
        await sleep(hz >= 100 ? 1000 : 3000)
        const b = (await agent.must('registers')).registers.cycles
        const rate = (b - a) / ((Date.now() - t) / 1000)
        const near = hz >= 100 ? Math.abs(rate - hz) / hz < 0.1 : Math.abs(rate - hz) <= 2
        // PHI2 itself, on the scope: within 1% of the clock asked for, half high.
        let onScope = ''
        if (SCOPE) {
          const m = scope('freq', 'CHAN1', String(hz))
          const right = m.captured && m.freq && Math.abs(m.freq - hz) / hz < 0.01 && m.high && m.low && Math.abs(m.high - m.low) / (m.high + m.low) < 0.02
          if (!right) ok = false
          seen.push(right)
          onScope = m.captured ? `, PHI2 ${m.freq?.toPrecision(5)} Hz, ${((m.high / (m.high + m.low)) * 100).toFixed(1)}% high${right ? '' : ' (off)'}` : ', PHI2 not captured'
        }
        await agent.must('stop')
        const s = await agent.must('tick', 10000)
        await agent.must('run')
        if (!near || !s.cycles.length) ok = false
        notes.push(`${hz} Hz: ${Math.round(rate)}/s${near ? '' : ' (off)'}${onScope}`)
      }
    } finally {
      await agent.must('clock 1000000')   // whatever happened, the machine back at 1 MHz
      await agent.must('run')
    }
    const scopeSaid = SCOPE
      ? { status: seen.every(Boolean) ? 'pass' : 'fail', detail: 'PHI2 measured on the scope at each speed' }
      : await ask('Through those speeds, PHI2 was the only thing on the scope that changed rate.', 'the scope')
    return { status: ok && scopeSaid.status !== 'fail' ? 'pass' : 'fail', detail: notes.join(', ') + (scopeSaid.detail ? '; ' + scopeSaid.detail : '') }
  })
  await step('1.11', `All the cards on the Backplane, the BIOS at its prompt, for ${MINUTES} minutes`, async () => {
    await fitCard(OUTPUT_BOARD ? OUTPUT_BOARD_FIT : 'Fit every card: GPIO, VGA, Sound and Memory.')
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
    return { status: ok ? 'pass' : 'fail', detail: `BASIC answered ${rounds - bad} of ${rounds} times; ${text}`, data: { selftest: r } }
  })
}

// --- Sitting 2's own: the board's address, the cable, the timed program, the
// commands checked, the browsers. ---

// The board's address for the commands: its IP from the agent port, so the
// checks measure the board, not name lookups (2.4 checks 6502.local); --address
// says otherwise. On devsim, devsim's own.
let boardAddress = null
async function target() {
  if (DEVSIM || argv.includes('--address')) return address()
  if (!boardAddress) {
    for (let i = 0; i < 60 && !boardAddress; i++) {
      boardAddress = (await agent.must('network')).network.address
      if (!boardAddress) await sleep(500)
    }
    if (!boardAddress) throw new Error('the board has no network address: is the cable in, and the network on?')
  }
  return boardAddress
}

// The network out or back, then the board's own word for it on the agent port:
// out when it has no address or isn't listening, back when it has both. By
// hand, the person at the bench pulls the cable and puts it back; on devsim
// and with --yes, or by the switch, the network is turned off and on instead.
// Says which. The owner's hands are asked for twice in the sitting, both near
// its start: 2.1's cable out, and one pull in 2.2 (the owner, 2026-12-08).
async function cable(out, how = 'hand') {
  const byHand = how === 'hand' && !DEVSIM && !ASK_NOTHING
  if (byHand) say(`\n  ${out ? 'Pull the Ethernet cable out of the DEV Board, and keep it out until the script asks for it back.' : 'Put the Ethernet cable back into the DEV Board.'} The script goes on when the board sees it.`)
  else await agent.must(out ? 'network off' : 'network on')
  const until = Date.now() + 300000
  for (;;) {
    const n = (await agent.must('network')).network
    const up = n.listening && n.address !== null
    if (out ? !up : up) {
      if (!out && boardAddress && n.address !== boardAddress && !DEVSIM) throw new Error(`the board came back at ${n.address}, not ${boardAddress}`)
      return byHand ? 'the cable' : how === 'hand' ? 'the network turned off and on (no one to pull the cable)' : 'the network switched off and on'
    }
    if (Date.now() > until) throw new Error(out ? 'the board never lost its link: was the cable pulled?' : 'the board never got its address back')
    await sleep(500)
  }
}
// Out for ten seconds, with whatever is going on, then back: started, and
// left to run beside the traffic. It never rejects: a pull that went wrong
// ends with `failed` and says why. `at` is when it was asked for, `backAt`
// when it ended.
function startPull(by = 'hand') {
  const pull = { at: Date.now(), backAt: null, done: false, result: null }
  pull.promise = (async () => {
    const how = await cable(true, by)
    const t = Date.now()
    await sleep(10000)
    await cable(false, by)
    return { how, outMs: Date.now() - t }
  })()
    .catch((e) => ({ how: `the cable (${e.message})`, outMs: 0, failed: true }))
    .then((result) => Object.assign(pull, { result, done: true, backAt: Date.now() }).result)
  return pull
}
const pullSaid = (pull) => (pull ? (pull.result.failed ? pull.result.how : `${pull.result.how} out for ${(pull.result.outMs / 1000).toFixed(0)} s`) : 'the cable never pulled')

// The timed program: dev-scope's endless pattern, run at every clock speed.
// Its reads of the video and sound windows (IO 8, IO 7) go out on the bus with
// or without a card there; its 65C22 is the GPIO stand-in's, inside the DEV.
// A reset ends it.
async function startTimed() {
  await agent.must('clock 1000000')
  if (!(await basicReady(30000))) throw new Error('BASIC is not at its prompt')
  const { data } = buildProgram('dev-scope')
  await agent.upload(data, '/Programs/DEV-SCOPE.PRG')
  await agent.must('load program DEV-SCOPE.PRG')
  await ace.type('SYS 2060\r')
  await sleep(1000)
}
async function stopTimed() {
  await agent.must('clock 1000000')
  await agent.must('reset')
  await sleep(3000)
  if (!(await basicReady(30000))) throw new Error('after the timed program, BASIC never reached its prompt')
}
// One second at the clock's speed now, timed by the board's own counts: the
// counts at its start, and at its end with PHI2's phase (measured after them,
// as selftest's is). Unlike selftest, which holds every port while it measures,
// commands go on inside the window.
async function counted(ms = 1000) {
  const a = (await agent.must('counts')).counts
  await sleep(ms)
  const b = (await agent.must('counts phase')).counts
  const d = (k) => b[k] - a[k]
  return {
    running: a.running && b.running, frequency: b.frequency, millis: d('millis'), cycles: d('cycles'), externals: d('externals'),
    moves: d('moves'), lateIdles: d('lateIdles'), lateLatches: d('lateLatches'),
    cpuShare: d('busyClocks') / ((d('millis') * b.cpuHz) / 1000), phi2Phase: b.phi2Phase,
  }
}
// A second at each of the clock's speeds, 1 MHz first, and 1 MHz again after.
async function atEachSpeed() {
  const speeds = ((await agent.must('clock')).choices ?? [1000000]).slice().sort((a, b) => b - a)
  const results = []
  try {
    for (const hz of speeds) {
      await agent.must(`clock ${hz}`)
      results.push(await counted())
    }
  } finally {
    await agent.must('clock 1000000')
  }
  return results
}
const hzLabel = (hz) => (hz >= 1000000 ? `${hz / 1000000} MHz` : hz >= 1000 ? `${hz / 1000} kHz` : `${hz} Hz`)
// Why a run at one speed isn't on time, against the first case's run at that
// speed: null when it is. PHI2's phase against the DEV's own periods is
// selftest's measure, held to selftest's own limit (30 clocks).
function offTime(r, first) {
  const want = (r.frequency * r.millis) / 1000
  if (!r.running) return 'not running'
  if (Math.abs(r.cycles - want) > Math.max(2, want * 0.01)) return `${r.cycles.toLocaleString()} cycles in ${r.millis} ms`
  if (r.lateIdles || r.lateLatches) return `${r.lateIdles} late idles, ${r.lateLatches} late latches`
  if (r.moves > first.moves) return `${r.moves} moved, against ${first.moves}`
  if (r.phi2Phase !== null && Math.abs(r.phi2Phase) > 30) return `PHI2 ${r.phi2Phase} clocks from its schedule`
  return null
}
// The cases' runs side by side: the same at every speed, or what differed.
function sameInEvery(runs, note) {
  const names = Object.keys(runs)
  const first = runs[names[0]]
  const off = []
  for (const name of names) runs[name].forEach((r, i) => {
    const why = offTime(r, first[i])
    if (why) off.push(`${name} at ${hzLabel(r.frequency)}: ${why}`)
  })
  const firstMoves = first.reduce((n, r) => n + r.moves, 0)
  const phases = names.flatMap((n) => runs[n].map((r) => r.phi2Phase)).filter((p) => p !== null)
  const shares = names.map((n) => `${n} ${(runs[n][0].cpuShare * 100).toFixed(1)}%`).join(', ')
  const said = off.length ? `${off.slice(0, 6).join('; ')}${off.length > 6 ? `, and ${off.length - 6} more` : ''}` : 'every one on time'
  return {
    status: off.length ? 'fail' : 'pass',
    detail: `${names.length} cases at ${first.length} speeds: ${said}${firstMoves ? ` (${firstMoves} moved with ${names[0]})` : ''}; ` +
      `PHI2 ${phases.length ? `${Math.min(...phases)} to ${Math.max(...phases)}` : 'not measured'} clocks from its schedule; ` +
      `the CPU at ${hzLabel(first[0].frequency)}: ${shares}${note ? `; ${note}` : ''}`,
    data: { runs },
  }
}

// Four clients sending `registers` as fast as the board answers, until stopped.
function flood(where) {
  let going = true, sent = 0
  const one = async () => {
    const n = DevNet.open(where)
    while (going) {
      await n.command('registers', 5000).then(() => sent++, () => sleep(50))
    }
  }
  const all = [one(), one(), one(), one()]
  return { async stop() { going = false; await Promise.all(all); return sent } }
}

// The page open in two browsers, each loaded again a second after its last
// load came. At the end each is waited for to show the machine running, with
// no message up; a script error is a failure, a failed load (the cable out)
// isn't.
async function openPages(where) {
  const { openChrome } = await import(join(firmware, 'test/net/chrome.mjs'))
  const tabs = []
  for (let i = 0; i < 2; i++) {
    const tab = await openChrome(join(work, `chrome-${i}-${Date.now()}`))
    await tab.cdp('Page.navigate', { url: `http://${where}/` })
    if (!(await tab.until(`document.getElementById('state').textContent === 'Running'`, 15000))) {
      tab.close()
      for (const t of tabs) t.close()
      throw new Error(`browser ${i} never showed the page`)
    }
    tabs.push(tab)
  }
  let going = true, loads = 0
  const loops = tabs.map(async (tab) => {
    while (going) {
      const n = tab.statuses.length
      await tab.cdp('Page.reload').catch(() => {})
      for (let i = 0; i < 100 && tab.statuses.length === n && going; i++) await sleep(100)
      if (tab.statuses.length > n) loads++
      await sleep(1000)
    }
  })
  return {
    async close() {
      going = false
      await Promise.all(loops)
      const fine = [], errors = []
      for (const tab of tabs) {
        await tab.cdp('Page.reload').catch(() => {})
        fine.push(await tab.until(`document.getElementById('state').textContent === 'Running' && document.getElementById('message').className === ''`, 15000))
        errors.push(...tab.problems.filter((p) => p.startsWith('exception:')))
        tab.close()
      }
      const ok = fine.every(Boolean) && !errors.length
      return { ok, text: `the page loaded ${loads.toLocaleString()} times in two browsers, ${ok ? 'both fine at the end' : `${fine.filter(Boolean).length} of 2 fine at the end${errors.length ? `, script errors: ${errors.slice(0, 2).join('; ')}` : ''}`}` }
    },
  }
}

// The heap in use, as the board says (info's `heap`), with nothing going on:
// the least of three looks a second apart.
async function heapNow() {
  let least = Infinity
  for (let i = 0; i < 3; i++) {
    await sleep(1000)
    least = Math.min(least, (await agent.must('info')).heap)
  }
  return least
}
const HEAP_SLACK = 4096   // bytes: a leak of a byte a command over 100,000 is far past it
function heapSaid(before, after) {
  const grew = after - before
  return { ok: grew <= HEAP_SLACK, text: `the heap ${before.toLocaleString()} bytes before, ${after.toLocaleString()} after (${grew >= 0 ? '+' : ''}${grew.toLocaleString()})` }
}
// How the machine and the network ended: running, listening, at its address.
async function endedWell(where) {
  const info = await agent.must('info')
  const n = info.network
  const answers = await DevNet.open(where).command('info', 10000).then((a) => a.ok, () => false)
  const ok = info.running && n.listening && answers && (DEVSIM || !boardAddress || n.address === boardAddress)
  return { ok, text: ok ? `the machine running, the board answering at ${n.address}` : `running ${info.running}, listening ${n.listening}, at ${n.address}, answering ${answers}` }
}

// The network test's commands (test/net's stability check): `read` of the ROM at random, each answer checked against
// the ROM file, from four clients, with the cable pulled and put back early in
// the run (3,000 commands in, or a third of a shorter run), so the person at
// the bench is done in a minute. A command not answered is sent again until it
// is, the run going on until the cable is back; one not answered in three
// minutes is lost.
async function commandsChecked(total, withPages) {
  const where = await target()
  const romStart = Math.max(0x10000 - rom.length, 0xA000)
  const warm = DevNet.open(where)
  for (let i = 0; i < 1000; i++) await warm.must('registers')
  const heapBefore = await heapNow()
  const pages = withPages ? await openPages(where) : null
  let done = 0, ok = 0, wrong = 0, lost = 0, resent = 0, pull = null, paged = null
  const worker = async () => {
    const n = DevNet.open(where)
    while (done < total || (pull && !pull.done)) {
      done++
      if (!pull && done >= Math.min(3000, total / 3)) pull = startPull('hand')
      const at = romStart + Math.floor(Math.random() * (0x10000 - romStart - 64)), count = 1 + Math.floor(Math.random() * 64)
      const want = rom.subarray(at - (0x10000 - rom.length), at - (0x10000 - rom.length) + count).toString('hex').toUpperCase()
      const sent = Date.now()
      for (;;) {
        try {
          const a = await n.command(`read ${at} ${count}`, 10000)
          if (a.ok && a.bytes === want) ok++
          else wrong++
          break
        } catch {
          if (Date.now() - sent > 180000) { lost++; break }
          resent++
          await sleep(250)
        }
      }
    }
  }
  try {
    await Promise.all([worker(), worker(), worker(), worker()])
    await pull?.promise
  } finally {
    if (pages) paged = await pages.close()
  }
  const heap = heapSaid(heapBefore, await heapNow())
  const end = await endedWell(where)
  const pass = wrong === 0 && lost === 0 && pull && !pull.result.failed && heap.ok && end.ok && (!paged || paged.ok)
  return {
    status: pass ? 'pass' : 'fail',
    detail: `${done.toLocaleString()} commands: ${ok.toLocaleString()} right, ${wrong} wrong, ${lost} lost, ${resent.toLocaleString()} sent again; ` +
      `${pullSaid(pull)}; ${heap.text}; ${end.text}${paged ? `; ${paged.text}` : ''}`,
  }
}

// A command a second for --hours, the network switched off and on halfway by
// the script (no hands: the cable's pull is 2.2's); then a DHCP renewal forced
// from the agent port, and the board answering at the same address after it. A
// command unanswered outside the network's time off, and up to half a minute
// after, fails it.
async function steadyAndRenewed(withPages) {
  const where = await target()
  const heapBefore = await heapNow()
  const pages = withPages ? await openPages(where) : null
  const n = DevNet.open(where)
  const until = Date.now() + HOURS * 3600000
  let sent = 0, missed = 0, pull = null
  const misses = []
  try {
    while (Date.now() < until || (pull && !pull.done)) {
      if (!pull && Date.now() > until - HOURS * 1800000) pull = startPull('switch')
      const t = Date.now()
      const a = await n.command('registers', 5000).catch(() => null)
      sent++
      if (!a?.ok) { missed++; misses.push(t) }
      await sleep(Math.max(0, 1000 - (Date.now() - t)))
    }
  } finally {
    await pull?.promise
  }
  const outside = misses.filter((t) => !pull || t < pull.at || t > pull.backAt + 30000).length

  // The renewal, from the agent port: sent, answered, the address the same.
  const was = (await agent.must('network')).network
  await agent.must('network renew')
  let now = was
  for (let i = 0; i < 60 && !(now.renewals > was.renewals && now.renewed > was.renewed); i++) {
    await sleep(500)
    now = (await agent.must('network')).network
  }
  const renewed = now.renewals > was.renewals && now.renewed > was.renewed
  const kept = now.address === was.address
  const after = await n.command('info', 10000).then((a) => a.ok, () => false)

  const paged = pages ? await pages.close() : null
  const heap = heapSaid(heapBefore, await heapNow())
  const end = await endedWell(where)
  const pass = outside === 0 && pull && !pull.result.failed && renewed && kept && after && heap.ok && end.ok && (!paged || paged.ok)
  return {
    status: pass ? 'pass' : 'fail',
    detail: `${sent - missed} of ${sent} answered, a second apart (${missed - outside} unanswered while the network was out, ${outside} not); ` +
      `${pullSaid(pull)}; ` +
      `the DHCP renewal ${renewed ? 'sent and answered' : now.renewals > was.renewals ? 'sent, never answered' : 'never sent'}, ` +
      `the address ${kept ? `kept (${now.address})` : `${was.address} then ${now.address}`}, ${after ? 'answering after it' : 'not answering after it'}; ` +
      `${heap.text}; ${end.text}${paged ? `; ${paged.text}` : ''}`,
  }
}

async function sitting2() {
  say('Sitting 2: Ethernet, and the page')
  // The board's address first, so a pull's return is checked against it.
  if (!DEVSIM) await target().catch((e) => say(`  ${e.message}`))
  await step('2.1', 'The CPU at every clock speed: the cable out, in, and commands as fast as they go', async () => {
    await startTimed()
    try {
      const runs = {}
      const how = await cable(true)
      runs['out'] = await atEachSpeed()
      await cable(false)
      runs['in'] = await atEachSpeed()
      const f = flood(await target())
      let sent = 0
      await sleep(500)
      try {
        runs['flooded'] = await atEachSpeed()
      } finally {
        sent = await f.stop()
      }
      return sameInEvery(runs, `out by ${how}; ${sent.toLocaleString()} commands answered while flooded`)
    } finally {
      await stopTimed()
    }
  })
  await step('2.2', `${COMMANDS.toLocaleString()} commands over the network, each checked, the page open in two browsers, the cable pulled once`, async () => commandsChecked(COMMANDS, true))
  await step('2.3', `A command a second for ${HOURS} hours, the page open, the network switched off and on; then a DHCP renewal forced`, async () => steadyAndRenewed(true))
  await step('2.4', '6502.local, with _http._tcp on port 80', async () => {
    if (DEVSIM) return { status: 'skip', detail: 'devsim: mDNS is the board\'s' }
    const { address: ip } = await lookup('6502.local', { family: 4 })
    const a = await DevNet.open(ip).command('info').catch(() => null)
    // dns-sd runs until stopped: five seconds of it.
    const browse = await new Promise((resolve) => {
      const p = spawn('dns-sd', ['-L', '6502', '_http._tcp', 'local.'], { stdio: ['ignore', 'pipe', 'ignore'] })
      let text = ''
      p.stdout.on('data', (d) => { text += d })
      setTimeout(() => { p.kill(); resolve(text) }, 5000)
    })
    const service = /can be reached at 6502\.local\.?:80\b/.test(browse)
    const same = !boardAddress || ip === boardAddress
    return { status: a?.ok && service && same ? 'pass' : 'fail', detail: `6502.local is ${ip}${same ? '' : `, not the board's ${boardAddress}`}; ${a?.ok ? 'it answers' : 'no answer'}; _http._tcp ${service ? 'on port 80' : `not found: ${browse.trim().split('\n').pop()}`}` }
  })
  await step('2.5', 'The page: the CPU at every clock speed, with it loaded over and over in two browsers', async () => {
    await startTimed()
    try {
      const runs = {}
      runs['no page'] = await atEachSpeed()
      const pages = await openPages(await target())
      let paged = null
      try {
        runs['the page'] = await atEachSpeed()
      } finally {
        paged = await pages.close()
      }
      const r = sameInEvery(runs, paged.text)
      return paged.ok ? r : { ...r, status: 'fail' }
    } finally {
      await stopTimed()
    }
  })
}

// Sitting 3 is the bench test of the whole machine, cut down by the owner (2026-12-08) to what
// sittings 1 and 2 hadn't shown: the release build, the DEV Board with the VCS
// Output Board on J5 (or a Backplane with a VGA and a Sound Card), BIOS 1.8.
// The person at the bench is needed for the keyboard and joystick, a look and a
// listen at two carts, and one power-off; the rest runs alone.

// What the console shows over `seconds`, after typing `line` ("" types nothing).
async function consoleFor(line, seconds) {
  ace.drain()
  if (line) await ace.type(line + '\r')
  await sleep(seconds * 1000)
  return ace.rx.toString('latin1').replace(/\r/g, '')
}
// BASIC after a reset, its serial mirror on (POKE 774,2: off after every reset),
// a bare Return first: characters typed while BASIC is still starting are lost.
async function basicMirrored() {
  if (!(await basicReady(30000))) throw new Error('BASIC is not at its prompt')
  await ace.type('\r')
  await sleep(300)
  await ace.type('POKE 774,2\r')
  await sleep(500)
}
// Two 5-second windows of the board's counts while the machine runs.
async function windows() {
  const out = []
  for (let w = 0; w < 2; w++) {
    const a = (await agent.must('counts')).counts
    await sleep(5000)
    const b = (await agent.must('counts phase')).counts
    const d = (k) => b[k] - a[k]
    out.push({ speed: d('cycles') / (d('millis') * b.frequency / 1000), moves: d('moves'), late: d('lateIdles') + d('lateLatches'),
      cpu: d('busyClocks') / ((d('millis') * b.cpuHz) / 1000), phi2: b.phi2Phase })
  }
  return out
}
const pct = (x) => `${(x * 100).toFixed(1)}%`

async function sitting3() {
  say('Sitting 3: the bench test, on the release build')
  await step('3.1', 'A USB keyboard, then an Xbox controller as the joystick', async () => {
    if (DEVSIM) return { status: 'skip', detail: 'devsim: a person with a keyboard and a controller does this on the board' }
    await basicMirrored()
    await doThen('Plug a USB keyboard into the DEV Board, type PRINT 6*7 on it and press Return.')
    const typed = await consoleFor('', 2)
    const keyboard = /\b42\b/.test(typed)
    // JOY(1) is the GPIO Card's port B, active low: 255 at rest, a bit clear for
    // each of A, B, X, Y, up, down, left, right (bits 0 to 7).
    await ace.type('NEW\r10 J=JOY(1):IF J<>K THEN PRINT J:K=J\r20 GOTO 10\rK=-1:RUN\r')
    await sleep(500)
    ace.drain()
    await doThen('Swap the keyboard for an Xbox One or Xbox 360 controller. Push the stick or the D-pad up, down, left and right, then press A, B, X and Y, each on its own.')
    const seen = new Set(ace.rx.toString('latin1').split(/\s+/).filter(Boolean).map(Number))
    await agent.must('reset')
    await sleep(3000)
    const want = { up: 239, down: 223, left: 191, right: 127, A: 254, B: 253, X: 251, Y: 247 }
    const missing = Object.entries(want).filter(([, v]) => !seen.has(v)).map(([k]) => k)
    // up with down, or left with right: no stick gives those
    const impossible = [...seen].filter((v) => v >= 0 && v < 256 && ((~v & 0x30) === 0x30 || (~v & 0xC0) === 0xC0))
    const ok = keyboard && !missing.length && !impossible.length
    return { status: ok ? 'pass' : 'fail',
      detail: `keyboard: ${keyboard ? 'PRINT 6*7 gave 42' : 'nothing came'}; joystick: ${missing.length ? `never saw ${missing.join(', ')}` : 'every direction and button'}${impossible.length ? `, and readings no stick gives (${impossible.join(', ')})` : ''}` }
  })
  await step('3.2', 'A flat cart and a banked one from the SD card, picture and sound right', async () => {
    const notes = []
    let ok = true
    let banked = option('--banked-cart')
    if (!banked && existsSync(join(asmRepo, 'BankedDemo/BankedDemo-512K.crt'))) banked = join(asmRepo, 'BankedDemo/BankedDemo-512K.crt')
    if (banked) await agent.upload(readFileSync(banked), '/Carts/BankedDemo-512K.crt')
    const carts = (await agent.must('list carts')).files
    const flat = carts.find((f) => /WizardsLab/i.test(f)) ?? carts[0]
    for (const [kind, name] of [['flat', flat], ['banked', banked ? 'BankedDemo-512K.crt' : null]]) {
      if (!name) { notes.push(`no ${kind} cart`); ok = false; continue }
      await agent.must(`load cart ${name}`)
      await agent.must('reset')
      if (!(await agent.must('info')).running) await agent.must('run')
      await sleep(4000)
      const w = await windows()
      const late = w.reduce((n, x) => n + x.late, 0)
      if (late) ok = false
      const looked = await ask(`The ${kind} cart (${name}) runs: its picture and sound right${kind === 'banked' ? ', and the joystick changes banks' : ''}.`, 'a person watching and listening')
      if (looked.status === 'fail') ok = false
      notes.push(`${name}: ${pct(w[0].speed)} and ${pct(w[1].speed)} of the clock, ${w[0].moves + w[1].moves} moved, ${late} late, CPU ${pct(w[1].cpu)}${looked.detail ? `; ${looked.detail}` : ''}`)
    }
    await agent.must('unload')
    await agent.must('reset')
    await sleep(3000)
    return { status: ok ? 'pass' : 'fail', detail: notes.join('; ') }
  })
  await step('3.3', 'One power-off: the clock, a file and a switch kept; the clock kept across a reset', async () => {
    const read = async () => ({ board: (await agent.must('info')).time, mac: Date.now() / 1000 })
    const r0 = await read()
    await agent.must('reset')
    await sleep(10000)
    const r1 = await read()
    const acrossReset = (r1.board - r0.board) - (r1.mac - r0.mac)
    await basicMirrored()
    await ace.type('NEW\r10 PRINT "KEPT ACROSS";" A POWER-OFF"\r')
    await typeAndWait('SAVE "DEVTEST"', 'OK', 30000)
    await agent.must('switch ramcard bus')
    const before = await read()
    await powerCycle()
    const after = await read()
    const drift = (after.board - before.board) - (after.mac - before.mac)
    const kept = (await agent.must('switches')).switches.ramcard === 'bus'
    await agent.must('switch ramcard internal')
    await agent.must('reset')
    await sleep(3000)
    await basicMirrored()
    await typeAndWait('LOAD "DEVTEST"', 'OK', 30000)
    const ran = await typeAndWait('RUN', 'KEPT ACROSS A POWER-OFF', 10000).then(() => true, () => false)
    const ok = Math.abs(acrossReset) <= 2 && Math.abs(drift) <= 3 && kept && ran
    return { status: ok ? 'pass' : 'fail',
      detail: `the clock ${acrossReset.toFixed(1)} s off across a reset and ${drift.toFixed(1)} s off across the power-off; the switch ${kept ? 'kept' : 'lost'}; the file ${ran ? 'loaded and ran' : 'not run'}` }
  })
  await step('3.4', 'A 512 KB upload to the SD card, twice, whole', async () => {
    const data = readFileSync(option('--banked-cart') ?? join(asmRepo, 'BankedDemo/BankedDemo-512K.crt'))
    const notes = []
    let whole = 0
    for (let i = 0; i < 2; i++) {
      let last = 0
      const t = Date.now()
      try {
        await agent.upload(data, '/Carts/BankedDemo-512K.crt', (n) => { last = n })
        whole++
        notes.push(`whole in ${((Date.now() - t) / 1000).toFixed(1)} s`)
      } catch (e) {
        notes.push(`failed after ${last} bytes: ${e.message}`)
      }
    }
    return { status: whole === 2 ? 'pass' : 'fail', detail: `${data.length.toLocaleString()} bytes: ${notes.join('; ')}` }
  })
}

// --- The run, and its log. ---

const started = new Date()
let session = null
if (!DEVSIM || argv.includes('--session')) {
  const logDir = option('--log-dir', DEVSIM ? join(work, 'Bench') : undefined)
  session = new Session(`sitting${SITTING}`, [...(logDir && !argv.includes('--log-dir') ? ['--log-dir', logDir] : []), ...argv])
}
const label = PART ? (FROM === TO ? FROM : `${FROM}-${TO}`) : ''
if (PART) say(`Steps ${FROM === TO ? FROM : `${FROM} to ${TO}`} only (--from, --to)`)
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
say(`\nSitting ${SITTING}${PART ? `, steps ${label}` : ''}${DEVSIM ? ' against devsim' : ''}: ${counts.pass} passed, ${counts.fail} failed, ${counts.skip} skipped`)
const summary = { sitting: SITTING, devsim: DEVSIM, from: FROM, to: TO, clean: counts.fail === 0, steps: results, counts }
const logDir = session?.dir ?? join(work, 'Bench')
mkdirSync(logDir, { recursive: true })
const base = session ? session.base(`sitting${SITTING}`, started, label) : join(logDir, `sitting${SITTING}${label ? '-' + label : ''}`)
writeFileSync(`${base}.txt`, lines.join('\n') + '\n')
writeFileSync(`${base}.json`, JSON.stringify(summary, null, 2) + '\n')
session?.addRun({ name: `sitting${SITTING}`, label, started, summary, files: [`${base}.txt`, `${base}.json`] })
say(`The record: ${base}.txt`)
process.exit(counts.fail ? 1 : 0)
