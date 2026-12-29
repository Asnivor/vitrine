; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test cartridge for the Game Gear, 64K. It tests the RAM and the picture's memory, the cartridge's banks,
; and the socket for the cable, whose lines read back what they are set to; sends a byte into the void and counts how
; long it takes; tells where the console comes from; and shows every button. The sixteen colours below are of twelve
; bits, and the bar on the right has another colour in every line, by the line interrupt. The first tone is heard on the
; left, the second on the right, and the noise on both sides.
        cpu z80
START   equ $00                 ; the button, and where it was sold
LINES   equ $01                 ; the socket: its seven lines,
INPUTS  equ $02                 ; which of them are inputs,
SEND    equ $03                 ; and the serial line
SERIAL  equ $05
SIDES   equ $06
TONES   equ $7F
VIDEO   equ $BE
VIDEOC  equ $BF
PADS    equ $DC
VARS    equ $C100
LINE    equ VARS+32
RUNNING equ VARS+33
REPORT  equ $C200
STACK   equ $DFF0
KEYLINES equ 2
FIRSTROW equ 3                  ; what shows of the picture: 20 columns from here, 18 rows
FIRSTCOLUMN equ 6
KEYROW  equ 16
NAMES   equ $3800
MAP1    equ $FFFE
MAP2    equ $FFFF

        org 0
        di
        jp start

        org $0038
        push af
        in a,(VIDEOC)
        rlca
        ld a,0
        jr c,.first
        ld a,(LINE)
        inc a
.first: ld (LINE),a             ; the third colour: red by the line, the others by sixteen of them
        push af
        ld a,4
        out (VIDEOC),a
        ld a,$C0
        out (VIDEOC),a
        pop af
        out (VIDEO),a
        rrca
        rrca
        rrca
        rrca
        and 15
        out (VIDEO),a
        pop af
        ei
        ret

        org $0066
        retn

start:  im 1
        ld d,$C0
        ld c,32
        ld ix,.done
        jp ram_test
.done:  ld sp,STACK
        push de
        ld hl,REPORT
        ld (RPTR),hl
        call video_memory
        push af
        call screen
        ld hl,t_title
        call print
        pop bc
        pop de
        push bc
        ld a,e
        or a
        call verdict
        ld hl,t_video
        call print
        pop af
        call verdict
        ld hl,t_banks
        call print
        call banks
        call verdict
        ld hl,t_socket
        call print
        call socket
        call verdict
        ld hl,t_sent
        call print
        call send
        call hex16
        ld hl,t_from
        call print
        in a,(START)
        and $40
        ld hl,t_japan
        jr z,.told
        ld hl,t_abroad
.told:  call print
        ld hl,t_done
        call print
        ld hl,tones
        ld b,8
.tone:  ld a,(hl)
        out (TONES),a
        inc hl
        djnz .tone
        ld a,$9A
        out (SIDES),a
        ld a,1
        ld (RUNNING),a
        ei
.keys:  call keys_look
        jr .keys

; Banks 1 and 3 change places, and come back. Each has its number at its start. Z if they did
banks:  ld e,0
        ld bc,$0301
        call .look
        ld bc,$0203
        call .look
        ld bc,$0102
        call .look
        ld a,e
        or a
        ret
.look:  ld a,b
        ld (MAP1),a
        ld a,c
        ld (MAP2),a
        ld a,($4000)
        xor b
        or e
        ld e,a
        ld a,($8000)
        xor c
        or e
        ld e,a
        ret

; What the lines are at first, and then as outputs of both kinds. Z if they are right
socket: ld e,0
        in a,(INPUTS)
        xor $FF
        or e
        ld e,a
        in a,(LINES)
        and $7F
        xor $7F
        or e
        ld e,a
        ld a,$80                ; seven outputs, and no interrupt
        out (INPUTS),a
        ld a,$55
        out (LINES),a
        in a,(LINES)
        xor $55
        or e
        ld e,a
        in a,(PADS)             ; two of them are here as well
        and $C0
        xor $40
        or e
        ld e,a
        ld a,$2A
        out (LINES),a
        in a,(LINES)
        xor $2A
        or e
        ld e,a
        ld a,$FF
        out (INPUTS),a
        ld a,$7F
        out (LINES),a
        ld a,e
        or a
        ret

; HL: how many loops of 40 T-states a byte takes at 4800 bits a second
send:   ld a,$10
        out (SERIAL),a
        ld a,$5A
        out (SEND),a
        ld hl,0
.wait:  inc hl
        in a,(SERIAL)
        and 1
        jr nz,.wait
        xor a
        out (SERIAL),a
        ret

; writes and reads all 16K; Z if it is good
video_memory:
        ld hl,registers
        ld b,22
.register:
        ld a,(hl)
        out (VIDEOC),a
        inc hl
        djnz .register
        in a,(VIDEOC)
        ld hl,$4000
        call address
        ld hl,0
.fill:  ld a,l
        xor h
        out (VIDEO),a
        inc hl
        ld a,h
        cp $40
        jr nz,.fill
        ld hl,0
        call address
        ld c,0
