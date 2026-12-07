; ramcard.s: every byte of both RAM Card windows' 256 banks, 512 KB, written
; and read back. Prints RAMCARD OK, or RAMCARD BAD and returns (SYS 2048).
;
; A window is 1 KB at $8000 (IO 1) or $8400 (IO 2). A write to its last byte
; sets the bank, and stores the byte there too, so the last byte of each bank
; must read back as its own number. Every other byte gets
;   offset + 3 * page + bank + ($55 for IO 2)
; so a bank that aliases another, or a window that aliases the other window,
; reads back wrong.
        .setcpu "65C02"

PrintStr = $A090

ptr     = $F0           ; 2: the window page being worked on
bank    = $F2
card    = $F3           ; 0 for IO 1, 1 for IO 2
k       = $F4           ; the value at offset 0 of this page
page    = $F5           ; 0-3

        .segment "CODE"
        ldx #5                  ; BASIC owns this zero page: keep it
@save:  lda ptr,x
        sta saved,x
        dex
        bpl @save

        stz errors
        stz errors+1
        lda #0
        jsr pass                ; write
        lda #1
        jsr pass                ; check

        ldx #5
@restore:
        lda saved,x
        sta ptr,x
        dex
        bpl @restore

        lda errors
        ora errors+1
        bne @bad
        lda #<good
        ldy #>good
        jmp PrintStr
@bad:   lda #<bad
        ldy #>bad
        jmp PrintStr

; One pass over both windows' banks: A = 0 writes, 1 checks.
pass:   sta checking
        stz card
@card:  stz bank
@bank:  jsr select
        stz page
@page:  jsr pagebase
        ldy #0
        lda checking
        bne @check
@write: tya                     ; ~21 cycles a byte
        clc
        adc k
        sta (ptr),y
        iny
        cpy last
        bne @write
        bra @paged
@check: tya
        clc
        adc k
        cmp (ptr),y
        beq @same
        jsr miss
@same:  iny
        cpy last
        bne @check
@paged: inc page
        lda page
        cmp #4
        bne @page

        lda checking            ; the bank register's byte holds the bank
        beq @nextbank
        ldy #$FF
        lda (ptr),y             ; ptr is still on page 3
        cmp bank
        beq @nextbank
        jsr miss
@nextbank:
        inc bank
        bne @bank
        inc card
        lda card
        cmp #2
        bne @card
        rts

; The bank register: the window's last byte gets the bank number.
select: lda card
        asl
        asl
        clc
        adc #$83                ; $83FF or $87FF
        sta ptr+1
        lda #$FF
        sta ptr
        lda bank
        ldy #0
        sta (ptr),y
        stz ptr
        rts

; ptr to this page of the window, and k for it.
pagebase:
        lda card
        asl
        asl
        clc
        adc #$80
        adc page
        sta ptr+1
        lda page                ; k = 3 * page + bank + ($55 for IO 2)
        asl
        clc
        adc page
        clc
        adc bank
        ldx card
        beq @one
        clc
        adc #$55
@one:   sta k
        lda page                ; the last page stops short of the bank register
        cmp #3
        bne @whole
        lda #$FF
        bra @last
@whole: lda #0
@last:  sta last
        rts

miss:   inc errors
        bne @done
        inc errors+1
@done:  rts

checking: .byte 0
last:   .byte 0
errors: .word 0
saved:  .res 6
good:   .byte "RAMCARD OK", 13, 10, 0
bad:    .byte "RAMCARD BAD", 13, 10, 0
