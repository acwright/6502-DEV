// heldread.mjs: do the VCS Output Board's chips answer a read? Step 1.3's scope capture saw D0 at the
// pico9918's and the ARMSID's reads always equal to what the bus held (470 reads each, held 0 and held 1).
// Here all eight bits, from BASIC: the BIOS's own findings at boot (HW_PRESENT, $030D: bit 6 the sound card,
// bit 7 the video card; IO_MODE, $0306), then a write to the SID's volume register ($9818, IO 7, always on
// the bus) to leave a byte held on the bus, and at once a read of each chip: the VDP's status ($9C01), its
// VRAM data ($9C00), the SID's OSC3 ($981B) and ENV3 ($981C). Rule, set before the run: a chip that reads
// back the held byte for both $AA and $55 is not driving the bus; anything else, it is.
//   node heldread.mjs   (from 6502-DEV's Firmware/DB Controller; the guarded release, stand-ins as shipped)
import { writeFileSync } from 'node:fs'
import { join } from 'node:path'
const repo = new URL('../../../', import.meta.url).pathname
const { devPorts } = await import(join(repo, 'Tools/bench/lib/dev.mjs'))
const { Ace } = await import(join(repo, 'Tools/bench/lib/ace.mjs'))
const { Session } = await import(join(repo, 'Tools/bench/lib/benchlog.mjs'))
const session = new Session('dbc-sitting1', ['heldread.mjs', '--session', 'dbc-sitting1'])
const started = new Date()
const ace = Ace.open(devPorts().console)
const lines = []
const say = (t) => { console.log(t); lines.push(t) }
const hw = await ace.value('PEEK(781)'), mode = await ace.value('PEEK(774)')
say(`HW_PRESENT $${hw.toString(16).toUpperCase()} (sound card ${hw & 0x40 ? 'found' : 'not found'}, video card ${hw & 0x80 ? 'found' : 'not found'}), IO_MODE ${mode}`)
const reads = { 'VDP status $9C01': 39937, 'VDP VRAM data $9C00': 39936, 'SID OSC3 $981B': 38939, 'SID ENV3 $981C': 38940 }
const result = {}
for (const [name, addr] of Object.entries(reads)) {
  result[name] = {}
  for (const held of [0xaa, 0x55]) {
    const got = []
    for (let i = 0; i < 4; i++) got.push((await ace.query(`POKE 38936,${held}:PRINT PEEK(${addr})`)).trim())
    result[name][held] = got.map(Number)
    say(`${name}, over $${held.toString(16).toUpperCase()}: ${got.join(' ')}`)
  }
}
await ace.query('POKE 38936,0')
const driving = Object.fromEntries(Object.entries(result).map(([n, r]) => [n, !(r[0xaa].every((v) => v === 0xaa) && r[0x55].every((v) => v === 0x55))]))
for (const [n, d] of Object.entries(driving)) say(`${n}: ${d ? 'drives the bus' : 'reads back what was held: not driving'}`)
ace.close()
const base = session.base('heldread', started)
writeFileSync(`${base}.txt`, lines.join('\n') + '\n')
const summary = { clean: Object.values(driving).every(Boolean), hw, mode, result, driving }
writeFileSync(`${base}.json`, JSON.stringify(summary, null, 2) + '\n')
session.addRun({ name: 'heldread', started, summary, files: [`${base}.txt`, `${base}.json`] })
