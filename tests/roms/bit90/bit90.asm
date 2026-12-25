; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Bit 90, in the place of its three: U4 at $0000, U2 at $2000, and the last 16 bytes of
; this file, which test.json puts at the end of a copy of U4 to make U3. It tests the RAM and that it shows four times, the
; memory card off and on, the switch between U4 and U3 and the picture's memory; shows the sixteen colours and some
; sprites; counts loops between two of the picture's interrupts; prints a line; plays each part of the SN76489A; and
; shows every key and controller. The code that switches is in U2, and U4 and U3 both have the interrupt's routine.
        cpu z80
LOWROM  equ $80                 ; read: U4 at $0000
HIGHROM equ $88                 ; read: U3
KEYPADS equ $80                 ; written
STICKS  equ $C0                 ; written
VIDEO   equ $A0
VIDEOC  equ $A1
KEYS    equ $C0                 ; read
LATCH   equ $E0
PAD1    equ $E0
PAD2    equ $E2
SOUND   equ $E4
PRINTER equ $48
PRINTC  equ $4A
CARDOFF equ $4E
CARDON  equ $4F

NAMES   equ $1800               ; in the picture's memory
SPRITES equ $1B00
COLOURS equ $2000

REPORT  equ $7000
VARS    equ $7500
BUSY    equ VARS+8              ; the routine must leave the picture's ports alone
OWED    equ VARS+9              ; and this is what it then didn't read
STATUS  equ VARS+10             ; every bit the picture's status has had
KEYLINES equ 12
STACK   equ $7800

        org $0000
        di
        jp start

        org $0066
        push af
        push hl
        ld hl,TICKS
        inc (hl)
        ld a,(BUSY)
        or a
        jr nz,.owe
        in a,(VIDEOC)
        ld hl,STATUS
        or (hl)
        ld (hl),a
        pop hl
        pop af
        retn
.owe:   ld (OWED),a
        pop hl
        pop af
        retn

        include "../common/font.asm"

        org $1FF0
        db "U4 IN PLACE     "

        org $2000
start:  ld d,$70
        ld c,8
        ld ix,.done
        jp ram_test
.done:  ld sp,STACK
        ld a,e
        push af
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,0
        ld (CURSOR),hl
        ld a,1
        ld (BUSY),a
        ld a,$9F                ; the sound chip quiet
.quiet: out (SOUND),a
        add a,$20
        jr nc,.quiet

; ---- the picture's memory ----
        in a,(VIDEOC)
        ld hl,registers
        ld bc,16*256+VIDEOC
.register:
        ld a,(hl)
        out (c),a
        inc hl
        djnz .register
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
.check: ex (sp),hl              ; time for the chip to fetch the byte
        ex (sp),hl
        in a,(VIDEO)
        xor l
        xor h
        jr z,.same
        ld c,1
.same:  inc hl
        ld a,h
        cp $40
        jr nz,.check
        ld a,c
        push af

        ld hl,$4000
        call address
        ld bc,$4000
.clear: xor a
        out (VIDEO),a
        dec bc
        ld a,b
        or c
        jr nz,.clear
        ld hl,$4000+NAMES       ; spaces
        call address
        ld bc,$0300
.space: ld a,32
        out (VIDEO),a
        dec bc
        ld a,b
        or c
        jr nz,.space
        ld hl,$4000+font_first*8
        call address
        ld hl,font
        ld bc,font_count*8
        call copy
        ld c,0                  ; a block for each colour: $80, $88 to $F8
.block: ld l,c                  ; its pattern is at $0400 + colour * 64
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        ld a,h
        add a,$44
        ld h,a
        call address
        ld b,8
.line:  ld a,$F0
        out (VIDEO),a
        ex (sp),hl
        ex (sp),hl
        djnz .line
        inc c
        ld a,c
        cp 16
        jr nz,.block
        ld hl,$4000+COLOURS
        call address
        ld b,16
.white: ld a,$F4
        out (VIDEO),a
        ex (sp),hl
        ex (sp),hl
        djnz .white
        ld b,16
        ld c,$0F
.pair:  ld a,c                  ; colour n on the left, 15 - n on the right
        out (VIDEO),a
        add a,$0F
        ld c,a
        ex (sp),hl
        ex (sp),hl
        djnz .pair
        ld hl,$4000+NAMES+23*32+8
        call address
        ld a,$80
.colour:
        out (VIDEO),a
        ex (sp),hl
        ex (sp),hl
        add a,8
        jr nz,.colour
        ld hl,$4000+SPRITES
        call address
        ld hl,sprites
        ld bc,sprites_end-sprites
        call copy
        ld a,$E0                ; the picture on, with its interrupt
        out (VIDEOC),a
        ld a,$81
        out (VIDEOC),a
        call free

; ---- what it found ----
        ld hl,t_title
        call print
        pop bc                  ; the picture's memory
        pop af
        push bc
        or a
        call verdict
        ld hl,t_echo
        call print
        ld a,$A5
        ld ($7700),a
        ld hl,$6700
        ld b,4
        xor a
.echo:  ld c,a
        ld a,(hl)
        xor $A5
        or c
        ld de,$0800
        add hl,de
        djnz .echo
        or a
        call verdict

        ld hl,t_cardoff
        call print
        out (CARDOFF),a
        call card
        ld hl,t_cardon
        call print
        out (CARDON),a
        call card

        ld hl,t_low
        call print
        call which
        in a,(HIGHROM)
        call which
        in a,(LOWROM)
        call which
        ld hl,t_video
        call print
        pop af
        or a
        call verdict

        ld hl,t_loops
        call print
        call count_loops
        ld hl,t_sprites
        call print
        ld a,(STATUS)
        call hex

        ld hl,t_paper           ; what a printer would get
