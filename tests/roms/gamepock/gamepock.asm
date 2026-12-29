; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Game Pocket Computer's own test ROM, in the place of its processor's 4K. Its words, nine a line and eight lines, are at
; $C000 in ASCII; `show` draws them through the display's three drivers. It tests both memories, looks at a cartridge, times the
; processor against its timer, plays the timer's pin and waits for each control. Only what the uPD78C06 has of the uPD7801's
; instructions is used.
        cpu upd7801
TEXT    equ $C000               ; 9 a line
RAM     equ $C000
TICKS   equ $FF80               ; low, high
FAULTS  equ $FF82
SEEN    equ $FF83               ; a byte for each line
LETTER  equ $FF85
ROW     equ $FF86
BITS    equ $FF87
LEFT    equ $FF88

        org $0000
        jmp start
        org $0008               ; the timer
        jmp tick

        org $0040
tick:   push va
        ldaw TICKS
        adi a,1
        staw TICKS
        ldaw TICKS+1
        aci a,0
        staw TICKS+1
        pop va
        ei
        reti

start:  mvi a,$FF
        mov mk,a
        mov mc,a                ; port C is read
        mvi b,0
        lxi h,$FF80             ; the processor's 128 bytes
.fill:  mov a,l
        stax h+
        mov a,h
        eqi a,0
        jr .fill
        lxi h,$FF80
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
        lxi h,RAM               ; the 2K beside it
.write: mov a,h
        xra a,l
        stax h+
        mov a,h
        eqi a,$C8
        jr .write
        lxi h,RAM
.read:  mov a,h
        xra a,l
        eqax h+
        mvi b,2
        mov a,h
        eqi a,$C8
        jr .read
        lxi sp,$0000
        mov a,b
        staw FAULTS
        lxi h,TEXT
.blank: mvi a,32
        stax h+
        mov a,h
        eqi a,$C1
        jr .blank
        mvi a,0
        staw SEEN
        staw SEEN+1
        staw TICKS
        staw TICKS+1

        mvi b,$39               ; the drivers on, counting up, from their first page
        call command
        mvi b,$3B
        call command
        mvi b,$3E
        call command

        lxi d,TEXT
        lxi h,text_title
        call print
        lxi d,TEXT+9
        lxi h,text_good
        ldaw FAULTS
        nei a,0
        jr .fine
        lxi h,text_fault
.fine:  call print
        lxi d,TEXT+2*9
        lxi h,$4000             ; a cartridge's first byte
        ldax h
        lxi h,text_cartridge
        nei a,$5A
        jr .in
        lxi h,text_none
.in:    call print
        call show

        mvi a,125               ; an interrupt for each 1000 states
        mov tm0,a
        mvi a,$03               ; and the pin quiet
        mov tmm,a
        stm
        mvi a,0
        staw TICKS
        staw TICKS+1
        mvi a,$FD
        mov mk,a
        ei
        mvi c,100               ; 100 times 38 and a bit thousand
.outer: mvi b,250
.inner: dcr b
        jr .inner
        dcr c
        jr .outer
        di
        lxi d,TEXT+3*9
        lxi h,text_time
        call print
        ldaw TICKS+1
        call hex
        ldaw TICKS
        call hex
        call show

        mvi a,0                 ; the pin turns
        mov tmm,a
        lxi h,tones
.tone:  ldax h+
        nei a,0
        jr .over
        mov tm0,a
        stm
        mvi c,20
.hold:  mvi b,250
.on:    dcr b
        jr .on
        dcr c
        jr .hold
        jr .tone
.over:  mvi a,$03
        mov tmm,a
        lxi d,TEXT+4*9
        lxi h,text_sound
        call print

