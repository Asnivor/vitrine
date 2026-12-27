; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the MULTI 8, 8K four times over. It tests the RAM, also under the ROM, and the four planes; shows 80 and
; 40 columns, the text's attributes and the planes with and without the palette; counts loops between the timer's two
; interrupts and between fields; looks at the kanji ROM; plays the AY-3-8912 and the bell; and shows the code of every key.
        cpu z80
KEYCODE equ $00
KEYNEW  equ $01
AYREG   equ $18
AYDATA  equ $19
AYIN    equ $1A
CRTC    equ $1C
SERIAL  equ $21
TIMER   equ $24
LOOK    equ $28                 ; bit 5 while the field's sync lasts, 6 low with a kanji ROM
VIEW    equ $29                 ; bits 0-2 planes in white, 6 for 80 columns, 7 for white text
MAP     equ $2A                 ; bits 0-3 low for a plane at 8000 and 4 to have them, 5 for RAM at 0000
PIC     equ $2C
PALETTE equ $30
KANJI   equ $40
FAR_PORT equ MAP
FAR_ROM equ $0F
FAR_RUN equ $C800
VARS    equ $C000
REPORT  equ $C100
STACK   equ $C800
SCREEN  equ $8000
PITCH   equ 80
COLUMNS equ 80
ROWS    equ 25
TEXT    equ $17                 ; the map with the text's plane
AYPORTS equ $40
FIELD   equ 1

        org $0000
        di
        ld a,$90
        out (MAP+1),a
        ld a,FAR_ROM
        out (MAP),a
        ld d,$80
        ld c,$80
        ld ix,tested
        jp ram_test

        org $0054               ; the controller's calls: the timer's first channel, and the one that it feeds
        jp first
        org $0058
        jp second

        org $0066
        retn

first:  push af
        push hl
        ld hl,TICKS
.count: inc (hl)
        ld a,$20
        out (PIC),a
        pop hl
        pop af
        ei
        ret
second: push af
        push hl
        ld hl,TICKS
        jr first.count

tested: ld sp,STACK
        push de
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,crtc
        ld c,0
.crtc:  ld a,c
        out (CRTC),a
        ld a,(hl)
        out (CRTC+1),a
        inc hl
        inc c
        ld a,c
        cp 16
        jr nz,.crtc
        ld a,$47
        out (VIEW),a
        ld a,$20                ; the other half of the RAM, from up there
        ld d,0
        ld c,$80
        call far_test
        push af
        call planes
        push af

        ld hl,t_title
        call print
        pop hl
        pop bc
        pop de
        push hl
        ld a,e
        or b
        call verdict
        ld hl,t_planes
        call print
        pop af
        or a
        call verdict

        ld a,$56                ; the controller: calls every 4 bytes from 0040, and it's the only one
        out (PIC),a
        xor a
        out (PIC+1),a
        ld a,$DF                ; IR5
        out (PIC+1),a
        ld a,$76
        out (TIMER+3),a
        ld hl,33280             ; a sixtieth of a second
        ld a,l
        out (TIMER+1),a
        ld a,h
        out (TIMER+1),a
        ld a,$B6
        out (TIMER+3),a
        ld a,6
        out (TIMER+2),a
        xor a
        out (TIMER+2),a
        im 0
        ei
        ld hl,t_loops
        call print
        call count_loops
        ld hl,t_field
        call print
        call count_field
        ld hl,t_second
        call print
        di
        ld a,$BF                ; IR6, a tenth of a second
        out (PIC+1),a
        ei
        call count_loops
        di
        ld a,$DF
        out (PIC+1),a
        ei
        ld hl,t_serial
        call print
        in a,(SERIAL)
        call hex
        ld hl,t_kanji
        call print
        in a,(LOOK)
        and $40
        ld hl,t_none
        jr nz,.kanji
        ld hl,$0084             ; our letter A, as a character of 16 rows
        ld c,l
        ld a,c
        out (KANJI),a
        ld a,h
        out (KANJI+1),a
        in a,(KANJI)
        call hex
        in a,(KANJI+1)
        call hex
        jr .sound
.kanji: call print
.sound: ld hl,t_sound
        call print
        call ay_check
        call verdict
        call attributes
        call bars
        ld hl,ay_song
        call ay_play
        ld a,$08                ; the bell
        ld e,14
        call ay_write
        ld b,10
        call wait
        xor a
        call ay_write
        ld hl,.views
        ld c,6
.view:  ld a,(hl)
        out (VIEW),a
        inc hl
        ld b,8
        call wait
        dec c
        jr nz,.view
        ld hl,t_done
        call print

.keys:  in a,(KEYNEW)
        ld c,a
        rrca
        jr nc,.keys
        in a,(KEYCODE)
        call hex
        ld a,c
        and $C0                 ; Shift, and a function key
        rlca
        rlca
        add a,' '
        call putc
        jr .keys
.views: db $07,$41,$42,$84,$C7,$40

; Fills the planes with a value of their own and looks at them: A = 0 if they are good, and they are empty after it
planes: ld bc,$0400             ; four to fill, no fault
        ld d,$1E                ; the select bits of the first
.fill:  ld hl,$8000
        ld a,d
        out (MAP),a
.store: call .value
        ld (hl),a
        inc hl
        bit 6,h
        jr z,.store
        call .next
        djnz .fill
        ld b,4
.look:  ld hl,$8000
        ld a,d
        out (MAP),a
.check: call .value
        cp (hl)
        jr z,.good
        ld c,1
.good:  inc hl
        bit 6,h
        jr z,.check
        call .next
        djnz .look
        ld a,$10                ; all four at once
        out (MAP),a
        ld hl,$8000
.clear: ld (hl),0
        inc hl
        bit 6,h
        jr z,.clear
        ld a,FAR_ROM
        out (MAP),a
        ld a,c
        ret
.value: ld a,h
        rlca
        rlca
        xor l
        xor d
        ret
.next:  ld a,d                  ; the bit that is low moves up, and from the last one back
        and $0F
        rlca
        bit 4,a
        jr z,.back
        res 4,a
        set 0,a
.back:  or $10
        ld d,a
        ret

; Rows of the attributes: colours, blinking, reversed, hidden
attributes:
        ld a,TEXT
        out (MAP),a
        ld hl,SCREEN+PITCH*17
        ld c,64
.next:  ld a,c
        add a,31
        ld (hl),a
        set 3,h
        ld a,c
        dec a
        cpl
        and $3F
        ld (hl),a
        res 3,h
        inc hl
        dec c
        jr nz,.next
        ld a,FAR_ROM
        out (MAP),a
        ret

; Eight bars of the planes in the lower half
bars:   ld hl,$8000+PITCH*8*18
        ld b,56
.line:  ld c,0
.byte:  ld a,c
        rrca
        rrca
        rrca
        and 7
        ld d,a                  ; the bar's number
        ld e,$1E
.plane: ld a,e
        out (MAP),a
        rr d
        sbc a,a
        bit 2,b                 ; every other four lines in dots
        jr z,.plain
        and $CC
.plain: ld (hl),a
        ld a,e
        rlca
        or 1
        and $0F
        or $10
        ld e,a
        cp $17
        jr nz,.plane
        inc hl
        inc c
        ld a,c
        cp PITCH
        jr nz,.byte
        djnz .line
        ld a,FAR_ROM
        out (MAP),a
        ld c,PALETTE            ; colours 0 to 6 as they are, and white is black
        xor a
.colour:
        out (c),a
        inc c
        inc a
        cp 7
        jr nz,.colour
        xor a
        out (c),a
        ret

; Loops of 35 T-states from one field's sync to the next
count_field:
.high:  in a,(LOOK)
        and $20
        jr z,.high
.low:   in a,(LOOK)
        and $20
        jr nz,.low
        ld hl,0
.first: inc hl
        in a,(LOOK)
        and $20
        jr z,.first
.second:
        inc hl
        in a,(LOOK)
        and $20
        jr nz,.second
        jp hex16

cell:   push af
        ld a,TEXT
        out (MAP),a
        pop af
        ld (hl),a
        set 3,h
        ld (hl),7
        res 3,h
        ld a,FAR_ROM
        out (MAP),a
        ret

ay_write:
        push af
        ld a,e
        out (AYREG),a
        pop af
        out (AYDATA),a
        ret
ay_read:
        ld a,e
        out (AYREG),a
        in a,(AYIN)
        ret

crtc:   db 111,80,90,$08,31,4,25,26,0,7,$20,0,0,0,0,0
t_title: db "VITRINE TESTS THE MULTI 8",13,"RAM 64K ",0
t_planes: db 13,"PLANES ",0
t_loops: db 13,"LOOPS A TICK ",0
t_field: db " A FIELD ",0
t_second: db " A SLOW TICK ",0
t_serial: db 13,"SERIAL ",0
t_kanji: db 13,"KANJI ",0
t_sound: db 13,"SOUND ",0
t_done: db " DONE",13,0
        include "../common/z80_ram_test.asm"
        include "../common/z80_far.asm"
        include "../common/z80_report.asm"
        include "../common/z80_wait.asm"
        include "../common/z80_text.asm"
        include "../common/z80_ay.asm"
read_line: ret                  ; keys_look isn't used: the keyboard sends codes
at_line equ read_line
key_wanted equ REPORT
KEYLINES equ 1
