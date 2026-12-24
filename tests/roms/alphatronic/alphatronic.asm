; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the alphaTronic PC, with its three parts in one file: 24K in the place of BASIC, 8K in the
; place of the monitor and 4K of characters. It tests the RAM above BASIC, the RAM behind it, the picture's memory and,
; where there is a graphics board, its 64K; looks at both halves of the monitor's ROM; counts loops between two of the
; frame's interrupts; shows every character, colour and attribute; beeps; and shows the keyboard.
; A key held at the start asks for another picture: 4 for 40 columns, 5 for the picture switched off.
        cpu z80
GFX     equ $00                 ; the graphics board: a colour, the address (low, high), 1 to show it
CONTROL equ $10                 ; written: 1 is 80 columns, 2 no picture, $10 the beep, $80 RAM in BASIC's place
STATUS  equ $10                 ; read: 1 floppy unit, 2 graphics board, $40 60 Hz
BANKS   equ $20                 ; written: 8 is the picture's memory at $F000, $40 the monitor's upper half
PICTURE equ $F000
COLOURS equ $0800               ; from a character to its attribute

LOW     equ $8000               ; what runs with RAM in BASIC's place
STACK   equ $E000
TABLE   equ $E000               ; interrupts, 4 bytes each
VARS    equ $E100
CURSOR  equ VARS
ROW     equ VARS+2
WIDTH   equ VARS+4
ATTR    equ VARS+6
FRAMES  equ VARS+7
F_HIGH  equ VARS+8
F_LOW   equ VARS+9
F_PIC   equ VARS+10
F_ROM   equ VARS+11
WHITE   equ 7

        org $0000
        di
        jp start
        org $0010
start:  ld a,0
        out (CONTROL),a
        out (BANKS),a
        ld hl,$6000
        ld de,$9000
        exx
        ld hl,$6000
        ld de,$9000
        ld ix,high_done
        jp ramtest
high_done:
        ld sp,STACK
        ld (F_HIGH),a
        ld hl,lowcode
        ld de,LOW
        ld bc,lowend-lowcode
        ldir
        call LOW

; ---- the monitor's ROM: each half has its own mark at both ends ----
        ld c,0
        ld hl,PICTURE
        ld a,(hl)
        cp $C1
        call nz,fault
        ld hl,$FFFF
        ld a,(hl)
        cp $C2
        call nz,fault
        ld a,$40
        out (BANKS),a
        ld a,(hl)
        cp $C4
        call nz,fault
        ld hl,PICTURE
        ld a,(hl)
        cp $C3
        call nz,fault
        ld a,c
        ld (F_ROM),a

; ---- the picture ----
        ld a,8
        out (BANKS),a
        ld hl,PICTURE
        ld de,$1000
        exx
        ld hl,PICTURE
        ld de,$1000
        ld ix,.tested
        jp ramtest
.tested:
        ld (F_PIC),a
        ld hl,PICTURE
        ld de,PICTURE+1
        ld bc,$07FF
        ld (hl),32
        ldir
        inc hl
        inc de
        ld bc,$07FF
        ld (hl),WHITE
        ldir
        ld hl,PICTURE
        ld (CURSOR),hl
        ld (ROW),hl
        ld a,WHITE
        ld (ATTR),a

        ld hl,80
        ld de,crtc_pal
        in a,(STATUS)
        bit 6,a
        jr z,.pal
        ld de,crtc_ntsc
.pal:   bit 1,a
        jr z,.plain
        ld de,crtc_graphics
.plain: ld c,1                  ; 80 columns
        in a,($26)
        bit 4,a
        jr z,.eighty
        ld hl,40
        ld de,crtc_40
        ld c,0
.eighty:
        in a,($26)
        bit 5,a
        jr z,.shown
        set 1,c
.shown: ld (WIDTH),hl
        ld a,c
        out (CONTROL),a
        ld a,0
.register:
        out ($50),a
        ld b,a
        ld a,(de)
        inc de
        out ($51),a
        ld a,b
        inc a
        cp 16
        jr nz,.register

; ---- the frame's interrupt, the last of the 8259's; each is a CALL into TABLE ----
        ld hl,TABLE
        ld b,8
