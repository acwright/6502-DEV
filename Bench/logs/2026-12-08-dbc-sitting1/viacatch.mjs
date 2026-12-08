// viacatch.mjs: step 1.5's failing read, caught on the scope. viacatch.asm is dev-via's register loop, the same
// bytes, that stops touching the bus at its first wrong read; the scope (DS1054Z, probes on the Backplane's J7:
// CH1 PHI2, CH2 A14, CH3 RWB, CH4 D0) is armed with a timeout trigger on A14, so it keeps the 11.5 ms before the
// bus went quiet, the failing read in it. Each external cycle's timing is listed: what the 65C22 saw as that read.
//   node viacatch.mjs [label]   (from 6502-DEV's Firmware/DB Controller)
import { execFile, execFileSync } from 'node:child_process'
import { readFileSync, writeFileSync } from 'node:fs'
import { homedir } from 'node:os'
import { join } from 'node:path'
const repo = new URL('../../../', import.meta.url).pathname
const here = new URL('.', import.meta.url).pathname
const fw = join(repo, 'Firmware/DB Controller')
const { DevAgent, devPorts } = await import(join(repo, 'Tools/bench/lib/dev.mjs'))
const { Ace } = await import(join(repo, 'Tools/bench/lib/ace.mjs'))
const { Session } = await import(join(repo, 'Tools/bench/lib/benchlog.mjs'))
const label = process.argv[2] ?? ''
const session = new Session('dbc-sitting1', ['viacatch.mjs', '--session', 'dbc-sitting1'])
const started = new Date()
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms))
const lines = []
const say = (text) => { console.log(text); lines.push(text) }
const scope = (...args) => JSON.parse(execFileSync(join(homedir(), '.venvs/scope/bin/python'),
  [join(fw, 'bench/scope.py'), '--host', '192.168.0.124', ...args], { encoding: 'utf8', timeout: 300000, maxBuffer: 16 << 20 }))
const NAMES = ['DDRB', 'DDRA', 'T1LL', 'T1LH', 'SR']
const lib = join(repo, 'Tools/bench/lib')
execFileSync('cl65', ['-t', 'none', '-C', join(lib, 'prg.cfg'), '--asm-include-dir', lib, '-g', '-Ln', join(fw, 'bench/build/viacatch.lbl'),
  '-o', join(fw, 'bench/build/viacatch.prg'), join(here, 'viacatch.asm')])
const labels = {}
for (const l of readFileSync(join(fw, 'bench/build/viacatch.lbl'), 'utf8').split('\n')) {
  const m = l.match(/^al ([0-9A-F]+) \.(\w+)/)
  if (m) labels[m[2]] = parseInt(m[1], 16)
}
const RESULTS = labels.results   // reg, value, atPass, pass, hit, done (viacatch.asm's RESULTS segment)
const agent = DevAgent.open()
const ace = Ace.open(devPorts().console)
async function basicReady(ms = 30000) {
  const until = Date.now() + ms
  for (;;) {
    try { if (String(await ace.value('6*7')).trim() === '42') return true } catch {}
    if (Date.now() > until) return false
    await sleep(1000)
  }
}
let summary = { clean: false }
try {
  await agent.must('switch gpio bus')
  await agent.must('reset')
  await sleep(3000)
  if (!(await basicReady())) throw new Error('no BASIC prompt')
  await agent.upload(readFileSync(join(fw, 'bench/build/viacatch.prg')), '/Programs/VIACATCH.PRG')
  await agent.must('load program VIACATCH.PRG')
  await ace.type('SYS 2060\r')
  await sleep(300)   // the program sits silent for 8.2 s: the scope is armed meanwhile, and waits in one connection
  const save = join(homedir(), 'Desktop/6502-WORKING/archive/dev/sitting1-scope',
    `${started.toISOString().replace(/[:.]/g, '-').slice(0, 19)}-viacatch${label ? '-' + label : ''}.npz`)
  const caught = new Promise((resolve) => execFile(join(homedir(), '.venvs/scope/bin/python'),
    [join(fw, 'bench/scope.py'), '--host', '192.168.0.124', '--save', save, 'start-catch'], { encoding: 'utf8', timeout: 300000, maxBuffer: 16 << 20 },
    (error, stdout) => resolve(error ? { captured: false, why: error.message } : JSON.parse(stdout))))
  let res = Buffer.alloc(6)
  for (const until = Date.now() + 60000; Date.now() < until; ) {
    res = Buffer.from((await agent.command(`read ${RESULTS} 6`)).bytes, 'hex')
    if (res[4] === 0xa5 || res[5] === 0xa5) break
    await sleep(200)
  }
  const hit = res[4] === 0xa5
  const byte = (b) => '$' + b.toString(16).padStart(2, '0').toUpperCase()
  say(hit ? `caught: ${NAMES[res[0]]} written ${byte(res[1])} read back wrong, in pass ${256 - res[2]}`
    : res[5] === 0xa5 ? '255 passes, no miss' : 'neither a miss nor the end in 60 s')
  const tail = await caught
  const span = (s) => (s ? `${s.min}-${s.max}` : '-')
  if (!tail.captured) say(`scope: ${tail.why}`)
  else {
    say(`scope: ${tail.externals} external cycles in the 11.5 ms; the address out ${span(tail.out)} ns after PHI2 fell, ` +
      `${span(tail.setup)} ns before it rose; periods ${span(tail.periods)} ns; ` +
      `${tail.brokeCount} with a set-up under 60 ns or A14 or RWB moving while PHI2 was high`)
    for (const b of tail.broke) say(`  broke: ${JSON.stringify(b)}`)
    say('the last external cycles in the window (the two marker reads at the end, if the miss came inside it; the failing read just before them):')
    for (const x of tail.last) say(`  ${JSON.stringify(x)}`)
  }
  summary = { clean: !hit, hit, reg: hit ? NAMES[res[0]] : null, value: hit ? res[1] : null, scope: tail, save }
} finally {
  try {
    await agent.must('reset')
    await sleep(3000)
    await agent.must('switch gpio internal')
    await agent.must('reset')
  } catch (error) { say(`restore: ${error.message}`) }
  agent.close()
  ace.close()
}
const base = session.base('viacatch', started, label)
writeFileSync(`${base}.txt`, lines.join('\n') + '\n')
writeFileSync(`${base}.json`, JSON.stringify(summary, null, 2) + '\n')
session.addRun({ name: 'viacatch', label, started, summary, files: [`${base}.txt`, `${base}.json`] })
