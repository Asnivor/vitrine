; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the ZX80, 4K in the place of its BASIC, and twice over in the place of the 8K one (the 4K ROM answers twice anyway). The processor
; draws the picture, as in the real machine: it runs through the characters at $C000, where the logic makes each a NOP and shows
; it, and R ends each line with an interrupt. There is nothing to time the lines above and below it but loops. It shows:
;   line 1       the RAM at $4000: how many pages, and whether all is well
;   line 2       $8000 and $C000: nothing, an echo of $4000, or RAM of their own
;   line 3       $2000, where nothing answers, and whether this ROM is there twice
;   line 5       the keyboard's eight half-rows, each key kept once it has been seen
;   lines 7-10   the 64 characters, and inverse
; The screen's codes are ASCII less 32.
        cpu z80
SCREEN  equ $4000               ; a HALT, and 24 rows of 32 characters and a HALT
HALT    equ $76
ECHO    equ $8000               ; where it is run through
KEYS    equ $4320               ; variables above it, in the first 1K
CURSOR  equ $4329
COLUMN  equ $432B
RPTR    equ $432C
REPORT  equ $4330               ; the same in ASCII
STACK   equ $4400
LINE    equ 207                 ; cycles
ABOVE   equ 49*LINE             ; from the sync to the picture and its first eight interrupts: the ULA counts them for the characters' lines
BELOW   equ 63*LINE

        org $0000
        di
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

; One picture. Reading the keyboard's first half-row starts the sync, writing to a port ends it.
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
        ld hl,(ABOVE-1400)/26
        call delay
        call picture
        ld hl,(BELOW-300)/26
        call delay
        pop bc
        pop de
        pop hl
        ret

delay:  dec hl                  ; 26 cycles each
        ld a,h
        or l
        jr nz,delay
        ret

picture:
        ld hl,SCREEN|ECHO
        ld bc,$1908             ; the first HALT stands for a row
        ld a,$F6
        ld r,a
        ld a,$DD
        ei
        jp (hl)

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
        ld b,16
.zero:  ld (hl),0
        inc hl
        djnz .zero
        call clear

        ld hl,REPORT
        ld (RPTR),hl
        ld hl,t_title
        call print
        pop de                  ; pages, faults
        ld a,d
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

        ld hl,t_2000
        call print
        ld a,($2000)
        inc a
        ld hl,t_none
        jr z,.empty
        ld hl,t_other
.empty: call print
        ld hl,$1000
        ld de,0
        ld bc,$1000
.twice: ld a,(de)
        cp (hl)
        jr nz,.differ
        inc de
        cpi
        jp pe,.twice
.differ: ld hl,t_twice
        jr z,.said
        ld hl,t_large
.said:  call print

; ---- the characters ----
        ld hl,SCREEN+1+7*33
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

        ld hl,t_done
        ld de,SCREEN+1+23*33
        ld (CURSOR),de
        call print
.forever:
        ld b,1
        call show
        jr .forever

; B pictures, with the keys seen so far
show:   push bc
        call frame
        ld hl,SCREEN+1+5*33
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
        ld hl,(RPTR)            ; (as far as there is room)
        push af
        ld a,l
        cp $C0
        jr nc,.full
        pop af
        push af
        ld (hl),a
        inc hl
        ld (RPTR),hl
.full:  pop af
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

t_title: db "TEST ROM - ZX80",10,"4000 ",0
t_pages: db " PAGES ",0
t_8000: db 10,"8000 ",0
t_c000: db ", C000 ",0
t_none: db "NOTHING",0
t_echo: db "ECHO",0
t_2000: db 10,"2000 ",0
t_other: db "SOMETHING",0
t_twice: db ", THIS ROM TWICE",0
t_large: db ", ANOTHER ROM ABOVE THIS",0
t_keys: db "KEYS ",0
t_done: db "DONE",0

        include "../common/z80_print.asm"
        include "../common/z80_ram_test.asm"
        org $0E00
        include "../common/font.asm"
