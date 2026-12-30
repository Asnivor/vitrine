; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the ZX81 and its relatives: 8K in the place of BASIC. The processor draws the picture, as in the real
; machine: it runs through the characters at $C000, where the ULA makes each a NOP and shows it, and R ends each line with
; an interrupt; NMIs count the lines above and below. It shows what it finds:
;   line 0       the title, and which machine: the Lambda's PAL diode, or 50 or 60 pictures a second by the keyboard's bit 6
;   line 1       the RAM at $4000: how many pages, and whether all is well
;   line 2       $8000 and $C000: nothing, an echo of $4000, or RAM of their own
;   line 3       $2000: the ROM again, 2K of its own (the TK85), the colour module, 8K of RAM, or the disk interface at $3000;
;                the QS Character Board, if it is there
;   line 4       loops counted in 32 lines with an NMI each; the ZX Printer, if it is there, with a line's time in loops
;   line 5       the Lambda's character generator, read through its ports
;   line 7       the keyboard's eight half-rows, each key kept once it has been seen
;   lines 9-12   the 64 characters, and inverse
;   lines 14-21  the Lambda's eight colours of paper, each with all inks
; Then it plays: the sound generator's song (nobody can tell whether one is there), or the Lambda's loudspeaker.
; Then what is there of these, 40 pictures each: characters in the RAM at $2000; those of the Character Board; the Chroma's colours
; by character, and by place; and true high resolution from 16K of RAM.
; The screen's codes are ASCII less 32.
        cpu z80
SCREEN  equ $4000               ; a HALT, and 24 rows of 32 characters and a HALT
HALT    equ $76
ECHO    equ $8000               ; where it is run through
KEYS    equ $4320               ; variables above it, in the first 1K
LINE    equ $4328
CURSOR  equ $4329
COLUMN  equ $432B
LOOPS   equ $432C
TOP     equ $432E               ; lines above the picture, less one, and below it
BOTTOM  equ $432F
KIND    equ $4330               ; 0: ZX81, 1: Lambda
LOWRAM  equ $4331               ; 1: RAM at $2000
BOARD   equ $4332               ; 1: the Character Board
PAGES   equ $4334               ; of RAM at $4000
FINE    equ $4333               ; 1: the picture is the high-resolution one
DOTLINE equ $5800               ; its line: 32 NOPs and the way back
TABLE   equ $5900               ; I and R for each line
DOTS    equ $6000               ; and its picture
STACK   equ $4400
AYPORTS equ 0
FIELD   equ 1

        org $0000
        di
        out ($FD),a             ; no NMIs
        im 1
        jp begin

; The end of a line: HL is the row's start, C how many of its lines are left, B how many rows. Both ways take 41 cycles before
; the next line, which begins 71 after the interrupt.
        org $0038
        dec c
        jr nz,.again
        pop hl                  ; behind the row's HALT: the next one
        ld c,8
        dec b
        ret z                   ; out of `picture`
        nop
        ld r,a
        ei
        jp (hl)
.again: inc sp
        inc sp
        ld d,(hl)               ; (13 cycles)
        inc de
        ld r,a
        ei
        jp (hl)

        org $0066
        push af
        ld a,(LINE)
        dec a
        ld (LINE),a
        pop af
        retn

; One picture. Reading the keyboard starts the sync, the next OUT ends it.
frame:  push hl
        push de
        push bc
        ld bc,$FEFE
        ld hl,KEYS
.keys:  in a,(c)
        cpl
        and $1F
        or (hl)
        ld (hl),a
        inc l
        rlc b
        jr c,.keys
        ld b,57                 ; six lines in all
.sync:  djnz .sync
        out ($FF),a
        ld a,(TOP)
        out ($FE),a
.above: halt                    ; until the NMI
        dec a
        jr nz,.above
        out ($FD),a
        ld a,(FINE)
        or a
        jr nz,.fine
        call picture
        jr .drawn
.fine:  call dots
.drawn: ld a,(BOTTOM)
        call lines
        ld (LOOPS),hl
        pop bc
        pop de
        pop hl
        ret