.paper: in a,(PRINTER)
        rrca
        jr c,.paper
        ld a,(hl)
        or a
        jr z,.printed
        out (PRINTER),a
        ld a,2
        out (PRINTC),a
        ld a,3
        out (PRINTC),a
        inc hl
        jr .paper
.printed:

; ---- the sound ----
        ld hl,tune
.note:  ld a,(hl)
        inc hl
        or a
        jr z,.over
        cp 1
        jr z,.hold
        out (SOUND),a
        jr .note
.hold:  ld b,8
        call wait
        jr .note
.over:  ld hl,t_done
        call print
.keys:  call keys_look
        jr .keys

; ---- what it calls ----
; 32K from $8000: as RAM, or that there is none
card:   ld hl,$8000
        ld a,$5A
        ld (hl),a
        cp (hl)
        jr nz,.none
        ld d,$80
        ld c,$40
        ld ix,.half
        jp ram_test
.half:  ld a,e
        or a
        call verdict
        ld hl,t_and
        call print
        ld hl,$C000
        ld a,$5A
        ld (hl),a
        cp (hl)
        jr nz,.none
        ld d,$C0
        ld c,$40
        ld ix,.whole
        jp ram_test
.whole: ld a,e
        or a
        jp verdict
.none:  ld hl,t_none
        jp print

; which ROM is at $0000
which:  ld hl,$1FF0
        ld a,(hl)
        call putc
        inc hl
        ld a,(hl)
        call putc
        ld a,' '
        jp putc

; C's line of keys: 0 to 7 the matrix, then a stick and a keypad for each controller
read_line:
        ld a,c
        cp 8
        jr nc,.pad
        rlca
        rlca
        rlca
        rlca
        out (LATCH),a
        in a,(KEYS)
        cpl
        ret
.pad:   bit 0,c
        jr nz,.keypad
        out (STICKS),a
        jr .read
.keypad:
        out (KEYPADS),a
.read:  cp 10
        jr nc,.second
        in a,(PAD1)
        jr .show
.second:
        in a,(PAD2)
.show:  cpl
        and $7F
        ret

; the cursor to where line C goes: two columns of six
at_line:
        ld a,c
        ld h,0
        cp KEYLINES
        jr z,.last
        cp 6
        jr c,.left
        sub 6
        ld h,16
.left:  add a,15
.put:   ld l,a                  ; the row
        ld a,h
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        ld e,a
        ld d,0
        add hl,de
        ld (CURSOR),hl
        ret
.last:  ld a,21
        jr .put

; A at the cursor; 13 goes to the next line
putscr: push hl
        ld hl,(CURSOR)
        cp 13
        jr z,.new
        push af
        ld a,1
        ld (BUSY),a
        push hl
        ld a,h
        add a,$40+hi(NAMES)
        ld h,a
        call address
        pop hl
        pop af
        out (VIDEO),a
        call free
        inc hl
        ld (CURSOR),hl
        pop hl
        ret
.new:   ld a,l
        and $E0
        add a,32
        ld l,a
        jr nc,.same
        inc h
.same:  ld (CURSOR),hl
        pop hl
        ret

; the interrupt's routine may use the ports again; reads what it left
free:   xor a
        ld (BUSY),a
        ld a,(OWED)
        or a
        ret z
        xor a
        ld (OWED),a
        push hl
        in a,(VIDEOC)
        ld hl,STATUS
        or (hl)
        ld (hl),a
        pop hl
        ret

; HL to the VDP, with $4000 to write there
address:
        ld a,l
        out (VIDEOC),a
        ld a,h
        out (VIDEOC),a
        ret

copy:   ld a,(hl)
        out (VIDEO),a
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,copy
        ret

; ---- what it says ----
t_title: db "BIT 90",13,"7000 2K ",0
t_echo:  db ", FOUR TIMES ",0
t_cardoff: db 13,"CARD OFF: ",0
t_cardon: db 13,"CARD ON: ",0
t_and:   db ", C000 ",0
t_none:  db "NOTHING",0
t_low:   db 13,"AT 0000: ",0
t_video: db 13,"PICTURE MEMORY ",0
t_loops: db 13,"LOOPS IN A FRAME ",0
t_sprites: db ", STATUS ",0
t_done:  db 13,"DONE. KEYS:",13,0
t_paper: db "VITRINE",13,0

key_wanted: db $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$4F,$4F,$4F,$4F

registers:
        db $00,$80, $80,$81, hi(NAMES)/4,$82, $80,$83
        db $00,$84, $36,$85, $00,$86, $F4,$87

; five on one line, of which the first two touch, and the end
sprites: db 95,40,'A',8, 95,43,'B',10, 95,80,'C',11, 95,120,'D',2, 95,160,'E',13, 208
sprites_end:

; bytes for the sound chip; 1 waits eight frames
tune:   db $8E,$0F,$90,1,$9F
        db $AA,$0D,$B2,1,$BF
        db $C6,$0A,$D4,1,$DF
        db $E5,$F0,1,$E1,1,$FF,0

        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_wait.asm"

        org $4000
        db "U3 IN PLACE     "
