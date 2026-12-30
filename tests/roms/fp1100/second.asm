; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The FP-1100's second processor, a uPD7801, which has the picture and the keyboard to itself: our own program for its two ROMs.
; It tests its RAM and the picture's 48K, and then does what the Z80 asks, a byte at a time, each answered with seven bits and
; one that changes:
;   20-7F  a character       0D  a new line        80-9F  port A: the planes shown, wide dots, one colour
;   A0-A7  the border        B0-B7  clears the picture to a colour           C0-CF  the bell (1) and the keyboard's lights
;   D0-DC and E0-EC  a line of the keyboard, its low and high half
;   F0 the switches   F1 faults   F2 draws bars   F3-F5 the CRTC: 80 columns, 400 lines, 40 columns   F6 interrupting keys
        cpu upd7801
CRTC    equ $E000
SELECT  equ $E400               ; written: the keyboard's line; read: the switches
Z80     equ $E800               ; the byte from the Z80, and to it
KEYACK  equ $EC00
COLOURS equ $F000               ; the border, and in bits 4 to 7 what the picture is cleared to
LETTERS equ $F000
SHOWN   equ $FF80               ; port A
SEQ     equ $FF81
FAULTS  equ $FF82               ; 1 its own RAM, 2 the picture's
KEYS    equ $FF83
WORK    equ $FF84
ROWS    equ $FF85
PLACE   equ $FF86
BASE    equ $FF88

        org $0000
        jmp start
        org $0004               ; a key that interrupts
        jmp key
        org $0008               ; the timer: the Z80 is interrupted for a moment
        ori pc,$08
        nop
        nop
        ani pc,$F7
        ei
        reti
        org $0020
        reti
        org $0040
        reti

        org $0050
key:    inrw KEYS
        nop
        mov [KEYACK],a
        ei
        reti

start:  mvi a,$3C               ; the timer and the keys; the Z80's interrupt by its rise, only looked at
        mov mk,a
        mvi v,$FF
        mvi a,$40
        mov pc,a
        lxi h,$FF80             ; its own 128 bytes
.fill:  mov a,l
        stax h+
        mov a,h
        eqi a,0
        jr .fill
        mvi b,0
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
        lxi sp,$0000
        mvi c,0
        call crtc
        mvi c,$E0               ; where the picture's memory ends: an FP-1000, by the switches, has a third of it
        mov a,[SELECT]
        ani a,$04
        nei a,0
        mvi c,$60
        lxi h,$2000             ; the picture's memory reads inverted
.picture:
        mov a,h
        xra a,l
        stax h+
        mov a,h
        eqa a,c
        jr .picture
        lxi h,$2000
.look:  mov a,h
        xra a,l
        xri a,$FF
        eqax h+
        mvi b,3
        mov a,h
        eqa a,c
        jr .look
        mov a,b
        staw FAULTS
        mvi a,0
        staw SEQ
        staw KEYS
        mvi a,$07
        staw SHOWN
        mvi a,0
        call clear
        mvi a,$FF
        mov tm0,a
        mvi a,$0F
        mov tm1,a
        stm
        mov [KEYACK],a
        ei

wait:   skit f2
        jr wait
        mov a,[Z80]
        staw WORK
        gti a,$1F
        jmp newline
        lti a,$80
        jmp .more
        call draw
        jmp nothing
.more:  gti a,$9F
        jmp port_a
        gti a,$AF
        jmp border
        gti a,$BF
        jmp blank
        gti a,$CF
        jmp bell
        gti a,$DF
        jmp low
        gti a,$EF
        jmp high
        nei a,$F0
        jmp switches
        nei a,$F1
        jmp faults
        nei a,$F2
        jmp bars
        nei a,$F6
        jmp pressed
        sui a,$F3
        mov c,a
        call crtc
nothing:
        mvi a,0
answer: ani a,$7F
        mov c,a
        ldaw SEQ
        xri a,$80
        staw SEQ
        ora a,c
        mov [Z80],a
        jmp wait

port_a: ani a,$1F
        staw SHOWN
        mov pa,a
        jmp nothing
border: ani a,$07
        mov [COLOURS],a
        jmp nothing
blank:  ani a,$07
        call clear
        jmp nothing
bell:   ani a,$0F
        eqi a,1
        jr .on
        mvi a,$10
.on:    mov [SELECT],a
        jmp nothing
low:    call line
        ani a,$0F
        jmp answer
high:   call line
        slr a
        slr a
        slr a
        slr a
        jmp answer
line:   ani a,$0F
        ori a,$20
        mov [SELECT],a
        mov a,pb
        ret
switches:
        mov a,[SELECT]
        ani a,$0F
        jmp answer
faults: ldaw FAULTS
        jmp answer
pressed:
        ldaw KEYS
        jmp answer

newline:
        lhld BASE
        mov a,l
        adi a,$80               ; 80 characters of eight bytes
        mov l,a
        mov a,h
        aci a,$02
        mov h,a
        lti a,$5C
        mvi h,$20
        shld BASE
        shld PLACE
        jmp nothing

; The letter A in all three planes
draw:   sll a
        sll a
        sll a
        mov l,a
        ldaw WORK
        slr a
        slr a
        slr a
        slr a
        slr a
        adi a,LETTERS/256
        mov h,a
        mvi b,$80
.plane: lded PLACE
        mov a,d
        add a,b
        mov d,a
        push h
        mvi c,7
        block                   ; eight bytes from HL to DE
        pop h
        mov a,b
        suinb a,$40
        jr .drawn
        mov b,a
        jr .plane
.drawn: sded PLACE
        ret

; The whole picture in the colour A, by the hardware, and the cursor at the top
clear:  sll a
        sll a
        sll a
        sll a
        ori a,$80
        mov [COLOURS],a
        ldaw SHOWN
        ori a,$20
        mov pa,a
        ani a,$DF
        mov pa,a
        mvi a,0
        mov [COLOURS],a
        lxi h,$2000
        shld BASE
        shld PLACE
        ret

; Eight bars of colours on the lower half, every other four lines in dots
bars:   lxi d,$3E00
        mvi b,1                 ; the plane
.plane: mvi a,11
        staw ROWS
.row:   mvi c,0
.cell:  mov a,c
        slr a
        slr a
        slr a
        ana a,b
        eqi a,0
        mvi a,$FF
        xri a,$FF
        stax d+
        stax d+
        stax d+
        stax d+
        ori a,$AA
        stax d+
        stax d+
        stax d+
        stax d+
        inr c
        mov a,c
        eqi a,80
        jre .cell
        dcrw ROWS
        jre .row
        mov a,d
        adi a,$22
        mov d,a
        mov a,b
        sll a
        mov b,a
        eqi a,8
        jre .plane
        jmp nothing

; The CRTC's registers from table C
crtc:   lxi h,.eighty
        mov a,c
.table: nei a,0
        jr .found
        push va
        mov a,l
        adi a,16
        mov l,a
        pop va
        sui a,1
        jr .table
.found: mvi c,0
.next:  mov a,c
        mov [CRTC],a
        ldax h+
        mov [CRTC+1],a
        inr c
        mov a,c
        eqi a,16
        jr .next
        ret
        align 256
.eighty: db 127,80,96,10,31,5,25,26,0,7,$20,0,0,0,0,0
.lines: db 127,80,96,10,31,5,25,26,3,14,$20,0,0,0,0,0
.forty: db 63,40,48,5,31,5,25,26,0,7,$20,0,0,0,0,0
