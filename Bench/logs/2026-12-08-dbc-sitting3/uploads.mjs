// Long uploads, N times: BankedDemo-512K (524,288 bytes) to the SD card over the agent port, each a pass or the
// offset it failed at. node uploads.mjs N LABEL
const { DevAgent } = await import('/Users/acwright/Developer/Kicad/6502-DEV/Tools/bench/lib/dev.mjs')
const { readFileSync } = await import('node:fs')
const [n = '4', label = ''] = process.argv.slice(2)
const data = readFileSync('/Users/acwright/Developer/Assembly/6502-ASM/BankedDemo/BankedDemo-512K.crt')
const a = DevAgent.open()
let passed = 0
for (let i = 1; i <= Number(n); i++) {
  let last = 0
  const t = Date.now()
  try {
    await a.upload(data, '/Carts/BankedDemo-512K.crt', (k) => { last = k })
    passed++
    console.log(`${label} ${i}: whole, ${data.length} bytes in ${((Date.now() - t) / 1000).toFixed(1)} s`)
  } catch (e) {
    console.log(`${label} ${i}: failed after ${last} bytes: ${e.message}`)
  }
}
console.log(`${label}: ${passed} of ${n} whole`)
a.close()
process.exit(0)
