; viamove: bench/programs/dev-via.asm as it stands, byte for byte but one write: at each timer pair not counted 8,
; a write to $9FFF (IO 8, nothing in it), which stops the guarded move-log build's record of moved cycles at the
; first such pair (devboard_guard_moves, 2026-12-08). Everything else is dev-via's.
; The GPIO Card's 65C22 at IO 6, on the bus (sitting 1): every register that
; reads back what is written, with every value, PASSES times (over 100,000
; writes each), then timer 1 read twice, 8 cycles apart, 256 times. The
; results are in `results` (the .lbl file names it); `done` is $A5 at the end.
; Interrupts are off throughout, and the ports are left as inputs.
.setcpu "65C02"
.include "machine.inc"

VIA       = $9400
VIA_DDRB  = VIA + 2
VIA_DDRA  = VIA + 3
VIA_T1CL  = VIA + 4
VIA_T1CH  = VIA + 5
VIA_T1LL  = VIA + 6
VIA_T1LH  = VIA + 7
VIA_SR    = VIA + 10
VIA_ACR   = VIA + 11
VIA_IFR   = VIA + 13
PASSES    = 80               ; x 256 values = 20,480 a pass... x 5 registers = 102,400 writes
EXPECT    = 8                ; STA abs, then LDA abs: 8 cycles between the two reads

.segment "CODE"
  BasicStub
  sei
  ldx #(results_end - results - 1)
: stz results, x
  dex
  bpl :-
  stz VIA_ACR                ; timers one-shot, the shift register off
  lda #PASSES
  sta pass

passLoop:
  ldx #0
valueLoop:
  stx VIA_DDRB
  cpx VIA_DDRB
  beq :+
  jsr miss
: stx VIA_DDRA
  cpx VIA_DDRA
  beq :+
  jsr miss
: stx VIA_T1LL
  cpx VIA_T1LL
  beq :+
  jsr miss
: stx VIA_T1LH
  cpx VIA_T1LH
  beq :+
  jsr miss
: stx VIA_SR
  cpx VIA_SR
  beq :+
  jsr miss
: inx
  bne valueLoop
  inc passes
  bne :+
  inc passes + 1
: dec pass
  bne passLoop
  stz VIA_DDRA               ; the ports as the GPIO Card expects them: inputs
  stz VIA_DDRB

  ldy #0                     ; 256 timer trials
timerLoop:
  lda #$FF
  sta VIA_T1LL
  sta VIA_T1CH               ; T1 from $FFFF
  lda VIA_T1CL               ; the first read...
  sta first                  ; (STA abs: 4 cycles)
  lda VIA_T1CL               ; ...and the second, 8 cycles later
  sta second
  lda first
  sec
  sbc second
  sta lastDiff
  cmp #EXPECT
  beq :++
  stz $9FFF                  ; viamove: the move record stops here, just after the pair not counted 8
  ldx offCount               ; the first 8 counts that weren't EXPECT, kept in offs
  cpx #8
  bcs :+
  sta offs, x
  inc offCount
: inc timingMisses
  bne :+
  inc timingMisses + 1
: dey
  bne timerLoop
  lda #16                    ; then T1 from 16, left to run out:
  sta VIA_T1LL
  stz VIA_T1CH
  ldx #10
: dex                        ; 50 cycles
  bne :-
  lda VIA_IFR                ; its flag, bit 6
  sta ifr

  lda #$A5
  sta done
  cli
  rts

miss:
  inc misses
  bne :+
  inc misses + 1
: rts

.segment "RESULTS"
results:
misses:       .word 0        ; registers that read back wrong
passes:       .word 0        ; passes made
timingMisses: .word 0        ; timer pairs not EXPECT apart
offCount:     .byte 0        ; ...and the first 8 of their counts, in offs
offs:         .res 8
lastDiff:     .byte 0
ifr:          .byte 0
pass:         .byte 0
first:        .byte 0
second:       .byte 0
done:         .byte 0
results_end:
