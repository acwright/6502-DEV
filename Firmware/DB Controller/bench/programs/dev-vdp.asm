; The video card at IO 8 (sitting 1): its 16 KB of VRAM written with a pattern
; and read back with the display blanked, then 120 frames counted from the
; status register's frame flag, which the sitting times by the machine's
; cycles. Results in `results`; `done` is $A5 at the end. The sitting resets
; the machine afterwards, which puts the BIOS's screen back.
.setcpu "65C02"
.include "machine.inc"

FRAMES = 120

.segment "CODE"
  BasicStub
  sei
  ldx #(results_end - results - 1)
: stz results, x
  dex
  bpl :-
  lda #$80                   ; R1: 16 KB, display blanked, no interrupt
  ldx #1
  SetRegA

  stz VC_REG                 ; write from $0000
  lda #$40
  sta VC_REG
  stz lo
  stz hi
writeLoop:
  lda lo
  eor hi
  sta VC_DATA
  inc lo
  bne writeLoop
  inc hi
  lda hi
  cmp #$40
  bne writeLoop

  stz VC_REG                 ; read from $0000
  stz VC_REG
  stz lo
  stz hi
readLoop:
  lda lo
  eor hi
  cmp VC_DATA
  beq :+
  inc misses
  bne :+
  inc misses + 1
: inc lo
  bne readLoop
  inc hi
  lda hi
  cmp #$40
  bne readLoop

  lda #$A5
  sta started                ; the sitting notes the cycles from here
  lda VC_STATUS              ; clears a frame flag left over
frameLoop:
  lda VC_STATUS
  bpl frameLoop
  inc frames
  lda frames
  cmp #FRAMES
  bne frameLoop

  lda #$A5
  sta done
  cli
  rts

.segment "RESULTS"
results:
misses:  .word 0             ; VRAM bytes that read back wrong
frames:  .byte 0
lo:      .byte 0
hi:      .byte 0
started: .byte 0
done:    .byte 0
results_end:
