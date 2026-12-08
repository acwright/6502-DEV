// dbeprobe.mjs OUTDIR LABEL=HEX [LABEL=HEX ...]: the DB Emulator on the DEV's own Teensy, with and without the
// PSRAM gap closed. Each build: uploaded (bench/core.mjs upload), Info's PSRAM line read on the menu port, the
// emulator started if it isn't running, then 60 s of Log (G) requests every 100 ms, timing each reply. A stall like
// the DB Controller's shows as replies over 1 s, about one every 7.16 s.
import { spawnSync } from 'node:child_process'
import { writeFileSync, appendFileSync, mkdirSync } from 'node:fs'
import { join } from 'node:path'
const { DevPort, devPorts } = await import('/Users/acwright/Developer/Kicad/6502-DEV/Tools/bench/lib/dev.mjs')

const PROJ = '/Users/acwright/Developer/Kicad/6502-DEV/Firmware/DB Controller'   // for bench/core.mjs upload
const OUT = process.argv[2]
const BUILDS = process.argv.slice(3).map((a) => a.split('='))
const SECONDS = Number(process.env.SECONDS_EACH ?? 60)
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
mkdirSync(OUT, { recursive: true })
const say = (line) => { console.log(line); appendFileSync(join(OUT, 'dbe-summary.txt'), line + '\n') }
const stamp = () => new Date().toISOString().replace(/\.\d+Z$/, '')

for (const [k, [label, hex]] of BUILDS.entries()) {
  const rec = { label, hex, started: new Date().toISOString() }
  const up = spawnSync('node', ['bench/core.mjs', 'upload', '--hex', hex], { cwd: PROJ, encoding: 'utf8', timeout: 240000, maxBuffer: 64 << 20 })
  if (up.status !== 0) { say(`${stamp()} ${label}: UPLOAD FAILED ${(up.stdout + up.stderr).trim().split('\n').slice(-2).join(' | ')}`); break }
  let ports = null
  for (let i = 0; i < 60 && !ports; i++) { await sleep(1000); ports = devPorts() }
  if (!ports) { say(`${stamp()} ${label}: no ports after the upload`); break }
  await sleep(4000)
  const menu = new DevPort(ports.menu)
  const lineMatching = async (re, ms) => { const from = Date.now(); while (Date.now() - from < ms) { const l = await menu.line(ms); if (re.test(l)) return l } throw new Error('no ' + re) }
  menu.drain(); menu.write('F')
  rec.version = await lineMatching(/Version:/, 8000)
  rec.psram = await lineMatching(/^PSRAM:/, 8000)
  await sleep(300)
  // Running? Two Log lines half a second apart.
  const logLine = async () => { menu.drain(); menu.write('G'); return lineMatching(/\S/, 3000) }
  const a = await logLine(); await sleep(500); const b = await logLine()
  rec.wasRunning = a !== b
  if (!rec.wasRunning) { menu.write('R'); await sleep(500) }
  const c = await logLine(); await sleep(500); const d = await logLine()
  rec.running = c !== d
  // The probe.
  const lat = []
  const from = Date.now()
  while (Date.now() - from < SECONDS * 1000) {
    const t = Date.now()
    try { await logLine(); lat.push(Date.now() - t) } catch { lat.push(-1) }
    await sleep(100)
  }
  menu.close()
  rec.replies = lat.length
  rec.over1s = lat.filter((x) => x > 1000).length
  rec.lost = lat.filter((x) => x < 0).length
  rec.worstMs = Math.max(...lat)
  rec.latencies = lat
  writeFileSync(join(OUT, `dbe${k + 1}-${label}.json`), JSON.stringify(rec, null, 2))
  say(`${stamp()} dbe ${k + 1} ${label}: ${rec.version.trim()} | ${rec.psram.trim()} | running ${rec.running} (was ${rec.wasRunning}) | ${rec.replies} replies in ${SECONDS} s: ${rec.over1s} over 1 s, ${rec.lost} lost, worst ${rec.worstMs} ms`)
}
say(`${stamp()} done`)