.vector:
        ld (hl),$C9
        inc hl
        inc hl
        inc hl
        inc hl
        djnz .vector
        ld a,$C3
        ld (TABLE+28),a
        ld hl,interrupt
        ld (TABLE+29),hl
        im 0
        ld a,$16+lo(TABLE)
        out ($70),a
        ld a,hi(TABLE)
        out ($71),a
        ld a,$7F
        out ($71),a
        ld a,0
        ld (FRAMES),a

        ld hl,t_title
        call print
        ld a,(F_HIGH)
        call verdict
        ld hl,t_low
        call print
        ld a,(F_LOW)
        call verdict
        ld hl,t_picture
        call print
        ld a,(F_PIC)
        call verdict
        ld hl,t_rom
        call print
        ld a,(F_ROM)
        call verdict
        in a,(STATUS)
        bit 1,a
        call nz,graphics

        ld hl,t_status
        call print
        in a,(STATUS)
        and $7F                 ; the last bit is whether there is a picture just now
        call hex
        in a,(STATUS)
        bit 0,a
        call nz,disks

        ei
        ld hl,t_loops
        call print
        ld hl,FRAMES
        ld a,(FRAMES)
        ld l,a
.sync:  ld a,(FRAMES)
        cp l
        jr z,.sync
        ld l,a
        ld de,0
.loop:  inc de
        ld a,(FRAMES)
        cp l
        jr z,.loop
        ex de,hl
        call hexword

; ---- every ink on every paper, dark on light and flashing ----
        ld hl,t_colours
        call print
        ld c,0
.colour:
        ld a,c
        ld (ATTR),a
        ld a,c
        and 7
        add a,'0'
        call putc
        inc c
        bit 6,c
        jr z,.colour
        ld a,$80+WHITE
        ld (ATTR),a
        ld hl,t_reverse
        call print
        ld a,$40+WHITE
        ld (ATTR),a
        ld hl,t_flash
        call print
        ld a,WHITE
        ld (ATTR),a

; ---- every character ----
        ld a,10
        call putc
        call putc
        ld c,0
.all:   ld a,c
        cp 10                   ; the one that putc takes for itself
        jr nz,.any
        ld a,0
.any:   call putc
        inc c
        jr nz,.all

; ---- the beep, three times ----
        ld hl,t_sound
        call print
        ld c,3
.beep:
        ld a,(WIDTH)
        cp 80
        ld a,$10
        jr nz,.forty
        inc a
.forty: call set_control
        ld b,5
        call wait
        and $EF
        call set_control
        ld b,3
        call wait
        dec c
        jr nz,.beep
        ld hl,t_done
        call print

; ---- the keyboard, for ever: a look a frame, each key kept once it has been seen ----
        ld hl,(CURSOR)
        push hl
        ld hl,seen
        ld de,seen+1
        ld bc,11
        ld (hl),0
        ldir
.watch: halt
        pop hl
        push hl
        ld (CURSOR),hl
        ld hl,seen
        ld bc,12*256+$20
.line:  in a,(c)
        or (hl)
        ld (hl),a
        inc hl
        inc c
        call hex
        ld a,' '
        call putc
        djnz .line
        jr .watch
seen    equ VARS+16

fault:  ld c,1
        ret

; A, but for the picture switched off when 5 was held at the start: that key is still down
set_control:
        push bc
        ld b,a
        in a,($26)
        bit 5,a
        ld a,b
        jr z,.on
        set 1,a
.on:    out (CONTROL),a
        res 1,a
        pop bc
        ret

wait:   halt
        djnz wait
        ret

interrupt:
        push af
        ld a,(FRAMES)
        inc a
        ld (FRAMES),a
        ld a,$20
        out ($70),a
        pop af
        ei
        ret

disks:  ld a,$FF                ; the motors, and the controller out of its reset
        out ($F0),a
        ld hl,t_disks
        call print
        in a,($F0)
        call hex
        ld a,' '
        call putc
        in a,($F9)
        jp hex

; ---- the graphics board ----
graphics:
        ld hl,t_graphics
        call print
        ld hl,0
