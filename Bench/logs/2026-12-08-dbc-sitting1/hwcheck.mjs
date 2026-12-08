// hwcheck.mjs: what the BIOS finds at boot (HW_PRESENT, $030D), with IO 6 inside the DEV and then on the bus.
// Bit 5 is the GPIO Card (IO 6), bit 6 the sound card (IO 7), bit 7 the video card (IO 8); IO 7 and IO 8 are
// always the bus. Asked after 1.5's A/B (16:44) read 0 wrong and every timer reading 9, where the morning's runs
// read 260-279 wrong: is a 65C22 answering at IO 6? Rule, set before the run: with IO 6 on the bus, bit 5 set
// means a card answers there; clear means none does.
//   node hwcheck.mjs   (from 6502-DEV's Firmware/DB Controller)
import { writeFileSync } from 'node:fs'
import { join } from 'node:path'
const repo = new URL('../../../', import.meta.url).pathname
const { DevAgent, devPorts } = await import(join(repo, 'Tools/bench/lib/dev.mjs'))
const { Ace } = await import(join(repo, 'Tools/bench/lib/ace.mjs'))
const { Session } = await import(join(repo, 'Tools/bench/lib/benchlog.mjs'))
const session = new Session('dbc-sitting1', ['hwcheck.mjs', '--session', 'dbc-sitting1'])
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
const found = (hw) => ['RAM L', 'RAM H', 'RTC', 'Storage', 'Serial', 'GPIO', 'sound', 'video'].filter((_, i) => hw & (1 << i)).join(', ')
const result = {}
try {
  for (const where of ['internal', 'bus']) {
    await agent.must(`switch gpio ${where}`)
    await agent.must('reset')
    await sleep(3000)
    if (!(await basicReady())) throw new Error(`no BASIC prompt with IO 6 ${where}`)
    const hw = await ace.value('PEEK(781)')
    result[where] = hw
    say(`IO 6 ${where === 'bus' ? 'on the bus' : 'inside the DEV'}: HW_PRESENT $${hw.toString(16).toUpperCase()} (${found(hw)})`)
  }
} finally {
  await agent.must('switch gpio internal')
  await agent.must('reset')
  agent.close()
  ace.close()
}
const answers = (result.bus & 0x20) !== 0
say(answers ? 'A card answers at IO 6.' : 'No card answers at IO 6.')
const base = session.base('hwcheck', started)
writeFileSync(`${base}.txt`, lines.join('\n') + '\n')
const summary = { clean: answers, result, gpioOnBus: answers, sound: (result.bus & 0x40) !== 0, video: (result.bus & 0x80) !== 0 }
writeFileSync(`${base}.json`, JSON.stringify(summary, null, 2) + '\n')
session.addRun({ name: 'hwcheck', started, summary, files: [`${base}.txt`, `${base}.json`] })
