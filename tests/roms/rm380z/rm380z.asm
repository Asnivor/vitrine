; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Research Machines 380Z, in the place of COS 4.0 or 3.4: the same 4K for both, and in the
; same file VDU-80's characters, the SN74S262's for VDU-40, and the marks that stand in COS 4.0's two small ROMs.
; It tests the RAM and the graphics board's; steps eight instructions to the front panel's interrupt; counts loops, the
; tape counter and the 1200 Hz clock over a frame; reads the timer and the disk controller; shows the attributes, every
; character and 128 of its own; sounds the speaker; draws colours with the graphics board; and shows what keys send.
; A key held at the start asks for another picture: 1 and 2 for 16 colours (page 0, page 1), 3 for 40 columns, 4 for the
; text scrolled by three rows, 5 for one line of each character all the way down, 6 for the graphics without text.
        cpu z80
HRG     equ $FB00               ; written: 3, $A3 or $C3 the mode, 4 its memory at $F000; bits 0 and 1 falling: a colour
PAGE    equ $FB01
PORT0   equ $FBFC               ; written: see the bits below. Read: the key's code
COUNTER equ $FBFD               ; COS 4.0: scroll, $40 the speaker, $80 text off; a character's dots. 3.4: the counter
PORT1   equ $FBFE               ; written: the text's rows, a character. Read: the blankings and the tape
KEYREADY equ $01
STEPOFF equ $02
OPEN    equ $04
DRAWN   equ $08
SMOOTH  equ $10
EIGHTY  equ $20
ATTRIB  equ $40
RAMIN   equ $80

STACK   equ $FB00
VARS    equ $FC00
CONTROL equ VARS                ; port 0 as it is now
WIDTH   equ VARS+1
ROW     equ VARS+2
COLUMN  equ VARS+3
ATTR    equ VARS+4
KEY     equ VARS+5
OLD     equ VARS+6              ; 1 for COS 3.4's boards
HAS_HRG equ VARS+7
MODE    equ VARS+8
F_RAM   equ VARS+9
F_ROM   equ VARS+10
STEPS   equ VARS+11

; ---- the characters: VDU-80's 128 ----
        org $D000
        include "../common/font16.asm"

; ---- the SN74S262's: ten lines each, dots from bit 6 to bit 2 ----
        org $D800
        db $00,$7C,$40,$40,$40,$40,$40,$7C,$00,$00 ; 0
        db $00,$7C,$40,$40,$40,$48,$40,$7C,$00,$00 ; 1
        db $00,$7C,$40,$40,$40,$60,$40,$7C,$00,$00 ; 2
        db $00,$7C,$40,$40,$40,$68,$40,$7C,$00,$00 ; 3
        db $00,$7C,$40,$40,$48,$40,$40,$7C,$00,$00 ; 4
        db $00,$7C,$40,$40,$48,$48,$40,$7C,$00,$00 ; 5
        db $00,$7C,$40,$40,$48,$60,$40,$7C,$00,$00 ; 6
        db $00,$7C,$40,$40,$48,$68,$40,$7C,$00,$00 ; 7
        db $00,$7C,$40,$40,$60,$40,$40,$7C,$00,$00 ; 8
        db $00,$7C,$40,$40,$60,$48,$40,$7C,$00,$00 ; 9
        db $00,$7C,$40,$40,$60,$60,$40,$7C,$00,$00 ; 10
        db $00,$7C,$40,$40,$60,$68,$40,$7C,$00,$00 ; 11
        db $00,$7C,$40,$40,$68,$40,$40,$7C,$00,$00 ; 12
        db $00,$7C,$40,$40,$68,$48,$40,$7C,$00,$00 ; 13
        db $00,$7C,$40,$40,$68,$60,$40,$7C,$00,$00 ; 14
        db $00,$7C,$40,$40,$68,$68,$40,$7C,$00,$00 ; 15
        db $00,$7C,$40,$48,$40,$40,$40,$7C,$00,$00 ; 16
        db $00,$7C,$40,$48,$40,$48,$40,$7C,$00,$00 ; 17
        db $00,$7C,$40,$48,$40,$60,$40,$7C,$00,$00 ; 18
        db $00,$7C,$40,$48,$40,$68,$40,$7C,$00,$00 ; 19
        db $00,$7C,$40,$48,$48,$40,$40,$7C,$00,$00 ; 20
        db $00,$7C,$40,$48,$48,$48,$40,$7C,$00,$00 ; 21
        db $00,$7C,$40,$48,$48,$60,$40,$7C,$00,$00 ; 22
        db $00,$7C,$40,$48,$48,$68,$40,$7C,$00,$00 ; 23
        db $00,$7C,$40,$48,$60,$40,$40,$7C,$00,$00 ; 24
        db $00,$7C,$40,$48,$60,$48,$40,$7C,$00,$00 ; 25
        db $00,$7C,$40,$48,$60,$60,$40,$7C,$00,$00 ; 26
        db $00,$7C,$40,$48,$60,$68,$40,$7C,$00,$00 ; 27
        db $00,$7C,$40,$48,$68,$40,$40,$7C,$00,$00 ; 28
        db $00,$7C,$40,$48,$68,$48,$40,$7C,$00,$00 ; 29
        db $00,$7C,$40,$48,$68,$60,$40,$7C,$00,$00 ; 30
        db $00,$7C,$40,$48,$68,$68,$40,$7C,$00,$00 ; 31
        db $00,$00,$00,$00,$00,$00,$00,$00,$00,$00 ; 32
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00 ; 33
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00 ; 34
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00 ; 35
        db $00,$10,$3C,$50,$38,$14,$78,$10,$00,$00 ; 36
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00 ; 37
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00 ; 38
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00 ; 39
        db $00,$08,$10,$20,$20,$20,$10,$08,$00,$00 ; 40
        db $00,$20,$10,$08,$08,$08,$10,$20,$00,$00 ; 41
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00 ; 42
        db $00,$00,$10,$10,$7C,$10,$10,$00,$00,$00 ; 43
        db $00,$00,$00,$00,$00,$30,$10,$20,$00,$00 ; 44
        db $00,$00,$00,$00,$7C,$00,$00,$00,$00,$00 ; 45
        db $00,$00,$00,$00,$00,$00,$30,$30,$00,$00 ; 46
        db $00,$04,$04,$08,$10,$20,$40,$40,$00,$00 ; 47
        db $00,$38,$44,$4C,$54,$64,$44,$38,$00,$00 ; 48
        db $00,$10,$30,$10,$10,$10,$10,$38,$00,$00 ; 49
        db $00,$38,$44,$04,$18,$20,$40,$7C,$00,$00 ; 50
        db $00,$78,$04,$04,$38,$04,$04,$78,$00,$00 ; 51
        db $00,$08,$18,$28,$48,$7C,$08,$08,$00,$00 ; 52
        db $00,$7C,$40,$78,$04,$04,$44,$38,$00,$00 ; 53
        db $00,$18,$20,$40,$78,$44,$44,$38,$00,$00 ; 54
        db $00,$7C,$04,$08,$10,$20,$20,$20,$00,$00 ; 55
        db $00,$38,$44,$44,$38,$44,$44,$38,$00,$00 ; 56
        db $00,$38,$44,$44,$3C,$04,$08,$30,$00,$00 ; 57
        db $00,$00,$30,$30,$00,$30,$30,$00,$00,$00 ; 58
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00 ; 59
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00 ; 60
        db $00,$00,$00,$7C,$00,$7C,$00,$00,$00,$00 ; 61
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00 ; 62
        db $00,$38,$44,$04,$18,$10,$00,$10,$00,$00 ; 63
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00 ; 64
        db $00,$38,$44,$44,$7C,$44,$44,$44,$00,$00 ; 65
        db $00,$78,$44,$44,$78,$44,$44,$78,$00,$00 ; 66
        db $00,$38,$44,$40,$40,$40,$44,$38,$00,$00 ; 67
        db $00,$78,$44,$44,$44,$44,$44,$78,$00,$00 ; 68
        db $00,$7C,$40,$40,$78,$40,$40,$7C,$00,$00 ; 69
        db $00,$7C,$40,$40,$78,$40,$40,$40,$00,$00 ; 70
        db $00,$38,$44,$40,$5C,$44,$44,$38,$00,$00 ; 71
        db $00,$44,$44,$44,$7C,$44,$44,$44,$00,$00 ; 72
        db $00,$38,$10,$10,$10,$10,$10,$38,$00,$00 ; 73
        db $00,$1C,$08,$08,$08,$08,$48,$30,$00,$00 ; 74
        db $00,$44,$48,$50,$60,$50,$48,$44,$00,$00 ; 75
        db $00,$40,$40,$40,$40,$40,$40,$7C,$00,$00 ; 76
        db $00,$44,$6C,$54,$54,$44,$44,$44,$00,$00 ; 77
        db $00,$44,$64,$54,$4C,$44,$44,$44,$00,$00 ; 78
        db $00,$38,$44,$44,$44,$44,$44,$38,$00,$00 ; 79
        db $00,$78,$44,$44,$78,$40,$40,$40,$00,$00 ; 80
        db $00,$38,$44,$44,$44,$54,$48,$34,$00,$00 ; 81
        db $00,$78,$44,$44,$78,$50,$48,$44,$00,$00 ; 82
        db $00,$3C,$40,$40,$38,$04,$04,$78,$00,$00 ; 83
        db $00,$7C,$10,$10,$10,$10,$10,$10,$00,$00 ; 84
        db $00,$44,$44,$44,$44,$44,$44,$38,$00,$00 ; 85
        db $00,$44,$44,$44,$44,$44,$28,$10,$00,$00 ; 86
        db $00,$44,$44,$44,$54,$54,$6C,$44,$00,$00 ; 87
        db $00,$44,$44,$28,$10,$28,$44,$44,$00,$00 ; 88
        db $00,$44,$44,$28,$10,$10,$10,$10,$00,$00 ; 89
        db $00,$7C,$04,$08,$10,$20,$40,$7C,$00,$00 ; 90
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00 ; 91
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00 ; 92
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00 ; 93
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00 ; 94
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00 ; 95
        db $00,$7C,$48,$60,$40,$40,$40,$7C,$00,$00 ; 96
        db $00,$7C,$48,$60,$40,$48,$40,$7C,$00,$00 ; 97
        db $00,$7C,$48,$60,$40,$60,$40,$7C,$00,$00 ; 98
        db $00,$7C,$48,$60,$40,$68,$40,$7C,$00,$00 ; 99
        db $00,$7C,$48,$60,$48,$40,$40,$7C,$00,$00 ; 100
        db $00,$7C,$48,$60,$48,$48,$40,$7C,$00,$00 ; 101
        db $00,$7C,$48,$60,$48,$60,$40,$7C,$00,$00 ; 102
        db $00,$7C,$48,$60,$48,$68,$40,$7C,$00,$00 ; 103
        db $00,$7C,$48,$60,$60,$40,$40,$7C,$00,$00 ; 104
        db $00,$7C,$48,$60,$60,$48,$40,$7C,$00,$00 ; 105
        db $00,$7C,$48,$60,$60,$60,$40,$7C,$00,$00 ; 106
        db $00,$7C,$48,$60,$60,$68,$40,$7C,$00,$00 ; 107
        db $00,$7C,$48,$60,$68,$40,$40,$7C,$00,$00 ; 108
        db $00,$7C,$48,$60,$68,$48,$40,$7C,$00,$00 ; 109
        db $00,$7C,$48,$60,$68,$60,$40,$7C,$00,$00 ; 110
        db $00,$7C,$48,$60,$68,$68,$40,$7C,$00,$00 ; 111
        db $00,$7C,$48,$68,$40,$40,$40,$7C,$00,$00 ; 112
        db $00,$7C,$48,$68,$40,$48,$40,$7C,$00,$00 ; 113
        db $00,$7C,$48,$68,$40,$60,$40,$7C,$00,$00 ; 114
        db $00,$7C,$48,$68,$40,$68,$40,$7C,$00,$00 ; 115
        db $00,$7C,$48,$68,$48,$40,$40,$7C,$00,$00 ; 116
        db $00,$7C,$48,$68,$48,$48,$40,$7C,$00,$00 ; 117
        db $00,$7C,$48,$68,$48,$60,$40,$7C,$00,$00 ; 118
        db $00,$7C,$48,$68,$48,$68,$40,$7C,$00,$00 ; 119
        db $00,$7C,$48,$68,$60,$40,$40,$7C,$00,$00 ; 120
        db $00,$7C,$48,$68,$60,$48,$40,$7C,$00,$00 ; 121
        db $00,$7C,$48,$68,$60,$60,$40,$7C,$00,$00 ; 122
        db $00,$7C,$48,$68,$60,$68,$40,$7C,$00,$00 ; 123
        db $00,$7C,$48,$68,$68,$40,$40,$7C,$00,$00 ; 124
        db $00,$7C,$48,$68,$68,$48,$40,$7C,$00,$00 ; 125
        db $00,$7C,$48,$68,$68,$60,$40,$7C,$00,$00 ; 126
        db $00,$7C,$48,$68,$68,$68,$40,$7C,$00,$00 ; 127

