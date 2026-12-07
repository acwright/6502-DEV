; viamark: dev-via's pattern (write, read straight back with cpx) on five 65C22 registers; at the first read
; that comes back wrong, a write to $9FFF (the diagnostic build's marker) freezes the record of bus cycles.
; A marker at the end too, so a clean run freezes as well.
.setcpu "65C02"
.include "machine.inc"
VIA = $9400
MARKER = $9FFF
PASSES = 80

.macro check reg
  .local ok
  stx reg
  cpx reg
  beq ok
  stz MARKER
  inc misses
ok:
.endmacro

.segment "CODE"
  BasicStub
  sei
  stz misses
  stz done
  stz VIA + 11
  lda #PASSES
  sta pass
passLoop:
  ldx #0
valueLoop:
  check VIA + 2
  check VIA + 3
  check VIA + 6
  check VIA + 7
  check VIA + 10
  inx
  beq :+
  jmp valueLoop
: dec pass
  beq :+
  jmp passLoop
: stz VIA + 2
  stz VIA + 3
  stz MARKER
  lda #$A5
  sta done
  cli
  rts

.segment "RESULTS"
results:
misses: .byte 0
pass:   .byte 0
done:   .byte 0