.fill:  call place
        ld a,l
        xor h
        xor $55
        out (GFX),a
        inc hl
        ld a,h
        or l
        jr nz,.fill
        ld b,0
.check: call place
        ld a,l
        xor h
        xor $55
        ld c,a
        in a,(GFX)
        cp c
        jr z,.good
        ld b,1
.good:  cpl
        ld c,a
        out (GFX),a
        in a,(GFX)
        cp c
        jr z,.good2
        ld b,1
.good2: ld a,0
        out (GFX),a
        inc hl
        ld a,h
        or l
        jr nz,.check
        ld a,b
        call verdict
; eight bars of colour under the text, each line further round
        ld hl,$1D92+209*228
        ld c,0                  ; line
.row:   push hl
        ld b,161
        ld d,0
.pair:  ld a,l
        out (GFX+1),a
        ld a,h
        out (GFX+2),a
        inc hl
        ld a,d
        add a,c
        inc d
        rrca
        rrca
        rrca
        rrca
        and 7
        ld e,a
        rlca
        rlca
        rlca
        rlca
        or e
        out (GFX),a
        djnz .pair
        pop hl
        ld de,228
        add hl,de
        inc c
        ld a,c
        cp 55
        jr nz,.row
        ld a,1
        out (GFX+3),a
        ret
place:  ld a,l
        out (GFX+1),a
        ld a,h
        out (GFX+2),a
        ret

; ---- a character at the cursor ----
putc:   push af
        push hl
        push de
        cp 10
        jr z,.newline
        ld hl,(CURSOR)
        ld (hl),a
        ld de,COLOURS
        add hl,de
        ld a,(ATTR)
        ld (hl),a
        sbc hl,de               ; no carry from the addition
        inc hl
        ld (CURSOR),hl
        ex de,hl                ; past the row's end, a new row
        ld hl,(ROW)
        ld a,(WIDTH)
        add a,l
        ld l,a
        jr nc,.same
        inc h
.same:  ld a,h
        cp d
        jr nz,.done
        ld a,l
        cp e
        jr nz,.done
        ld (ROW),hl
.done:  pop de
        pop hl
        pop af
        ret
.newline:
        ld hl,(ROW)
        ld de,(WIDTH)
        add hl,de
        ld (ROW),hl
        ld (CURSOR),hl
        jr .done

; ---- copied to LOW: the RAM behind BASIC ----
lowcode:
        ld a,$80
        out (CONTROL),a
        ld hl,0
        ld de,$6000
        exx
        ld hl,0
        ld de,$6000
        ld ix,LOW+.tested-lowcode
        jr ramtest
.tested:
        ld (F_LOW),a
        ld a,0
        out (CONTROL),a
        ret
        include "../common/z80_ram.asm"
lowend:

        include "../common/z80_print.asm"

; characters a line, shown, sync, widths; rows, lines over, rows shown, sync; interlace, last line, cursor; start, cursor
crtc_pal: db 126,80,96,$5A,30,4,24,27,0,9,$20,0,0,0,0,0
crtc_ntsc: db 126,80,96,$5A,29,1,24,26,0,8,$20,0,0,0,0,0
crtc_graphics: db 113,80,90,$5A,27,4,24,25,0,10,$20,0,0,0,0,0
crtc_40: db 63,40,48,$55,30,4,24,27,0,9,$20,0,0,0,0,0

t_title: db "VITRINE TEST ROM - ALPHATRONIC PC",10,10,"RAM FROM $6000 ",0
t_low:  db 10,"RAM BEHIND BASIC ",0
t_picture: db 10,"PICTURE MEMORY ",0
t_rom:  db 10,"MONITOR ROM ",0
t_graphics: db 10,"GRAPHICS MEMORY ",0
t_status: db 10,"SWITCHES ",0
t_disks: db 10,"FLOPPY UNIT ",0
t_loops: db 10,"LOOPS A FRAME ",0
t_colours: db 10,0
t_reverse: db "REVERSE",0
t_flash: db "FLASH",0
t_sound: db 10,"SOUND: THREE BEEPS",0
t_done: db 10,"DONE",10,"KEYS ",0

; ---- the monitor's place ----
        org $6000
        db $C1
        org $6FFF
        db $C2,$C3
        org $7FFF
        db $C4

