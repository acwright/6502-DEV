#!/usr/bin/env node
// core.mjs: the core build (core/core.h) at the bench, with nobody's hand on the board.
//
//   node bench/core.mjs images             BIOS 1.8 and Klaus Dormann's tests into bench/build/core/
//   node bench/core.mjs flash [--env E]    images, build, upload; recovers a hung board by itself
//                                          (E: devboard_core, the default, or any of core/core.h's rungs:
//                                          devboard_core_sd, _cards, _usbhost, _net; or the release itself,
//                                          devboard or devboard_nonet, or the guarded release, devboard_guard)
//   node bench/core.mjs info               ...or any agent command (core/agent.cpp lists them); the agent is the
//                                          Teensy's one serial port, or the third of three (the ports rung)
//   node bench/core.mjs soak --minutes N [--workload klaus|bios|storage]
//                                          the workload watched; resets, safe mode and anomalies logged,
//                                          safe mode left again so the soak goes on. storage (the cards
//                                          rung): the BIOS, and a BASIC loop typed to its console that
//                                          BSAVEs and BLOADs a file for ever, so the Storage Card and
//                                          the SD card are used all the while
//   node bench/core.mjs prove              the recovery proven: a hang in loop(), in a batch and a fault,
//                                          each ended by the watchdog; then an upload onto a hung board
//   ... soak --release, prove --release    the same for the guarded release (devboard_guard): the release
//                                          itself with the guard, its agent on the third port
//
// soak and prove are bench runs, logged in AC6502-DEV's Bench/ (--session NAME, --setup FILE on a session's
// first run, --log-dir DIR), as every runner in forge's bench is.
//
// THE UPLOAD never needs the program button. teensy_loader_cli waits for the bootloader while this asks
// for it: the core build's agent `bootloader` (which stretches the watchdog first), or, for another
// firmware, Teensyduino's own reboot request. A hung core build stops answering, and its watchdog resets
// it within 2 s into safe mode, which answers. The Teensy Loader app is quit first: in its auto mode it
// flashes the last file it was given whenever the bootloader appears, whatever this was asked to send.
//
// The Teensy is found by its USB vendor ID (PJRC's, 0x16C0), so no other serial device on this Mac is
// ever sent a command. CORE_PORT names the port instead.

import { execFileSync, spawn } from 'node:child_process'
import { existsSync, mkdirSync, readdirSync, writeFileSync, copyFileSync, rmSync } from 'node:fs'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import { homedir } from 'node:os'

const here = dirname(fileURLToPath(import.meta.url))
const project = join(here, '..')
const tools = resolve(process.env.FORGE ?? join(project, '../../../AC6502-FORGE'), 'bench')
const { DevAgent, DevPort } = await import(join(project, 'tools/dev.mjs'))
const { Session } = await import(join(tools, 'lib/benchlog.mjs'))

const ENV = process.argv.includes('--env') ? process.argv[process.argv.indexOf('--env') + 1] : 'devboard_core'
const PIO = join(homedir(), '.platformio/penv/bin/pio')
const TOOLS = join(homedir(), '.platformio/packages/tool-teensy')
const LOADER = join(TOOLS, 'teensy_loader_cli')
const HEX = process.argv.includes('--hex') ? process.argv[process.argv.indexOf('--hex') + 1] : join(project, `.pio/build/${ENV}/firmware.hex`)
const IMAGES = join(project, 'bench/build/core')
const SUITES = process.env.CPU_SUITES ?? join(project, '../../../AC6502-EMULATOR/test-suites')
const BIOS_REPO = process.env.BIOS_REPO ?? join(project, '../../../AC6502-BIOS')
const PJRC = 0x16c0

const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const argv = process.argv.slice(2)
const option = (name, fallback) => {
  const i = argv.indexOf(name)
  return i >= 0 && i + 1 < argv.length ? argv[i + 1] : fallback
}
const lines = []
const say = (text) => {
  const stamp = new Date().toISOString().slice(11, 19)
  console.log(`${stamp} ${text}`)
  lines.push(`${stamp} ${text}`)
}

// --- The images ---

function images() {
  mkdirSync(IMAGES, { recursive: true })
  for (const f of ['6502_functional_test.bin', '65C02_extended_opcodes_test.bin']) {
    const from = join(SUITES, 'klaus', f)
    if (!existsSync(from)) throw new Error(`${from} is missing: AC6502-EMULATOR's npm run fetch:conformance fetches it (or set CPU_SUITES)`)
    copyFileSync(from, join(IMAGES, f))
  }
  // BIOS 1.8: AC6502-BIOS's v1.x branch, built in a scratch folder (the repository's own checkout is left alone).
  const work = join(project, 'bench/build/core/bios-1.x')
  rmSync(work, { recursive: true, force: true })
  mkdirSync(work, { recursive: true })
  execFileSync('sh', ['-c', `git -C "${BIOS_REPO}" archive origin/v1.x | tar -x -C "${work}" && make -C "${work}" build`], { stdio: 'pipe' })
  copyFileSync(join(work, 'BIOS.bin'), join(IMAGES, 'bios-1.8.bin'))
  rmSync(work, { recursive: true, force: true })
  say(`images in ${IMAGES}: Klaus's functional and extended-opcode tests, BIOS 1.8`)
}