; ---- COS 4.0's small ROM at $1C00 ----
        org $DE00
        db $D1
        org $DFFF
        db $D2

        org $E000
        ld a,KEYREADY+STEPOFF   ; before the eighth instruction, which would be interrupted
        ld (PORT0),a
        jp start
start:  ld hl,$FC00
        ld de,$0400
        exx
        ld hl,$FC00
        ld de,$0400
        ld ix,high_done
        jp ramtest
high_done:
        ld c,a
        ld hl,$FA00
        ld de,$0100
        exx
        ld hl,$FA00
        ld de,$0100
        ld ix,higher_done
        jp ramtest
higher_done:                    ; C is still what it was: the test uses only the other set's B
        ld sp,STACK
        or c
        ld (F_RAM),a
        ld a,(PORT0)            ; a key that is held
        ld (KEY),a

; ---- the small ROMs, of COS 4.0's boards ----
        ld c,0
        ld b,1
        ld a,($F600)
        cp $FF
        jr z,.boards
        ld b,0
        cp $D3
        call nz,fault
        ld a,($F9FF)
        cp $D4
        call nz,fault
        ld a,($1C00)
        cp $D1
        call nz,fault
        ld a,($1DFF)
        cp $D2
        call nz,fault
        ld hl,(0)               ; and the large one at both of its places
        ld de,($E000)
        or a
        sbc hl,de
        call nz,fault
.boards:
        ld a,b
        ld (OLD),a
        ld a,c
        ld (F_ROM),a

; ---- 80 columns but for VDU-40 and for key 3; VDU-40's bits are its recorder's relays, open ----
        ld a,(KEY)
        ld (MODE),a
        ld hl,40*256+RAMIN+STEPOFF+KEYREADY
        cp '3'
        jr z,.columns
        ld h,80
        set 5,l
        ld a,b
        or a
        jr z,.columns
        ld h,40
        set 3,l
.columns:
        ld a,h
        ld (WIDTH),a
        ld a,l
        ld (CONTROL),a
        ld (PORT0),a

; ---- 56K of RAM ----
        ld hl,0
        ld de,$E000
        exx
        ld hl,0
        ld de,$E000
        ld ix,.low_done
        jp ramtest
.low_done:
        ld hl,F_RAM
        or (hl)
        ld (hl),a

        ld a,0
        ld (ROW),a
        ld (COLUMN),a
        ld (ATTR),a
        ld a,(OLD)
        or a
        jr nz,.no_scroll
        ld (COUNTER),a
.no_scroll:
        ld c,24                 ; an empty picture
.clear: ld a,(WIDTH)
        ld b,a
.clear_row:
        ld a,' '
        call putc
        djnz .clear_row
        dec c
        jr nz,.clear
        ld a,0
        ld (ROW),a

        ld hl,t_title
        call print
        ld a,(F_RAM)
        call verdict
        ld hl,t_rom
        call print
        ld a,(F_ROM)
        call verdict
        ld hl,t_graphics
        call print
        call graphics

; ---- the front panel's single step: an interrupt at $0066 after eight instructions ----
        ld hl,stepped
        ld ($0067),hl
        ld a,$C3
        ld ($0066),a
        ld a,(CONTROL)
        and $FF-STEPOFF
        ld c,0
        ld (PORT0),a
        inc c
        inc c
        inc c
        inc c
        inc c
        inc c
        inc c
        inc c
        inc c
        inc c
        inc c
        inc c
        ld a,(CONTROL)
        ld (PORT0),a
        ld hl,t_step
        call print
        ld a,(STEPS)
        call hex

        ld hl,t_loops
        call print
        call frame_start
        ld hl,0
        ld de,PORT1
.shown: inc hl                  ; the picture's lines, then the others
        ld a,(de)
        and $40
        jr z,.shown
.dark:  inc hl
        ld a,(de)
        and $40
        jr nz,.dark
        call hexword

        ld hl,t_tone            ; how often the 1200 Hz clock changes in a frame: 48 times
        call print
        call frame_start
        ld hl,PORT1
        ld bc,0
        ld d,(hl)
.tone:  ld a,(hl)
        ld e,a
        xor d
        ld d,e
        and 2
        jr z,.steady
        inc c
.steady:
        ld a,d                  ; until the picture's end and then its start
        and $40
        jr z,.lit
        ld b,1
        jr .tone
.lit:   ld a,b
        or a
        jr z,.tone
        ld a,c
        call hex

        ld a,(OLD)
        or a
        jr z,.no_counter
        ld hl,t_counter         ; 8 us each, over 256 turns of a loop
        call print
        ld a,(CONTROL)
        or $40
        ld (PORT0),a
        and $BF
        ld (PORT0),a
        ld b,64
.count: djnz .count
        ld a,(COUNTER)
        call hex
.no_counter:

        ld hl,t_timer           ; a channel of the CTC, 64 us each
        call print
        ld a,$27
        out ($CD),a
        ld a,0
        out ($CD),a
        ld bc,1000
.pause: dec bc
        ld a,b
        or c
        jr nz,.pause
        in a,($CD)
        call hex

        ld hl,t_disk            ; its track and sector registers keep what they get
        call print
        ld a,$A5
        out ($C1),a
        ld a,$3C
        out ($C2),a
        in a,($C1)
        ld h,a
        in a,($C2)
        ld l,a
        call hexword

        ld a,(OLD)
        or a
        call z,vdu80
        ld a,10
        call putc

; ---- every character ----
        ld c,0
.all:   ld a,c
        cp 10                   ; the one that putc takes for itself
        jr nz,.any
        ld a,' '
.any:   call putc
        inc c
        jr nz,.all

        ld a,(OLD)
        or a
        call z,sound
        ld hl,t_done
        call print
        call other_pictures

; ---- the keyboard, for ever: each code as it comes, once a frame ----
.keys:  call frame_end
        ld a,(PORT0)
        or a
        jr z,.keys
        ld c,a
        ld a,(CONTROL)          ; the latch is cleared
        and $FF-KEYREADY
        ld (PORT0),a
        or KEYREADY
        ld (PORT0),a
        ld a,c
        call hex
        jr .keys

fault:  ld c,1
        ret

stepped:
        ld a,(CONTROL)
        ld (PORT0),a
        ld a,c
        ld (STEPS),a
        retn

; the next start of the picture, or its end
frame_start:
        call frame_end
.wait:  ld a,(PORT1)
        and $40
        jr nz,.wait
        ret
frame_end:
        ld a,(PORT1)
        and $40
        jr nz,frame_end
.wait:  ld a,(PORT1)
        and $40
        jr z,.wait
        ret

; ---- a character at the cursor ----
putc:   push af
        push hl
        push de
        push bc
        cp 10
        jr z,.newline
        ld c,a
        ld a,(CONTROL)          ; the memory is the CPU's now, and the picture dark
        or OPEN
        ld (PORT0),a
        ld a,(ROW)
        ld d,a
        ld a,(WIDTH)
        cp 80
        jr z,.eighty
        ld a,d                  ; 64 bytes a row
        rrca
        rrca
        ld e,a
        and $3F
        add a,$F0
        ld h,a
        ld a,e
        and $C0
        jr .placed
.eighty:
        ld a,d                  ; two rows of 128 bytes at a time
        rrca
        and $7F
        ld (PORT1),a
        ld h,$F0
        ld a,d
        rrca
        and $80
.placed:
        ld l,a
        ld a,(COLUMN)
        add a,l
        ld l,a
        ld (hl),c
        ld a,(ATTR)
        or a
        jr z,.plain
        ld c,a
        ld a,(CONTROL)
        or OPEN+ATTRIB
        ld (PORT0),a
        ld (hl),c
.plain: ld a,(CONTROL)
        ld (PORT0),a
        ld a,(COLUMN)
        inc a
        ld (COLUMN),a
        ld hl,WIDTH
        cp (hl)
        jr nz,.done
.newline:
        ld a,0
        ld (COLUMN),a
        ld a,(ROW)
        inc a
        cp 24
        jr nz,.row
        ld a,0
.row:   ld (ROW),a
.done:  pop bc
        pop de
        pop hl
        pop af
        ret

; ---- VDU-80: the attributes, and characters 128 on drawn as the first ones on a light ground ----
vdu80:  ld a,(CONTROL)
        or DRAWN
        ld d,a
        ld e,0                  ; the character
.character:
        ld b,16
.line:  ld a,b
        dec a
        ld (PORT1),a            ; with the memory closed, the line
        ld a,d
        or OPEN
        ld (PORT0),a
        ld a,e
        ld (PORT1),a            ; with it open, the character
        ld a,(COUNTER)
        cpl
        ld c,a
        ld a,e
        or $80
        ld (PORT1),a
        ld a,c
        ld (COUNTER),a
        ld a,d
        ld (PORT0),a
        djnz .line
        inc e
        bit 7,e
        jr z,.character
        ld a,(CONTROL)
        ld (PORT0),a
        ld a,10
        call putc
        ld c,0                  ; underlined 2, dim 4, reversed 8
.attribute:
        ld a,c
        ld (ATTR),a
        ld hl,t_attribute
        call print
        ld a,c
        add a,2
        ld c,a
        cp 16
        jr nz,.attribute
        ld a,0
        ld (ATTR),a
        ret

sound:  ld hl,t_sound           ; three tones of a tenth of a second or so
        call print
        ld c,3
.tone:  ld hl,300
.wave:  ld a,$40
        call .half
        ld a,0
        call .half
        dec hl
        ld a,h
        or l
        jr nz,.wave
        ld hl,8000
.rest:  dec hl
        ld a,h
        or l
        jr nz,.rest
        dec c
        jr nz,.tone
        ret
.half:  ld (COUNTER),a
        ld a,c
        rlca
        rlca
        rlca
        rlca
        ld b,a
.wait:  djnz .wait
        ret

other_pictures:
        ld a,(OLD)
        or a
        ret nz
        ld a,(MODE)
        cp '4'
        jr z,.scrolled
        cp '5'
        jr z,.line
        cp '6'
        ret nz
        ld a,$80
        jr .count
.scrolled:
        ld a,3
.count: ld (COUNTER),a
        ret
.line:  ld a,(CONTROL)
        or SMOOTH
        ld (CONTROL),a
        ld (PORT0),a
        ld a,4
        ld (PORT1),a
        ret

; ---- the graphics board: 12 pages of 1280 bytes and 4 of 256 ----
graphics:
        call frame_end          ; between two pictures its status isn't $FF
        ld a,(HRG)
        cp $FF
        jr nz,.there
        ld hl,t_none
        jp print
.there: ld a,3
        ld (HRG),a
        ld a,7
        ld (HRG),a
        ld c,0                  ; the page
        ld b,0
.test:  ld a,c
        ld (PAGE),a
        ld de,$0500
        cp 12
        jr c,.whole
        ld de,$0100
.whole: push bc
        push de
        ld hl,$F000
        exx
        pop de
        ld hl,$F000
        exx
        ld ix,.tested
        jp ramtest
.tested:
        pop bc
        or b
        ld b,a
        ld a,c
        ld ($F0AA),a
        inc c
        bit 4,c
        jr z,.test
.pages: dec c                   ; each has its own number still
        ld a,c
        ld (PAGE),a
        ld a,($F0AA)
        cp c
        jr z,.own
        ld b,1
.own:   ld a,c
        or a
        jr nz,.pages
        ld a,3                  ; the text's memory again, for a word
        ld (HRG),a
        ld a,b
        call verdict
        ld a,7
        ld (HRG),a

        ld c,0                  ; empty pages
