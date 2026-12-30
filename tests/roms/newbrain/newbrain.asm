; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Grundy NewBrain: the 8K at &E000, which the machine sees everywhere until its power has
; settled. It then tests the RAM, looks at the other ROMs, counts loops between two pictures without and with one on the
; screen, which takes the bus for every character, tests the expansion interface's paging and RAM and calls the disk
; controller, whose program is in disk.asm; it talks to the COP420 (keys.asm), which looks at the keys and lights the model
; AD's display, shows text and graphics in every mode, and then every key.
        cpu z80
PAGE    equ $02                 ; the expansion's page registers, their number on the upper address lines
QUIET   equ $04                 ; ends the clock's interrupt
CHIP    equ $06                 ; the COP420
ENABLE  equ $07
PLACE   equ $08                 ; the picture's address, by 128
MODE    equ $0C
STATUS  equ $14
CONTROL equ $FF
PICTURE equ $04                 ; on, and the clock too
SCREEN  equ $4000
SECOND  equ $5000
VARS    equ $6000
COLUMN  equ VARS+8
ROW     equ VARS+9
CHECK   equ VARS+10             ; what the COP420 says of itself
key_wanted equ VARS+32
KEYBITS equ VARS+48
LIGHTS  equ VARS+64             ; the display's sixteen characters, two bytes each
REPORT  equ VARS+$80
STACK   equ $7000
SAID    equ $7E00               ; the disk controller's answer, its first byte last
KEYLINES equ 8

        org $E000
        jp start                ; seen at 0 as well
start:  di
        xor a
        out (ENABLE),a
.power: in a,(STATUS)
        bit 1,a
        jr nz,.power
        ld d,0
        ld c,$80
        ld ix,.main
        jp ram_test
.main:  ld sp,STACK
        push de
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,wanted
        ld de,key_wanted
        ld bc,KEYLINES
        ldir
        ld hl,lights
        ld de,LIGHTS
        ld bc,32
        ldir
        ld hl,SCREEN
        ld de,SCREEN+1
        ld bc,18*64-1
        ld (hl),' '
        ldir
        call graphics
        xor a
        out (MODE),a
        ld a,SCREEN>>7
        out (PLACE),a
        ld a,VECTOR>>8
        ld i,a
        im 2

        ld hl,t_title
        call print
        pop de
        ld a,e
        or a
        call verdict
        ld hl,t_roms            ; each begins with its number
        call print
        ld a,($A000)
        cp 5
        jr nz,.rom
        ld a,($C000)
        cp 6
.rom:   call verdict
        ld hl,t_loops
        call print
        call loops
        ld a,PICTURE
        out (ENABLE),a
        ld a,' '
        call putc
        call loops
        in a,($10)              ; only the expansion answers here
        or a
        call z,expansion
        ei
        ld b,40
        call wait
        ld hl,t_chip
        call print
        ld a,(CHECK)
        call hex
        call modes
        ld hl,t_done
        call print
.look:  call keys_look
        jr .look

test_ram:                       ; as ram_test, with a stack
        ld ix,.back
        jp ram_test
.back:  ret

; Loops of 37 T-states from one clock interrupt to the next, seen in the status; no interrupts.
loops:  call .clock
        ld hl,0
.loop:  inc hl
        in a,(STATUS)
        bit 5,a
        jr nz,.loop
        jp hex16
.clock: in a,(QUIET)
.wait:  in a,(STATUS)
        bit 5,a
        jr nz,.wait
        in a,(QUIET)
        ret

; ---- the expansion interface: 8K pages by number, through one of two sets of eight registers ----
expansion:
        ld hl,t_expansion
        call print
        ld hl,pages             ; both sets as the machine is without them
        ld b,0
.set:   ld a,(hl)
        inc hl
        cpl
        ld c,PAGE
        out (c),a
        ld a,b
        add a,$10
        ld b,a
        jr nz,.set
        ld bc,$0100+CONTROL
        ld a,1
        out (c),a
        ld b,8                  ; each page of its RAM its number, the last one first
.mark:  ld a,b
        add a,$17
        call .window
        ld a,b
        dec a
        ld ($8010),a
        djnz .mark
        ld c,0
.count: ld a,c
        add a,$18
        call .window
        ld a,($8010)
        cp c
        jr nz,.counted
        inc c
        bit 3,c
        jr z,.count
.counted:
        ld a,c
        call hex
        ld a,' '
        call putc
        ld b,8
        ld e,0
.test:  ld a,b
        add a,$17
        call .window
        push bc
        push de
        ld d,$80
        ld c,$20
        call test_ram
        ld a,e
        pop de
        or e
        ld e,a
        pop bc
        djnz .test
        ld a,e
        or a
        call verdict
        ld hl,t_paged
        call print
        ld b,3                  ; its ROMs, pages 2 to 4
        ld e,0
.rom:   ld a,b
        inc a
        call .window
        ld d,a
        ld a,($8000)
        sub d
        or e
        ld e,a
        djnz .rom
        ld a,3                  ; and the other set: its page 2 while the first has 3
        call .window
        ld bc,$9000+PAGE
        ld a,~2&$FF
        out (c),a
        ld bc,$0100+CONTROL
        ld a,5
        out (c),a
        ld a,($8000)
        sub 2
        or e
        ld e,a
        ld a,1
        out (c),a
        ld a,($8000)
        sub 3
        or e
        call verdict
        ld a,8                  ; the disk controller's board
        call .window
        ld a,($8000)
        cp 8
        jr nz,.off
        call disks
.off:   ld bc,$0100+CONTROL
        xor a
        out (c),a
        ret
.window:                        ; page A at &8000
        push bc
        ld bc,$8000+PAGE
        cpl
        out (c),a
        cpl
        pop bc
        ret

disks:  ld hl,t_disks
        call print
        xor a
        ld (SAID),a
        ld bc,$0200+CONTROL
        ld a,$A0                ; let it run, and call it
        out (c),a
        ld hl,0
        ld b,40
.wait:  ld a,(SAID)
        or a
        jr nz,.there
        dec l
        jr nz,.wait
        dec h
        jr nz,.wait
        djnz .wait
.there: ld bc,$0200+CONTROL
        xor a
        out (c),a
        ld hl,SAID
        jp print

; ---- the picture ----
; Two rows without a character and then graphics: a sloping chequer, 40 bytes a line.
graphics:
        ld hl,SCREEN+18*64
        ld d,h
        ld e,l
        inc de
        ld bc,70*40-1
        ld (hl),0
        ldir
        ld hl,SCREEN+18*64+8
        ld bc,68*40
.next:  ld a,b
        xor l
        and $1F
        cp 24
        ld a,l
        jr c,.put
        ld a,$F0
.put:   ld (hl),a
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,.next
        ret

; All 256 characters in rows of 80, with ten lines and with eight, and the graphics with their margins.
modes:  ld hl,SECOND
        ld bc,$1000
.fill:  ld a,l
        or a
        jr nz,.some
        inc a
.some:  ld (hl),a
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,.fill
        ld a,SECOND>>7
        out (PLACE),a
        ld hl,ways
.way:   ld a,(hl)
        or a
        jr z,.narrow
        inc hl
        out (MODE),a
        ld b,12
        call wait
        jr .way
.narrow: ld a,SCREEN>>7
        out (PLACE),a
        ld a,$04
        out (MODE),a
        ld b,12
        call wait
        xor a
        out (MODE),a
        ld a,SCREEN>>7
        out (PLACE),a
        ret

putscr: push hl
        push de
        cp 13
        jr z,.new
        ld hl,(ROW-1)           ; the row, by 256
        ld l,0
        srl h
        rr l
        srl h
        rr l
        ld de,(COLUMN)
        ld d,0
        add hl,de
        ld de,SCREEN+2
        add hl,de
        ld (hl),a
        ld a,(COLUMN)
        inc a
        cp 40
        jr c,.put
.new:   ld hl,ROW
        inc (hl)
        xor a
.put:   ld (COLUMN),a
        pop de
        pop hl
        ret

read_line:                      ; two of the COP420's rows
        push hl
        push de
        ld a,c
        add a,a
        ld e,a
        ld d,0
        ld hl,KEYBITS
        add hl,de
        ld e,(hl)
        inc hl
        ld a,(hl)
        rlca
        rlca
        rlca
        rlca
        or e
        pop de
        pop hl
        ret

at_line:
        ld a,c                  ; four to a row
        rrca
        rrca
        and 3
        add a,14
        ld (ROW),a
        ld a,c
        and 3
        ld l,a
        add a,a
        add a,a
        add a,a
        add a,l
        ld (COLUMN),a
        ret

; ---- interrupts: the clock's, and the COP420's, which brings a row of keys and wants the next character of the display ----
interrupt:
        push af
        push bc
        push de
        push hl
        in a,(STATUS)
        bit 5,a
        jr nz,.chip
        in a,(QUIET)
        ld hl,TICKS
        inc (hl)
.chip:  in a,(STATUS)
        rlca
        jr c,.done
        in a,(CHIP)
        ld c,a
        rrca
        rrca
        rrca
        rrca
        and 15
        ld e,a
        ld d,0
        ld hl,KEYBITS
        add hl,de
        ld a,c
        and 15
        ld (hl),a
        ld a,e
        inc a
        and 15
        add a,a
        ld e,a
        ld hl,LIGHTS
        add hl,de
        ld a,(hl)
        out (CHIP),a
.second: in a,(STATUS)
        rlca
        jr c,.second
        in a,(CHIP)
        ld (CHECK),a
        inc hl
        ld a,(hl)
        out (CHIP),a
.done:  pop hl
        pop de
        pop bc
        pop af
        ei
        ret

; B pictures
wait:   ld a,(TICKS)
.same:  push hl
        ld hl,TICKS
        cp (hl)
        pop hl
        jr z,.same
        djnz wait
        ret

        include ../common/z80_ram_test.asm
        include ../common/z80_report.asm

wanted: db $F2,$FF,$FF,$FF,$FF,$FF,$FF,$FF
; TEST ROM, and then the strokes in pairs, and all of them
lights: db $90,$04,$82,$71,$83,$61,$90,$04,$00,$00,$C2,$72,$C1,$51,$65,$50
        db $C0,$00,$01,$01,$00,$50,$02,$20,$24,$00,$10,$04,$00,$0A,$FF,$7F
pages:  db $14,$14,$15,$15,$16,$16,$17,$17,$20,$20,5,5,6,6,7,7
ways:   db $40,$41,$42,$4A,$48,0

t_title: db "TEST ROM - GRUNDY NEWBRAIN",13,"32K OF RAM ",0
t_roms: db 13,"ROMS ",0
t_loops: db 13,"LOOPS WITHOUT AND WITH A PICTURE",13,0
t_expansion: db 13,"EXPANSION RAM ",0
t_paged: db 13,"PAGED ROMS ",0
t_disks: db 13,"DISK CONTROLLER ",0
t_chip: db 13,"KEYBOARD CHIP ",0
t_done: db 13,"DONE",0
        ds $FEFF-$,$FF
VECTOR: dw interrupt
        ds $10000-$,$FF
