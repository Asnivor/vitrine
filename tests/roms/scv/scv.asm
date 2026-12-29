; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Super Cassette Vision's own test ROM, in the place of its processor's 4K. It tests the processor's RAM and the picture's,
; the cartridge and its RAM, counts milliseconds by the processor's timer in 60 pictures, has the sound chip play and answer,
; draws sprites of each kind over blocks of colour, and then waits for each contact of the sticks and keys.
        cpu upd7801
SCREEN  equ $3000               ; 32 a row; the columns 3 to 26 and the rows 2 to 14 are seen whole
SPRITES equ $3200
MODE    equ $3400
SOUND   equ $3600
FAULTS  equ $FF80               ; 1 the processor's RAM, 2 the picture's
FRAMES  equ $FF81
MILLIS  equ $FF82               ; low, high
SEEN    equ $FF84               ; a byte for each line
COUNT   equ $FF8C
LEFT    equ $FF8D
PAUSED  equ $FF8E
CARTRAM equ $FF8F

        org $0000
        jmp start
        org $0008               ; the timer
        jmp tick
        org $0010               ; the sound chip
        ei
        reti
        org $0020               ; the picture is over
        jmp frame
        org $0040
        ei
        reti

        org $00C0
; The text at HL to DE, up to a nought
print:  ldax h+
        nei a,0
        ret
        stax d+
        jr print
; A as two digits to DE
hex:    push va
        slr a
        slr a
        slr a
        slr a
        call .digit
        pop va
        ani a,$0F
.digit: lti a,10
        adi a,7
        adi a,$30
        stax d+
        ret

tick:   push va
        ldaw MILLIS
        adi a,1
        staw MILLIS
        ldaw MILLIS+1
        aci a,0
        staw MILLIS+1
        pop va
        ei
        reti
frame:  push va
        inrw FRAMES
        nop
        pop va
        ei
        reti

start:  mvi v,$FF
        mvi a,$FF
        mov mb,a                ; port B is read
        mvi a,$93
        mov mc,a
        mvi a,$FF
        mov pa,a
        mvi a,0
        mov pc,a                ; the sound chip stands still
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
        lxi sp,$0000
        lxi h,$2000             ; the picture's
.write: mov a,h
        xra a,l
        stax h+
        mov a,h
        eqi a,$34
        jr .write
        lxi h,$2000
.read:  mov a,h
        xra a,l
        eqax h+
        mvi b,2
        mov a,h
        eqi a,$34
        jr .read
        mov a,b
        staw FAULTS
        lxi h,$2000             ; and all clear
.clear: mvi a,0
        stax h+
        mov a,h
        eqi a,$34
        jr .clear
        lxi h,FRAMES
.zero:  mvi a,0
        stax h+
        mov a,l
        eqi a,$90
        jr .zero

        lxi h,data_modes            ; text above row 11, blocks of colour under it, sprites with two colours
        lxi d,MODE
        mvi c,3
        block
        lxi d,SCREEN+2*32+4
        lxi h,text_title
        call print
        lxi d,SCREEN+3*32+4
        lxi h,text_good
        ldaw FAULTS
        nei a,0
        jr .fine
        lxi h,text_fault
.fine:  call print
        lxi d,SCREEN+4*32+4
        call cartridge
        lxi d,SCREEN+5*32+4
        call cartridge_ram
        call blocks
        call sprites

        mvi a,249               ; a millisecond: 250 times 8 states
        mov tm0,a
        mvi a,0
        mov tm1,a
        mvi a,$31               ; the timer, the sound chip and the picture, by its rise
        mov mk,a
        ei
        nop                     ; a picture that was over before comes now
        nop
        ldaw FRAMES
        mov b,a
.begin: ldaw FRAMES
        nea a,b
        jr .begin
        stm
        mvi a,0
        staw MILLIS
        staw MILLIS+1
        staw FRAMES
.sixty: gtiw FRAMES,59
        jr .sixty
        di
        ldaw MILLIS+1
        mov b,a
        ldaw MILLIS
        mov c,a
        ei
        lxi d,SCREEN+6*32+4
        lxi h,text_time
        call print
        mov a,b
        call hex
        mov a,c
        call hex

        mvi a,$37               ; the sound chip's interrupt is only looked at, and the timer's not at all
        mov mk,a
        mvi a,$08               ; the sound chip runs
        mov pc,a
        mvi a,5
        call wait
        lxi d,SCREEN+7*32+4
        lxi h,text_sound
        call print
        lxi h,data_tones
.tone:  ldax h+
        mov b,a
        skit f1                 ; forget what was
        nop
        mov a,b
        mov [SOUND],a
        mvi a,12
        call wait
        mvi a,'-'
        skit f1
        jr .silent
        mvi a,'+'
.silent: stax d+
        mov a,b
        eqi a,0
        jr .tone
        lxi d,SCREEN+8*32+4
        lxi h,text_keys
        call print

; Each contact, once
keys:   lxi h,SEEN
        mvi b,$FE
.line:  mov a,b
        mov pa,a
        mov a,pb
        xri a,$FF
        orax h
        stax h+
        mov a,b
        sll a
        ori a,1
        mov b,a
        eqi a,$FF
        jr .line
        mov a,pc
        ani a,1
        nei a,1
        jr .up
        mvi a,1
        staw PAUSED
.up:    lxi d,SCREEN+9*32+4
        lxi h,SEEN
.show:  ldax h+
        push h
        call hex
        pop h
        mov a,l
        eqi a,COUNT&$FF
        jr .show
        ldaw PAUSED
        nei a,1
        jr .paused
        jmp keys
.paused: lxi h,SEEN
        lxi d,data_all
.compare: ldax d+
        eqax h+
        jmp keys
        mov a,l
        eqi a,COUNT&$FF
        jr .compare
        lxi d,SCREEN+10*32+4
        lxi h,text_done
        call print
.stop:  jr .stop

data_modes: db $73,$F1,$B0,$F2
text_title: db "SUPER CASSETTE VISION",0
text_good:  db "MEMORY GOOD",0
text_fault: db "MEMORY FAULT",0
text_time:  db "MS IN 60 FRAMES ",0
text_sound: db "SOUND ",0
text_keys:  db "PRESS EVERY KEY",0
text_done:  db "ALL KEYS SEEN",0
data_tones: db $FF,$C0,$80,$60,$38,$1C,$0E,0
data_all:   db $3F,$3F,$C0,$C0,$C0,$C0,$C0,$C0

; A pictures
wait:   staw LEFT
        mvi a,0
        staw FRAMES
.more:  ldaw FRAMES
        eqaw LEFT
        jr .more
        ret

cartridge:
        lxi h,$8000
        push d
        lxi d,.name
.next:  ldax d+
        nei a,0
        jr .found
        eqax h+
        jr .none
        jr .next
.none:  pop d
        lxi h,.missing
        jmp print
.found: pop d
        jmp $8004
.name:  db "SCV8",0
.missing: db "NO CARTRIDGE",0

; 8K at E000 behind port C's bit 5, or 4K at F000 behind bit 6
cartridge_ram:
        mvi a,$20
        mov pc,a
        lxi h,$E000
        call .test
        jr .four
        lxi h,.eight
        jr .say
.four:  mvi a,$40
        mov pc,a
        lxi h,$F000
        call .test
        jr .neither
        lxi h,.half
        jr .say
.neither: lxi h,.no
.say:   mvi a,0
        mov pc,a
        jmp print
; Skips if there is RAM from HL to FF7F
.test:  push h
.put:   mov a,h
        xra a,l
        stax h+
        mov a,l
        eqi a,$80
        jr .put
        mov a,h
        eqi a,$FF
        jr .put
        pop h
.get:   mov a,h
        xra a,l
        eqax h+
        ret
        mov a,l
        eqi a,$80
        jr .get
        mov a,h
        eqi a,$FF
        jr .get
        rets
.eight: db "8K OF RAM IN IT",0
.half:  db "4K OF RAM IN IT",0
.no:    db "NO RAM IN IT",0

; Every pair of colours on the rows from 11 on
blocks: lxi d,SCREEN+11*32
        mvi c,0
.next:  mov a,c
        stax d+
        inr c
        nop
        mov a,c
        eqi a,5*32
        jr .next
        ret

; Two patterns of a frame with a cross in it, and the sprites of the table
sprites: lxi d,$2000
.copy:  lxi h,.pattern
        mvi c,31
        block
        mov a,d
        eqi a,$22               ; the first 16 patterns the same but for a corner that tells them apart
        jr .copy
        lxi d,$2000
        mvi c,0
.mark:  mov a,c
        stax d
        mov a,e
        adi a,$20
        mov e,a
        mov a,d
        aci a,0
        mov d,a
        mov a,c
        adi a,$11
        mov c,a
        sknc
        jr .marked
        jr .mark
.marked: lxi h,.table
        lxi d,SPRITES
        mvi c,.first_end-.table-1
        block
        lxi d,SPRITES+32*4      ; those with two colours
        mvi c,.table_end-.first_end-1
        block
        ret
.pattern:
        db $FF,$FF,$FF,$FF, $8C,$00,$00,$31, $83,$00,$00,$C1, $80,$C0,$03,$01
        db $80,$3C,$3C,$01, $80,$0F,$F0,$01, $80,$30,$0C,$01, $FF,$FF,$FF,$FF
.table: db 176,$0F,40,0         ; plain
        db 176,$24,60,1         ; without its first four lines
        db 177,$0C,80,2         ; tall
        db 177,$08,101,4        ; and wide
        db 176,$06,141,6        ; only wide
        db 176,$0A,180,$80      ; the left half
        db 176,$0B,205,$80      ; the right
        db 200,$09,40,$C0       ; the upper half
        db 201,$05,60,$C0       ; the lower
        db 201,$07,81,$C0       ; a quarter
        db 0,$0F,100,0          ; none
        db 200,$00,120,0        ; and none
.first_end:
        db 205,$0F,146,2        ; a second pattern, but no size to say so
        db 205,$0F,167,2        ; two colours
        db 205,$0C,186,2
.table_end:
        ds $1000-$,$FF
