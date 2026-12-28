; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Game Master's own test ROM, in the place of its processor's 4K. Its words, ten a line and eight lines, are at $4000 in
; ASCII; `show` draws them through the display's two drivers. It tests both memories, looks at a cartridge, calculates with the
; accumulator of 16 bits, times the processor against its timer and its event counter, plays the timer's pin and waits for each
; control.
        cpu upd7810
WINDOW  equ $4000               ; the 2K of RAM or a driver, by port C
TEXT    equ $4000               ; 10 a line
WIDTH   equ 10
TICKS   equ $FF00               ; low, high
FAULTS  equ $FF02
SEEN    equ $FF03
ROW     equ $FF04
LETTER  equ $FF05
STACK   equ $FFF0

        org $0000
        jmp start
        org $0008               ; the first timer
        jmp tick

        org $0040
tick:   push v
        push ea
        push h
        lhld TICKS
        inx h
        shld TICKS
        pop h
        pop ea
        pop v
        ei
        reti

start:  di
        mvi mkl,$FF
        mvi mkh,$FF
        mvi a,$08               ; the RAM inside is on
        mov mm,a
        mvi pc,$01              ; the RAM outside
        mvi a,0
        mov mc,a
        mvi b,0
        lxi h,$FF00             ; the processor's 256 bytes
.fill:  mov a,l
        stax h+
        mov a,h
        eqi a,0
        jr .fill
        lxi h,$FF00
.check: mov a,l
        eqax h
        mvi b,1
        xri a,$FF
        stax h
        eqax h+
        mvi b,1
        mov a,h
        eqi a,0
        jr .check
        lxi h,WINDOW            ; the 2K beside it
.write: mov a,h
        xra a,l
        stax h+
        mov a,h
        eqi a,$48
        jr .write
        lxi h,WINDOW
.read:  mov a,h
        xra a,l
        eqax h+
        mvi b,2
        mov a,h
        eqi a,$48
        jr .read
        lxi sp,STACK
        mvi v,$FF               ; V's page is that inside
        mov a,b
        staw FAULTS
        lxi h,TEXT
.blank: mvi a,32
        stax h+
        mov a,h
        eqi a,$41
        jr .blank
        mvi a,0
        staw SEEN

        mvi c,$02               ; both drivers on, from their first line
        call wake
        mvi c,$04
        call wake

        lxi d,TEXT
        lxi h,text_title
        call print
        lxi d,TEXT+WIDTH
        lxi h,text_good
        ldaw FAULTS
        nei a,0
        jr .fine
        lxi h,text_fault
.fine:  call print
        lxi d,TEXT+2*WIDTH
        lxi h,$8000             ; a cartridge's first byte
        ldax h
        lxi h,text_cartridge
        nei a,$5A
        jr .in
        lxi h,text_none
.in:    call print

; 1000 57 times, 9 more and 1 less make 57008: by 200 that is 285 (011D) and 8 over, whose 25 times has a half of 100 (64)
        lxi ea,1000
        lxi b,57
        lxi h,0
.times: dmov d,ea
        dmov ea,h
        dadd ea,d
        dmov h,ea
        dmov ea,d
        dcx b
        mov a,b
        ora a,c
        eqi a,0
        jr .times
        dmov ea,h               ; 57000
        mvi a,9
        eadd ea,a
        mvi b,1
        esub ea,b
        mvi c,200
        div c                   ; 285 and 8
        push b
        lxi d,TEXT+3*WIDTH
        lxi h,text_sum
        call print
        mov a,eah
        call hex
        mov a,eal
        call hex
        pop b
        mov a,c
        mvi b,25
        mul b                   ; 200
        dslr ea
        mov a,eal               ; 100
        call hex
        call show

        mvi tmm,$FF
        mvi a,250               ; an interrupt for each 1000 states
        mov tm0,a
        mvi a,0
        mov h,a
        mov l,a
        shld TICKS
        mvi etmm,$00            ; the counter to nought, and then free
        nop
        mvi mkl,$FD
        mvi tmm,$E3             ; the first timer by 4 states, no pin
        mvi etmm,$04
        ei
        mvi c,99                ; 100 times 251 times 14, and some
