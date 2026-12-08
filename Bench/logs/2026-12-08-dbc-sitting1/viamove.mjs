// viamove.mjs: are 1.5's timer pairs counted 9 reads the DEV moved? On devboard_guard_moves (the guarded release
// with a record of moved cycles), viamove.asm (dev-via, with a write to $9FFF at the first pair not counted 8, which
// stops the record) runs with the board left alone while it does. Rule, set before the run: if the record's last
// moves before it stopped include the T1CL read ($9404) moved by one period, the 9 is a read the DEV moved (its design,
// rule 5), and the entry says whether the core or its batch was late, and what the batch interrupted; if no move of a
// T1CL read is there, the 9 is not a move.
//   node viamove.mjs [label]   (from 6502-DEV's Firmware/DB Controller, devboard_guard_moves on the board)
import { execFileSync } from 'node:child_process'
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
const session = new Session('dbc-sitting1', ['viamove.mjs', '--session', 'dbc-sitting1'])
const started = new Date()
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms))
const lines = []
const say = (text) => { console.log(text); lines.push(text) }
const lib = join(repo, 'Tools/bench/lib')
execFileSync('cl65', ['-t', 'none', '-C', join(lib, 'prg.cfg'), '--asm-include-dir', lib, '-g', '-Ln', join(fw, 'bench/build/viamove.lbl'),
  '-o', join(fw, 'bench/build/viamove.prg'), join(here, 'viamove.asm')])
const labels = {}
for (const l of readFileSync(join(fw, 'bench/build/viamove.lbl'), 'utf8').split('\n')) {
  const m = l.match(/^al ([0-9A-F]+) \.(\w+)/)
  if (m) labels[m[2]] = parseInt(m[1], 16)
}
const A2L = execFileSync('sh', ['-c', `ls ${homedir()}/.platformio/packages/toolchain-gccarmnoneeabi*/bin/arm-none-eabi-addr2line | head -1`], { encoding: 'utf8' }).trim()
const where = (pc) => {
  if (!pc) return '-'
  try {
    return execFileSync(A2L, ['-f', '-C', '-e', join(fw, '.pio/build/devboard_guard_moves/firmware.elf'), '0x' + pc.toString(16)], { encoding: 'utf8' }).split('\n')[0]
  } catch { return '?' }
}
const REASONS = ['address late', 'RDY held', 'stop', 'far behind']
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
  await agent.upload(readFileSync(join(fw, 'bench/build/viamove.prg')), '/Programs/VIAMOVE.PRG')
  await agent.must('load program VIAMOVE.PRG')
  await agent.must('movelog clear')
  await ace.type('SYS 2060\r')
  await sleep(8000)   // left alone while it runs
  for (const until = Date.now() + 30000; Date.now() < until; ) {
    if ((await agent.command(`read ${labels.done} 1`)).bytes === 'A5') break
    await sleep(200)
  }
  const at = async (label, n = 1) => Buffer.from((await agent.must(`read ${labels[label]} ${n}`)).bytes, 'hex')
  const misses = (await at('misses', 2)).readUInt16LE(0), timing = (await at('timingMisses', 2)).readUInt16LE(0)
  const offCount = (await at('offCount'))[0], offs = [...(await at('offs', 8))].slice(0, Math.min(offCount, 8))
  say(`dev-via's results: ${misses} read back wrong; timer ${timing} of 256 not 8 (${offs.join(', ') || '-'})`)
  const log = await agent.must('movelog 32')
  say(`the move record: ${log.written} moves recorded in the run, ${log.frozen ? 'stopped at the first pair not counted 8' : 'NOT stopped (no pair off 8)'}; its last ${log.entries.length}:`)
  for (const e of log.entries) {
    say(`  period ${e.period}  ${REASONS[e.reason] ?? e.reason}  ${e.address ? '$' + e.address.toString(16).toUpperCase() : 'internal'}  moved ${e.skip}` +
      `  ${e.past} clocks past the period's start  batch ${e.batchLate} late, ${e.sinceEntry} in  interrupted ${where(e.pc)}`)
  }
  const last = log.entries[log.entries.length - 1]
  const t1 = log.frozen && log.entries.slice(-3).some((e) => e.address === 0x9404 && e.reason === 0 && e.skip === 1)
  say(!log.frozen ? 'No pair off 8 in this run: nothing to tell.'
    : t1 ? 'A T1CL read moved one period just before the record stopped: the 9 is a read the DEV moved.'
    : 'No T1CL read moved just before the record stopped: the 9 is not a move.')
  summary = { clean: !log.frozen, misses, timing, offs, frozen: log.frozen, written: log.written, t1Moved: t1, last, entries: log.entries }
} finally {
  await agent.must('switch gpio internal')
  await agent.must('reset')
  agent.close()
  ace.close()
}
const base = session.base('viamove', started, label)
writeFileSync(`${base}.txt`, lines.join('\n') + '\n')
writeFileSync(`${base}.json`, JSON.stringify(summary, null, 2) + '\n')
session.addRun({ name: 'viamove', label, started, summary, files: [`${base}.txt`, `${base}.json`] })
