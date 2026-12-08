// phi2phase.mjs: selftest's PHI2 phase, read 20 times, to tell the poll's own lateness from PHI2 off its
// schedule. Rule, set before the run: most of the 20 under 30 clocks, spread widely -> the one reading of
// 34 was the poll's lateness (an interrupt between seeing the fall and reading the counter can only make
// it later); most over 30 -> PHI2 is off its schedule, a finding.
//   node phi2phase.mjs   (from 6502-DEV's Firmware/DB Controller; the guarded release on the DEV)
import { writeFileSync } from 'node:fs'
import { join } from 'node:path'
const repo = new URL('../../../', import.meta.url).pathname
const { DevAgent } = await import(join(repo, 'Tools/bench/lib/dev.mjs'))
const { Session } = await import(join(repo, 'Tools/bench/lib/benchlog.mjs'))
const session = new Session('dbc-sitting1', ['phi2phase.mjs', '--session', 'dbc-sitting1'])
const started = new Date()
const agent = DevAgent.open()
const phases = [], cpu = []
for (let i = 0; i < 20; i++) {
  const r = (await agent.must('selftest', 30000)).selftest
  phases.push(r.phi2Phase)
  cpu.push(r.cpuShare)
}
agent.close()
const over = phases.filter((p) => p === null || Math.abs(p) > 30).length
const sorted = phases.filter((p) => p !== null).sort((a, b) => a - b)
const median = sorted[Math.floor(sorted.length / 2)]
const verdict = over > 10 ? 'PHI2 off its schedule: most readings over 30' : `the poll's lateness: ${over} of 20 over 30, median ${median}`
const text = `selftest's PHI2 phase, 20 readings (clocks): ${phases.join(' ')}\nmin ${sorted[0]}, median ${median}, max ${sorted[sorted.length - 1]}; ${over} over 30\nCPU ${Math.min(...cpu).toFixed(3)}-${Math.max(...cpu).toFixed(3)}\n${verdict}\n`
process.stdout.write(text)
const base = session.base('phi2phase', started)
writeFileSync(`${base}.txt`, text)
const summary = { clean: over <= 10, phases, cpu, over, median }
writeFileSync(`${base}.json`, JSON.stringify(summary, null, 2) + '\n')
session.addRun({ name: 'phi2phase', started, summary, files: [`${base}.txt`, `${base}.json`] })
