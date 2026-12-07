; viadiag: the 65C22's DDRB at $9402. Read errors alone, write errors alone, and which bits.
.setcpu "65C02"
.include "machine.inc"
VIA_DDRB = $9402

.macro inc16 addr
  .local skip
  inc addr
  bne skip
  inc addr+1
skip:
.endmacro

.segment "CODE"
  BasicStub
  sei
  ldx #(results_end - results - 1)
: stz results, x
  dex
  bpl :-

  lda #$A5                ; T1: written once, read 65,536 times
  sta VIA_DDRB
  sta want
  jsr readMany
  lda rdMiss
  sta rdMissA5
  lda rdMiss+1
  sta rdMissA5+1
  stz rdMiss
  stz rdMiss+1
  lda #$5A                ; T2: the same with $5A
  sta VIA_DDRB
  sta want
  jsr readMany

  lda #64                 ; T3: every value written, then read 8 times; 64 passes
  sta pass
t3pass:
  ldx #0
t3val:
  stx VIA_DDRB
  stx want
  ldy #8
  stz wrong
t3read:
  lda VIA_DDRB
  cmp want
  beq t3good
  inc wrong
  jsr logBad
  eor want
  ora wrBits
  sta wrBits
  cpy #8
  bne t3good
  inc16 wrFirst            ; the read straight after the write
t3good:
  dey
  bne t3read
  lda wrong
  beq t3next
  clc
  adc wrReads
  sta wrReads
  bcc :+
  inc wrReads+1
: lda wrong
  cmp #8
  bne t3next
  inc16 wrAll              ; all 8 wrong: the write went wrong
t3next:
  inx
  bne t3val
  dec pass
  bne t3pass

  stz VIA_DDRB
  lda #$A5
  sta done
  cli
  rts

readMany:                 ; VIA_DDRB 65,536 times against want
  ldy #0
  ldx #0
rmLoop:
  lda VIA_DDRB
  cmp want
  bne rmBad
rmNext:
  inx
  bne rmLoop
  iny
  bne rmLoop
  rts
rmBad:
  phx
  jsr logBad
  plx
  eor want
  ora rdBits
  sta rdBits
  inc16 rdMiss
  bra rmNext

logBad:                   ; the first 16 wrong values (A kept), with what was wanted
  phx
  ldx nlog
  cpx #16
  bcs :+
  sta logGot, x
  pha
  lda want
  sta logWant, x
  pla
  inc nlog
: plx
  rts

.segment "RESULTS"
results:
rdMissA5: .word 0
rdMiss:   .word 0         ; T2's ($5A)
rdBits:   .byte 0         ; bits wrong in T1 and T2
wrReads:  .word 0         ; T3: reads wrong
wrFirst:  .word 0         ; T3: the first read after a write wrong
wrAll:    .word 0         ; T3: all 8 wrong
wrBits:   .byte 0
nlog:     .byte 0
logGot:   .res 16
logWant:  .res 16
want:     .byte 0
wrong:    .byte 0
pass:     .byte 0
done:     .byte 0
results_end:
