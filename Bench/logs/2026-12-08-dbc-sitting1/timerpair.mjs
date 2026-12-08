// timerpair.mjs: 1.5's timer check, period by period. On devboard_guard_buslog (the guarded release with the record
// of external cycles), timerpair.asm makes dev-via's timer pair eight times and writes $9FFF, which freezes the
// record just after the last pair. Rule, set before the run: the two T1CL reads 9 periods apart in the record, the
// DEV moved the second (its entry says how late the core was, and the batch); 8 apart while the 65C22 counts 9,
// the DEV put them out on time and the extra count is on the bus's side.
//   node timerpair.mjs [label]   (from 6502-DEV's Firmware/DB Controller, devboard_guard_buslog on the board)
import { execFileSync } from 'node:child_process'
import { readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
const repo = new URL('../../../', import.meta.url).pathname
const here = new URL('.', import.meta.url).pathname
const fw = join(repo, 'Firmware/DB Controller')
const { DevAgent, devPorts } = await import(join(repo, 'Tools/bench/lib/dev.mjs'))
const { Ace } = await import(join(repo, 'Tools/bench/lib/ace.mjs'))
const { Session } = await import(join(repo, 'Tools/bench/lib/benchlog.mjs'))
const label = process.argv[2] ?? ''
const session = new Session('dbc-sitting1', ['timerpair.mjs', '--session', 'dbc-sitting1'])
const started = new Date()
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms))
const lines = []
const say = (text) => { console.log(text); lines.push(text) }
const lib = join(repo, 'Tools/bench/lib')
execFileSync('cl65', ['-t', 'none', '-C', join(lib, 'prg.cfg'), '--asm-include-dir', lib, '-g', '-Ln', join(fw, 'bench/build/timerpair.lbl'),
  '-o', join(fw, 'bench/build/timerpair.prg'), join(here, 'timerpair.asm')])
const labels = {}
for (const l of readFileSync(join(fw, 'bench/build/timerpair.lbl'), 'utf8').split('\n')) {
  const m = l.match(/^al ([0-9A-F]+) \.(\w+)/)
  if (m) labels[m[2]] = parseInt(m[1], 16)
}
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
  const info = await agent.must('guard')
  say(`firmware: ${info.fw}, build ${info.build}`)
  await agent.must('switch gpio bus')
  await agent.must('reset')
  await sleep(3000)
  if (!(await basicReady())) throw new Error('no BASIC prompt')
  await agent.upload(readFileSync(join(fw, 'bench/build/timerpair.prg')), '/Programs/TIMERPAIR.PRG')
  await agent.must('load program TIMERPAIR.PRG')
  await agent.must('buslog clear')
  await ace.type('SYS 2060\r')
  for (const until = Date.now() + 20000; Date.now() < until; ) {
    if ((await agent.command(`read ${labels.done} 1`)).bytes === 'A5') break
    await sleep(200)
  }
  const r = Buffer.from((await agent.must(`read ${labels.first} 3`)).bytes, 'hex')
  say(`the 65C22's count between the last pair's reads: ${r[2]} (first $${r[0].toString(16)}, second $${r[1].toString(16)})`)
  const log = await agent.must('buslog 12')
  say(`the record, ${log.frozen ? 'frozen at the marker' : 'NOT frozen'}; its last external cycles (clocks from each period's start; 600 a period):`)
  const names = { 0x9406: 'T1LL', 0x9405: 'T1CH', 0x9404: 'T1CL', 0x9fff: 'marker' }
  for (const e of log.entries) {
    say(`  period ${e.period}  ${(names[e.address] ?? '$' + e.address.toString(16)).padEnd(6)} ${e.rwb ? 'read ' : 'write'} $${e.data.toString(16).padStart(2, '0')}` +
      `  ahead ${e.ahead}  put ${e.putFrom}-${e.put}  latch ${e.latchFrom}-${e.latch}  idle ${e.idleFrom}-${e.idle}  wakeLate ${e.wakeLate}  flags ${e.flags}`)
  }
  const reads = log.entries.filter((e) => e.address === 0x9404)
  const apart = reads.length >= 2 ? reads[reads.length - 1].period - reads[reads.length - 2].period : null
  say(`the last pair's two T1CL reads: ${apart} periods apart; the 65C22 counted ${r[2]}`)
  const trials = parseInt((await agent.must(`read ${labels.trials} 1`)).bytes, 16) || 256
  say(`pairs made: ${trials}${r[2] === 8 ? ', every one counted 8' : ''}`)
  say(r[2] === 8 && apart === 8 ? 'On time, and counted right.'
    : apart === 9 ? 'The DEV moved the second read: see its entry.'
    : apart === 8 ? 'The DEV put them out 8 periods apart, and the 65C22 counted otherwise: on the bus side.'
    : 'Neither, by the rule.')
  summary = { clean: apart === 8 && r[2] === 8, count: r[2], apart, trials, entries: log.entries }
} finally {
  await agent.must('switch gpio internal')
  await agent.must('reset')
  agent.close()
  ace.close()
}
const base = session.base('timerpair', started, label)
writeFileSync(`${base}.txt`, lines.join('\n') + '\n')
writeFileSync(`${base}.json`, JSON.stringify(summary, null, 2) + '\n')
session.addRun({ name: 'timerpair', label, started, summary, files: [`${base}.txt`, `${base}.json`] })
