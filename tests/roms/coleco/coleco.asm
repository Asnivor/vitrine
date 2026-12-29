; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the ColecoVision, in the place of its own at $0000. It tests the 1K of RAM and that it shows
; eight times, the Super Game Module's two pieces of RAM and the picture's memory; shows the sixteen colours and some
; sprites; counts loops between two of the picture's interrupts; plays each part of the SN76489A and of the module's
; AY-3-8910; and shows both controllers and how many steps each of the sockets' turning parts has made, up and down.
        cpu z80
KEYPADS equ $80                 ; written
STICKS  equ $C0
VIDEO   equ $A0
VIDEOC  equ $A1
PAD1    equ $FC                 ; read
PAD2    equ $FF
SOUND   equ $FF                 ; written
MODULEA equ $50                 ; the module's sound chip
MODULED equ $51
MODULER equ $52
UPPER   equ $53                 ; bit 0: 24K from $2000
LOWER   equ $7F                 ; bit 1 low: 8K from $0000

NAMES   equ $1800               ; in the picture's memory
SPRITES equ $1B00
COLOURS equ $2000

REPORT  equ $7000
VARS    equ $7300
BUSY    equ VARS+8              ; the routine must leave the picture's ports alone
OWED    equ VARS+9              ; and this is what it then didn't read
STATUS  equ VARS+10             ; every bit the picture's status has had
TURNS   equ VARS+11             ; a byte for each socket
KEYLINES equ 4
MOVED   equ $6200               ; where code goes that the ROM can't run
STACK   equ $7400

        org $0000
        di
        im 1
        jp start

; Something has turned: which way, as the console's own routine does it.
        org $0038
        push af
        push hl
        ld hl,TURNS
        in a,(PAD1)
        call turned
        inc hl
        in a,(PAD2)
        call turned
        pop hl
        pop af
        ei
        reti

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

start:  ld d,$70
        ld c,4
        ld ix,.done
        jp ram_test
.done:  ld sp,STACK
        ld a,e
        push af

; ---- the module's RAM: a byte on the stack for each piece ----
        ld a,1
        out (UPPER),a
        ld hl,$2000
        ld (hl),$5A
        ld a,(hl)
        cp $5A
        ld a,2
        jr nz,.found
        ld d,$20
        ld c,$60
        ld ix,.upper
        jp ram_test
.upper: ld a,e
.found: ld b,a
        xor a
        out (UPPER),a
        ld a,b
        push af                 ; 0 good, 1 a fault, 2 nothing there
        ld hl,ram_test
        ld de,MOVED+3
        ld bc,ram_test_end-ram_test
        ldir
        ld hl,.back
        ld de,MOVED+$80
        ld bc,.back_end-.back
        ldir
        ld d,0
        ld c,$20
        ld ix,MOVED+$80
        ld a,$D3                ; the ROM goes away under this, so the OUT is in the RAM too
        ld (MOVED),a
        ld hl,LOWER             ; the port, and a NOP
        ld (MOVED+1),hl
        xor a
        jp MOVED
.back:  ld a,$0F
        out (LOWER),a
        jp .lower
.back_end:
.lower: ld a,e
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
        pop de                  ; the module's
        pop hl
        pop af
        push bc
        push hl
        push de
        or a
        call verdict
        ld hl,t_echo
        call print
        ld a,$A5
        ld ($72F0),a
        ld hl,$62F0
        ld b,8
        xor a
.echo:  ld c,a
        ld a,(hl)
        xor $A5
        or c
        ld de,$0400
        add hl,de
        djnz .echo
        or a
        call verdict

        ld hl,t_module
        call print
        pop de
        pop af
        cp 2
        jr z,.none
        or a
        call verdict
        ld hl,t_lower
        call print
        ld a,d
        or a
        call verdict
        jr .video
.none:  ld hl,t_none
        call print
.video:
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
.over:  ld hl,tune2             ; the module's: a register and its value
.pair2: ld a,(hl)
        inc hl
        cp $FF
        jr z,.over2
        cp $FE
        jr z,.hold2
        out (MODULEA),a
        ld a,(hl)
        inc hl
        out (MODULED),a
        jr .pair2
.hold2: ld b,8
        call wait
        jr .pair2
.over2: ld hl,t_chip            ; a register read back
        call print
        xor a
        out (MODULEA),a
        in a,(MODULER)
        call hex
        ld hl,t_done
        call print
        out (STICKS),a
        ei
.keys:  call keys_look
        ld hl,20*32
        ld (CURSOR),hl
        ld de,t_turns
.word:  ld a,(de)
        inc de
        or a
        jr z,.count
        call putscr
        jr .word
.count: ld hl,TURNS
        call show
        inc hl
        call show
        jr .keys

; a byte of (HL) and a space, on the screen alone
show:   ld a,(hl)
        rrca
        rrca
        rrca
        rrca
        call .digit
        ld a,(hl)
        call .digit
        ld a,' '
        jp putscr
.digit: and 15
        add a,'0'
        cp '9'+1
        jr c,.put
        add a,'A'-'9'-1
.put:   jp putscr

turned: bit 4,a
        ret nz
        bit 5,a
        jr nz,.down
        inc (hl)
        ret
.down:  dec (hl)
        ret

; ---- what it calls ----
; C's line: a stick or a keypad for each controller
read_line:
        bit 0,c
        jr nz,.keypad
        in a,(PAD1)
        bit 1,c
        jr z,.show
        in a,(PAD2)
        jr .show
.keypad:
        di                      ; the turning shows on the sticks' side alone
        out (KEYPADS),a
        ex (sp),hl
        ex (sp),hl
        in a,(PAD1)
        bit 1,c
        jr z,.back
        in a,(PAD2)
.back:  out (STICKS),a
        ei
.show:  cpl
        and $4F
        ret

; the cursor to where line C goes
at_line:
        ld a,c
        add a,15
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        ld (CURSOR),hl
        ret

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
t_title: db "COLECOVISION",13,"7000 1K ",0
t_echo:  db ", EIGHT TIMES ",0
t_module: db 13,"MODULE 2000 ",0
t_lower: db ", 0000 ",0
t_none:  db "NOTHING",0
t_video: db 13,"PICTURE MEMORY ",0
t_loops: db 13,"LOOPS IN A FRAME ",0
t_sprites: db ", STATUS ",0
t_done:  db 13,"DONE. KEYS:",13,0
t_chip:  db 13,"CHIP ",0
t_turns: db "TURNS ",0

key_wanted: db $4F,$4F,$4F,$4F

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
tune2:  db 7,$3E, 0,$FE, 1,0, 8,15, $FE, 8,0
        db 7,$3D, 2,$AA, 3,0, 9,13, $FE, 9,0
        db 7,$1F, 6,10, 10,16, 11,0, 12,4, 13,0, $FE, 10,0, 7,$3F, 0,$5A, $FF

        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_wait.asm"
