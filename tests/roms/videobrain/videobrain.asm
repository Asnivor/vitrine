; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the VideoBrain, in the place of its two: 2K at $0000, which only the CPU sees, and 2K at
; $2000, which the video chip has at its address 0, and which holds the letters. The picture is sixteen objects: five
; lines of 20 letters drawn in RAM, whose words stand at TEXT too, eight blocks of colour and two pieces of the second
; ROM.
;   line 0  the title
;   line 1  the 1K of RAM and its mirror, the CPU's scratchpad of 64 bytes
;   line 2  loops counted between two of the video chip's interrupts, and between two of the timer's
;   line 3  the keyboard's nine columns, 1 = pressed, each key kept once it has been seen; the joysticks' buttons alike
;   line 4  the joysticks' eight potentiometers: the lines of the picture that each takes to charge
; Between lines 2 and 3 come three tones and, for ten fields each, the picture zoomed across, zoomed down, from the
; other list of places, and in the opposite colours.
        cpu f8
REGS    equ $0800               ; the video chip's
IRQLINE equ $08F0
INVERT  equ $08F2
PAPER   equ $08F5
COMMAND equ $08F7               ; 1 zoom across, 2 freeze, 4 on, 8 interrupt, $20 zoom down, $40 list A;
                                ; $10 is the ninth column, off
FREEZEY equ $08F9
LINE    equ $08FB               ; the beam's
RAM     equ $0C00
TEXT    equ RAM+5*160
SEEN    equ TEXT+5*20           ; nine columns, the buttons
POTS    equ SEEN+10
NORMAL  equ $14
BARS    equ $200                ; solid lines, after the letters in the second ROM
STICKSOFF equ $80
; Registers: 0 an argument; 1 a count; 2, 3 the cursor in the picture; 4, 5 in TEXT; 6 and 7 the callers'; 8 interrupts
; so far. In the scratchpad at ISAR 16 is the command for the next field, at 17 the faults: 1 the scratchpad, 2 the RAM.

        org $0000
        di
; ---- the scratchpad: each byte its own number, then the opposite ----
        lis 0
        lr is,a
.pad:   lr a,is
        lr s,a
        inc
        lr is,a
        ci 64
        bnz .pad
.check: lr a,is
        xs s
        bnz .bad
        lr a,is
        com
        lr s,a
        lr a,is
        com
        xs s
        bnz .bad
        lr a,is
        inc
        lr is,a
        ci 64
        bnz .check
        lis 0
        br .padded
.bad:   lis 1
.padded: lisu 2
        lisl 1
        lr s,a

; ---- the RAM. Each byte is the one before and 1Dh, and one for a carry: it repeats after 255 ----
        li $A5
        lr 0,a
        lis 4
        lr 2,a
        lis 0
        lr 1,a
        dci RAM
.fill:  lr a,0
        st
        ai $1D
        lnk
        lr 0,a
        dec 1
        bnz .fill
        dec 2
        bnz .fill
        li $A5
        lr 0,a
        lis 4
        lr 2,a
        dci RAM
.read:  lr a,0
        cm
        bz .good
        lr a,s
        oi 2
        lr s,a
.good:  li $FF                  ; back, and every bit the other way
        adc
        lr a,0
        com
        st
        lr a,0
        ai $1D
        lnk
        lr 0,a
        dec 1
        bnz .read
        dec 2
        bnz .read
        li $A5
        lr 0,a
        lis 4
        lr 2,a
        dci RAM
.again: lr a,0
        com
        cm
        bz .good2
        lr a,s
        oi 2
        lr s,a
.good2: lr a,0
        ai $1D
        lnk
        lr 0,a
        dec 1
        bnz .again
        dec 2
        bnz .again
        dci RAM+$2010           ; the mirror
        li $96
        st
        dci RAM+$10
        cm
        bz .same
        lr a,s
        oi 2
        lr s,a
.same:  lis 4
        lr 2,a
        dci RAM
.blank: lis 0
        st
        dec 1
        bnz .blank
        dec 2
        bnz .blank

; ---- the picture ----
        li STICKSOFF
        outs 1
        dci OBJECTS             ; all of the chip's own RAM
        xdc
        dci REGS
        xdc
        li $90
        lr 1,a
.object: lm
        xdc
        st
        xdc
        dec 1
        bnz .object
        dci INVERT
        lis 0
        st
        dci PAPER
        lis 4                   ; blue
        st
        lisl 0
        li NORMAL
        lr s,a
        dci COMMAND
        st
        lis 0
        lr 0,a
        pi at
        dci t_title
        pi print
        lis 1
        lr 0,a
        pi at
        dci t_ram
        pi print
        lisl 1
        lr a,s
        ni 2
        pi verdict
        dci t_pad
        pi print
        lr a,s
        ni 1
        pi verdict

; ---- the interrupts: the video chip's at line 100, then the timer's, every 255 of its counts ----
        lis 2
        lr 0,a
        pi at
        dci t_loops
        pi print
        li hi(TIMED)
        out $0C
        li lo(TIMED)
        out $0D
        li $FF                  ; the timer stands
        out $0F
        lis 0                   ; the joysticks on: they hold the interrupt line otherwise
        outs 0
        outs 1
        lis 1
        out $0E
        dci IRQLINE
        li 100
        st
        dci COMMAND
        li NORMAL+8
        st
        pi count
        dci COMMAND
        li NORMAL
        st
        pi hex4
        dci t_time
        pi print
        li STICKSOFF
        outs 1
        lis 3
        out $0E
        lis 0
        out $0F
        pi count
        pi hex4
        lis 0
        out $0E

; ---- the sound: two bits, taken in when port 1's bit 4 rises ----
        li 60
        lr 0,a
        pi tone
        li 30
        lr 0,a
        pi tone
        li 15
        lr 0,a
        pi tone
        lis 0
        outs 0
        li STICKSOFF+$10
        outs 1
        li STICKSOFF
        outs 1

; ---- the picture's modes ----
        lisu 2
        lisl 0
        li NORMAL
        lr 0,a
        pi show
        li NORMAL+1
        lr 0,a
        pi show
        li NORMAL+$20
        lr 0,a
        pi show
        li NORMAL+$40
        lr 0,a
        pi show
        dci INVERT
        lis 7
        st
        li NORMAL
        lr 0,a
        pi show
        dci INVERT
        lis 0
        st
        lis 3
        lr 0,a
        pi at
        dci t_keys
        pi print
        lis 4
        lr 0,a
        pi at
        dci t_pots
        pi print

; ---- the keyboard and the joysticks, for ever ----
look:   pi refresh
        dci SEEN
        lis 1
        lr 1,a
.column: lr a,1
        outs 0
        pi keep
        lr a,1
        sl 1
        lr 1,a
        bnz .column
        lis 0                   ; the ninth
        outs 0
        xdc
        dci COMMAND
        li NORMAL-$10
        st
        xdc
        pi keep
        xdc
        dci COMMAND
        li NORMAL
        st
        xdc
        pi keep                 ; no column: the buttons
        lis 5                   ; the columns' digits
        lr 0,a
        pi at
        dci SEEN
        lis 9
        lr 7,a
        pi digits
        lis 6
        lr 0,a
        pi at
        dci SEEN+9
        lis 1
        lr 7,a
        pi digits

        pi refresh
        dci COMMAND
        li NORMAL+2             ; the joysticks' timer freezes the beam's place
        st
        dci POTS
        xdc
        lis 1
        lr 1,a
.pot:   lr a,1
        outs 0
        dci LINE                ; into the next line
        lm
        lr 6,a
.wait:  dci LINE
        lm
        xs 6
        bz .wait
        dci LINE
        lm
        com
        inc
        lr 6,a                  ; its number, negative
        lis 0
        outs 1                  ; at the end of this line the timer starts
.wait2: dci LINE
        lm
        as 6
        bz .wait2
        li STICKSOFF            ; and when it ends the line falls
        outs 1
.wait3: dci LINE
        lm
        as 6
        ci 9
        bnz .wait3
        dci FREEZEY
        lm
        as 6
        xdc
        st
        xdc
        lr a,1
        sl 1
        lr 1,a
        bnz .pot
        dci COMMAND
        li NORMAL
        st
        lis 7
        lr 0,a
        pi at
        dci POTS
        lis 8
        lr 7,a
        pi digits
        jmp look

; ---- interrupts: the vector's bit 7 is set for the video chip's ----
        org $0300
TIMED:  lr 6,a
        lr j,w
        lr a,8
        inc
        lr 8,a
        lr a,6
        lr w,j
        ei
        pop
        org TIMED+$80
        lr 6,a
        lr j,w
        lr a,8
        inc
        lr 8,a
        lr a,6
        lr w,j
        ei
        pop

; ---- the parts used above ----
; ten fields with the command 0
show:   lr k,p
        lr a,0
        lr s,a
        lr a,ku                 ; refresh uses K
        lr qu,a
        lr a,kl
        lr ql,a
        lis 10
        lr 7,a
.field: pi refresh
        dec 7
        bnz .field
        lr p0,q

; waits for the end of the field, and sets again what the chip has counted: where each object is read, and its height
refresh: lr k,p
.wait:  dci LINE
        lm
        ci 242
        bnz .wait
        dci OBJECTS
        xdc
        dci REGS
        xdc
        li 32
        lr 1,a
.first: lm
        xdc
        st
        xdc
        dec 1
        bnz .first
        dci OBJECTS+$30
        xdc
        dci REGS+$30
        xdc
        li 16
        lr 1,a
.second: lm
        xdc
        st
        xdc
        dec 1
        bnz .second
        lisu 2
        lisl 0
        dci COMMAND
        lr a,s
        st
        pk

; the rows of the columns chosen, added to the byte at DC0
keep:   ins 1
        ni 15
        om
        lr 6,a
        li $FF
        adc
        lr a,6
        st
        pop

; the 7 bytes at DC0 as a digit each
digits: lr k,p
        lr q,dc
.next:  lr dc,q
        lm
        lr q,dc
        lr 0,a
        pi digit
        dec 7
        bnz .next
        pk

; 1 and 0 count loops between two interrupts. An interrupt takes the place of the return address, so that is in K
count:  lr k,p
        lis 0
        lr 0,a
        lr 1,a
        lr a,8
        lr 7,a
        ei
.sync:  lr a,8
        xs 7
        bz .sync
        lr a,8
        lr 7,a
.loop:  lr a,0
        inc
        lr 0,a
        bnz .low
        lr a,1
        inc
        lr 1,a
.low:   lr a,8
        xs 7
        bz .loop
        di
        pk

; 200 steps of a sawtooth, 0 loops long each
tone:   li 200
        lr 1,a
.step:  lr a,1
        ni 3
        outs 0
        li STICKSOFF+$10
        outs 1
        li STICKSOFF
        outs 1
        lr a,0
        lr 6,a
.wait:  dec 6
        bnz .wait
        dec 1
        bnz .step
        pop

; the cursor to place 0 of PLACES
at:     dci PLACES
        lr a,0
        sl 1
        sl 1
        adc
        lm
        lr 2,a
        lm
        lr 3,a
        lm
        lr 4,a
        lm
        lr 5,a
        pop

; GOOD if Z was set before, else FAULT. PI changes A, but no flags
verdict: bz .good
        dci t_fault
        br print
.good:  dci t_good
; DC0's text, up to a 0
print:  lr k,p
        lr q,dc
.next:  lr dc,q
        lm
        lr q,dc
        ci 0
        bz .end
        lr 0,a
        pi putc
        br .next
.end:   pk

; the numbers 1 and 0 in hexadecimal
hex4:   lr k,p
        lr a,0
        lr 6,a
        lr a,1
        lr 7,a
        sr 4
        lr 0,a
        pi digit
        lr a,7
        lr 0,a
        pi digit
        lr a,6
        sr 4
        lr 0,a
        pi digit
        lr a,6
        lr 0,a
        pi digit
        pk

digit:  lr a,0
        ni 15
        ai '0'
        ci '9'
        bp .figure
        ai 7
.figure: lr 0,a
; the character 0 at the cursor
putc:   lr a,4
        lr hu,a
        lr a,5
        lr hl,a
        lr dc,h
        lr a,0
        st
        lr h,dc
        lr a,hu
        lr 4,a
        lr a,hl
        lr 5,a
        lr a,2
        lr hu,a
        lr a,3
        lr hl,a
        lr dc,h
        xdc
        lr a,0
        ai $E0                  ; the letters start at the space
        lr hu,a
        sl 1
        sl 1
        sl 1
        lr hl,a
        lr a,hu
        sr 4
        sr 1
        ai hi(font)
        lr hu,a
        lr dc,h
        lis 8
        lr 1,a
.row:   lm
        xdc
        st
        li 19
        adc
        xdc
        dec 1
        bnz .row
        lr a,3
        inc
        lr 3,a
        bnz .same
        lr a,2
        inc
        lr 2,a
.same:  pop

; places for `at`: in the picture and in TEXT
PLACES: dwbe RAM,TEXT
        dwbe RAM+160,TEXT+20
        dwbe RAM+320,TEXT+40
        dwbe RAM+480,TEXT+60
        dwbe RAM+640,TEXT+80
        dwbe RAM+485,TEXT+65
        dwbe RAM+499,TEXT+79
        dwbe RAM+645,TEXT+85

; the video chip's RAM: sixteen objects, the last of which is never reached
OBJECTS:
        db 0,160,64,224,128
        db lo(BARS),lo(BARS),lo(BARS),lo(BARS),lo(BARS),lo(BARS),lo(BARS),lo(BARS)
        db lo(font+8*33-$2000),lo(font+8*8-$2000),0
        ; the address's high part, and the colour: $80 red, $40 green, $20 blue
        db $EC,$CC,$ED,$6D,$EE
        db $00+hi(BARS),$20+hi(BARS),$40+hi(BARS),$60+hi(BARS),$80+hi(BARS),$A0+hi(BARS),$C0+hi(BARS),$E0+hi(BARS)
        db $C0+hi(font+8*33-$2000),$A0+hi(font+8*8-$2000),0
        ; bytes across, $40 for the brighter colours, $80 for one byte all the way
        db 20|$40,20|$40,20|$40,20|$40,20|$40
        db $82,$82,$82,$82,$C2,$C2,$C2,$C2,8|$40,$81,1
        db 8,8,8,8,8,24,24,24,24,24,24,24,24,40,30,1
        db 14,14,14,14,14,14,58,102,146,14,58,102,146,20,120,0
        ; the lines they start at, for the two lists
        db 60,76,92,108,124,2,2,2,2,28,28,28,28,180,170,255
        db 30,46,62,78,94,112,112,112,112,138,138,138,138,170,180,255
        db 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,$8F
        db 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,$8F

t_title: db "VITRINE VIDEOBRAIN",0
t_ram:  db "RAM ",0
t_pad:  db " PAD ",0
t_loops: db "LOOPS ",0
t_time: db " TIME ",0
t_keys: db "KEYS           BUT ",0
t_pots: db "POTS          DONE",0
t_good: db "GOOD",0
t_fault: db "FAULT",0

        org $2000
        include "../common/font.asm"
        ds 40,$FF
