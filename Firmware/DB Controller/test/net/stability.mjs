// The network's stability check, before the board: devsim serving
// in real time, as the board would, with BIOS 1.8 running.
//
//   - COMMANDS commands (100,000 unless given) from four clients at once, each
//     answer checked: a read of the ROM must give the ROM file's own bytes, so
//     an answer lost, cut short or given to the wrong request is caught.
//   - Meanwhile, clients that misbehave: half a request and then nothing,
//     connected and silent, closed or reset half way, reset before the answer,
//     random bytes, headers too long, a body too big, a request a byte at a time.
//   - Meanwhile, the agent port and BASIC on the console, which must answer
//     throughout, and the machine's clock, which must keep its 1 MHz.
//   - With --browsers N, the page open in N headless Chromes throughout, each
//     reloaded every 30 seconds; at the end each still showing the machine
//     running, with no error in it.
//   - At the end: devsim's memory and open descriptors as they were after the
//     first thousand commands, and every connection closed.
//
//   node stability.mjs [COMMANDS] [--browsers N]
//
// Reads BIOS 1.8 from AC6502-EMULATOR (EMULATOR, as test/devsim).
import { spawn, execFileSync } from 'node:child_process'
import { existsSync, mkdirSync, mkdtempSync, readFileSync, copyFileSync } from 'node:fs'
import { connect } from 'node:net'
import { tmpdir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const root = resolve(here, '../..')
const bench = resolve(process.env.FORGE ?? resolve(root, '../../../AC6502-FORGE'), 'bench')
const emulator = resolve(process.env.EMULATOR ?? resolve(root, '../../../AC6502-EMULATOR'))
const biosPath = join(emulator, 'src/renderer/public/roms/BIOS.bin')
if (!existsSync(biosPath)) {
  console.log(`AC6502-EMULATOR is not at ${emulator}, so the network was NOT tested. Set EMULATOR.`)
  process.exit(1)
}
const args = process.argv.slice(2)
const browsersAt = args.indexOf('--browsers')
const BROWSERS = browsersAt >= 0 ? Number(args.splice(browsersAt, 2)[1]) : 0
const TOTAL = Number(args[0] ?? 100000)
const WORKERS = 4

const { DevAgent, DevNet } = await import(join(root, 'tools/dev.mjs'))
const { Ace } = await import(join(bench, 'lib/ace.mjs'))
const { openChrome } = await import(join(here, 'chrome.mjs'))
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))

let failures = 0
const fail = (what) => {
  failures++
  if (failures <= 20) console.log(`FAIL: ${what}`)
}

// devsim, serving a fresh card in real time.
const work = mkdtempSync(join(tmpdir(), 'dbc-stability-'))
const sd = join(work, 'sd'), ports = join(work, 'ports')
for (const f of ['ROMs', 'Carts', 'Programs']) mkdirSync(join(sd, f), { recursive: true })
copyFileSync(biosPath, join(sd, 'ROMs/BIOS.bin'))
const bios = readFileSync(biosPath)
const romBase = 0x10000 - bios.length   // where the file's first byte would be
const romStart = Math.max(romBase, 0xa000)  // the ROM window starts at $A000
execFileSync(join(root, 'devsim/build.sh'))
const devsim = spawn(join(root, 'devsim/build/devsim'), ['--sd', sd, '--serve', ports], { stdio: ['ignore', 'ignore', 'inherit'] })
let exited = null
devsim.on('exit', (code) => { exited = code })
for (let i = 0; i < 200 && !existsSync(join(ports, 'net')); i++) await sleep(50)
process.env.DEV_PORTS = ports
const net = DevNet.open()

const memory = () => Number(execFileSync('ps', ['-o', 'rss=', '-p', String(devsim.pid)]).toString().trim())
const descriptors = () => execFileSync('lsof', ['-p', String(devsim.pid)]).toString().trim().split('\n').length - 1
const random = (n) => Math.floor(Math.random() * n)

// One good command, and what its answer must be.
function goodCommand() {
  const r = random(100)
  if (r < 70) {
    const address = romStart + random(0x10000 - romStart - 64), count = 1 + random(64)
    const want = bios.subarray(address - romBase, address - romBase + count).toString('hex').toUpperCase()
    return [`read $${address.toString(16)} ${count}`, (a) => a.ok && a.address === address && a.bytes === want]
  }
  if (r < 80) return ['registers', (a) => a.ok && a.registers.cycles > 0]
  if (r < 90) return ['info', (a) => a.ok && a.firmware === 'DB Controller' && a.running]
  if (r < 95) return ['log 8', (a) => a.ok && a.cycles.length === 8]
  return ['switches', (a) => a.ok && a.switches.ram === 'internal']
}