// --- Finding the Teensy ---

/** The serial ports of PJRC's USB devices: [{ port, product, device }], device telling the boards apart. */
function teensyPorts() {
  if (process.env.CORE_PORT) return [{ port: process.env.CORE_PORT, product: 'CORE_PORT', device: 'CORE_PORT' }]
  let text = ''
  try {
    text = execFileSync('ioreg', ['-r', '-c', 'IOUSBHostDevice', '-l', '-w', '0'], { encoding: 'utf8', maxBuffer: 64 << 20 })
  } catch {
    return []
  }
  const found = []
  let vendor = null, product = null, device = null
  for (const line of text.split('\n')) {
    let m = line.match(/<class IOUSBHostDevice, id (0x[0-9a-f]+)/)
    if (m) { vendor = null; product = null; device = m[1]; continue }
    m = line.match(/"idVendor" = (\d+)/)
    if (m) { vendor = Number(m[1]); continue }
    m = line.match(/"USB Product Name" = "([^"]*)"/)
    if (m) { product = m[1]; continue }
    m = line.match(/"IOCalloutDevice" = "(\/dev\/cu\.[^"]+)"/)
    if (m && vendor === PJRC && !found.some((f) => f.port === m[1])) found.push({ port: m[1], product, device })
  }
  return found
}

/** The one Teensy's ports, sorted; throws if two Teensies are on USB (CORE_PORT picks one). */
function oneTeensy() {
  const ports = teensyPorts()
  const devices = [...new Set(ports.map((p) => p.device))]
  if (devices.length > 1) {
    throw new Error(`${devices.length} Teensies on USB: unplug all but the one to work on, or set CORE_PORT (${ports.map((p) => p.port).join(', ')})`)
  }
  return ports.map((p) => p.port).sort()
}

/** The core build's agent port: the Teensy's one serial port, or the third of three (the ports rung's, as the
 *  release's). */
function corePort() {
  const ports = oneTeensy()
  return ports.length === 1 ? ports[0] : ports.length === 3 ? ports[2] : null
}

async function withAgent(fn, port = corePort()) {
  if (!port) return null
  let agent
  try {
    agent = new DevAgent(port)
    return await fn(agent)
  } catch {
    return null
  } finally {
    agent?.close()
  }
}

async function command(line, timeoutMs = 5000) {
  return withAgent((a) => a.command(line, timeoutMs))
}

/** info, waiting up to `ms` for the board to answer (through a reset, a re-enumeration). */
async function waitInfo(ms = 30000) {
  const until = Date.now() + ms
  while (Date.now() < until) {
    const info = await command('info', 3000)
    if (info?.ok && info.fw === 'dbc-core') return info
    await sleep(1000)
  }
  return null
}

// --- The upload ---

function quitTeensyApp() {
  try {
    execFileSync('pgrep', ['-f', 'tool-teensy/teensy.app/Contents/MacOS/teensy'], { stdio: 'pipe' })
  } catch {
    return   // not running
  }
  try { execFileSync('osascript', ['-e', 'quit app "teensy"'], { stdio: 'pipe', timeout: 5000 }) } catch {}
  try { execFileSync('pkill', ['-f', 'tool-teensy/teensy.app/Contents/MacOS/teensy'], { stdio: 'pipe' }) } catch {}
  say('the Teensy Loader app quit (it would re-flash its own last file whenever the bootloader appears)')
}

// The core build (one port) through its agent, which stretches the watchdog first: Teensyduino's own
// request would leave it at 2 s while the bootloader chip takes over. A core build that doesn't answer is
// hung or starting, and answers in safe mode within seconds; only after three asks (over a watchdog's
// cycle) with no answer does it get Teensyduino's request too, which the core's USB interrupt honors
// as long as USB runs. Another firmware (the release has three ports) gets that request at once: any of
// its serial ports set to 134 baud (usb.c), as teensy_reboot sends it. (teensy_reboot itself goes
// through the Teensy Loader app, which this has quit.)
function rebootRequest(port) {
  try {
    execFileSync('stty', ['-f', port, '134'], { stdio: 'pipe', timeout: 5000 })
    return true
  } catch {
    return false
  }
}

