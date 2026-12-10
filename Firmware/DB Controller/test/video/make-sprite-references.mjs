// Draws the random sprite scenes of sprites.cpp with AC6502-EMULATOR's TMS9918A
// model and writes what it drew to sprite-references.h: one CRC-32 of the
// frame's palette indices and the sprite status for each scene.
//
// The emulator's goldens have no sprite on screen, so this is how devsim's
// TMS9918A is held to the emulator's sprites. It needs AC6502-EMULATOR beside
// this repository (or EMULATOR=path) with its node_modules:
//
//   node make-sprite-references.mjs
//
// Run it only when the scenes change, and commit what it writes with them.
import { execFileSync } from 'node:child_process'
import { mkdtempSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, dirname } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const emulator = process.env.EMULATOR ?? join(here, '../../../../../../NodeJS/AC6502-EMULATOR')
const out = mkdtempSync(join(tmpdir(), 'tms-'))
const bundle = join(out, 'tms.mjs')
execFileSync(join(emulator, 'node_modules/.bin/esbuild'),
  [join(emulator, 'src/core/IO/TMS9918A.ts'), '--bundle', '--format=esm', '--platform=node', `--outfile=${bundle}`])
const { TMS9918A } = await import(bundle)

const SCENES = 40

// xorshift32, the same in sprites.cpp
function rng(seed) {
  let s = seed >>> 0
  return () => { s ^= s << 13; s >>>= 0; s ^= s >>> 17; s ^= s << 5; s >>>= 0; return s }
}

// The scene for a seed: the same steps, in the same order, as sprites.cpp.
function scene(seed) {
  const next = rng(seed)
  const vram = new Uint8Array(16384)
  for (let i = 0; i < 16384; i++) vram[i] = next() & 0xFF
  const modeKind = next() % 3                   // 0 Graphics I, 1 Graphics II, 2 multicolor
  const regs = new Uint8Array(8)
  regs[0] = modeKind === 1 ? 0x02 : 0x00
  regs[1] = 0x40 | (modeKind === 2 ? 0x08 : 0) | (next() & 0x03)  // display on, sprite size and magnification
  for (let r = 2; r < 8; r++) regs[r] = next() & 0xFF
  // A sprite table worth drawing: Y on screen or wrapping above it, some sprites
  // on the same lines, and the terminator somewhere or nowhere.
  const sat = (regs[5] & 0x7F) << 7
  const end = next() % 40                       // 32 or more: no terminator
  for (let i = 0; i < 32; i++) {
    const a = (sat + i * 4) & 0x3FFF
    const kind = next() % 8
    let y = kind === 0 ? 0xE1 + (next() % 31) : (kind < 4 ? 40 + (next() % 8) : next() % 192)
    if (y === 0xD0) y = 0xD1
    vram[a] = i === end ? 0xD0 : y
    vram[(a + 1) & 0x3FFF] = next() & 0xFF
    vram[(a + 2) & 0x3FFF] = next() & 0xFF
    vram[(a + 3) & 0x3FFF] = next() & 0x8F
  }
  return { vram, regs }
}

function crc32(bytes) {
  let crc = 0xFFFFFFFF
  for (const b of bytes) {
    crc ^= b
    for (let k = 0; k < 8; k++) crc = (crc >>> 1) ^ (0xEDB88320 & -(crc & 1))
  }
  return (~crc) >>> 0
}

const lines = []
for (let seed = 1; seed <= SCENES; seed++) {
  const { vram, regs } = scene(seed * 2654435761 >>> 0)
  const card = new TMS9918A()
  card.reset(true)
  for (let i = 0; i < 16384; i++) card.setVramByte(i, vram[i])
  for (let r = 0; r < 8; r++) card.setRegister(r, regs[r])
  // One whole frame from scanline 0, as renderFrame() draws it: 262 lines of
  // 1e6 / 60 / 262 cycles is 16,666.7, so the 16,667th cycle ends it, and the
  // next frame's first line would come at the 16,730th.
  for (let i = 0; i < 16667; i++) card.tick(1_000_000)
  const frame = card.frameIndices()
  lines.push(`  { 0x${(seed * 2654435761 >>> 0).toString(16).padStart(8, '0')}u, 0x${crc32(frame).toString(16).padStart(8, '0')}u, 0x${(card.getStatus() & 0x7F).toString(16).padStart(2, '0')} },`)
}

writeFileSync(join(here, 'sprite-references.h'),
`// Written by make-sprite-references.mjs from AC6502-EMULATOR's TMS9918A.ts. Don't edit.
// { seed, CRC-32 of the frame's palette indices, sprite status (bits 6-0) }
struct SpriteReference { uint32_t seed; uint32_t crc; uint8_t status; };
static const SpriteReference SPRITE_REFERENCES[] = {
${lines.join('\n')}
};
`)
console.log(`${SCENES} scenes written to sprite-references.h`)
