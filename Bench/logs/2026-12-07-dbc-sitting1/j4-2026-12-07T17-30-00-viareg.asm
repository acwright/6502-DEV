; viareg: dev-via's pattern (write, read straight back), counted per register, with the bits that went wrong.
.setcpu "65C02"
.include "machine.inc"
VIA = $9400
PASSES = 80

.macro inc16 addr
  .local skip
  inc addr
  bne skip
  inc addr+1
skip:
.endmacro

.macro check reg, n
  .local ok
  stx reg
  lda reg              ; straight back, as cpx abs: the read 4 cycles after the write
  sta first
  stx written
  cmp written
  beq ok
  lda reg              ; read again: is the register wrong, or was the read?
  ldy #n
  jsr bad
ok:
.endmacro

.segment "CODE"
  BasicStub
  sei
  ldx #(results_end - results - 1)
: stz results, x
  dex
  bpl :-
  stz VIA + 11           ; ACR: timers one-shot, the shift register off
  lda #PASSES
  sta pass
passLoop:
  ldx #0
valueLoop:
  check VIA + 2, 0       ; DDRB
  check VIA + 3, 1       ; DDRA
  check VIA + 6, 2       ; T1LL
  check VIA + 7, 3       ; T1LH
  check VIA + 10, 4      ; SR
  inx
  beq :+
  jmp valueLoop
: dec pass
  beq :+
  jmp passLoop
:
  stz VIA + 2
  stz VIA + 3
  lda #$A5
  sta done
  cli
  rts

bad:                     ; A: the register read again; X: written; Y: which register
  sta again
  stx written
  tya
  asl
  tay
  lda count, y           ; count[n]++
  clc
  adc #1
  sta count, y
  bcc :+
  lda count + 1, y
  adc #0
  sta count + 1, y
: tya
  lsr
  tay
  lda again
  cmp written
  bne :+
  inc16 readOnly         ; the second read was right: the first read went wrong
  bra :++
: eor written            ; the register itself wrong: those bits
  ora bits, y
  sta bits, y
: ldx nlog
  cpx #12
  bcs :+
  tya
  sta logReg, x
  lda written
  sta logWant, x
  lda again
  sta logGot, x
  lda first
  sta logFirst, x
  inc nlog
: ldx written
  rts

.segment "RESULTS"
results:
count:    .res 10        ; misses per register
bits:     .res 5         ; bits wrong, when the register was wrong
readOnly: .word 0        ; misses where a second read was right
nlog:     .byte 0
logReg:   .res 12
logWant:  .res 12
logGot:   .res 12
logFirst: .res 12
first:    .byte 0
again:    .byte 0
written:  .byte 0
pass:     .byte 0
done:     .byte 0
results_end:
