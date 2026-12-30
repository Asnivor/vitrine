; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test program for the Amstrad PCW. The PCW has no ROM: at power on its printer's controller gives the Z80 256
; bytes, which begin at 0002. Those fetch the rest from our program in the keyboard's controller (keyboard.asm), at 0102.
; It tests all of the RAM and both ways of paging; shows text and patterns through the roller, then moved, reversed and off;
; counts loops between the 300 Hz interrupts; asks the disk controller, by NMI too, and the printer's; beeps; and shows
; the keyboard's lines as they are sent, and any of the joysticks; plays the dk'tronics board's sound chip.
        cpu z80
FDC     equ $00
FDCDATA equ $01
PAGE1   equ $F1                 ; what 4000 shows
FORCE   equ $F4                 ; read: the status, and the interrupts' number begins again
ROLLER  equ $F5
SCROLL  equ $F6
SHOWS   equ $F7                 ; 7 reversed, 6 the picture
SYSTEM  equ $F8
PRINTER equ $FC
KEYS    equ $FFF0
VARS    equ $0A00
NMIS    equ VARS+8
HELD    equ VARS+32
REPORT  equ $0B00
STACK   equ $1000
ROLL equ $4000               ; the roller: a word for each line
SCREEN  equ $4200
PITCH   equ 720                 ; 90 cells of eight bytes
COLUMNS equ 90
ROWS    equ 22
LINES   equ 14

        org 2
        di
        ld a,$80                ; dark
        out (SHOWS),a
        ld de,$0102
        ld a,1
.wait:  ld hl,KEYS+14
.same:  cp (hl)
        jr nz,.same
        ld l,KEYS&$FF
        ld bc,14
        ldir
        inc a
        jp p,.wait              ; 127 times
        jp main
        ds $38-$,0
        push af                 ; 300 times a second
        push hl
        in a,(FORCE)
        ld hl,TICKS
        inc (hl)
        pop hl
        pop af
        ei
        ret
        ds $66-$,0
        push af                 ; the disk controller's
        push hl
        ld a,4                  ; no more of them
        out (SYSTEM),a
        ld hl,NMIS
        inc (hl)
        pop hl
        pop af
        retn

main:   ld sp,STACK
        ld hl,REPORT
        ld (RPTR),hl
        ld d,$40                ; the blocks 1 to 3, but not where the keyboard writes
        ld c,$BF
        ld ix,.tested
        jp ram_test
.tested:
        push de
        call blocks             ; the others, less thoroughly
        push af
        ld a,$81
        out (PAGE1),a
        ld hl,ROLL           ; each cell is eight lines, 720 bytes a row
        ld de,SCREEN/2
        ld b,32
.row:   ld c,8
.line:  ld (hl),e
        inc l
        ld (hl),d
        inc hl
        inc de
        dec c
        jr nz,.line
        push hl
        ld hl,PITCH/2-8
        add hl,de
        ex de,hl
        pop hl
        djnz .row
        ld a,$20+(ROLL&$3FFF)/512 ; block 1
        out (ROLLER),a
        xor a
        out (SCROLL),a
        ld hl,SCREEN+PITCH*24   ; patterns below the text
        ld bc,PITCH*8
.pattern:
        ld a,h
        rrca
        rrca
        xor l
        ld (hl),a
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,.pattern
        ld a,$40
        out (SHOWS),a

        ld hl,t_title
        call print
        pop af
        pop hl
        push af
        ld a,l
        or a
        call verdict
        ld hl,t_blocks
        call print
        ld a,(COUNT)
        call hex
        ld a,' '
        call putc
        pop af
        call verdict
        ld hl,t_paging
        call print
        call paging
        call verdict
        in a,(FORCE)
        im 1
        ei
        ld hl,t_loops
        call print
        call count_loops
        ld hl,t_disk
        call print
        ld a,9                  ; the motors
        out (SYSTEM),a
        call fdc_test
        xor a
        ld (NMIS),a
        ld a,2                  ; its interrupt is now an NMI
        out (SYSTEM),a
        ld a,7
        call fdc_tell
        xor a
        call fdc_tell
        ld b,60
        call wait
        ld a,8
        call fdc_tell
        call fdc_ask
        call fdc_ask
        ld a,10
        out (SYSTEM),a
        ld hl,t_nmi
        call print
        ld a,(NMIS)
        call hex
        ld hl,t_printer
        call print
        call printer
        ld hl,t_beep
        call print

        ld b,4
.beep:  push bc
        ld a,11
        out (SYSTEM),a
        ld b,50
        call wait
        ld a,12
        out (SYSTEM),a
        ld b,30
        call wait
        pop bc
        djnz .beep
        call sound
        ld hl,shows             ; the picture moved up, reversed, off, off and reversed
        ld c,ROLLER
.show:  ld a,(hl)
        inc hl
        or a
        jr z,.shown
        ld c,a
        ld a,(hl)
        inc hl
        out (c),a
        ld b,60
        call wait
        jr .show
.shown: ld hl,t_done
        call print
        jp matrix

; The blocks from 4 on: each page has a byte of its own, which is looked at when all have been written. A = 0, Z: good
blocks: ld a,$80+16             ; with 256K that is the first block again
        out (PAGE1),a
        ld a,$5A
        ld (VARS+10),a
        ld ($4000+VARS+10),a
        cpl
        ld ($4000+VARS+10),a
        ld hl,VARS+10
        cp (hl)
        ld a,16
        jr z,.count
        ld a,32
.count: ld (COUNT),a
        call .all               ; the first time to write, the second time to look
        ld e,0
.all:   ld a,(COUNT)
        ld b,a
.block: dec b
        ld a,b
        cp 3
        jr z,.end
        or $80
        out (PAGE1),a
        ld h,$40
.page:  ld l,b
        ld a,h
        add a,a
        xor b
        ld c,a
        ld a,(hl)
        cp c
        jr z,.same
        ld e,1
.same:  ld (hl),c
        inc h
        bit 7,h
        jr z,.page
        jr .block
.end:   ld a,e
        or a
        ret
COUNT   equ VARS+11

; Paging as the CPC does it: one block to read and another to write, unless FORCE says both are the second
paging: ld a,$86
        out (PAGE1),a
        ld hl,$4321
        ld (hl),$66
        ld a,$65
        out (PAGE1),a
        ld (hl),$55             ; to 5, in both ways
        xor a
        out (FORCE),a
        ld (hl),$77
        ld a,(hl)
        cp $66
        jr nz,.end
        ld a,$10
        out (FORCE),a
        ld a,(hl)
        cp $77
.end:   push af
        ld a,$F0
        out (FORCE),a
        ld a,$81
        out (PAGE1),a
        pop af
        ret

; The printer's status, then either its controller answers, or it is a port for another printer
printer:
        in a,(PRINTER+1)
        cp $BD
        jp z,hex
        call hex
        ld a,' '
        call putc
        ld a,$5A
        out (PRINTER),a
        call .answer
        cp $A5
        call verdict
        ld a,' '
        call putc
        ld a,1                  ; the head
        out (PRINTER+1),a
        call .answer
        jp hex
.answer:
        ld b,20
        call wait
        in a,(PRINTER)
        ret

readline:
        ld a,c
        cp 11
        jr c,.key
        jr nz,.others
        in a,($9F)              ; Kempston's
        jr .stick
.key:   push hl
        ld h,KEYS/256
        or KEYS&$FF
        ld l,a
        ld a,(hl)
        pop hl
        cpl
        ret
.others:
        cp 13
        jr z,.board
        in a,($E0)
        bit 7,a                 ; Cascade's, low when pressed
        ret nz
        cp $7F
        ret z
        xor $60                 ; Spectravideo's
.stick: cp $FF
        ret z
        cpl
        ret
.board: ld a,14                 ; dk'tronics': its chip's port
        out ($AA),a
        in a,($A9)
        ret

; The dk'tronics board, if it is there: two tones, one with the envelope, and the noise
sound:  xor a
        out ($AA),a
        ld a,$5A
        out ($AB),a
        in a,($A9)
        cp $5A
        ret nz
        ld hl,t_sound
        call print
        ld hl,.values
        ld bc,$0E00
.set:   ld a,c
        out ($AA),a
        ld a,(hl)
        out ($AB),a
        inc hl
        inc c
        djnz .set
        ld b,120
        call wait
        ld a,7
        out ($AA),a
        ld a,$3F
        out ($AB),a
        ret
.values: db 142,0, 71,0, 0,0, 8, $1C, 15,16,8, 0,4,14

; The character A at the cursor
putscr: push bc
        push de
        push hl
        cp 13
        jr z,.newline
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,letters-32*8
        add hl,de
        push hl
        ld hl,SCREEN
        ld de,PITCH
        ld a,(CURSOR+1)
        or a
        jr z,.top
.row:   add hl,de
        dec a
        jr nz,.row
.top:   ex de,hl
        ld a,(CURSOR)
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,de
        ex de,hl
        pop hl
        ld bc,8
        ldir
        ld hl,CURSOR
        inc (hl)
        ld a,(hl)
        cp COLUMNS
        jr c,.done
.newline:
        ld hl,CURSOR
        ld (hl),0
        inc hl
        inc (hl)
        ld a,(hl)
        cp ROWS
        jr c,.done
        ld (hl),0
.done:  pop hl
        pop de
        pop bc
        ret

shows:  db SCROLL,40, SCROLL,0, SHOWS,$C0, SHOWS,$00, SHOWS,$80, SHOWS,$40, 0
t_title: db "VITRINE TESTS THE PCW",13,"RAM ",0
t_blocks: db 13,"BLOCKS ",0
t_paging: db 13,"PAGING ",0
t_loops: db 13,"LOOPS ",0
t_disk: db 13,"DISK ",0
t_nmi:  db " NMI ",0
t_printer: db 13,"PRINTER ",0
t_beep: db 13,"BEEPER",0
t_sound: db " SOUND",0
t_done: db " DONE",13,0
        include "../common/z80_ram_test.asm"
        include "../common/z80_wait.asm"
        include "../common/z80_upd765.asm"
        include "../common/z80_matrix.asm"
        include "../common/z80_report.asm"
read_line:                      ; keys_look isn't used
at_line:
key_wanted equ 0
KEYLINES equ 1
letters:
        font 8