picture:
        ld hl,SCREEN|ECHO
        ld bc,$1901             ; the first HALT stands for a row of one line
        ld a,$F6
        ld r,a
        ld a,$DD
        ei
        jp (hl)

; 192 lines of 32 bytes from RAM. The ULA doesn't reach the RAM's address lines, so each byte is the one that the Z80 refreshes, at I
; and R, while it runs through 32 NOPs.
dots:   ld hl,0
        add hl,sp
        ld ix,.back
        ld b,15                 ; to the place where the ROM's own lines begin
.delay: djnz .delay
        nop
        nop
        ld de,0
        ld sp,TABLE
        ld b,192
.line:  pop de                  ; 207 cycles from here to here
        ld a,d
        ld i,a
        ld a,e
        ld r,a
        jp DOTLINE|ECHO
.back:  nop
        nop
        nop
        djnz .line
        ld sp,hl
        ld a,font>>8
        ld i,a
        ret

; A lines go by; HL counts loops of 35 cycles
lines:  ld (LINE),a
        ld hl,0
        out ($FE),a
.wait:  inc hl
        ld a,(LINE)
        dec a
        jr nz,.wait
        halt                    ; the last one to the cycle
        out ($FD),a
        ret

wait:   push bc                 ; B pictures
        call frame
        pop bc
        djnz wait
        ret

; ---- memory, before there is a stack ----
begin:  ld a,font>>8
        ld i,a                  ; where the ULA finds the characters
        ld d,$40
        ld c,4
        ld ix,.first
        jp ram_test
.first: ld a,e
        exx
        ld e,a                  ; E': faults
        exx
        ld hl,$4400             ; how large? The first 1K repeats
        ld a,$5A
.size:  ld ($4000),a
        ld (hl),$A5
        cp (hl)                 ; (nothing there at all?)
        ld a,($4000)
        cp $A5
        jr z,.found
        ld a,$5A
        add hl,hl               ; $4400, $4800, $5000, $6000: twice what is above $4000
        res 7,h
        set 6,h
        ld a,h
        cp $40
        ld a,$5A
        jr nz,.size
        ld h,$80                ; all of the 16K
.found: ld a,h
        sub $40
        exx
        ld d,a                  ; D': pages
        exx
        ld c,a
        ld d,$40
        ld ix,.second
        jp ram_test
.second: ld a,e
        exx
        or e
        ld e,a
        exx
        ld sp,STACK
        exx
        push de
        exx
        ld hl,KEYS
        ld b,208
.zero:  ld (hl),0
        inc hl
        djnz .zero
        call clear

; ---- which machine ----
        ld hl,t_title
        call print
        ld a,$FF
        in a,($7E)
        rra
        jr c,.sinclair
        ld a,1
        ld (KIND),a
        ld hl,t_lambda
        jr .pal
.sinclair:
        ld a,$FF
        in a,($FE)
        out ($FF),a
        add a,a
        ld hl,t_60
        jp p,.ntsc
        ld hl,t_50
.pal:   ld de,(57<<8)|54
        jr .lines
.ntsc:  ld de,(32<<8)|30
.lines: ld (TOP),de
        call print

        ld hl,t_ram
        call print
        pop de                  ; pages, faults
        ld a,d
        ld (PAGES),a
        call hex
        ld hl,t_pages
        call print
        ld a,e
        call verdict

        ld hl,t_8000
        call print
        ld h,$80
        call upper
        ld hl,t_c000
        call print
        ld h,$C0
        call upper

; ---- $2000 ----
        ld hl,t_2000
        call print
        ld hl,$2000
        ld a,(hl)
        cpl
        ld (hl),a
        cp (hl)
        jr nz,.notcolour
        ld a,(KIND)
        or a
        jr z,.low
        ld de,$2004
        ld ix,.module
        ld c,4
        ld d,$20
        jp ram_test
.module: ld hl,t_module
        call print
        ld a,e
        call verdict
        call colours
        jp .fast
.low:   ld d,$20
        ld c,$20
        ld ix,.eight
        jp ram_test
.eight: ld hl,t_low
        call print
        ld a,e
        call verdict
        ld a,1
        ld (LOWRAM),a
        jp .fast
.notcolour:
        ld hl,$3000
        ld a,(hl)
        cpl
        ld (hl),a
        cp (hl)
        jr nz,.nodisk
        ld d,$30
        ld c,8
        ld ix,.disk
        jp ram_test
.disk:  ld hl,t_disk
        call print
        ld a,e
        call verdict
        ld hl,t_ldos
        call print
        ld hl,$3800
        ld de,$1800
        ld b,8
        call same
        jr .said
.nodisk: ld hl,$2000
        ld de,0
        ld b,$20
        call same
        or a
        ld hl,t_again
        jr z,.text
        ld hl,$2000             ; the last 2K of our own ROM, four times over
        ld de,$1800
        ld b,8
        call same
        ld c,a
        ld hl,$2000
        ld de,$2800
        ld b,$10
        call same
        or c
        ld hl,t_own
        push af
        call print
        pop af
.said:  call verdict
        jp .fast
.text:  call print

; ---- how fast ----
.fast:  call find_board
        ld a,32
        call lines
        push hl
        ld hl,t_loops
        call print
        pop hl
        call hexword
        ld a,(KIND)
        or a
        jr nz,.lambda
        call printer
        call board_font
        jr .characters
.lambda: call generator
.characters:

; ---- the characters ----
        ld hl,SCREEN+1+9*33
        ld b,0
.char:  ld a,b
        add a,a                 ; 64 plain, 64 inverse
        and $80
        ld c,a
        ld a,b
        and $3F
        or c
        ld (hl),a
        inc hl
        inc b
        ld a,b
        and $1F
        jr nz,.char
        inc hl                  ; over the HALT
        bit 7,b
        jr z,.char

        ld b,20
        call show
        ld a,(KIND)
        or a
        jr nz,.speaker
        ld hl,ay_song
        call ay_play
        jr .play
.speaker:
        call tones
.play:  ld hl,t_done
        ld de,SCREEN+1+23*33
        ld (CURSOR),de
        call print
        ld a,(KIND)
        or a
        call z,pictures
.forever:
        ld b,1
        call show
        jr .forever

; B pictures, with the keys seen so far
show:   push bc
        call frame
        ld hl,SCREEN+1+7*33
        ld (CURSOR),hl
        xor a
        ld (COLUMN),a
        ld hl,t_keys
        call print
        ld hl,KEYS
        ld b,8
.key:   ld a,(hl)
        inc hl
        call hex
        ld a,' '
        call putc
        djnz .key
        pop bc
        djnz show
        ret

