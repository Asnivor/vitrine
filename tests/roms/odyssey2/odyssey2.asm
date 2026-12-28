; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A cartridge for the Odyssey 2 and its relatives, for Vitrine's tests. It shows sprites of every size and shift, the
; twelve characters, the four groups, the grid and a bar, sounds the tone and then the noise, and fills the second
; picture of a Videopac+ with every attribute. The first sprite goes across the others, and what it hits is at 7Eh.
;
; In the RAM: at 0 a letter for each key as it goes down (what the encoder says, from " " up: each line backwards) and for each change of a
; stick ("`" and its contacts), and at 70h "C" and "H" if a chess or a Home Computer module answers.
;
; python tools/testrom/asm.py tests/roms/odyssey2/odyssey2.asm tests/roms/odyssey2/odyssey2.bin --size 2048
        cpu mcs48

VIDEO   equ $B7                 ; port 1: what the data memory is
MEMORY  equ $AF
KEYS    equ $FB
SECOND  equ $DF
CHESS   equ $AE
HOME    equ $AD
NOTHING equ $FF

COUNT   equ $20                 ; in the 8048
NEXT    equ $21                 ; where the next letter goes
KEY     equ $22                 ; the last one
STICK   equ $23                 ; and the last of both sticks
        ; $24 too

; ---- the characters: Y, X, address and colour ----
        org $700
; r3 bytes from r2 in these 256 to r0 up in the 8244
copy:   mov a,r2
        movp a,@a
        movx @r0,a
        inc r0
        inc r2
        djnz r3,copy
        ret

sprites:
        db $30,$10,$08,0        ; one of each kind, the last doubled
        db $30,$30,$11,0
        db $30,$50,$1A,0
        db $30,$70,$27,0

Y1      equ $10
; V I T R I N E  8 0 4 8
        db Y1,$08,lo($24*8-Y1/2),($24*8-Y1/2)>>8&1|0
        db Y1,$12,lo($16*8-Y1/2),($16*8-Y1/2)>>8&1|2
        db Y1,$1C,lo($14*8-Y1/2),($14*8-Y1/2)>>8&1|4
        db Y1,$26,lo($13*8-Y1/2),($13*8-Y1/2)>>8&1|6
        db Y1,$30,lo($16*8-Y1/2),($16*8-Y1/2)>>8&1|8
        db Y1,$3A,lo($2D*8-Y1/2),($2D*8-Y1/2)>>8&1|10
        db Y1,$44,lo($12*8-Y1/2),($12*8-Y1/2)>>8&1|12
        db Y1,$58,lo($08*8-Y1/2),($08*8-Y1/2)>>8&1|14
        db Y1,$62,lo($00*8-Y1/2),($00*8-Y1/2)>>8&1|14
        db Y1,$6C,lo($04*8-Y1/2),($04*8-Y1/2)>>8&1|14
        db Y1,$76,lo($08*8-Y1/2),($08*8-Y1/2)>>8&1|14
        db Y1+8,$80,lo($31*8-Y1/2-4),($31*8-Y1/2-4)>>8&1|14

; 0 1 2 3, A B C D, X Y Z = and four of the figures
        db $60,$10,lo($00*8-$30),1|14
        db $60,$10,lo($01*8-$30),1|14
        db $60,$10,lo($02*8-$30),1|14
        db $60,$10,lo($03*8-$30),1|14
        db $60,$58,lo($20*8-$30),0|2
        db $60,$58,lo($25*8-$30),0|2
        db $60,$58,lo($23*8-$30),0|2
        db $60,$58,lo($1A*8-$30),0|2
        db $80,$10,lo($22*8-$40),0|6
        db $80,$10,lo($2C*8-$40),1|6
        db $80,$10,lo($21*8-$40),0|6
        db $80,$10,lo($2B*8-$40),1|6
        db $80,$58,lo($32*8-$40),1|4
        db $80,$58,lo($35*8-$40),1|4
        db $80,$58,lo($38*8-$40),1|4
        db $80,$58,lo($3B*8-$40),1|4

shapes: db $FF,$81,$BD,$A5,$85,$FD,$01,$FF
        db $18,$3C,$7E,$FF,$FF,$7E,$3C,$18
        db $AA,$55,$AA,$55,$AA,$55,$AA,$55
        db $01,$03,$07,$0F,$1F,$3F,$7F,$FF
bars:   db $41,$41,$C1,$41,$49,$41,$41,$41,$C1
        db $01,$00,$00,$00,$01,$00,$00,$00,$01
        db $FF,$00,$20,$00,$30,$00,$00,$10,$00,$FF

        org $400
        mov a,#VIDEO
        outl p1,a
        mov r0,#0
        mov r2,#lo(sprites)
        mov r3,#128
        call copy               ; the sprites, characters and groups
        mov r3,#32
        call copy
        mov r0,#$C0
        mov r3,#9
        call copy
        mov r0,#$D0
        mov r3,#9
        call copy
        mov r0,#$E0
        mov r3,#10
        call copy
        mov r0,#$A3             ; a blue ground and a green grid
        mov a,#$0A
        movx @r0,a
        mov r0,#$A7
        mov a,#$F0
        movx @r0,a
        inc r0
        movx @r0,a
        inc r0
        movx @r0,a
        inc r0
        mov a,#$AF              ; its fast step, as loud as it gets
        movx @r0,a
        mov r0,#$A2
        mov a,#$01              ; what does the first sprite hit?
        movx @r0,a

        mov r0,#NEXT
        mov @r0,#0
        inc r0
        mov @r0,#NOTHING
        inc r0
        mov @r0,#0
        inc r0
        mov @r0,#0
        call modules
        call second
        mov r5,#$10             ; where the first sprite is
        en i
        jmp frame

; a letter in A for the RAM
log:    mov r4,a
        mov r0,#NEXT
        mov a,@r0
        mov r1,a
        xrl a,#$60
        jz full
        inc @r0
        mov a,#MEMORY
        outl p1,a
        mov a,r4
        movx @r1,a
full:   ret

        org $500
frame:  mov a,#VIDEO
        outl p1,a
        mov r0,#$A0
        mov a,#$68              ; the grid with its dots, and the objects
        movx @r0,a
        mov r0,#COUNT
        mov a,@r0
        mov r1,a
wait:   mov a,r1
        xrl a,@r0
        jz wait

        mov a,#VIDEO            ; the picture is over
        outl p1,a
        mov r0,#$A0
        clr a
        movx @r0,a
        mov r0,#1
        inc r5
        mov a,r5
        movx @r0,a
        mov r0,#$A2
        movx a,@r0
        mov r4,a
        mov a,#MEMORY
        outl p1,a
        mov r0,#$7E
        mov a,r4
        movx @r0,a

        mov r0,#COUNT           ; the noise, in the second half of 256 pictures
        mov a,@r0
        jb7 noisy
        jmp keys
noisy:  mov a,#VIDEO
        outl p1,a
        mov r0,#$AA
        mov a,#$BF
        movx @r0,a

keys:   mov a,#KEYS
        outl p1,a
        mov r2,#0
line:   mov a,r2
        orl a,#$F0
        outl p2,a
        in a,p2
        jb4 none
        rl a                    ; the encoder's three bits, and the line's above them
        rl a
        rl a
        anl a,#7
        mov r3,a
        mov a,r2
        rl a
        rl a
        rl a
        orl a,r3
        jmp found
none:   inc r2
        mov a,r2
        xrl a,#8
        jnz line
        mov a,#NOTHING
found:  mov r3,a
        mov r0,#KEY
        xrl a,@r0
        jz sticks
        mov a,r3
        mov @r0,a
        cpl a
        jz sticks
        mov a,r3
        add a,#' '
        call log
sticks: mov r2,#0
stick:  mov a,#KEYS
        outl p1,a
        mov a,r2
        orl a,#$F0
        outl p2,a
        ins a,bus
        cpl a
        mov r3,a
        mov a,r2
        add a,#STICK
        mov r0,a
        mov a,@r0
        xrl a,r3
        jz same
        mov a,r3
        mov @r0,a
        orl a,#'`'
        call log
same:   inc r2
        mov a,r2
        xrl a,#2
        jnz stick
        jmp frame

        org $600
; both modules' processors give a byte back with its bits turned
modules:
        mov r5,#'C'
        mov r1,#$70
        mov a,#CHESS
        call ask
        mov r5,#'H'
        mov r1,#$71
        mov a,#HOME
ask:    outl p1,a
        mov r0,#$A0
        mov a,#$5A
        movx @r0,a
        mov r2,#200
hold:   djnz r2,hold
        movx a,@r0
        xrl a,#$A5
        jnz absent
        mov a,#MEMORY
        outl p1,a
        mov a,r5
        movx @r1,a
absent: ret

; a command in r2 with A for the EF9341
order:  mov r0,#2
        movx @r0,a
        inc r0
        mov a,r2
        movx @r0,a
        ret

second: mov a,#$FE              ; the first picture's blue lets the second through: P6 has colours 4 to 7
        movd p6,a
        mov a,#$0F
        movd p7,a
        movd p4,a
        mov a,#$0D              ; of which green is a bright one
        movd p5,a
        mov a,#SECOND
        outl p1,a
        mov a,#$49              ; 50 Hz, the service row and the display
        mov r2,#$A0
        call order
        clr a
        mov r2,#$80             ; writing, and on to the next
        call order
        clr a
        mov r2,#$C0
        call order
        mov r5,#0
        mov r3,#23              ; the rows, but for the first
row:    mov r2,#0
        mov a,r3
        call order
        mov r4,#40
column: mov r0,#0
        mov a,r5
        movx @r0,a              ; the attribute
        inc r0
        mov a,r5
        xrl a,r3
        anl a,#$7F
        movx @r0,a              ; the character
        inc r5
        djnz r4,column
        djnz r3,row
        mov a,#31               ; and the service row
        mov r2,#0
        call order
        mov r4,#40
service:
        mov r0,#0
        mov a,#7
        movx @r0,a
        inc r0
        mov a,r4
        add a,#' '
        movx @r0,a
        djnz r4,service
        ret