; ---- the characters: 128 to 255 are the first 128 on a light ground ----
        org $8000
        include "../common/font16.asm"
inverse:
        db $FF,$81,$BD,$BD,$BD,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 128
        db $FF,$81,$BD,$BD,$BD,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 129
        db $FF,$81,$BD,$BD,$BD,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 130
        db $FF,$81,$BD,$BD,$BD,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 131
        db $FF,$81,$BD,$BD,$B5,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 132
        db $FF,$81,$BD,$BD,$B5,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 133
        db $FF,$81,$BD,$BD,$B5,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 134
        db $FF,$81,$BD,$BD,$B5,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 135
        db $FF,$81,$BD,$BD,$9D,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 136
        db $FF,$81,$BD,$BD,$9D,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 137
        db $FF,$81,$BD,$BD,$9D,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 138
        db $FF,$81,$BD,$BD,$9D,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 139
        db $FF,$81,$BD,$BD,$95,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 140
        db $FF,$81,$BD,$BD,$95,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 141
        db $FF,$81,$BD,$BD,$95,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 142
        db $FF,$81,$BD,$BD,$95,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 143
        db $FF,$81,$BD,$B5,$BD,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 144
        db $FF,$81,$BD,$B5,$BD,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 145
        db $FF,$81,$BD,$B5,$BD,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 146
        db $FF,$81,$BD,$B5,$BD,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 147
        db $FF,$81,$BD,$B5,$B5,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 148
        db $FF,$81,$BD,$B5,$B5,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 149
        db $FF,$81,$BD,$B5,$B5,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 150
        db $FF,$81,$BD,$B5,$B5,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 151
        db $FF,$81,$BD,$B5,$9D,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 152
        db $FF,$81,$BD,$B5,$9D,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 153
        db $FF,$81,$BD,$B5,$9D,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 154
        db $FF,$81,$BD,$B5,$9D,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 155
        db $FF,$81,$BD,$B5,$95,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 156
        db $FF,$81,$BD,$B5,$95,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 157
        db $FF,$81,$BD,$B5,$95,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 158
        db $FF,$81,$BD,$B5,$95,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 159
        db $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 160
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 161
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 162
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 163
        db $FF,$EF,$C3,$AF,$C7,$EB,$87,$EF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 164
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 165
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 166
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 167
        db $FF,$F7,$EF,$DF,$DF,$DF,$EF,$F7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 168
        db $FF,$DF,$EF,$F7,$F7,$F7,$EF,$DF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 169
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 170
        db $FF,$FF,$EF,$EF,$83,$EF,$EF,$FF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 171
        db $FF,$FF,$FF,$FF,$FF,$CF,$EF,$DF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 172
        db $FF,$FF,$FF,$FF,$83,$FF,$FF,$FF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 173
        db $FF,$FF,$FF,$FF,$FF,$FF,$CF,$CF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 174
        db $FF,$FB,$FB,$F7,$EF,$DF,$BF,$BF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 175
        db $FF,$C7,$BB,$B3,$AB,$9B,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 176
        db $FF,$EF,$CF,$EF,$EF,$EF,$EF,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 177
        db $FF,$C7,$BB,$FB,$E7,$DF,$BF,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 178
        db $FF,$87,$FB,$FB,$C7,$FB,$FB,$87,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 179
        db $FF,$F7,$E7,$D7,$B7,$83,$F7,$F7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 180
        db $FF,$83,$BF,$87,$FB,$FB,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 181
        db $FF,$E7,$DF,$BF,$87,$BB,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 182
        db $FF,$83,$FB,$F7,$EF,$DF,$DF,$DF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 183
        db $FF,$C7,$BB,$BB,$C7,$BB,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 184
        db $FF,$C7,$BB,$BB,$C3,$FB,$F7,$CF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 185
        db $FF,$FF,$CF,$CF,$FF,$CF,$CF,$FF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 186
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 187
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 188
        db $FF,$FF,$FF,$83,$FF,$83,$FF,$FF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 189
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 190
        db $FF,$C7,$BB,$FB,$E7,$EF,$FF,$EF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 191
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 192
        db $FF,$C7,$BB,$BB,$83,$BB,$BB,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 193
        db $FF,$87,$BB,$BB,$87,$BB,$BB,$87,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 194
        db $FF,$C7,$BB,$BF,$BF,$BF,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 195
        db $FF,$87,$BB,$BB,$BB,$BB,$BB,$87,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 196
        db $FF,$83,$BF,$BF,$87,$BF,$BF,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 197
        db $FF,$83,$BF,$BF,$87,$BF,$BF,$BF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 198
        db $FF,$C7,$BB,$BF,$A3,$BB,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 199
        db $FF,$BB,$BB,$BB,$83,$BB,$BB,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 200
        db $FF,$C7,$EF,$EF,$EF,$EF,$EF,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 201
        db $FF,$E3,$F7,$F7,$F7,$F7,$B7,$CF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 202
        db $FF,$BB,$B7,$AF,$9F,$AF,$B7,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 203
        db $FF,$BF,$BF,$BF,$BF,$BF,$BF,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 204
        db $FF,$BB,$93,$AB,$AB,$BB,$BB,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 205
        db $FF,$BB,$9B,$AB,$B3,$BB,$BB,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 206
        db $FF,$C7,$BB,$BB,$BB,$BB,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 207
        db $FF,$87,$BB,$BB,$87,$BF,$BF,$BF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 208
        db $FF,$C7,$BB,$BB,$BB,$AB,$B7,$CB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 209
        db $FF,$87,$BB,$BB,$87,$AF,$B7,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 210
        db $FF,$C3,$BF,$BF,$C7,$FB,$FB,$87,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 211
        db $FF,$83,$EF,$EF,$EF,$EF,$EF,$EF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 212
        db $FF,$BB,$BB,$BB,$BB,$BB,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 213
        db $FF,$BB,$BB,$BB,$BB,$BB,$D7,$EF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 214
        db $FF,$BB,$BB,$BB,$AB,$AB,$93,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 215
        db $FF,$BB,$BB,$D7,$EF,$D7,$BB,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 216
        db $FF,$BB,$BB,$D7,$EF,$EF,$EF,$EF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 217
        db $FF,$83,$FB,$F7,$EF,$DF,$BF,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 218
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 219
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 220
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 221
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 222
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 223
        db $FF,$81,$B5,$9D,$BD,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 224
        db $FF,$81,$B5,$9D,$BD,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 225
        db $FF,$81,$B5,$9D,$BD,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 226
        db $FF,$81,$B5,$9D,$BD,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 227
        db $FF,$81,$B5,$9D,$B5,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 228
        db $FF,$81,$B5,$9D,$B5,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 229
        db $FF,$81,$B5,$9D,$B5,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 230
        db $FF,$81,$B5,$9D,$B5,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 231
        db $FF,$81,$B5,$9D,$9D,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 232
        db $FF,$81,$B5,$9D,$9D,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 233
        db $FF,$81,$B5,$9D,$9D,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 234
        db $FF,$81,$B5,$9D,$9D,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 235
        db $FF,$81,$B5,$9D,$95,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 236
        db $FF,$81,$B5,$9D,$95,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 237
        db $FF,$81,$B5,$9D,$95,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 238
        db $FF,$81,$B5,$9D,$95,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 239
        db $FF,$81,$B5,$95,$BD,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 240
        db $FF,$81,$B5,$95,$BD,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 241
        db $FF,$81,$B5,$95,$BD,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 242
        db $FF,$81,$B5,$95,$BD,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 243
        db $FF,$81,$B5,$95,$B5,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 244
        db $FF,$81,$B5,$95,$B5,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 245
        db $FF,$81,$B5,$95,$B5,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 246
        db $FF,$81,$B5,$95,$B5,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 247
        db $FF,$81,$B5,$95,$9D,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 248
        db $FF,$81,$B5,$95,$9D,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 249
        db $FF,$81,$B5,$95,$9D,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 250
        db $FF,$81,$B5,$95,$9D,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 251
        db $FF,$81,$B5,$95,$95,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 252
        db $FF,$81,$B5,$95,$95,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 253
        db $FF,$81,$B5,$95,$95,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 254
        db $FF,$81,$B5,$95,$95,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 255
