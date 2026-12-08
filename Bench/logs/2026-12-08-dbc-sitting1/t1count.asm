; t1count: does a bus access make the 65C22's timer count an extra PHI2 period? Timer 1 is started from $FFFF
; (the T1CH write), then a stretch of about 100 cycles, then T1CL is read; then a write to $9FFF, the bus-log
; build's marker, so the record holds the T1CH write and the read and the true periods between them. Built twice:
; BUSY=0, the stretch all inside the DEV (the bus idle); BUSY=1, the same length with 20 writes to $9C00 (IO 8,
; nothing fitted there) among it. `count` is $FF less T1CL: the periods the 65C22 counted.
.setcpu "65C02"
.include "machine.inc"
VIA = $9400

.segment "CODE"
  BasicStub
  sei
  stz VIA + 11               ; ACR: timers one-shot
  lda #$FF
  sta VIA + 6                ; T1LL
  sta VIA + 5                ; T1CH: T1 from $FFFF
.if BUSY
  .repeat 20
  stz $9C00                  ; 4 cycles, one an external write
  .endrepeat
.else
  .repeat 20
  stz scratch                ; 4 cycles, all inside the DEV
  .endrepeat
.endif
  lda VIA + 4                ; T1CL
  sta t1
  stz $9FFF                  ; the marker: the record stops here
  lda #$FF
  sec
  sbc t1
  sta count
  lda #$A5
  sta done
  cli
  rts

.segment "RESULTS"
results:
t1:      .byte 0
count:   .byte 0
scratch: .byte 0
done:    .byte 0