; H: $80 or $C0. Nothing, an echo of $4000, or RAM
upper:  ld l,0
        ld a,($4000)            ; (the picture's first HALT)
        ld c,a
        ld (hl),$5A
        ld a,(hl)
        cp $5A
        jr nz,.none
        ld a,($4000)
        cp $5A
        ld a,c
        ld ($4000),a
        jr z,.echo
        ld d,h
        ld c,$40
        ld ix,.tested
        jp ram_test
.tested: ld a,e
        jp verdict
.none:  ld hl,t_none
        jp print
.echo:  ld hl,t_echo
        jp print

; A: 0 if B pages at HL and DE are alike
same:   ld c,0
.next:  ld a,(de)
        cp (hl)
        jr nz,.differ
        inc de
        inc hl
        dec c
        jr nz,.next
        djnz .next
        xor a
        ret
.differ: ld a,1
        ret

; ---- the boards ----
; The Character Board is 1K at $8400, with nothing at $8000. Its characters are ours, plain and inverse, until `pictures`.
find_board:
        ld hl,$8000
        ld a,$5A
        ld (hl),a
        cp (hl)
        ret z
        ld h,$84
        ld (hl),a
        cp (hl)
        ret nz
        ld a,1
        ld (BOARD),a
        ld hl,t_board
        jp print
board_font:
        ld a,(BOARD)
        or a
        ret z
        ld de,$8400
        ld hl,font
        ld bc,512
        ldir
        ld hl,font
        ld bc,512
        ldir
        ret

; HL loops of 40 cycles from one line's start on the paper to the next's
printer:
        in a,($FB)
        bit 6,a
        ret nz
        ld hl,t_printer
        call print
        xor a
        out ($FB),a             ; the motor, fast
        call .paper
        ld hl,0
.along: in a,($FB)              ; until bit 0 says that it is past the first dots
        inc hl
        ld a,h
        cp 1
        jr nz,.along
        call .paper
        ld a,4
        out ($FB),a
        jp hexword
.paper: in a,($FB)
        inc hl
        nop
        rla
        jr nc,.paper
        ret

pictures:
        ld a,(LOWRAM)
        or a
        jr z,.nolow
        ld hl,font              ; a line under the plain ones, and a line over the inverse
        ld de,$2000
        ld bc,$FF07
        call .copy
        ld hl,font
        ld bc,$FF00
        call .copy
        ld a,$21
        ld i,a
        ld b,40
        call show
        ld a,font>>8
        ld i,a
.nolow: ld a,(BOARD)
        or a
        jr z,.noboard
        ld hl,font
        ld de,$8400
        ld bc,$8107
        call .copy
        ld hl,font
        ld bc,$8100
        call .copy
        ld b,40
        call show
        call board_font
.noboard:
        ld bc,$7FEF
        in a,(c)
        bit 5,a
        jr nz,.nocolour
        ld hl,$C000             ; each line of a character has colours of its own
.table: ld a,l
        xor h
        ld (hl),a
        inc hl
        ld a,h
        cp $C4
        jr nz,.table
        call board_font         ; (which shares the RAM but not the place)
        ld bc,$7FEF
        ld a,$2A                ; a bright red border
        out (c),a
        ld b,40
        call show
        ld hl,SCREEN|$C000
        ld e,24*33/8
.place: ld b,8
.cell:  ld a,l
        add a,h
        ld (hl),a
        inc hl
        djnz .cell
        dec e
        jr nz,.place
        ld bc,$7FEF
        ld a,$35                ; a cyan one
        out (c),a
        ld b,40
        call show
        ld bc,$7FEF
        ld a,$0F
        out (c),a
.nocolour:
        ld a,(PAGES)
        cp $40
        ret nz
        ld hl,DOTLINE
        ld b,32
.nops:  ld (hl),0
        inc hl
        djnz .nops
        ld (hl),$DD             ; JP (IX)
        inc hl
        ld (hl),$E9
        ld hl,TABLE
        ld de,DOTS-1            ; R is one on by the first NOP, in its low seven bits
        ld b,192
.entry: push de
        ld a,e
        inc de
        bit 7,e
        jr z,.lower
        or $80
        jr .set
.lower: and $7F
.set:   ld (hl),a
        inc hl
        ld (hl),d
        inc hl
        pop de
        ld a,e
        add a,32
        ld e,a
        jr nc,.same
        inc d
.same:  djnz .entry
        ld hl,DOTS              ; diagonals on a chequerboard, 8 dots by 16 lines
        ld d,$80
.dot:   ld a,h
        rra
        xor l
        rra
        ld a,d
        jr c,.white
        cpl
.white: ld (hl),a
        inc hl
        ld a,l
        and 31
        jr nz,.dot
        rrc d
        ld a,h
        cp $78
        jr nz,.dot
        ld a,1
        ld (FINE),a
        ld b,40
        call show
        xor a
        ld (FINE),a
        ret
; 64 characters from HL to DE, with B over the line C of each
.copy:  ld a,l
        and 7
        cp c
        ld a,(hl)
        jr nz,.plain
        or b
.plain: ld (de),a
        inc hl
        inc de
        ld a,h
        cp $20                  ; the end of the ROM
        jr nz,.copy
        ret

; ---- the Lambda 8300 ----
generator:
        ld hl,t_generator
        call print
        ld hl,font
        ld b,0                  ; character
.char:  ld c,0                  ; line
.line:  ld a,c
        out ($F5),a
        ld a,b
        out ($F6),a
        in a,($F6)
        cp (hl)
        ld a,1
        jr nz,.done
        inc hl
        inc c
        bit 3,c
        jr z,.line
        inc b
        bit 6,b
        jr z,.char
        xor a
.done:  jp verdict

; The attributes: white on black, and in lines 14 to 21 a paper each, with the inks one after the other. The module looks one place
; further than the character; the HALT's gives the border.
colours:
        ld hl,$2000
.white: ld (hl),7
        inc hl
        bit 2,h
        jr z,.white
        ld hl,$2000+2+14*33
        ld c,0
.row:   ld b,33
        ld e,0
.ink:   ld a,e
        and 7
        or c
        ld (hl),a
        inc hl
        inc e
        djnz .ink
        ld a,c
        add a,16
        ld c,a
        bit 7,c
        jr z,.row
        ld hl,SCREEN+1+14*33
        ld c,8
.text:  ld b,32
.star:  ld (hl),'0'-32
        inc hl
        djnz .star
        inc hl
        dec c
        jr nz,.text
        ld ($3001),a
        ret

tones:  ld c,120
.tone:  ld de,0
.half:  in a,($F5)
        ld b,c
.wait:  djnz .wait
        ld a,e
        add a,c
        ld e,a
        jr nc,.half
        inc d
        ld a,d
        cp 40
        jr nz,.half
        push bc
        ld b,4
        call wait
        pop bc
        srl c
        ld a,c
        cp 20
        jr nc,.tone
        ret

; ---- the sound generator, which can't be read ----
ay_write:                       ; A to register E
        push af
        ld a,e
        out ($DF),a
        pop af
        out ($0F),a
        ret
ay_read: ret

; ---- text ----
clear:  ld hl,SCREEN
        ld (hl),HALT
        inc hl
        ld (CURSOR),hl
        ld c,24
.row:   ld b,32
.cell:  ld (hl),0
        inc hl
        djnz .cell
        ld (hl),HALT
        inc hl
        dec c
        jr nz,.row
        ret

putc:   push hl
        push de
        ld hl,COLUMN
        cp 10
        jr z,.line
        sub 32
        ld de,(CURSOR)
        ld (de),a
        inc de
        ld (CURSOR),de
        inc (hl)
.done:  pop de
        pop hl
        ret
.line:  ld a,33
        sub (hl)
        ld (hl),0
        ld hl,(CURSOR)
        ld e,a
        ld d,0
        add hl,de
        ld (CURSOR),hl
        jr .done

t_title: db "TEST ROM - ",0
t_50:   db "ZX81, 50 PICTURES",10,0
t_60:   db "ZX81, 60 PICTURES",10,0
t_lambda: db "LAMBDA 8300",10,0
t_ram:  db "4000 ",0
t_pages: db " PAGES ",0
t_8000: db 10,"8000 ",0
t_c000: db ", C000 ",0
t_none: db "NOTHING",0
t_echo: db "ECHO",0
t_2000: db 10,"2000 ",0
t_module: db "COLOUR MODULE ",0
t_low:  db "8K OF RAM ",0
t_board: db ", CHARACTERS",0
t_printer: db ", PRINTER ",0
t_disk: db "ROM, 3000 ",0
t_ldos: db ", 3800 ",0
t_again: db "THE ROM AGAIN",0
t_own:  db "2K FOUR TIMES ",0
t_loops: db 10,"LOOPS ",0
t_generator: db 10,"CHARACTER GENERATOR ",0
t_keys: db "KEYS ",0
t_done: db "DONE",0

        include "../common/z80_print.asm"
        include "../common/z80_ay.asm"
        include "../common/z80_ram_test.asm"
        org $1E00
        include "../common/font.asm"
