; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own program for the KSM, the 8080 card that is the DVK-3's terminal. It tests its 256 bytes and the picture's 16K,
; says so in the status line, and then puts what the computer sends on the screen and sends it the keyboard's codes, both
; by the 8259's interrupts. It knows the characters 10 (a new line), 12 (the top) and 13 (the start of the line), and says
; that it is ready with a 17.

        cpu 8080

RAM     equ $2000
PLACE   equ RAM                 ; the cursor's address, and that of the start of its line
LINE    equ RAM+2
PICTURE equ $C000
STATUS  equ $F8B0
TOP     equ $E030

        org 0
        di
        jmp start
        org $0040+4             ; the 8259's calls, four bytes apart: the keyboard and the line
        jmp key
        org $0040+12
        jmp come

start:  lxi h,RAM               ; the small RAM, with registers alone
        mvi d,0
.fill:  mov a,l
        xri $5A
        mov m,a
        inr l
        jnz .fill
.check: mov a,l
        xri $5A
        xra m
        ora d
        mov d,a
        mov m,l
        inr l
        jnz .check
.last:  mov a,m
        xra l
        ora d
        mov d,a
        inr l
        jnz .last
        lxi sp,RAM+$100
        push d

        lxi h,PICTURE           ; every byte of the picture holds a mixture of its address
        mvi d,0
.put:   mov a,h
        add l
        xra h
        mov m,a
        inx h
        mov a,h
        ora a
        jnz .put
        lxi h,PICTURE
.get:   mov a,h
        add l
        xra h
        xra m
        ora d
        mov d,a
        mvi m,0
        inx h
        mov a,h
        ora a
        jnz .get
        push d

        mvi a,$82               ; the 8255: A, the first line, and C are written
        out $7B
        xra a
        out $78
        mvi a,$40               ; the line at 9600 baud, with the keyboard's outputs below
        out $7A
        mvi a,$4E               ; eight bits, no parity, one stop bit, a sixteenth of the clock
        out $77
        out $6F
        mvi a,$15               ; both ways, and the error flags cleared
        out $77
        mvi a,$16               ; the keyboard's: DTR without RTS
        out $6F

        lxi h,STATUS
        lxi d,.small
        call words
        pop b
        mov a,b
        pop b
        push psw
        mov a,b
        call verdict
        lxi d,.large
        call words
        pop psw
        ora a
        call verdict
        lxi h,TOP
        shld PLACE
        shld LINE
        lxi h,TOP-$2000+24*128-128+79   ; a mark under the last place, which blinks
        mvi m,'_'

        mvi a,$56               ; the 8259: calls four bytes apart from $0040, alone
        out $5E
        xra a
        out $5F
        mvi a,$F5               ; the inputs 1 and 3
        out $5F
        ei
        mvi a,17
        call send
.rest:  hlt
        jmp .rest
.small: db "KSM RAM ",0
.large: db " PICTURE ",0

; The words at DE go to HL.
words:  ldax d
        ora a
        rz
        mov m,a
        inx h
        inx d
        jmp words
verdict: ora a
        lxi d,.good
        jz words
        lxi d,.bad
        jmp words
.good:  db "GOOD",0
.bad:   db "FAULT",0

send:   push psw
.wait:  in $77
        rrc
        jnc .wait
        pop psw
        out $76
        ret

key:    push psw
        in $6E
        call send
        jmp served

come:   push psw
        push h
        in $76
        cpi 10
        jz .new
        cpi 12
        jz .top
        cpi 13
        jz .start
        cpi 32
        jc .end
        lhld PLACE
        mov m,a
        inx h
        shld PLACE
        jmp .end
.new:   push d
        lhld LINE
        lxi d,128
        dad d
        pop d
        jmp .line
.top:   lxi h,TOP
.line:  shld LINE
        shld PLACE
        jmp .end
.start: lhld LINE
        shld PLACE
.end:   pop h
served: mvi a,$20               ; the end of the interrupt
        out $5E
        pop psw
        ei
        ret
