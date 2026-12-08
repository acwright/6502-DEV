// network off then on, right after traffic: how long until the board answers again.
const { DevAgent, DevNet } = await import('/Users/acwright/Developer/Kicad/6502-DEV/Tools/bench/lib/dev.mjs')
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const a = DevAgent.open()
const ip = (await a.must('network')).network.address
const n = DevNet.open(ip)
for (const round of [1, 2, 3]) {
  for (let i = 0; i < 200; i++) await n.must('registers')
  await a.must('network off')
  while ((await a.must('network')).network.listening) await sleep(100)
  const t = Date.now()
  await a.must('network on')
  let ok = false
  while (!ok && Date.now() - t < 180000) {
    ok = await n.command('info', 2000).then((x) => x.ok, () => false)
    if (!ok) await sleep(250)
  }
  console.log(`round ${round}: ${ok ? `answering ${((Date.now() - t) / 1000).toFixed(1)} s after network on` : 'never answered in 180 s'}`)
}
a.close()
process.exit(0)