let done = 0, slowest = 0, measuring = false
const goodWorker = async () => {
  while (done < TOTAL) {
    done++
    const [line, right] = goodCommand()
    const t = Date.now()
    try {
      const a = await net.command(line, 15000)
      if (!right(a)) fail(`"${line}" answered ${JSON.stringify(a).slice(0, 200)}`)
    } catch (error) {
      fail(`"${line}": ${error.message}`)
    }
    slowest = Math.max(slowest, Date.now() - t)
    if (measuring && done % 10000 === 0) console.log(`  ${done} commands`)
  }
}

// The misbehaving clients, one at a time, until the good ones are done.
const [host, port] = devNetAddress()
function devNetAddress() {
  const text = readFileSync(join(ports, 'net'), 'utf8').trim().split(':')
  return [text[0], Number(text[1])]
}
const bad = { kinds: {}, answered: 0 }
function misbehave(kind) {
  bad.kinds[kind] = (bad.kinds[kind] ?? 0) + 1
  return new Promise((resolveDone) => {
    const s = connect({ host, port })
    let got = ''
    const finish = () => { clearTimeout(timer); s.destroy(); resolveDone(got) }
    const timer = setTimeout(finish, 6000)
    s.on('data', (d) => { got += d.toString('latin1') })
    s.on('close', finish)
    s.on('error', () => {})
    s.on('connect', async () => {
      const post = (body) => `POST / HTTP/1.1\r\nContent-Length: ${body.length}\r\n\r\n${body}`
      switch (kind) {
        case 'half': s.write('POST / HTTP/1.1\r\nContent-Len'); break                      // then nothing: dropped
        case 'silent': break
        case 'close': s.write('POST / HTTP/1.1\r\nContent-Length: 4\r\n\r\nin'); await sleep(5); s.end(); break
        case 'reset': s.write('POST / HTTP/1.1\r\nContent-Length: 4\r\n\r\nin'); await sleep(5); s.resetAndDestroy(); break
        case 'resetBeforeAnswer': s.write(post('info')); s.resetAndDestroy(); break
        case 'random': {
          const bytes = Buffer.alloc(1 + random(6000))
          for (let i = 0; i < bytes.length; i++) bytes[i] = random(256)
          s.end(bytes)
          break
        }
        case 'headers': s.write(`POST / HTTP/1.1\r\n${'X-Pad: 0123456789\r\n'.repeat(400)}\r\n`); break
        case 'big': s.write(`POST / HTTP/1.1\r\nContent-Length: 50000\r\n\r\n${'x'.repeat(50000)}`); break
        case 'drip': {
          for (const ch of post('registers')) { s.write(ch); await sleep(3) }
          break
        }
      }
    })
  })
}
const kinds = ['half', 'silent', 'close', 'reset', 'resetBeforeAnswer', 'random', 'random', 'random', 'headers', 'big', 'drip', 'drip']
const badWorker = async () => {
  while (done < TOTAL) {
    // The kinds that hold the server for its whole timeout, a fifth as often.
    let kind = kinds[random(kinds.length)]
    if ((kind === 'half' || kind === 'silent') && random(5)) kind = 'random'
    const got = await misbehave(kind)
    if (kind === 'drip' && !/^HTTP\/1\.1 200 [^]*"registers"/.test(got)) fail(`a request a byte at a time: ${got.slice(0, 100)}`)
    if (['headers', 'big'].includes(kind) && got && !/^HTTP\/1\.1 4(13|31)/.test(got)) fail(`${kind}: ${got.slice(0, 100)}`)
    if (['half', 'silent'].includes(kind) && got) fail(`${kind} was answered: ${got.slice(0, 100)}`)
    if (got.startsWith('HTTP/1.1')) bad.answered++
    await sleep(20)
  }
}

// The agent port and BASIC, throughout; and the machine's clock.
const agent = DevAgent.open()
const ace = Ace.open()
let serialAnswers = 0, basicAnswers = 0, slowestAgent = 0, slowestBasic = 0
const clock = []
const sideWorker = async () => {
  while (done < TOTAL) {
    const t = Date.now()
    try {
      const a = await agent.command('registers', 5000)
      if (!a.ok) fail(`the agent port: ${JSON.stringify(a)}`)
      clock.push([t, a.registers.cycles])
      serialAnswers++
      slowestAgent = Math.max(slowestAgent, Date.now() - t)
      const tb = Date.now()
      const v = await ace.value(`${serialAnswers}*7`)
      slowestBasic = Math.max(slowestBasic, Date.now() - tb)
      if (String(v).trim() !== String(serialAnswers * 7)) fail(`BASIC said ${v} for ${serialAnswers}*7`)
      basicAnswers++
    } catch (error) {
      fail(`the serial ports: ${error.message}`)
    }
    await sleep(1000)
  }
}

