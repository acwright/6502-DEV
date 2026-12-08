// Sitting 3's carts: (upload,) load a cart from the SD card, reset into it, then two 5-second windows of the
// board's own counts while it runs: the CPU's share, cycles, bus accesses, moved and late.
//   node cart.mjs NAME [FILE] [--stopped]   FILE: a .crt to send to /Carts/NAME first
const { DevAgent } = await import('/Users/acwright/Developer/Kicad/6502-DEV/Tools/bench/lib/dev.mjs')
const { readFileSync } = await import('node:fs')
const [name, file] = process.argv.slice(2).filter((x) => !x.startsWith('--'))
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const a = DevAgent.open()
if (file) {
  // --stopped: the machine stopped while the file goes (an upload while a cart ran broke twice, 2026-12-08)
  if (process.argv.includes('--stopped')) await a.must('stop')
  await a.upload(readFileSync(file), `/Carts/${name}`)
  console.log(`sent ${file} to /Carts/${name}${process.argv.includes('--stopped') ? ', the machine stopped' : ''}`)
}
const loaded = await a.must(`load cart ${name}`)
await a.must('reset')
if (!(await a.must('info')).running) await a.must('run')
await sleep(4000)
console.log(`loaded: ${loaded.cart}`)
for (let w = 1; w <= 2; w++) {
  const p = (await a.must('counts')).counts
  await sleep(5000)
  const q = (await a.must('counts phase')).counts
  const d = (k) => q[k] - p[k]
  const share = d('busyClocks') / ((d('millis') * q.cpuHz) / 1000)
  console.log(`window ${w}: ${d('millis')} ms, ${d('cycles').toLocaleString()} cycles (${(d('cycles') / d('millis') * 1000 / q.frequency * 100).toFixed(2)}% of ${q.frequency} Hz), ${d('externals').toLocaleString()} on the bus, ${d('moves')} moved, ${d('lateIdles')} late idles, ${d('lateLatches')} late latches, CPU ${(share * 100).toFixed(1)}%, PHI2 ${q.phi2Phase}`)
}
console.log(`now: ${(await a.must('info')).cart}`)
a.close()
process.exit(0)