keys:   mvi a,$80
        mov pa,a
        mov a,pc
        xri a,$FF
        lxi h,SEEN
        orax h
        stax h
        mvi a,$40
        mov pa,a
        mov a,pc
        xri a,$FF
        lxi h,SEEN+1
        orax h
        stax h
        lxi d,TEXT+5*9
        lxi h,text_keys
        call print
        ldaw SEEN
        call hex
        ldaw SEEN+1
        call hex
        call show
        ldaw SEEN
        eqi a,$1F
        jmp keys
        ldaw SEEN+1
        eqi a,$1F
        jmp keys
        lxi d,TEXT+6*9
        lxi h,text_all
        call print
        lxi d,TEXT+7*9
        lxi h,text_seen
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
hex:    push va
        clc
        rlr a
        clc
        rlr a
        clc
        rlr a
        clc
        rlr a
        call .digit
        pop va
        ani a,$0F
.digit: lti a,10
        adi a,7
        adi a,$30
        stax d+
        ret

; B to all three drivers, or C's: as a command and as data
command: mvi a,$3A
        mov pa,a
        mov a,b
        mov pb,a
        mvi a,$38
        mov pa,a
        ret
; B as data to the driver whose bit C has
data:   mov a,c
        ori a,$06
        mov pa,a
        mov a,b
        mov pb,a
        mov a,c
        ori a,$04
        mov pa,a
        ret
; and as a command
order:  mov a,c
        ori a,$02
        mov pa,a
        mov a,b
        mov pb,a
        mov a,c
        mov pa,a
        ret

; The 72 letters to the display, dot by dot in columns of eight
show:   mvi a,0
        staw ROW
.row:   ldaw ROW
        mov l,a                 ; its text: nine times the row
        add a,a
        add a,a
        add a,a
        add a,l
        mov e,a
        mvi d,TEXT>>8
        mvi c,$08               ; the upper left, whose first column is on the right
        ldaw ROW
        lti a,4
        mvi c,$10
        ani a,3
        clc                     ; the page, in the upper bits
        rlr a
        rlr a
        rlr a
        ani a,$C0
        mov b,a
        staw BITS
        mov a,c
        nei a,$08
        jr .left
        jr .begin
.left:  mov a,b
        ori a,49
        mov b,a
        call order
        mvi b,$3A               ; and counts down
        call order
        jr .go
.begin: call order
.go:    mvi a,0
        staw LETTER             ; the column of the 72
.column: ldaw LETTER
        eqi a,50
        jr .same
        mvi c,$20               ; the right: its lower half begins at column 25
        ldaw BITS
        mov b,a
        ldaw ROW
        lti a,4
        jr .lower
        jr .upper
.lower: mov a,b
        ori a,25
        mov b,a
.upper: call order
.same:  ldaw LETTER
        push d
        push b
        mov b,a
        clc
        rlr a
        clc
        rlr a
        clc
        rlr a
        add a,e
        mov e,a
        ldax d                  ; the letter
        sui a,32
        lxi h,font
        mov c,a
        ani a,$1F               ; eight times that
        clc
        rll a
        clc
        rll a
        clc
        rll a
        add a,l
        mov l,a
        mov a,h
        aci a,0
        mov h,a
        mov a,c
        ani a,$E0
        clc
        rlr a
        clc
        rlr a
        clc
        rlr a
        clc
        rlr a
        clc
        rlr a
        add a,h
        mov h,a
        mov a,b
        ani a,7
        add a,l
        mov l,a
        ldax h
        pop b
        mov b,a
        call data
        pop d
        ldaw LETTER
        adi a,1
        staw LETTER
        eqi a,72
        jmp .column
        ldaw ROW
        adi a,1
        staw ROW
        eqi a,8
        jmp .row
        mvi c,$08               ; up again
        mvi b,$3B
        call order
        ret

tones:  db 200,150,100,75,50,25,0
text_title: db "POCKET",0
text_good:  db "RAM GOOD",0
text_fault: db "RAM FAULT",0
text_cartridge: db "CARTRIDGE",0
text_none:  db "NO CART",0
text_time:  db "TIME ",0
text_sound: db "SOUND ",0
text_keys:  db "KEYS ",0
text_all:   db "ALL KEYS",0
text_seen:  db "SEEN",0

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
