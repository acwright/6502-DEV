// Sitting 3's one power-off, three checks: `before` saves a BASIC file to the Storage Card, switches the RAM Card's
// stand-in to the bus and notes the clock; `after` (once the power has been off and back) reads the clock against the
// Mac's, the switch, and loads and runs the file; then puts the switch back.
//   node power.mjs before|after
const { DevAgent, devPorts } = await import('/Users/acwright/Developer/Kicad/6502-DEV/Tools/bench/lib/dev.mjs')
const { Ace } = await import('/Users/acwright/Developer/Kicad/6502-DEV/Tools/bench/lib/ace.mjs')
const { readFileSync, writeFileSync } = await import('node:fs')
const { join, dirname } = await import('node:path')
const { fileURLToPath } = await import('node:url')
const state = join(dirname(fileURLToPath(import.meta.url)), 'power-state.json')
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const which = process.argv[2]
const a = DevAgent.open()
const ace = Ace.open(devPorts().console)
async function basic(line, until, ms = 15000) {
  ace.drain()
  await ace.type(line + '\r')
  if (until) await ace.waitFor(until, ms)
  await sleep(200)
  return ace.rx.toString('latin1').replace(/\r/g, '')
}
if (which === 'before') {
  await a.command('unload')                  // none left, on a second try
  await a.must('reset')
  await sleep(6000)
  await basic('')                            // a bare Return first: BASIC still starting lost "PO" of a POKE once
  await sleep(500)
  await basic('POKE 774,2')                  // the mirror's own OK goes only to the screen
  await sleep(500)
  await basic('NEW', 'OK')
  await basic('10 PRINT "KEPT ACROSS";" A POWER-OFF"')
  const saved = await basic('SAVE "DEVTEST"', 'OK', 30000)
  await a.must('switch ramcard bus')
  const t = (await a.must('info')).time
  writeFileSync(state, JSON.stringify({ boardTime: t, macTime: Date.now() / 1000 }))
  console.log(`saved: ${saved.trim().split('\n').pop()}; ramcard: ${(await a.must('switches')).switches.ramcard}; the clock ${new Date(t * 1000).toISOString()}`)
} else {
  const s = JSON.parse(readFileSync(state, 'utf8'))
  const i = await a.must('info')
  const boardMoved = i.time - s.boardTime, macMoved = Date.now() / 1000 - s.macTime
  console.log(`the clock moved ${boardMoved} s while the Mac's moved ${macMoved.toFixed(0)} s: ${(boardMoved - macMoved).toFixed(1)} s off`)
  const sw = (await a.must('switches')).switches.ramcard
  console.log(`ramcard after the power-off: ${sw} (${sw === 'bus' ? 'kept' : 'LOST'})`)
  await a.must('switch ramcard internal')
  await a.must('reset')
  await sleep(6000)
  await basic('')
  await sleep(500)
  await basic('POKE 774,2')
  await sleep(500)
  await basic('LOAD "DEVTEST"', 'OK', 30000)
  const ran = await basic('RUN', 'OK', 10000).catch((e) => `nothing: ${e.message}`)
  console.log(`LOAD and RUN: ${/KEPT ACROSS A POWER-OFF/.test(ran) ? 'KEPT ACROSS A POWER-OFF, as saved' : ran.trim()}`)
  console.log(`ramcard put back: ${(await a.must('switches')).switches.ramcard}`)
}
ace.close()
a.close()
process.exit(0)