let silentAsks = 0
async function askForBootloader() {
  const ports = oneTeensy()
  if (!ports.length) return 'no Teensy on USB'
  // One port, or three: the agent is the only port, or the third. Any other count is a board part-way
  // through enumerating: ask again.
  if (ports.length !== 1 && ports.length !== 3) return `${ports.length} ports (enumerating): asking again shortly`
  const agent = ports.length === 1 ? ports[0] : ports[2]
  const answer = await withAgent((a) => a.command('bootloader', 3000), agent)
  if (answer?.ok && answer.bootloader === true) { silentAsks = 0; return 'the agent' }
  // A firmware that answers but has no bootloader command (the release): Teensyduino's request at once,
  // once its info confirms it isn't a core build (a stale line from an earlier command could say no).
  if (answer && !answer.ok) {   // the release says "bad", the core builds "unknown": guard and info decide
    // A guarded release (or its safe mode) has its own bootloader command: never Teensyduino's request.
    const guarded = await withAgent((a) => a.command('guard', 3000), agent)
    if (guarded?.fw === 'dbc-guard') return 'the guarded release answered something else: asking again shortly'
    const info = await withAgent((a) => a.command('info', 3000), agent)
    if (info?.ok && info.fw !== 'dbc-core') return rebootRequest(ports[0]) ? 'the reboot request (134 baud)' : 'no answer'
    return 'an unclear answer: asking again shortly'
  }
  if (++silentAsks < 3) return 'no answer from the agent (hung, or starting): asking again shortly'
  silentAsks = 0
  return rebootRequest(ports[0]) ? 'no answer three times: the reboot request (134 baud)' : 'no answer'
}

// teensy_loader_cli now and then fails partway through writing ("error writing to Teensy"), the board
// still in its bootloader: up to three tries.
async function upload(hex = HEX, limitMs = 120000) {
  for (let attempt = 1; ; attempt++) {
    try {
      return await uploadOnce(hex, limitMs)
    } catch (error) {
      if (attempt === 3 || !/error writing|error reading|Programming/i.test(error.message)) throw error
      say(`the write failed (${error.message.split('|').pop().trim()}): again`)
    }
  }
}

async function uploadOnce(hex, limitMs) {
  if (!existsSync(hex)) throw new Error(`${hex} isn't built`)
  quitTeensyApp()
  const loader = spawn(LOADER, ['--mcu=TEENSY41', '-w', '-v', hex], { stdio: ['ignore', 'pipe', 'pipe'] })
  let output = ''
  loader.stdout.on('data', (d) => { output += d })
  loader.stderr.on('data', (d) => { output += d })
  const done = new Promise((resolve) => loader.on('exit', (code) => resolve(code)))
  let exit = null
  done.then((code) => { exit = code })
  const until = Date.now() + limitMs
  let askedAt = 0
  while (exit === null && Date.now() < until) {
    if (Date.now() - askedAt > 6000 && !/Programming|Found HalfKay/i.test(output)) {
      askedAt = Date.now()
      say(`asking for the bootloader: ${await askForBootloader()}`)
    }
    await sleep(500)
  }
  if (exit === null) {
    loader.kill()
    throw new Error(`no bootloader in ${limitMs / 1000} s. The board isn't on USB at all, or the watchdog didn't reset it ` +
      `(it always should). Only then: its program button.`)
  }
  if (exit !== 0) throw new Error(`teensy_loader_cli failed (${exit}): ${output.trim().split('\n').slice(-3).join(' | ')}`)
  say('uploaded')
}

async function flash() {
  const needsImages = ENV.startsWith('devboard_core')   // only the core builds carry the images
  if (needsImages && !['6502_functional_test.bin', '65C02_extended_opcodes_test.bin', 'bios-1.8.bin'].every((f) => existsSync(join(IMAGES, f)))) images()
  say('building')
  execFileSync(PIO, ['run', '-e', ENV], { cwd: project, stdio: 'pipe', maxBuffer: 64 << 20 })
  await upload()
  if (ENV.startsWith('devboard_guard')) {   // the guarded release, or a diagnostic build of it
    let g = null
    for (const until = Date.now() + 40000; !g && Date.now() < until; ) { g = await guardOf(3000); if (!g) await sleep(1000) }
    if (!g) throw new Error('the guarded release never answered after the upload')
    say(`running: the guarded release, build ${g.build}, ${g.mode} mode, reason ${g.reason}, running ${g.running}`)
    return g
  }
  if (ENV === 'devboard' || ENV === 'devboard_nonet') {   // the release: its own agent, on the third port
    let info = null
    for (const until = Date.now() + 40000; !info && Date.now() < until; ) {
      const port = corePort()
      info = port ? await withAgent((a) => a.command('info', 3000), port) : null
      if (!(info?.ok && info.firmware === 'DB Controller')) { info = null; await sleep(1000) }
    }
    if (!info) throw new Error('the release never answered after the upload')
    say(`running: the release (${ENV}), version ${info.version}, running ${info.running}`)
    return info
  }
  const info = await waitInfo(30000)
  if (!info) throw new Error('the core build never answered after the upload')
  say(`running: build ${info.build}, ${info.mode} mode, reason ${info.reason}, workload ${info.workload}`)
  return info
}

// --- The soak ---

const hex4 = (n) => '$' + Number(n).toString(16).toUpperCase().padStart(4, '0')

function describeWarning(w) {
  if (!w) return 'none'
  const where = w.exc === 0 ? 'loop()' : w.exc === 138 ? `a batch (the PIT), ${w.batchUs} us into it` : `exception ${w.exc}`
  return `in ${where} at PC 0x${w.pc.toString(16)} (LR 0x${w.lr.toString(16)}), cycle counter ${w.cyccnt}, ${w.uptimeMs} ms after boot ${w.boot}`
}

// The storage soak's BASIC program, typed after each start (its file, SOAKDAT, is the only one it writes).
// POKE 774,2 first: with a video card fitted the BIOS prints to the screen only; this mirrors it to the
// serial console (BIOS 1.8 and 2.2.0; harmless without one), so the soak can read the count.
const STORAGE_PROGRAM = ['POKE 774,2', 'NEW', '10 C=0', '20 BSAVE 20480,512,"SOAKDAT"', '30 BLOAD 20480,"SOAKDAT"', '40 C=C+1',
  '50 IF C-INT(C/50)*50=0 THEN PRINT "SOAK";C', '60 GOTO 20', 'RUN']

async function startWorkload(workload) {
  await command(`start ${workload === 'storage' ? 'bios' : workload}`, 4000)
  if (workload !== 'storage') return
  await sleep(5000)   // the BIOS's boot
  for (const line of STORAGE_PROGRAM) {
    await command(`type ${line}`, 4000)
    await sleep(300)
  }
}

// The ports rung's console, on the second of three ports: read all the while, as a terminal would, so
// the Serial Card isn't held up by a port nobody reads. Reopened after a reset.
let consolePort = null, consoleRead = ''
function drainConsole(reopen = false) {
  let ports = []
  try { ports = oneTeensy() } catch {}
  if (reopen || ports.length !== 3) { try { consolePort?.close() } catch {} consolePort = null }
  if (ports.length !== 3) return
  if (!consolePort) {
    try { consolePort = new DevPort(ports[1]) } catch { consolePort = null; return }
  }
  if (consolePort.rx.length) {
    consoleRead = (consoleRead + consolePort.rx.toString('latin1')).slice(-4000)
    consolePort.drain()
  }
}

async function soak(minutes, workload = 'klaus') {
  try {
    return await soakRun(minutes, workload)
  } finally {
    try { consolePort?.close() } catch {}
    consolePort = null
  }
}

