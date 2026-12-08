// viapresent.mjs: does a 65C22 answer at IO 6? The BIOS's probe (DDRB written $AA, read back) and dev-via's
// read-backs pass on a bus that still holds the byte just written, so neither can tell. Here a different byte goes
// to DDRA between DDRB's write and its read: a 65C22 gives back DDRB's byte, an empty window what is left of DDRA's.
// Rule, set before the run: four tries with different bytes; all four right, a 65C22 answers; none, nothing does.
//   node viapresent.mjs   (from 6502-DEV's Firmware/DB Controller)
import { writeFileSync } from 'node:fs'
import { join } from 'node:path'
const repo = new URL('../../../', import.meta.url).pathname
const { DevAgent, devPorts } = await import(join(repo, 'Tools/bench/lib/dev.mjs'))
const { Ace } = await import(join(repo, 'Tools/bench/lib/ace.mjs'))
const { Session } = await import(join(repo, 'Tools/bench/lib/benchlog.mjs'))
const session = new Session('dbc-sitting1', ['viapresent.mjs', '--session', 'dbc-sitting1'])
const started = new Date()
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms))
const lines = []
const say = (text) => { console.log(text); lines.push(text) }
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
const DDRB = 0x9402, DDRA = 0x9403
const tries = [[0xaa, 0x55], [0x55, 0xaa], [0x0f, 0xf0], [0xc3, 0x3c]]
let right = 0
const got = []
try {
  await agent.must('switch gpio bus')
  await agent.must('reset')
  await sleep(3000)
  if (!(await basicReady())) throw new Error('no BASIC prompt')
  for (const [b, a] of tries) {
    const v = await ace.query(`POKE ${DDRB},${b}:POKE ${DDRA},${a}:PRINT PEEK(${DDRB})`)
    const n = Number(String(v).trim())
    got.push(n)
    if (n === b) right++
    say(`DDRB written $${b.toString(16).toUpperCase()}, then DDRA $${a.toString(16).toUpperCase()}: DDRB read $${n.toString(16).toUpperCase().padStart(2, '0')}`)
  }
  await ace.query(`POKE ${DDRB},0:POKE ${DDRA},0`)
} finally {
  await agent.must('switch gpio internal')
  await agent.must('reset')
  agent.close()
  ace.close()
}
const verdict = right === tries.length ? 'A 65C22 answers at IO 6.' : right === 0 ? 'Nothing answers at IO 6.' : `${right} of ${tries.length} right: neither, by the rule.`
say(verdict)
const base = session.base('viapresent', started)
writeFileSync(`${base}.txt`, lines.join('\n') + '\n')
const summary = { clean: right === tries.length, right, got }
writeFileSync(`${base}.json`, JSON.stringify(summary, null, 2) + '\n')
session.addRun({ name: 'viapresent', started, summary, files: [`${base}.txt`, `${base}.json`] })