.check: in a,(VIDEO)
        xor l
        xor h
        jr z,.same
        ld c,1
.same:  inc hl
        ld a,h
        cp $40
        jr nz,.check
        ld a,c
        or a
        ret

; the colours, the letters, a plain tile of each colour, and the picture on
screen: ld hl,$4000
        call address
        ld bc,$4000
.clear: xor a
        out (VIDEO),a
        dec bc
        ld a,b
        or c
        jr nz,.clear
        ld hl,$C000
        call address
        ld hl,colours
        ld b,64
.colour:
        ld a,(hl)
        out (VIDEO),a
        inc hl
        djnz .colour
        ld hl,$4000+font_first*32
        call address
        ld hl,font
        ld bc,font_count*8
.letter:
        ld a,(hl)
        out (VIDEO),a
        xor a
        out (VIDEO),a
        nop
        out (VIDEO),a
        nop
        out (VIDEO),a
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,.letter
        ld hl,$4000+128*32
        call address
        ld c,0
.tile:  ld b,8
.row:   ld e,c
        ld d,4
.plane: xor a
        srl e
        jr nc,.none
        dec a
.none:  out (VIDEO),a
        dec d
        jr nz,.plane
        djnz .row
        inc c
        ld a,c
        cp 16
        jr nz,.tile
        ld hl,$4000+NAMES+(FIRSTROW+17)*64+(FIRSTCOLUMN+2)*2
        call address
        ld c,128
.patch: ld a,c
        out (VIDEO),a
        ld a,8                  ; of the second sixteen
        out (VIDEO),a
        inc c
        ld a,c
        cp 144
        jr nz,.patch
        ld b,16
        ld hl,$4000+NAMES+FIRSTROW*64+(FIRSTCOLUMN+19)*2
.bar:   call address
        ld a,130
        out (VIDEO),a
        xor a
        out (VIDEO),a
        ld de,64
        add hl,de
        djnz .bar
        ld hl,$4000+$3F00       ; no sprites
        call address
        ld a,208
        out (VIDEO),a
        ld a,$E0
        out (VIDEOC),a
        ld a,$81
        out (VIDEOC),a
        in a,(VIDEOC)
        ld hl,(FIRSTROW*32+FIRSTCOLUMN)*2
        ld (CURSOR),hl
        ret

address:
        ld a,l
        out (VIDEOC),a
        ld a,h
        out (VIDEOC),a
        ret

; ---- for the report ----
; A at the cursor; 13 goes to the next line
putscr: push hl
        ld hl,(CURSOR)
        cp 13
        jr z,.new
        di
        push af
        push hl
        ld a,h
        add a,$40+hi(NAMES)
        ld h,a
        call address
        pop hl
        pop af
        out (VIDEO),a
        inc hl
        inc hl
        ld (CURSOR),hl
        xor a
        out (VIDEO),a
        ld a,(RUNNING)
        or a
        jr z,.done
        ei
.done:  pop hl
        ret
.new:   ld a,l
        and $C0
        add a,64+FIRSTCOLUMN*2
        ld l,a
        jr nc,.same
        inc h
.same:  ld (CURSOR),hl
        pop hl
        ret

at_line:
        ld a,c
        ld hl,((FIRSTROW+KEYROW-1)*32+FIRSTCOLUMN)*2
        cp KEYLINES
        jr z,.last
        or a
        jr z,.put
        ld de,18
        add hl,de
.put:   ld (CURSOR),hl
        ret
.last:  ld de,64
        add hl,de
        jr .put

read_line:
        ld a,c
        or a
        jr nz,.start
        in a,(PADS)
        cpl
        and $3F
        ret
.start: in a,(START)
        cpl
        rlca
        and 1
        ret

registers:
        db $16,$80, $A0,$81, $FF,$82, $FF,$83, $FF,$84, $FF,$85, $FB,$86, $00,$87, $00,$88, $00,$89, $00,$8A
tones:  db $8E,$0F,$94, $AB,$07,$B4, $E4,$F8
colours:
        db $00,$00, $FF,$0F, $00,$00, $0F,$00, $F0,$00, $00,$0F, $FF,$00, $0F,$0F
        db $F0,$0F, $88,$08, $44,$04, $CC,$0C, $08,$00, $80,$00, $00,$08, $01,$00
        db $00,$00, $11,$01, $22,$02, $33,$03, $44,$04, $55,$05, $66,$06, $77,$07
        db $88,$08, $99,$09, $AA,$0A, $BB,$0B, $CC,$0C, $DD,$0D, $EE,$0E, $FF,$0F

        include "../common/font.asm"
        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"

key_wanted: db $3F,$01
t_title: db "GAME GEAR TEST",13,"RAM ",0
t_video: db 13,"VIDEO RAM ",0
t_banks: db 13,"BANKS ",0
t_socket: db 13,"SOCKET ",0
t_sent: db 13,"A BYTE ",0
t_from: db 13,"FROM ",0
t_japan: db "JAPAN",0
t_abroad: db "ABROAD",0
t_done: db 13,"PRESS EACH KEY",0

        org $4000
        db 1
        org $8000
        db 2
        org $C000
        db 3