async function soakRun(minutes, workload) {
  const until = Date.now() + minutes * 60000
  const samples = []
  const events = []
  const totals = { passes: [0, 0], failures: 0, lost: 0, resets: {}, safe: 0, silent: 0, sdMissing: 0 }
  let last = null
  let anomaliesSeen = 0   // the last anomaly's number logged, this boot
  let silentSince = null
  say(`soak: ${minutes} min, ${workload}`)
  const first = await command('info', 4000)
  if (first?.ok) say(`the ${first.rung} rung, build ${first.build}`)
  await command('clear', 4000)               // the counts are the soak's own, not an earlier run's
  await startWorkload(workload)              // from the beginning, and out of safe mode
  while (Date.now() < until) {
    drainConsole()
    const info = await command('info', 4000)
    if (!info?.ok) {
      silentSince ??= Date.now()
      await sleep(1000)
      continue
    }
    if (silentSince) {
      const ms = Date.now() - silentSince
      events.push({ at: new Date().toISOString(), kind: 'silent', ms })
      if (ms > 4000) { totals.silent++; say(`no answer for ${(ms / 1000).toFixed(1)} s`) }
      silentSince = null
    }
    if (last && info.boots !== last.boots) {
      drainConsole(true)
      totals.resets[info.reason] = (totals.resets[info.reason] ?? 0) + 1
      for (let t = 0; t < 2; t++) totals.passes[t] += last.klaus.passes[t]
      totals.failures += last.klaus.failures
      totals.lost += last.klaus.lost
      anomaliesSeen = 0
      const e = { at: new Date().toISOString(), kind: 'reset', reason: info.reason, mode: info.mode, lastWarning: info.lastWarning, crash: info.crash, before: last }
      events.push(e)
      say(`RESET (${info.reason}), now in ${info.mode} mode; the last warning: ${describeWarning(info.lastWarning)}` +
        (info.crash ? `; crash record: CFSR 0x${info.crash.cfsr.toString(16)}, return 0x${info.crash.ret.toString(16)}` : ''))
    }
    if (info.anomalies > anomaliesSeen) {
      const list = await command('anomalies', 4000)
      for (const a of (list?.anomalies ?? []).filter((x) => x.n > anomaliesSeen)) {
        events.push({ at: new Date().toISOString(), kind: 'anomaly', ...a })
        if (a.kind !== 'boot') say(`anomaly: ${a.kind} ${a.value} (${a.extra}) at ${a.uptimeMs} ms, cycle counter ${a.cyccnt}`)
        anomaliesSeen = Math.max(anomaliesSeen, a.n)
      }
    }
    if (info.mode === 'safe') {
      totals.safe++
      say('safe mode: starting the workload again')
      await startWorkload(workload)
    }
    if (info.sd === false) totals.sdMissing++
    samples.push({ t: Date.now(), sd: info.sd, serviceMaxUs: info.serviceMaxUs, console: info.console, boots: info.boots, rate: info.rate, busy: info.busyPermille, gap: info.maxGapUs, cycles: info.cycles, klaus: info.klaus })
    last = info
    await sleep(1000)
  }
  if (last) {
    for (let t = 0; t < 2; t++) totals.passes[t] += last.klaus.passes[t]
    totals.failures += last.klaus.failures
    totals.lost += last.klaus.lost
  }
  const resets = Object.values(totals.resets).reduce((a, b) => a + b, 0)
  const clean = resets === 0 && totals.sdMissing === 0 && totals.failures === 0 && totals.lost === 0 && totals.silent === 0 && (last?.slowSeconds ?? 1) === 0 &&
    (last?.warnings ?? 1) === 0 && (last?.noBatch ?? 1) === 0
  drainConsole()
  try { consolePort?.close() } catch {}
  if (consoleRead) say(`read from the console port: ${consoleRead.length} characters, the last: ${JSON.stringify(consoleRead.slice(-200))}`)
  const console_ = ['cards', 'usbhost', 'net', 'ports'].includes(last?.rung) ? (await command('console', 4000))?.text ?? null : null
  const lates = (await command('lates', 4000))?.lates ?? null   // the last 16 late batches, with the code each interrupted
  if (lates?.length) say(`late batches (the last ${lates.length} of ${last?.lates}): ${lates.map((l) => `${l.us} us at 0x${l.pc.toString(16)} (exc ${l.exc})`).join(', ')}`)
  if (console_) say(`the Serial Card's console, its last ${console_.length} characters: ${JSON.stringify(console_)}`)
  const summary = {
    clean, minutes, workload, lates, rung: last?.rung ?? null, romSource: last?.romSource ?? null, sd: last?.sd ?? null, console: console_, totals, resets,
    last: last && {
      seconds: last.seconds, slowSeconds: last.slowSeconds, minRate: last.minRate, maxBusyPermille: last.maxBusyPermille,
      maxGapUs: last.maxGapUs, serviceMaxUs: last.serviceMaxUs, noBatch: last.noBatch, lates: last.lates, longestBatchUs: last.longestBatchUs,
      longestBatchPc6502: last.longestBatchPc6502, moves: last.moves, warnings: last.warnings, watchdogResets: last.watchdogResets,
      worstWakeLate: last.worstWakeLate, lowestLead: last.lowestLead, worstEnd: last.worstEnd, hz: last.hz, workload: last.workload,
    },
    events,
  }
  say(`soak done: ${clean ? 'CLEAN' : 'NOT CLEAN'}. Klaus passes ${totals.passes[0]} functional + ${totals.passes[1]} extended, ` +
    `${totals.failures} failed, ${totals.lost} lost; ${resets} resets; slow seconds ${last?.slowSeconds}; ` +
    `min rate ${last?.minRate}; longest loop() gap ${last?.maxGapUs} us; busiest ${(last?.maxBusyPermille ?? 0) / 10}%`)
  return { summary, samples }
}

// --- The guarded release (devboard_guard): the release with the core build's guard ---
//
// The agent is the release's own, on the third port; `guard` gives the guard and the figures. Safe mode's
// small agent answers guard, bootloader and start (a restart into normal mode). The release boots the
// card's BIOS itself; the storage workload's BASIC loop is typed on the console port, the second.

async function guardOf(timeoutMs = 4000) {
  const port = corePort()
  if (!port) return null
  const answer = await withAgent((a) => a.command('guard', timeoutMs), port)
  return answer?.ok && answer.fw === 'dbc-guard' ? answer : null
}

async function typeOnConsole(lines) {
  drainConsole()
  if (!consolePort) return false
  for (const line of lines) {
    consolePort.write(`${line}\r`)
    await sleep(300)
  }
  return true
}

async function soakRelease(minutes, workload) {
  try {
    return await soakReleaseRun(minutes, workload)
  } finally {
    try { consolePort?.close() } catch {}
    consolePort = null
  }
}

async function soakReleaseRun(minutes, workload) {
  const until = Date.now() + minutes * 60000
  const events = [], samples = []
  const totals = { resets: {}, safe: 0, silent: 0, typed: 0 }
  say(`soak of the guarded release: ${minutes} min, ${workload}`)
  let g = await guardOf()
  if (!g) throw new Error('the guarded release is not answering: core.mjs flash --env devboard_guard')
  if (g.mode === 'safe') {
    await withAgent((a) => a.command('start', 3000), corePort())
    await sleep(8000)
  }
  await withAgent((a) => a.command('guardclear', 4000), corePort())
  const prepare = async () => {
    if (workload !== 'storage') return
    await sleep(6000)   // the BIOS's boot, from the card
    if (await typeOnConsole(STORAGE_PROGRAM)) totals.typed++
  }
  await prepare()
  let last = null, latesSeen = 0, silentSince = null, expectReboot = false
  const soakCount = () => {
    const m = [...consoleRead.matchAll(/SOAK\s+(\d+)/g)]
    return m.length ? Number(m[m.length - 1][1]) : 0
  }
  let soakHigh = 0
  while (Date.now() < until) {
    drainConsole()
    soakHigh = Math.max(soakHigh, soakCount())
    g = await guardOf()
    if (!g) {
      silentSince ??= Date.now()
      await sleep(1000)
      continue
    }
    if (silentSince) {
      const ms = Date.now() - silentSince
      if (ms > 4000) { totals.silent++; events.push({ at: new Date().toISOString(), kind: 'silent', ms }); say(`no answer for ${(ms / 1000).toFixed(1)} s`) }
      silentSince = null
    }
    if (last && g.boots !== last.boots && expectReboot && g.reason === 'reboot') {
      expectReboot = false   // our own start, out of safe mode: not a reset of the board's
    } else if (last && g.boots !== last.boots) {
      totals.resets[g.reason] = (totals.resets[g.reason] ?? 0) + 1
      events.push({ at: new Date().toISOString(), kind: 'reset', reason: g.reason, mode: g.mode, lastWarning: g.lastWarning, before: last })
      say(`RESET (${g.reason}), now in ${g.mode} mode; the last warning: ${describeWarning(g.lastWarning)}`)
      latesSeen = 0
      drainConsole(true)
    }
    if (g.mode === 'safe') {
      totals.safe++
      say('safe mode: restarting into normal mode')
      expectReboot = true
      await withAgent((a) => a.command('start', 3000), corePort())
      await sleep(8000)
      await prepare()
      last = g
      continue
    }
    if (g.lates > latesSeen) {
      const list = await withAgent((a) => a.command('lates', 4000), corePort())
      const fresh = (list?.lates ?? []).slice(-Math.min(g.lates - latesSeen, 16))
      for (const l of fresh) {
        events.push({ at: new Date().toISOString(), kind: 'late', ...l })
        say(`late batch: ${l.us} us, interrupting 0x${l.pc.toString(16)} (exc ${l.exc})`)
      }
      latesSeen = g.lates
    }
    samples.push({ t: Date.now(), boots: g.boots, rate: g.rate, gap: g.maxGapUs, cycles: g.cycles, lates: g.lates })
    last = g
    await sleep(1000)
  }
  drainConsole()
  const resets = Object.values(totals.resets).reduce((a, b) => a + b, 0)
  // Clean only if the 6502 ran the whole while (nearly every second counted) and, for storage, the BASIC
  // loop's count kept rising.
  const counted = (last?.seconds ?? 0) >= minutes * 60 * 0.9
  const stored = workload !== 'storage' || soakHigh > 0
  const clean = !!last && last.running === true && counted && stored && resets === 0 && totals.silent === 0 &&
    last.slowSeconds === 0 && last.warnings === 0
  say(`the console port read ${consoleRead.length} characters; the last: ${JSON.stringify(consoleRead.slice(-200))}`)
  const summary = {
    clean, minutes, workload, rung: 'guarded release', totals, resets, soakCount: soakHigh, consoleTail: consoleRead.slice(-1000),
    last: last && { seconds: last.seconds, slowSeconds: last.slowSeconds, minRate: last.minRate, maxGapUs: last.maxGapUs,
      lates: last.lates, longestBatchUs: last.longestBatchUs, moves: last.moves, warnings: last.warnings, worstWakeLate: last.worstWakeLate,
      lowestLead: last.lowestLead, hz: last.hz, running: last.running },
    events,
  }
  say(`soak done: ${clean ? 'CLEAN' : 'NOT CLEAN'}. ${resets} resets; ${last?.seconds} seconds counted; the BASIC loop at ${soakHigh}; ` +
    `slow seconds ${last?.slowSeconds}; min rate ${last?.minRate}; ` +
    `longest loop() gap ${last?.maxGapUs} us; late batches ${last?.lates}; warnings ${last?.warnings}`)
  return { summary, samples }
}

/** The guarded release's recovery: a hang in loop() and in a batch, each back by the watchdog in safe mode,
 *  then started again. */
async function proveRelease() {
  const steps = []
  const step = (name, ok, detail) => { steps.push({ name, ok, detail }); say(`${ok ? 'PASS' : 'FAIL'}  ${name}: ${detail}`); return ok }
  for (const how of ['loop', 'isr']) {
    let before = await guardOf()
    if (before?.mode === 'safe') { await withAgent((a) => a.command('start', 3000), corePort()); await sleep(8000); before = await guardOf() }
    if (!before || before.mode !== 'normal') { step(`hang ${how}`, false, `not running normally first (${before?.mode})`); break }
    await withAgent((a) => a.command(`hang ${how}`, 3000), corePort())
    const t0 = Date.now()
    let after = null
    while (Date.now() - t0 < 25000) {
      after = await guardOf(2000)
      if (after && after.boots > before.boots) break
      after = null
      await sleep(500)
    }
    const w = after?.lastWarning
    const ok = !!after && after.reason === 'watchdog' && after.mode === 'safe' && !!w && w.boot === before.boots &&
      (how === 'loop' ? (w.exc === 0 || (w.exc === 138 && w.batchUs < 1000)) : (w.exc === 138 && w.batchUs > 400000))
    step(`hang ${how}`, ok, after ? `back in ${((Date.now() - t0) / 1000).toFixed(1)} s, ${after.reason}, ${after.mode} mode; warning ${describeWarning(w)}` : 'no reset within 25 s')
    await withAgent((a) => a.command('start', 3000), corePort())
    await sleep(8000)
    const g = await guardOf()
    step(`started again after hang ${how}`, g?.mode === 'normal' && g?.running === true, `${g?.mode} mode, running ${g?.running}`)
  }
  // An upload onto the guarded release hung where USB can't answer.
  const hung = await withAgent((a) => a.command('hang isr', 3000), corePort())
  if (!hung?.ok) step('upload onto a hung board', false, `hang isr not taken: ${JSON.stringify(hung)}`)
  else {
    const t0 = Date.now()
    try {
      await upload(join(project, '.pio/build/devboard_guard/firmware.hex'), 90000)   // the guarded release's own, whatever --env says
      let back = null
      for (const until = Date.now() + 40000; !back && Date.now() < until; ) { back = await guardOf(3000); if (!back) await sleep(1000) }
      step('upload onto a hung board', back?.mode === 'normal', `took ${((Date.now() - t0) / 1000).toFixed(1)} s with no hand on the board; ${back ? `${back.mode} mode, reason ${back.reason}` : 'never answered'}`)
    } catch (error) {
      step('upload onto a hung board', false, error.message)
    }
  }
  return { summary: { clean: steps.every((s) => s.ok), steps } }
}

// --- The proof ---

async function waitForReset(boots, ms = 20000) {
  const until = Date.now() + ms
  while (Date.now() < until) {
    const info = await command('info', 2000)
    if (info?.ok && info.boots > boots) return info
    await sleep(500)
  }
  return null
}

