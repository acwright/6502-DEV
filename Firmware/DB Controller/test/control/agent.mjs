// Every agent command against devsim serving its three ports, through the bench
// tools' own client (tools/dev.mjs): what the README's table promises,
// checked. Then BASIC on the console, as forge's bench reaches it, and an upload
// through the menu by XMODEM.
//
// With --net, every command goes over the network instead (DevNet), as a POST.
//
// Reads BIOS 1.8 and Wizards Lab from AC6502-EMULATOR (EMULATOR, as test/devsim).
import { spawn, execFileSync } from 'node:child_process'
import { existsSync, mkdirSync, mkdtempSync, readFileSync, writeFileSync, copyFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const root = resolve(here, '../..')
const bench = resolve(process.env.FORGE ?? resolve(root, '../../../AC6502-FORGE'), 'bench')
const emulator = resolve(process.env.EMULATOR ?? resolve(root, '../../../AC6502-EMULATOR'))
const bios = join(emulator, 'src/renderer/public/roms/BIOS.bin')
const cart = join(emulator, 'src/tests/fixtures/WizardsLab.crt')
if (!existsSync(bios) || !existsSync(cart)) {
  console.log(`AC6502-EMULATOR is not at ${emulator}, so the agent port was NOT tested. Set EMULATOR.`)
  process.exit(1)
}

const { DevAgent, DevNet, DevPort, crc32 } = await import(join(root, 'tools/dev.mjs'))
const overNet = process.argv.includes('--net')
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))

let failures = 0, checks = 0
const check = (ok, what) => {
  checks++
  if (!ok) {
    failures++
    console.log(`FAIL: ${what}`)
  }
}

// A fresh card and devsim serving it, as fast as the Mac goes.
const work = mkdtempSync(join(tmpdir(), 'dbc-agent-'))
const sd = join(work, 'sd'), ports = join(work, 'ports')
for (const f of ['ROMs', 'Carts', 'Programs']) mkdirSync(join(sd, f), { recursive: true })
copyFileSync(bios, join(sd, 'ROMs/BIOS.bin'))
copyFileSync(cart, join(sd, 'Carts/WizardsLab.crt'))
execFileSync(join(root, 'devsim/build.sh'))
const devsim = spawn(join(root, 'devsim/build/devsim'), ['--sd', sd, '--serve', ports, '--fast'], { stdio: ['ignore', 'pipe', 'inherit'] })
let exited = null
devsim.on('exit', (code) => { exited = code })
for (let i = 0; i < 100 && !existsSync(join(ports, overNet ? 'net' : 'agent')); i++) await sleep(50)
process.env.DEV_PORTS = ports

const agent = overNet ? DevNet.open() : DevAgent.open()
const covered = new Set()
const ask = async (line) => {
  covered.add(line.split(' ')[0])
  return agent.command(line)
}

