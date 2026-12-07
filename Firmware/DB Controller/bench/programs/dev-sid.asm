; The sound card at IO 7 (sitting 1): voice 3's oscillator run as noise and
; read back 256 times through OSC3 (the changes counted), then a scale on voice
; 1 to listen to: C to C, a quarter second a note. Results in `results`;
; `done` is $A5 at the end.
.setcpu "65C02"
.include "machine.inc"

SID       = $9800
V1_FREQ   = SID + 0
V1_CTRL   = SID + 4
V1_AD     = SID + 5
V1_SR     = SID + 6
V3_FREQ   = SID + 14
V3_CTRL   = SID + 18
VOLUME    = SID + 24
OSC3      = SID + 27

.segment "CODE"
  BasicStub
  sei
  ldx #(results_end - results - 1)
: stz results, x
  dex
  bpl :-

  lda #$FF
  sta V3_FREQ
  sta V3_FREQ + 1
  lda #$80                   ; noise, gate off: OSC3 runs anyway
  sta V3_CTRL
  lda OSC3
  sta last
  ldy #0
oscLoop:
  nop
  nop
  lda OSC3
  cmp last
  beq :+
  sta last
  inc changes
  bne :+
  inc changes + 1
: dey
  bne oscLoop
  stz V3_CTRL

  lda #$0F
  sta VOLUME
  lda #$09                   ; attack 0, decay 9
  sta V1_AD
  lda #$F0                   ; sustain 15, release 0
  sta V1_SR
  ldx #0
noteLoop:
  lda notes, x
  sta V1_FREQ
  lda notes + 1, x
  sta V1_FREQ + 1
  lda #$11                   ; triangle, gate on
  sta V1_CTRL
  jsr quarter
  lda #$10                   ; gate off
  sta V1_CTRL
  inx
  inx
  cpx #(notesEnd - notes)
  bne noteLoop
  stz VOLUME

  lda #$A5
  sta done
  cli
  rts

; About a quarter of a second at 1 MHz: 49 x 256 x 20 cycles.
quarter:
  phx
  lda #49
  sta count
@outer:
  ldy #0
@inner:
  nop
  nop
  nop
  nop
  nop
  nop
  nop
  dey
  bne @inner
  dec count
  bne @outer
  plx
  rts

; C4 to C5 for a 1 MHz SID clock: f * 16777216 / 1000000.
notes:
  .word 4389, 4927, 5530, 5859, 6577, 7382, 8286, 8779
notesEnd:

.segment "RESULTS"
results:
changes: .word 0             ; times OSC3 had moved since the last read
last:    .byte 0
count:   .byte 0
done:    .byte 0
results_end:
