// Sitting 3's joystick check: a BASIC loop typed on the console that prints JOY(1) when it changes; then listens.
const { devPorts } = await import('/Users/acwright/Developer/Kicad/6502-DEV/Tools/bench/lib/dev.mjs')
const { Ace } = await import('/Users/acwright/Developer/Kicad/6502-DEV/Tools/bench/lib/ace.mjs')
const seconds = Number(process.argv[2] ?? '300')
const ace = Ace.open(devPorts().console)
for (const line of ['POKE 774,2', 'NEW', '10 J=JOY(1):IF J<>K THEN PRINT J:K=J', '20 GOTO 10', 'K=-1:RUN']) { await ace.type(line + '\r'); await new Promise((r) => setTimeout(r, 300)) }
ace.drain()
const until = Date.now() + seconds * 1000
let shown = 0
while (Date.now() < until) {
  await new Promise((r) => setTimeout(r, 500))
  const text = ace.rx.toString('latin1')
  if (text.length > shown) { process.stdout.write(text.slice(shown).replace(/\r/g, '')); shown = text.length }
}
ace.close()
process.exit(0)