try {
  // help names every command; each is tried below.
  const help = await ask('help')
  check(help.ok && help.commands.length > 20, 'help')
  const verbs = new Set(help.commands.map((c) => c.split(' ')[0]))

  let a = await ask('info')
  check(a.ok && a.firmware === 'DB Controller' && a.rom === 'BIOS.bin' && a.running && a.sd && a.heap > 0, `info: ${JSON.stringify(a)}`)
  await sleep(1500)   // BIOS 1.8 to its prompt
  a = await ask('registers')
  check(a.ok && a.registers.cycles > 1000000, `registers: ${JSON.stringify(a)}`)
  a = await ask('log 5')
  check(a.ok && a.cycles.length === 5 && 'sync' in a.cycles[0], 'log 5')
  a = await ask('step')
  check(!a.ok && a.error === 'running', 'step while running')
  a = await ask('stop')
  check(a.ok && a.running === false, 'stop')
  a = await ask('tick')
  check(a.ok && a.cycles.length === 1, 'tick')
  a = await ask('step')
  check(a.ok && a.cycles.length >= 1 && a.cycles.length <= 8, 'step')
  a = await ask('run')
  check(a.ok && a.running === true, 'run')
  a = await ask('reset')
  check(a.ok, 'reset')
  a = await ask('clock')
  check(a.ok && a.frequency === 1000000 && a.choices.length === 19, 'clock')
  a = await ask('clock 100000')
  check(a.ok && a.frequency === 100000 && a.clock === '100 kHz', 'clock 100000')
  a = await ask('clock faster')
  check(a.ok && a.frequency === 200000, 'clock faster')
  a = await ask('clock slower')
  check(a.ok && a.frequency === 100000, 'clock slower')
  a = await ask('clock 1000000')
  check(a.ok && a.frequency === 1000000, 'clock back to 1 MHz')
  a = await ask('switches')
  check(a.ok && a.switches.gpio === 'internal', 'switches')
  a = await ask('switch gpio bus')
  check(a.ok && a.switches.gpio === 'bus', 'switch gpio bus')
  await ask('switch gpio internal')
  check(readFileSync(join(sd, 'Settings.ini'), 'utf8').includes('GPIO Card = internal'), 'the switch in Settings.ini')
  a = await ask('list roms')
  check(a.ok && a.files.join() === 'BIOS.bin', 'list roms')
  a = await ask('list carts')
  check(a.ok && a.files.join() === 'WizardsLab.crt', 'list carts')
  a = await ask('list programs')
  check(a.ok && a.files.length === 0, 'list programs')
  a = await ask('load rom BIOS.bin')
  check(a.ok && a.rom === 'BIOS.bin', 'load rom')
  a = await ask('load cart WizardsLab.crt')
  check(a.ok && a.cart === 'WizardsLab.crt (32K)', 'load cart')
  a = await ask('read $FFFC 2')
  check(a.ok && a.bytes.length === 4 && !a.bytes.includes('-'), 'read the cart\'s reset vector')
  a = await ask('save')
  check(!a.ok && a.error === 'nothing-to-save', 'save')
  a = await ask('unload')
  check(a.ok, 'unload')
  a = await ask('read $9C00')
  check(a.ok && a.bytes === '--', 'read an I/O window')
  a = await ask('snapshot')
  check(a.ok && readFileSync(join(sd, a.path)).length === 32768, 'snapshot')

  // An upload in pieces, then a program loaded from it; one with a wrong CRC.
  const program = Buffer.from(Array.from({ length: 700 }, (_, i) => (i * 13 + 7) & 0xff))
  covered.add('upload').add('data').add('end')
  a = await agent.upload(program, '/Programs/UP.BIN')
  check(a.ok && Buffer.compare(readFileSync(join(sd, 'Programs/UP.BIN')), program) === 0, 'upload, byte for byte')
  a = await ask('load program UP.BIN')
  check(a.ok && a.program === 'UP.BIN', 'load program')
  a = await ask(`upload 3 ${(crc32(Buffer.from('abc')) ^ 1).toString(16)} /Programs/UP.BIN`)
  await ask('data 0 616263')
  a = await ask('end')
  check(!a.ok && a.error === 'upload' && readFileSync(join(sd, 'Programs/UP.BIN')).length === 700, 'a wrong CRC kept the old file')
  await ask('upload 3 0 /Programs/X.BIN')
  a = await ask('cancel')
  check(a.ok && !existsSync(join(sd, 'Programs/X.BIN.part')), 'cancel')

  a = await ask('network')
  check(a.ok && a.network.on && a.network.listening && a.network.address === '127.0.0.1', `network: ${JSON.stringify(a)}`)
  a = await ask('network on')
  check(a.ok && a.network.on, 'network on')
  a = await ask('network renew')
  check(a.ok && a.network.renewals === 0, `network renew: ${JSON.stringify(a)}`)
  for (let i = 0; i < 50 && !(a.network.renewals === 1 && a.network.renewed > 0); i++) {
    await new Promise((r) => setTimeout(r, 100))
    a = await ask('network')
  }
  check(a.network.renewals === 1 && a.network.renewed > 0 && a.network.address === '127.0.0.1', `the renewal answered: ${JSON.stringify(a)}`)

  a = await ask('counts')
  const counted = a.counts
  await new Promise((r) => setTimeout(r, 300))
  a = await ask('counts phase')
  check(a.ok && counted.running && a.counts.cycles > counted.cycles && a.counts.millis > counted.millis && a.counts.busyClocks > counted.busyClocks &&
    a.counts.cpuHz === 600000000 && 'phi2Phase' in a.counts && a.counts.lateIdles === 0, `counts: ${JSON.stringify(a)}`)

  a = await ask('selftest')
  check(a.ok && a.selftest.running && a.selftest.cycles > 900000 && a.selftest.lateIdles === 0 && a.selftest.cpuHz === 600000000 &&
    Array.isArray(a.selftest.problems), `selftest: ${JSON.stringify(a).slice(0, 300)}`)

  const missed = [...verbs].filter((v) => !covered.has(v))
  check(missed.length === 0, `agent commands not tried: ${missed.join(', ')}`)

  // BASIC on the console, as the bench tools reach a machine: with DEV_PORTS
  // set, lib/ace.mjs takes devsim's console.
  const { Ace } = await import(join(bench, 'lib/ace.mjs'))
  await ask('reset')
  await sleep(1500)
  const ace = Ace.open()
  const v = await ace.value('6*7')
  check(String(v).trim() === '42', `BASIC on the console said ${v}`)
  ace.close()

  // An upload through the menu, by XMODEM-CRC, as a terminal sends it.
  const menu = new DevPort(join(ports, 'menu'))
  menu.drain()
  menu.write('l')
  await menu.waitFor((b) => (b.includes('Progr(A)ms') ? true : undefined))
  menu.write('aMENU.BIN\r')
  await menu.waitFor((b) => (b.at(-1) === 0x43 ? true : undefined), 5000)   // 'C'
  const file = Buffer.from(Array.from({ length: 300 }, (_, i) => i & 0xff))
  const crc16 = (bytes) => {
    let c = 0
    for (const byte of bytes) {
      c ^= byte << 8
      for (let k = 0; k < 8; k++) c = c & 0x8000 ? ((c << 1) ^ 0x1021) & 0xffff : (c << 1) & 0xffff
    }
    return c
  }
  for (let n = 0; n * 128 < file.length; n++) {
    const body = Buffer.alloc(128, 0x1a)
    file.copy(body, 0, n * 128, n * 128 + 128)
    const c = crc16(body)
    menu.drain()
    menu.write(Buffer.concat([Buffer.from([1, n + 1, 254 - n]), body, Buffer.from([c >> 8, c & 0xff])]))
    const reply = await menu.waitFor((b) => (b.length ? b[0] : undefined))
    check(reply === 6, `XMODEM block ${n + 1} not acknowledged: ${reply} ${JSON.stringify(menu.rx.toString("latin1").slice(0, 80))}`)
  }
  menu.drain()
  menu.write([4])
  const done = await menu.waitFor((b) => (b.toString('latin1').includes('bytes.') ? b.toString('latin1') : undefined))
  check(done.includes('Uploaded /Programs/MENU.BIN, 384 bytes.'), `the menu's upload: ${done}`)
  const got = readFileSync(join(sd, 'Programs/MENU.BIN'))
  check(got.length === 384 && Buffer.compare(got.subarray(0, 300), file) === 0, 'the file uploaded through the menu')
  menu.close()
} catch (error) {
  failures++
  console.log(`FAIL: ${error.message}`)
} finally {
  agent.close()
  devsim.kill('SIGINT')
  for (let i = 0; i < 40 && exited === null; i++) await sleep(50)
}
check(exited === 0, `devsim ended with ${exited}`)
console.log(`agent port${overNet ? ', over the network' : ''}: ${checks} checks, ${failures} failures`)
process.exit(failures ? 1 : 0)
