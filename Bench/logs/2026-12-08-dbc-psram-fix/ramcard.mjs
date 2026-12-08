// ramcard.mjs: sitting 3's step 3.4 alone: all 512 KB of the RAM Card's banks (in PSRAM), from BASIC's prompt.
import { execFileSync } from 'node:child_process'
import { readFileSync, mkdirSync } from 'node:fs'
import { join } from 'node:path'
const firmware = '/Users/acwright/Developer/Kicad/6502-DEV/Firmware/DB Controller'
const tools = '/Users/acwright/Developer/Kicad/6502-DEV/Tools/bench'
const { DevAgent, devPorts } = await import(join(tools, 'lib/dev.mjs'))
const { Ace } = await import(join(tools, 'lib/ace.mjs'))
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const build = '/private/tmp/claude-501/s/742132548929/scratchpad/ramcard-build'
mkdirSync(build, { recursive: true })
execFileSync('ca65', ['-o', join(build, 'ramcard.o'), join(firmware, 'test/devsim/programs/ramcard.s')])
execFileSync('ld65', ['-C', join(firmware, 'test/devsim/programs/program.cfg'), '-o', join(build, 'ramcard.bin'), join(build, 'ramcard.o')])
const agent = DevAgent.open()
const ace = Ace.open(devPorts().console)
const info = await agent.must('info')
console.log('psram', info.psram, 'rom', info.rom, 'running', info.running)
let ready = false
for (let i = 0; i < 30 && !ready; i++) { try { ready = String(await ace.value('6*7')).trim() === '42' } catch {} if (!ready) await sleep(1000) }
if (!ready) throw new Error('BASIC is not at its prompt')
await agent.upload(readFileSync(join(build, 'ramcard.bin')), '/Programs/RAMCARD.BIN')
await agent.must('load program RAMCARD.BIN')
await ace.type('POKE 774,1\r'); await sleep(300); ace.drain()
const t = Date.now()
await ace.type('SYS 2048\r')
const said = await ace.waitFor(/RAMCARD (OK|BAD)/, 180000).catch(() => null)
await ace.type('POKE 774,0\r'); await sleep(300)
console.log('result:', said ? String(said).match(/RAMCARD (OK|BAD)/)[0] : 'no answer in 3 minutes', `in ${((Date.now() - t) / 1000).toFixed(1)} s`)
agent.close?.(); ace.close?.()
