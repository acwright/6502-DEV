; timerpair: dev-via's timer check alone (T1 started from $FFFF, T1CL read twice, the second 8 cycles after the
; first), eight times, then a write to $9FFF, the bus-log build's marker, so the record of external cycles stops
; just after the last pair. With IO 6 on the bus. `first`, `second` and `diff` are the last pair's.
.setcpu "65C02"
.include "machine.inc"
VIA = $9400

.segment "CODE"
  BasicStub
  sei
  stz VIA + 11               ; ACR: timers one-shot, the shift register off (as dev-via)
  ldy #8
loop:
  lda #$FF
  sta VIA + 6                ; T1LL
  sta VIA + 5                ; T1CH: T1 from $FFFF
  lda VIA + 4                ; T1CL, the first read...
  sta first                  ; (STA abs: 4 cycles)
  lda VIA + 4                ; ...and the second, 8 cycles later
  sta second
  dey
  bne loop
  stz $9FFF                  ; the marker: the record stops here
  lda first
  sec
  sbc second
  sta diff
  lda #$A5
  sta done
  cli
  rts

.segment "RESULTS"
results:
first:  .byte 0
second: .byte 0
diff:   .byte 0
done:   .byte 0