.empty: ld a,c
        ld (PAGE),a
        ld hl,$F000
        ld de,$F001
        push bc
        ld bc,$04FF
        ld (hl),0
        ldir
        pop bc
        inc c
        ld a,c
        cp 12
        jr nz,.empty

        ld hl,m_high            ; the mode: its byte, its colours, how a byte is made
        ld a,(MODE)
        cp '1'
        jr c,.mode
        cp '3'
        jr nc,.mode
        ld hl,m_medium
        cp '1'
        jr z,.mode
        inc hl
.mode:  ld a,(hl)
        ld (HRG),a
        ld ix,HRG
        ld b,a
        ld de,colours
        ld c,0                  ; the colour's number, in the high half
.palette:
        ld a,(de)
        and 15
        or c
        ld (PAGE),a
        ld a,b
        and $FE
        ld (HRG),a
        ld a,b
        ld (HRG),a
        ld a,(de)
        rrca
        rrca
        rrca
        rrca
        and 15
        or c
        ld (PAGE),a
        ld a,b
        and $FD
        ld (HRG),a
        ld a,b
        ld (HRG),a
        inc de
        ld a,c
        add a,16
        ld c,a
        jr nz,.palette

; bars on the right, from column 48 to 79, in the first six rows of 16 lines; each row starts a bar further
        ld a,b
        or 4
        ld (HRG),a
        ld c,0
.bars:  ld a,c
        ld (PAGE),a
        ld hl,$F000+48*16
        ld b,32                 ; columns
.column:
        ld a,32
        sub b
        rrca
        add a,c
        and 15                  ; the bar's colour: 16 of two columns
        ld e,a
        ld a,(MODE)
        cp '1'
        jr z,.medium
        cp '2'
        jr z,.medium
        ld a,e                  ; 4 colours: four dots of two bits
        and 3
        ld e,a
        rlca
        rlca
        or e
        ld e,a
        rlca
        rlca
        rlca
        rlca
        or e
        ld d,a
        ld e,a
        jr .fill
.medium:                        ; 16: a byte for page 0 and one for page 1, which has the bars the other way round
        ld ix,medium
        push bc
        ld a,15
        sub e
        ld c,a
        ld b,0
        add ix,bc
        ld d,(ix+0)
        ld ix,medium
        ld c,e
        add ix,bc
        ld e,(ix+0)
        pop bc
.fill:  ld a,8
.lines: ld (hl),e
        inc hl
        ld (hl),d
        inc hl
        dec a
        jr nz,.lines
        djnz .column
        inc c
        ld a,c
        cp 6
        jr nz,.bars
        ld hl,m_high
        ld a,(MODE)
        cp '1'
        jr c,.close
        cp '3'
        jr nc,.close
        ld hl,m_medium
        cp '1'
        jr z,.close
        inc hl
.close: ld a,(hl)
        ld (HRG),a
        ret
m_high: db $03
m_medium: db $A3,$C3
; two dots of a colour: its low bits in 0-1 and 2-3, its high ones in 4-5 and 6-7
medium: db $00,$05,$0A,$0F,$50,$55,$5A,$5F,$A0,$A5,$AA,$AF,$F0,$F5,$FA,$FF
; green, red, green, blue, red, green, blue, red from the highest bit
colours: db $00,$49,$A4,$12,$ED,$5B,$B6,$FF,$40,$80,$10,$C0,$50,$90,$D2,$2D

        include "../common/z80_ram.asm"
        include "../common/z80_print.asm"

t_title: db "VITRINE TEST ROM - 380Z",10,10,"RAM ",0
t_rom:  db 10,"ROM ",0
t_graphics: db 10,"GRAPHICS MEMORY ",0
t_none: db "NONE",0
t_step: db 10,"SINGLE STEP ",0
t_loops: db 10,"LOOPS A FRAME ",0
t_tone: db 10,"1200 HZ ",0
t_counter: db "  COUNTER ",0
t_timer: db 10,"TIMER ",0
t_disk: db "  DISK ",0
t_attribute: db "TEXT",0
t_sound: db 10,"SOUND: THREE TONES",0
t_done: db 10,"DONE",10,"KEYS ",0

        org $EFFF
        db $FF

; ---- COS 4.0's small ROM at $F600 ----
        org $F600
        db $D3
        org $F9FF
        db $D4