.outer: mvi b,250
.inner: dcr b
        jr .inner
        dcr c
        jr .outer
        di
        dmov ea,ecnt
        push ea
        lxi d,TEXT+4*WIDTH
        lxi h,text_time
        call print
        lhld TICKS
        mov a,h
        push h
        call hex
        pop h
        mov a,l
        call hex
        pop ea                  ; the counter's upper byte: units of 1024 states
        mov a,eah
        staw LETTER
        lxi d,TEXT+5*WIDTH
        lxi h,text_count
        call print
        ldaw LETTER
        call hex
        call show

                mvi a,$10               ; the timer's pin to the loudspeaker
        mov mcc,a
        lxi h,tones
.tone:  ldax h+
        nei a,0
        jr .over
        mov tm0,a
        mvi tmm,$E4             ; by 128 states
        mvi c,60
.hold:  mvi b,250
.on:    dcr b
        jr .on
        dcr c
        jr .hold
        jr .tone
.over:  mvi tmm,$FF
        mvi a,0
        mov mcc,a

keys:   mov a,pa
        xri a,$FF
        lxi h,SEEN
        orax h
        stax h
        lxi d,TEXT+6*WIDTH
        lxi h,text_keys
        call print
        ldaw SEEN
        call hex
        call show
        ldaw SEEN
        eqi a,$FF
        jre keys
        lxi d,TEXT+7*WIDTH
        lxi h,text_all
        call print
        call show
.stop:  jr .stop

; The text at HL to DE, up to a nought
print:  ldax h+
        nei a,0
        ret
        stax d+
        jr print
; A as two digits to DE
hex:    push v
        slr a
        slr a
        slr a
        slr a
        call .digit
        pop v
        ani a,$0F
.digit: lti a,10
        adi a,7
        adi a,$30
        stax d+
        ret

; B to the driver that C selects, as a command; the RAM again after it
command: mov a,c
        mov pc,a
        mov a,b
        mov [WINDOW],a
        mvi pc,$01
        ret
wake:   mvi b,$E2
        call command
        mvi b,$C0
        call command
        mvi b,$A4
        call command
        mvi b,$AF
        call command
        ret

; The 80 letters to the display, six columns each, and the last column of the 61 dark
show:   mvi a,0
        staw ROW
        lxi d,TEXT
.row:   mvi c,$02
        ldaw ROW
        lti a,4
        mvi c,$04
        ani a,3
        ori a,$B8               ; the page
        mov b,a
        call command
        mvi b,0                 ; the column
        call command
        mviw LETTER,WIDTH
.letter: ldax d+
        push d
        sui a,32
        mvi b,8
        mul b
        lxi h,font
        dadd ea,h
        dmov h,ea
        mvi b,5                 ; six columns
.column: ldax h+
        mov e,a
        mov a,c
        mov pc,a
        mov a,e
        mov [WINDOW+1],a
        mvi pc,$01
        dcr b
        jr .column
        pop d
        dcrw LETTER
        eqiw LETTER,0
        jre .letter
        mov a,c
        mov pc,a
        mvi a,$FF
        mov [WINDOW+1],a
        mvi pc,$01
        ldaw ROW
        adi a,1
        staw ROW
        eqi a,8
        jre .row
        ret

tones:  db 25,20,15,12,10,8,0
text_title: db "GAMEMASTER",0
text_good:  db "RAM GOOD",0
text_fault: db "RAM FAULT",0
text_cartridge: db "CARTRIDGE",0
text_none:  db "NO CART",0
text_sum:   db "SUM ",0
text_time:  db "TIME ",0
text_count: db "COUNT ",0
text_keys:  db "KEYS ",0
text_all:   db "KEYS SEEN",0

        org $0C00
