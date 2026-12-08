; viacatch: dev-via's register loop, byte for byte (write, then cpx straight back), on the five 65C22 registers
; that read back what is written, for up to 255 passes. At the first read that comes back wrong it notes which
; register and value, reads the timer latch twice exactly 40 us apart (A14 high for 30 to 50 us between them, a gap
; neither dev-via's loop, under 15 us, nor BASIC's keyboard polls, milliseconds apart, makes), and stops touching
; the bus. The scope's pulse trigger fires on that gap and keeps the 11.5 ms before it, the failing read among them.
; (A read-modify-write as the marker didn't work: the DEV puts the idle between a read and the access after it.) `done` is $A5 with no miss. It first sits
; for about 8 s touching nothing on the bus, interrupts off, while the scope is armed: the BIOS polls the 65C22 for
; the keyboard while BASIC waits, and those gaps would fire the trigger.
.setcpu "65C02"
.include "machine.inc"
VIA    = $9400
PASSES = 255

.macro check reg, n
  .local ok
  stx reg
  cpx reg
  beq ok
  ldy #n
  jmp caught
ok:
.endmacro

.segment "CODE"
  BasicStub
  sei
  stz hit
  stz done
  lda #25                    ; about 8.2 s inside the DEV: 25 x 256 x 256 x 5 cycles (arming takes over 3 s)
  sta count
wait:
  ldx #0
waitX:
  ldy #0
waitY:
  dey
  bne waitY
  dex
  bne waitX
  dec count
  bne wait
  stz VIA + 11               ; ACR: timers one-shot, the shift register off (as dev-via)
  lda #PASSES
  sta pass
passLoop:
  ldx #0
valueLoop:
  check VIA + 2, 0           ; DDRB
  check VIA + 3, 1           ; DDRA
  check VIA + 6, 2           ; T1LL
  check VIA + 7, 3           ; T1LH
  check VIA + 10, 4          ; SR
  inx
  beq :+
  jmp valueLoop
: dec pass
  beq :+
  jmp passLoop
: stz VIA + 2
  stz VIA + 3
  lda #$A5
  sta done
  cli
  rts
caught:
  sty reg                    ; inside the DEV: nothing more on the bus
  stx value
  lda pass
  sta atPass
  lda #$A5
  sta hit
  lda VIA + 6                ; the marker: a read, 40 cycles inside the DEV, a read
  ldx #7
: dex
  bne :-
  nop
  nop
  lda VIA + 6
: bra :-

.segment "RESULTS"
results:
reg:    .byte 0
value:  .byte 0
atPass: .byte 0
pass:   .byte 0
hit:    .byte 0
done:   .byte 0
count:  .byte 0
