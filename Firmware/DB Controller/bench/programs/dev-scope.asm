; The scope's pattern (sitting 1, steps 1.3 and 1.4): the same external cycles
; over and over, for ever, with interrupts off; the sitting resets the machine
; to end it. Two writes, then nine reads, a pass:
;
;   write $55 to the 65C22's timer 1 latch, $AA to its shift register   (IO 6)
;   read the latch ($55, D0 1), the shift register ($AA, D0 0)
;   read the video card's VRAM data (IO 8), over a bus left at D0 0
;   read the latch (D0 1), then the sound chip's OSC3 (IO 7) over D0 1
;   read the shift register (D0 0), then OSC3 over D0 0
;   read the latch (D0 1), then VRAM data over D0 1
;
; Between two accesses only internal cycles run (the program and its stack are
; inside the DEV), which leave the bus idle at $FFFF; on the board's first
; capture (2026-12-08) D0 held the last byte driven through them. Each card is
; read once over a held 0 and once over a held 1: a card that drives D0 shows
; an edge one way or the other, and one that doesn't reads back what was held.
; The 65C22's reads give D0 edges both ways, to time. On the scope A14 is low
; only for these eleven accesses, and ACR's write before the first pass; a pass
; starts at the two writes. The latch and the shift register (ACR 0: its mode
; off, as dev-via sets it) read back what is written and touch no port pin. The
; GPIO Card's stand-in must be off (switch gpio bus), or IO 6 stays inside the
; DEV.
.setcpu "65C02"
.include "machine.inc"

VIA_T1LL = $9406
VIA_SR   = $940A
VIA_ACR  = $940B
SID_OSC3 = $981B

.segment "CODE"
  BasicStub
  sei
  stz VIA_ACR                ; the shift register off, so it reads back what is written
loop:
  lda #$55
  sta VIA_T1LL
  lda #$AA
  sta VIA_SR
  lda VIA_T1LL               ; D0 up
  lda VIA_SR                 ; D0 down
  lda VC_DATA                ; over 0
  lda VIA_T1LL               ; D0 up
  lda SID_OSC3               ; over 1
  lda VIA_SR                 ; D0 down
  lda SID_OSC3               ; over 0
  lda VIA_T1LL               ; D0 up
  lda VC_DATA                ; over 1
  bra loop

.segment "RESULTS"
results:
done: .byte 0
