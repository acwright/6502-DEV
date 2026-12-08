// infocheck.mjs: the agent's info (psram, psramPads, version) and the menu's Info screen PSRAM line.
const { DevAgent, DevPort, devPorts } = await import('/Users/acwright/Developer/Kicad/6502-DEV/Tools/bench/lib/dev.mjs')
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
let ports = null
for (let i = 0; i < 60 && !ports; i++) { ports = devPorts(); if (!ports) await sleep(1000) }
await sleep(3000)
let info = null
for (let i = 0; i < 20 && !info; i++) { try { const a = DevAgent.open(); info = await a.must('info', 8000); a.close() } catch { await sleep(1500) } }
console.log('agent info:', JSON.stringify({ version: info.version, psram: info.psram, psramPads: info.psramPads, rom: info.rom, running: info.running }))
const menu = new DevPort(devPorts().menu)
menu.drain(); menu.write('F')
const from = Date.now()
while (Date.now() - from < 8000) {
  const l = await menu.line(8000)
  if (/^PSRAM:/.test(l)) { console.log('menu Info:', l.trim()); break }
}
menu.close()
