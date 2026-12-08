// t1count.mjs: does a bus access make the 65C22's timer count an extra PHI2 period? On devboard_guard_buslog,
// t1count.asm built quiet (BUSY=0: the stretch inside the DEV) and busy (BUSY=1: 20 writes to $9C00 among it), run
// quiet, busy, quiet, busy. Each: the 65C22's count between the T1CH write and the T1CL read, against the periods
// between them in the DEV's record. Rule, set before the run: if the busy runs' count exceeds their periods by about
// 20 more than the quiet runs' does, each bus access adds a count; if the two match, accesses don't.
//   node t1count.mjs   (from 6502-DEV's Firmware/DB Controller, devboard_guard_buslog on the board)
import { execFileSync } from 'node:child_process'
import { readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
const repo = new URL('../../../', import.meta.url).pathname
const here = new URL('.', import.meta.url).pathname
const fw = join(repo, 'Firmware/DB Controller')
const { DevAgent, devPorts } = await import(join(repo, 'Tools/bench/lib/dev.mjs'))
const { Ace } = await import(join(repo, 'Tools/bench/lib/ace.mjs'))
const { Session } = await import(join(repo, 'Tools/bench/lib/benchlog.mjs'))
const session = new Session('dbc-sitting1', ['t1count.mjs', '--session', 'dbc-sitting1'])
const started = new Date()
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms))
const lines = []
const say = (text) => { console.log(text); lines.push(text) }
const lib = join(repo, 'Tools/bench/lib')
const builds = {}
for (const busy of [0, 1]) {
  const prg = join(fw, `bench/build/t1count${busy}.prg`), lbl = join(fw, `bench/build/t1count${busy}.lbl`)
  execFileSync('cl65', ['-t', 'none', '-C', join(lib, 'prg.cfg'), '--asm-include-dir', lib, '--asm-define', `BUSY=${busy}`, '-g', '-Ln', lbl, '-o', prg, join(here, 't1count.asm')])
  const labels = {}
  for (const l of readFileSync(lbl, 'utf8').split('\n')) {
    const m = l.match(/^al ([0-9A-F]+) \.(\w+)/)
    if (m) labels[m[2]] = parseInt(m[1], 16)
  }
  builds[busy] = { data: readFileSync(prg), labels }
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
const runs = []
try {
  const info = await agent.must('guard')
  say(`firmware: ${info.fw}, build ${info.build}`)
  await agent.must('switch gpio bus')
  await agent.must('reset')
  await sleep(3000)
  if (!(await basicReady())) throw new Error('no BASIC prompt')
  for (const busy of [0, 1, 0, 1]) {
    const { data, labels } = builds[busy]
    await agent.upload(data, `/Programs/T1COUNT${busy}.PRG`)
    await agent.must(`load program T1COUNT${busy}.PRG`)
    await agent.must('buslog clear')
    await ace.type('SYS 2060\r')
    for (const until = Date.now() + 20000; Date.now() < until; ) {
      if ((await agent.command(`read ${labels.done} 1`)).bytes === 'A5') break
      await sleep(200)
    }
    const count = parseInt((await agent.must(`read ${labels.count} 1`)).bytes, 16)
    const log = await agent.must('buslog 64')
    const start = log.entries.find((e) => e.address === 0x9405 && !e.rwb)
    const read = log.entries.find((e) => e.address === 0x9404 && e.rwb)
    const accesses = log.entries.filter((e) => e.address === 0x9c00).length
    const periods = start && read ? read.period - start.period : null
    runs.push({ busy, count, periods, excess: periods === null ? null : count - periods, accesses, frozen: log.frozen })
    say(`${busy ? 'busy ' : 'quiet'}: the 65C22 counted ${count}; the record: ${periods} periods from the T1CH write to the T1CL read, ` +
      `${accesses} writes to $9C00 between; count less periods ${periods === null ? '-' : count - periods}`)
    await sleep(500)
  }
} finally {
  await agent.must('switch gpio internal')
  await agent.must('reset')
  agent.close()
  ace.close()
}
const mean = (xs) => xs.reduce((a, b) => a + b, 0) / xs.length
const quiet = mean(runs.filter((r) => !r.busy).map((r) => r.excess))
const busy = mean(runs.filter((r) => r.busy).map((r) => r.excess))
const verdict = Math.abs(busy - quiet - 20) <= 3 ? 'Each bus access adds a count.'
  : Math.abs(busy - quiet) <= 1 ? "Accesses don't add counts."
  : `Neither, by the rule: busy less quiet ${busy - quiet}.`
say(`count less periods: quiet ${quiet}, busy ${busy}. ${verdict}`)
const base = session.base('t1count', started)
writeFileSync(`${base}.txt`, lines.join('\n') + '\n')
const summary = { clean: Math.abs(busy - quiet) <= 1, runs, quiet, busy }
writeFileSync(`${base}.json`, JSON.stringify(summary, null, 2) + '\n')
session.addRun({ name: 't1count', started, summary, files: [`${base}.txt`, `${base}.json`] })