font:
        db $00,$00,$00,$00,$00,$00,$00,$00 ; common/font.asm's letters, a byte for each column with its top dot in bit 0
        db $00,$7F,$41,$41,$41,$7F,$00,$00 ; !
        db $00,$7F,$41,$41,$41,$7F,$00,$00 ; "
        db $00,$7F,$41,$41,$41,$7F,$00,$00 ; #
        db $00,$24,$2A,$7F,$2A,$12,$00,$00 ; $
        db $00,$7F,$41,$41,$41,$7F,$00,$00 ; %
        db $00,$7F,$41,$41,$41,$7F,$00,$00 ; &
        db $00,$7F,$41,$41,$41,$7F,$00,$00 ; '
        db $00,$00,$1C,$22,$41,$00,$00,$00 ; (
        db $00,$00,$41,$22,$1C,$00,$00,$00 ; )
        db $00,$7F,$41,$41,$41,$7F,$00,$00 ; *
        db $00,$08,$08,$3E,$08,$08,$00,$00 ; +
        db $00,$00,$50,$30,$00,$00,$00,$00 ; ,
        db $00,$08,$08,$08,$08,$08,$00,$00 ; -
        db $00,$00,$60,$60,$00,$00,$00,$00 ; .
        db $00,$60,$10,$08,$04,$03,$00,$00 ; /
        db $00,$3E,$51,$49,$45,$3E,$00,$00 ; 0
        db $00,$00,$42,$7F,$40,$00,$00,$00 ; 1
        db $00,$62,$51,$49,$49,$46,$00,$00 ; 2
        db $00,$41,$49,$49,$49,$36,$00,$00 ; 3
        db $00,$18,$14,$12,$7F,$10,$00,$00 ; 4
        db $00,$27,$45,$45,$45,$39,$00,$00 ; 5
        db $00,$3C,$4A,$49,$49,$30,$00,$00 ; 6
        db $00,$01,$71,$09,$05,$03,$00,$00 ; 7
        db $00,$36,$49,$49,$49,$36,$00,$00 ; 8
        db $00,$06,$49,$49,$29,$1E,$00,$00 ; 9
        db $00,$00,$36,$36,$00,$00,$00,$00 ; :
        db $00,$7F,$41,$41,$41,$7F,$00,$00 ; ;
        db $00,$7F,$41,$41,$41,$7F,$00,$00 ; <
        db $00,$14,$14,$14,$14,$14,$00,$00 ; =
        db $00,$7F,$41,$41,$41,$7F,$00,$00 ; >
        db $00,$02,$01,$59,$09,$06,$00,$00 ; ?
        db $00,$7F,$41,$41,$41,$7F,$00,$00 ; @
        db $00,$7E,$09,$09,$09,$7E,$00,$00 ; A
        db $00,$7F,$49,$49,$49,$36,$00,$00 ; B
        db $00,$3E,$41,$41,$41,$22,$00,$00 ; C
        db $00,$7F,$41,$41,$41,$3E,$00,$00 ; D
        db $00,$7F,$49,$49,$49,$41,$00,$00 ; E
        db $00,$7F,$09,$09,$09,$01,$00,$00 ; F
        db $00,$3E,$41,$49,$49,$3A,$00,$00 ; G
        db $00,$7F,$08,$08,$08,$7F,$00,$00 ; H
        db $00,$00,$41,$7F,$41,$00,$00,$00 ; I
        db $00,$20,$40,$41,$3F,$01,$00,$00 ; J
        db $00,$7F,$08,$14,$22,$41,$00,$00 ; K
        db $00,$7F,$40,$40,$40,$40,$00,$00 ; L
        db $00,$7F,$02,$0C,$02,$7F,$00,$00 ; M
        db $00,$7F,$02,$04,$08,$7F,$00,$00 ; N
        db $00,$3E,$41,$41,$41,$3E,$00,$00 ; O
        db $00,$7F,$09,$09,$09,$06,$00,$00 ; P
        db $00,$3E,$41,$51,$21,$5E,$00,$00 ; Q
        db $00,$7F,$09,$19,$29,$46,$00,$00 ; R
        db $00,$46,$49,$49,$49,$31,$00,$00 ; S
        db $00,$01,$01,$7F,$01,$01,$00,$00 ; T
        db $00,$3F,$40,$40,$40,$3F,$00,$00 ; U
        db $00,$1F,$20,$40,$20,$1F,$00,$00 ; V
        db $00,$7F,$20,$18,$20,$7F,$00,$00 ; W
        db $00,$63,$14,$08,$14,$63,$00,$00 ; X
        db $00,$03,$04,$78,$04,$03,$00,$00 ; Y
        db $00,$61,$51,$49,$45,$43,$00,$00 ; Z
        db $00,$7F,$41,$41,$41,$7F,$00,$00 ; [
        db $00,$7F,$41,$41,$41,$7F,$00,$00 ; \
        db $00,$7F,$41,$41,$41,$7F,$00,$00 ; ]
        db $00,$7F,$41,$41,$41,$7F,$00,$00 ; ^
        db $00,$7F,$41,$41,$41,$7F,$00,$00 ; _
