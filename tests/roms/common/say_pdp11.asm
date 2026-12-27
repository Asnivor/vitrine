; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Words and numbers for the PDP-11's processors. The machine's own `putc` draws or sends the character in r0, takes 10 as
; the end of a line and keeps r1 to r5. All of these keep r1 to r5 too.
;   jsr r5,say      with the words behind it, a nought and `align 2`
;   jsr pc,verdict  GOOD if r0 is nought, or else FAULT
;   jsr pc,hex      r0 as four digits; `hexb` as two
;   jsr pc,number   r0 as a decimal number
; None of it minds where it runs.

say:    movb (r5)+,r0
        beq .end
        jsr pc,putc
        br say
.end:   inc r5
        bic #1,r5
        rts r5

verdict:
        tst r0
        bne .bad
        jsr r5,say
        db "GOOD",0
        align 2
        rts pc
.bad:   jsr r5,say
        db "FAULT",0
        align 2
        rts pc

hex:    mov r0,-(sp)
        swab r0
        jsr pc,hexb
        mov (sp)+,r0
hexb:   mov r0,-(sp)
        asr r0
        asr r0
        asr r0
        asr r0
        jsr pc,digit
        mov (sp)+,r0
digit:  bic #$FFF0,r0
        add #'0',r0
        cmp r0,#'9'
        ble .send
        add #7,r0
.send:  jmp putc

number: mov r1,-(sp)
        mov r2,-(sp)
        mov r3,-(sp)
        mov r0,r1
        mov pc,r2               ; no address of its own, for a copy that runs elsewhere
        add #.tens-$,r2
        clr r3                  ; whether a digit has been written
.next:  clr r0
.take:  cmp r1,(r2)
        blo .taken
        sub (r2),r1
        inc r0
        br .take
.taken: bis r0,r3
        bne .write
        cmp (r2),#1
        bne .skip
.write: jsr pc,digit
.skip:  tst (r2)+
        tst (r2)
        bne .next
        mov (sp)+,r3
        mov (sp)+,r2
        mov (sp)+,r1
        rts pc
.tens:  dw 10000,1000,100,10,1,0