// The page, open in browsers, reloaded now and then.
const tabs = []
let reloads = 0
const browserWorker = async () => {
  let next = 0
  while (done < TOTAL) {
    await sleep(30000 / Math.max(1, tabs.length))
    if (done >= TOTAL) break
    const tab = tabs[next++ % tabs.length]
    await tab.cdp('Page.reload').catch((e) => fail(`a reload: ${e.message}`))
    reloads++
  }
}

let startMemory, startDescriptors, startInfo
const started = Date.now()
try {
  await sleep(1500)   // BIOS 1.8 to its prompt
  await ace.hasMirror()   // asked once, slowly: not part of what is measured
  // A thousand commands first, so the memory measured is the working set.
  const warm = TOTAL
  done = Math.max(0, TOTAL - Math.min(1000, TOTAL))
  await Promise.all(Array.from({ length: WORKERS }, goodWorker))
  for (let i = 0; i < BROWSERS; i++) {
    const tab = await openChrome(join(work, `chrome-${i}`))
    await tab.cdp('Page.navigate', { url: `http://${host}:${port}/` })
    if (!(await tab.until(`document.getElementById('state').textContent === 'Running'`, 10000))) fail(`browser ${i} never showed the page`)
    tabs.push(tab)
  }
  done = 0
  measuring = true
  await sleep(1000)
  startMemory = memory()
  startDescriptors = descriptors()
  startInfo = (await net.command('info')).network
  console.log(`  start: ${startMemory} KB, ${startDescriptors} descriptors; ${warm} commands to go`)

  await Promise.all([...Array.from({ length: WORKERS }, goodWorker), badWorker(), sideWorker(), ...(tabs.length ? [browserWorker()] : [])])
  await sleep(1500)   // the last connections close

  const endMemory = memory(), endDescriptors = descriptors()
  const info = await net.command('info')
  const n = info.network
  const seconds = (Date.now() - started) / 1000
  const hz = clock.length > 1 ? (clock.at(-1)[1] - clock[0][1]) / ((clock.at(-1)[0] - clock[0][0]) / 1000) : 0
  console.log(`  ${TOTAL} commands in ${seconds.toFixed(0)} s; the slowest answer ${slowest} ms`)
  console.log(`  misbehaving clients: ${Object.entries(bad.kinds).map(([k, v]) => `${k} ${v}`).join(', ')}; ${bad.answered} answered`)
  console.log(`  the server: answered ${n.answered - startInfo.answered}, refused ${n.refused - startInfo.refused}, dropped ${n.dropped - startInfo.dropped}`)
  console.log(`  the agent port ${serialAnswers} times, the slowest ${slowestAgent} ms; BASIC ${basicAnswers} times, the slowest ${slowestBasic} ms; the clock ${(hz / 1e6).toFixed(3)} MHz`)
  console.log(`  end: ${endMemory} KB, ${endDescriptors} descriptors`)
  if (n.answered - startInfo.answered < TOTAL) fail(`the server answered fewer than ${TOTAL}`)
  if (endMemory > startMemory + 1024) fail(`devsim's memory grew from ${startMemory} KB to ${endMemory} KB`)
  if (endDescriptors !== startDescriptors) fail(`devsim's descriptors went from ${startDescriptors} to ${endDescriptors}`)
  if (slowestAgent > 500 || slowestBasic > 3000) fail('the serial ports were held up')
  if (hz < 0.95e6) fail(`the machine ran at ${hz} Hz`)
  if (!info.running) fail('the machine stopped')
  for (const [i, tab] of tabs.entries()) {
    const shown = await tab.until(`document.getElementById('state').textContent === 'Running' && document.getElementById('message').className === ''`, 5000)
    if (!shown) fail(`browser ${i} at the end: ${await tab.text('message').catch(() => '?')}`)
    if (tab.problems.length) fail(`browser ${i}: ${tab.problems.slice(0, 5).join('; ')}`)
    if (tab.statuses[0] !== 200 || tab.statuses.slice(1).some((s) => s !== 304)) fail(`browser ${i}'s loads: ${tab.statuses.join()}`)
  }
  if (tabs.length) {
    console.log(`  ${tabs.length} browsers open throughout: ${reloads} reloads, ${tabs.flatMap((t) => t.statuses).filter((s) => s === 304).length} of them answered 304`)
  }
} catch (error) {
  fail(error.message)
} finally {
  for (const tab of tabs) tab.close()
  agent.close()
  ace.close()
  devsim.kill('SIGINT')
  for (let i = 0; i < 40 && exited === null; i++) await sleep(50)
}
if (exited !== 0) fail(`devsim ended with ${exited}`)
console.log(`stability: ${TOTAL} commands, ${failures} failures`)
process.exit(failures ? 1 : 0)
