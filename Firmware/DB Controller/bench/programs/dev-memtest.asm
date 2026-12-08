; The COB Memory Card's RAM, with the DEV's RAM switched to the bus (sitting 1,
; step 1.8): $2000-$7EFF written, then read back, in machine code. `load program`
; can't put it there (it writes the DEV's own RAM), so the sitting POKEs these
; bytes in through BASIC, at $1E00, below the range, and calls it with SYS 7680.
;
; Each byte gets its offset in the page plus the page, EORed with `mask`: so a
; page's pattern differs from every other page's, and an address line stuck or
; crossed leaves a page reading back another's. All of it is written before any
; is read. The sitting runs it with `mask` 0, then $FF, so every bit is tried
; both ways. Bytes that read back wrong add up in `errors` (16 bits, never
; cleared here: the sitting POKEs it 0 first). No zero page, so BASIC's is safe.
.setcpu "65C02"

FIRST = $20
LAST  = $7F                  ; the page after the last: $7F00 up is the BIOS's

.org $1E00
start:
  lda #FIRST
  sta wr + 2
wpage:
  ldx #0
wloop:
  txa
  clc
  adc wr + 2
  eor mask
wr:
  sta $2000, x
  inx
  bne wloop
  inc wr + 2
  lda wr + 2
  cmp #LAST
  bne wpage

  lda #FIRST
  sta rd + 2
rpage:
  ldx #0
rloop:
  txa
  clc
  adc rd + 2
  eor mask
rd:
  cmp $2000, x
  beq :+
  inc errors
  bne :+
  inc errors + 1
: inx
  bne rloop
  inc rd + 2
  lda rd + 2
  cmp #LAST
  bne rpage
  rts

mask:   .byte 0
errors: .word 0
