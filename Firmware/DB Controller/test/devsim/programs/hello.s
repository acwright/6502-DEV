; hello.s: prints a line through the Kernal and returns to BASIC (SYS 2048).
        .setcpu "65C02"

PrintStr = $A090                ; A = low, Y = high: a NUL-terminated string

        .segment "CODE"
        lda #<message
        ldy #>message
        jmp PrintStr

message:
        .byte "PROGRAM RAN", 13, 10, 0