async function prove() {
  const steps = []
  const step = (name, ok, detail) => {
    steps.push({ name, ok, detail })
    say(`${ok ? 'PASS' : 'FAIL'}  ${name}: ${detail}`)
    return ok
  }
  let info = await waitInfo(10000)
  if (!info) throw new Error('the core build is not answering: run flash first')
  if (info.mode === 'safe') await command('start klaus')
  await command('clear')
  await sleep(3000)

  const cases = [
    { how: 'loop', exc: 0, what: 'loop() spinning, USB alive' },
    { how: 'isr', exc: 138, what: 'a batch that never ends, USB starved' },
    { how: 'fault', exc: null, what: "a fault (the core's handler, interrupts off)" },
  ]
  for (const c of cases) {
    info = await command('info', 3000)
    if (!info?.ok) { step(`hang ${c.how}`, false, 'not answering before the test'); continue }
    const t0 = Date.now()
    await command(`hang ${c.how}`, 3000)
    const after = await waitForReset(info.boots, 20000)
    const took = ((Date.now() - t0) / 1000).toFixed(1)
    if (!after) { step(`hang ${c.how}`, false, `${c.what}: no reset within 20 s`); break }
    // The warning names where the CPU was: for a loop() hang it may catch a healthy batch, microseconds in
    // (the batches keep running); a hung batch has run the whole half second.
    const w = after.lastWarning
    const fromThisHang = after.warningsThisBoot === 0 && w && w.boot === info.boots
    const warned = c.exc === null ||
      (c.how === 'loop' && fromThisHang && (w.exc === 0 || (w.exc === 138 && w.batchUs < 1000))) ||
      (c.how === 'isr' && fromThisHang && w.exc === 138 && w.batchUs > 400000)
    const ok = after.reason === 'watchdog' && after.mode === 'safe' && warned && (c.how !== 'fault' || after.crash !== null)
    step(`hang ${c.how}`, ok, `${c.what}: back in ${took} s, reason ${after.reason}, ${after.mode} mode; warning ${describeWarning(after.lastWarning)}` +
      (after.crash ? `; crash record CFSR 0x${after.crash.cfsr.toString(16)}` : ''))
    await command('start klaus')
    await sleep(2000)
    const running = await command('info')
    step(`started again after hang ${c.how}`, !!running?.running && running.mode === 'normal', `running ${running?.running}, ${running?.mode} mode`)
  }

  // An upload onto a board hung where USB can't answer: the watchdog, safe mode, then the bootloader.
  const hung = await command('hang isr', 3000)
  const t0 = Date.now()
  if (!hung?.ok) step('upload onto a hung board', false, `hang isr not taken: ${JSON.stringify(hung)}`)
  else try {
    await upload(HEX, 90000)
    const back = await waitInfo(30000)
    step('upload onto a hung board', back?.mode === 'normal', `took ${((Date.now() - t0) / 1000).toFixed(1)} s with no hand on the board; ${back ? `${back.mode} mode, reason ${back.reason}` : 'never answered'}`)
  } catch (error) {
    step('upload onto a hung board', false, error.message)
  }
  const clean = steps.every((s) => s.ok)
  return { summary: { clean, steps } }
}

// --- The command line ---

const verb = argv[0]
async function logged(name, fn) {
  const started = new Date()
  const session = new Session('dbc-core', ['core.mjs', ...argv])   // Session's arg() skips the first
  const result = await fn()
  const base = session.base(name, started)
  writeFileSync(`${base}.txt`, lines.join('\n') + '\n')
  writeFileSync(`${base}.json`, JSON.stringify(result.summary, null, 2) + '\n')
  const files = [`${base}.txt`, `${base}.json`]
  if (result.samples) {
    writeFileSync(`${base}-samples.jsonl`, result.samples.map((s) => JSON.stringify(s)).join('\n') + '\n')
    files.push(`${base}-samples.jsonl`)
  }
  session.addRun({ name, started, summary: result.summary, files })
  say(`logged: ${base}.txt`)
  return result.summary.clean
}

try {
  if (verb === 'images') images()
  else if (verb === 'flash') await flash()
  else if (verb === 'upload') await upload()
  else if (verb === 'soak') {
    const workload = option('--workload', argv.includes('--release') ? 'storage' : 'klaus')
    if (!['klaus', 'bios', 'storage'].includes(workload)) throw new Error('--workload klaus, bios or storage')
    if (argv.includes('--release') && workload === 'klaus') throw new Error('the guarded release runs the card\'s BIOS: --workload bios or storage')
    const minutes = Number(option('--minutes', '10'))
    process.exitCode = argv.includes('--release')
      ? ((await logged(`soak-release-${workload}`, () => soakRelease(minutes, workload))) ? 0 : 1)
      : ((await logged(`soak-${workload}`, () => soak(minutes, workload))) ? 0 : 1)
  }
  else if (verb === 'prove' && argv.includes('--release')) process.exitCode = (await logged('prove-release', proveRelease)) ? 0 : 1
  else if (verb === 'prove') process.exitCode = (await logged('prove', prove)) ? 0 : 1
  else if (verb === 'ports') console.log(JSON.stringify(teensyPorts()))
  else if (verb) {
    const answer = await command(argv.join(' '), 10000)
    if (!answer) throw new Error(corePort() ? 'no answer' : `no core build on USB (${JSON.stringify(teensyPorts())})`)
    console.log(JSON.stringify(answer))
    process.exitCode = answer.ok ? 0 : 1
  } else {
    console.error('core.mjs images | flash | upload | soak [--minutes N] | prove | ports | AGENT COMMAND')
    process.exitCode = 2
  }
} catch (error) {
  console.error(`core.mjs: ${error.message}`)
  process.exitCode = 1
}
