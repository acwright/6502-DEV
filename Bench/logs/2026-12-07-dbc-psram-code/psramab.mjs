// psramab.mjs OUTDIR [ORDER]: Q12, code against chip, on the DEV's own Teensy with its PSRAM chip left in place.
// Waits for that Teensy (usbmodem16312540*) to be the only one on USB, then for each build in ORDER (default
// control,unused,noremap,sealed,control): uploads it, records info's psdiag (FlexSPI2's state, the MPU region,
// the crash record), then the stall reproduction of Bench dbc-stall-psram (the GPIO stand-in to the bus, reset,
// 30 selftests; a stall is a selftest over 1.5 s or a loop() pass over 0.5 s), then psdiag again.
import { execFileSync, spawnSync } from 'node:child_process'
import { writeFileSync, appendFileSync, mkdirSync, readdirSync } from 'node:fs'
import { join } from 'node:path'
const { DevAgent } = await import('/Users/acwright/Developer/Kicad/6502-DEV/Tools/bench/lib/dev.mjs')

const PROJ = '/Users/acwright/Developer/Kicad/6502-DEV/Firmware/DB Controller'
const OUT = process.argv[2]
const ORDER = (process.argv[3] ?? 'control,unused,noremap,sealed,control').split(',')
const N = Number(process.env.N ?? 30)
const FROM = Number(process.env.RUN_FROM ?? 1)   // the first run's number
const OLD = 'usbmodem16312540', LOOSE = 'usbmodem15467100'
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const stamp = () => new Date().toISOString().replace(/\.\d+Z$/, '').replace(/:/g, '-')
mkdirSync(OUT, { recursive: true })
const summary = join(OUT, 'summary.txt')
const say = (line) => { console.log(line); appendFileSync(summary, line + '\n') }
const modems = () => readdirSync('/dev').filter((f) => f.startsWith('cu.usbmodem'))

// 1. The DEV's own Teensy, alone on USB.
let waited = 0
while (!(modems().some((f) => f.includes(OLD)) && !modems().some((f) => f.includes(LOOSE)))) {
  if (waited % 60 === 0) console.log(`waiting for the DEV's own Teensy (${OLD}*) alone on USB; now: ${modems().join(' ') || 'none'}`)
  await sleep(5000); waited += 5
}
say(`${stamp()} the DEV's own Teensy is on USB: ${modems().join(' ')}`)
await sleep(5000)

let agent = null
function close() { try { agent?.close() } catch {} agent = null }
async function cmd(c, ms = 30000) {
  if (!agent) agent = DevAgent.open()
  return agent.must(c, ms)
}
async function waitAgent(limitMs = 90000) {
  const from = Date.now()
  while (Date.now() - from < limitMs) {
    try { close(); await sleep(1500); return await cmd('info', 8000) } catch { await sleep(2500) }
  }
  throw new Error('the agent never answered')
}

for (const [k, item] of ORDER.entries()) {
  const [mode, count] = item.split(':')         // MODE or MODE:SELFTESTS
  const runs = Number(count ?? N)
  const env = `devboard_ps_${mode}`
  // PlatformIO clears other environments' build folders, so build right before the upload.
  const built = spawnSync('/Users/acwright/.platformio/penv/bin/pio', ['run', '-e', env], { cwd: PROJ, encoding: 'utf8', timeout: 300000, maxBuffer: 256 << 20 })
  if (built.status !== 0) { say(`${stamp()} ${mode}: BUILD FAILED`); break }
  const hex = join(PROJ, '.pio/build', env, 'firmware.hex')
  const rec = { run: k + FROM, mode, env, started: new Date().toISOString(), selftests: [], errors: [] }
  close()
  let up = null
  for (let t = 0; t < 2 && (!up || up.status !== 0); t++) {
    up = spawnSync('node', ['bench/core.mjs', 'upload', '--hex', hex], { cwd: PROJ, encoding: 'utf8', timeout: 240000 })
  }
  rec.upload = { status: up.status, tail: (up.stdout + up.stderr).trim().split('\n').slice(-3) }
  if (up.status !== 0) { say(`${stamp()} ${mode}: UPLOAD FAILED ${rec.upload.tail.join(' | ')}`); writeFileSync(join(OUT, `run${k + FROM}-${mode}.json`), JSON.stringify(rec, null, 2)); break }
  let info
  try { info = await waitAgent() } catch (e) { rec.errors.push(String(e)); say(`${stamp()} ${mode}: no agent after upload`); writeFileSync(join(OUT, `run${k + FROM}-${mode}.json`), JSON.stringify(rec, null, 2)); break }
  rec.before = { psram: info.psram, version: info.version, psdiag: info.psdiag }
  if (info.psdiag?.mode !== mode) say(`${stamp()} ${mode}: WRONG BUILD on the board: ${JSON.stringify(info.psdiag)}`)

  const prepare = async () => { await cmd('switch gpio bus'); await cmd('reset'); await sleep(3000) }
  await prepare()
  let slow = 0, longPass = 0, over = 0, failures = 0, run = 0
  const t0 = Date.now()
  while (run < runs && failures < 4) {
    const t = Date.now()
    try {
      const s = (await cmd('selftest', 60000)).selftest
      const took = Date.now() - t
      run++
      rec.selftests.push({ took, longestPass: s.longestPass, cpuShare: s.cpuShare, moves: s.moves, cycles: s.cycles, millis: s.millis })
      if (took > 1500) slow++
      if (s.longestPass > 500000) longPass++
      if (s.cpuShare > 1) over++
      failures = 0
    } catch (e) {
      failures++
      rec.errors.push(`${new Date().toISOString()} selftest ${run + 1}: ${String(e).slice(0, 200)}`)
      try {
        const again = await waitAgent(60000)
        rec.errors.push(`recovered: psdiag ${JSON.stringify(again.psdiag)}`)
        await prepare()
      } catch (e2) { rec.errors.push(`no recovery: ${String(e2).slice(0, 200)}`) }
    }
  }
  rec.seconds = Math.round((Date.now() - t0) / 1000)
  try { const after = await cmd('info'); rec.after = { psdiag: after.psdiag }; await cmd('switch gpio internal') } catch (e) { rec.errors.push('after: ' + String(e).slice(0, 200)) }
  rec.result = { selftests: run, slow, longPass, over, errors: rec.errors.length }
  writeFileSync(join(OUT, `run${k + FROM}-${mode}.json`), JSON.stringify(rec, null, 2))
  const d = rec.before.psdiag ?? {}
  say(`${stamp()} run ${k + FROM} ${mode}: ${run} selftests in ${rec.seconds} s: ${slow} over 1.5 s, ${longPass} loop() passes over 0.5 s, ${over} over 100% CPU, ${rec.errors.length} errors | psram ${info.psram} first ${d.first} a1 ${d.a1} a2 ${d.a2} b1 ${d.b1} b2 ${d.b2} mpu ${d.mpuBase}/${d.mpuAttr} crash ${JSON.stringify(rec.after?.psdiag?.crash ?? d.crash)}`)
}
close()
say(`${stamp()} done`)
