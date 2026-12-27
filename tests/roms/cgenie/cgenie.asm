; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Colour Genie: 4K of program and 4K with the characters. The first and third of the machine's
; four 4K ROMs are the one, the second and fourth the other; the disk box's 8K is both, one after the other. It tests the RAM,
; the colours' and the characters' memory, reads the tape's port, plays the tape's output and the AY-3-8910, looks for the
; disk box and counts loops between two ticks of its timer, shows its characters from the ROM and from the RAM in all sixteen
; colours, the backgrounds and a picture in dots, and then every key, with both sticks and keypads.
        cpu z80
AYREG   equ $F8
AYDATA  equ $F9
CRTREG  equ $FA
CRTDATA equ $FB
CONTROL equ $FF                 ; bit 0 the tape, 2 purple, 3 and 4 the upper characters from the ROM, 5 dots, 6 and 7 the background
KEYS    equ $F800               ; an address bit for each line
COLOURS equ $F000
SHAPES  equ $F400
DISKS   equ $FFE0               ; read: bit 7 the timer; written: the drive
TRACK   equ $FFED
SECTOR  equ $FFEE
VARS    equ $4000
COLUMN  equ VARS+8
BOX     equ VARS+9              ; not 0: there is a disk box
key_wanted equ VARS+32
REPORT  equ $4040
SCREEN  equ $4400
DOTS    equ $5000
STACK   equ $8000
KEYLINES equ 12
AYPORTS equ $40                 ; port A is the sticks' output, port B their input
FIELD   equ 1

        org $0000
        di
        im 1
        ld a,0
        out (CONTROL),a
        ld hl,$8000             ; 16K or 32K?
        ld (hl),$5A
        ld a,(hl)
        ld c,$40
        cp $5A
        jr nz,.sized
        ld c,$80
.sized: ld a,c
        exx
        ld d,a
        exx
        ld d,$40
        ld ix,.main
        jp ram_test
.main:  ld a,e
        exx
        ld e,a
        exx
        jr shapes_test

        org $0038               ; the disk box's timer
        push af
        ld a,(DISKS)
        rlca
        jr nc,.not
        ld a,(TICKS)
        inc a
        ld (TICKS),a
.not:   pop af
        ei
        ret

shapes_test:
        ld d,SHAPES>>8
        ld c,4
        ld ix,tested
        jp ram_test

tested: ld sp,STACK
        ld a,e                  ; the characters' faults
        exx
        push de                 ; pages, faults
        push af
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,wanted
        ld de,key_wanted
        ld bc,KEYLINES
        ldir
        ld hl,text_registers
        call registers
        ld hl,SCREEN
        ld (CURSOR),hl
.clear: ld (hl),' '
        inc hl
        ld a,h
        cp $48
        jr nz,.clear

        ld hl,COLOURS           ; four bits each
        ld bc,$0400
        ld e,0
.fill:  ld a,h
        rlca
        xor l
        ld (hl),a
        inc hl
        dec c
        jr nz,.fill
        djnz .fill
        ld hl,COLOURS
        ld bc,$0400
.check: ld a,h
        rlca
        xor l
        or $F0
        cp (hl)
        jr z,.good
        ld e,1
.good:  ld (hl),1
        inc hl
        dec c
        jr nz,.check
        djnz .check
        ld a,e
        push af

        ld hl,t_title
        call print
        pop bc
        pop hl
        pop de
        push bc
        push hl
        push de
        ld a,d
        call hex
        ld hl,t_pages
        call print
        pop de
        ld a,e
        or a
        call verdict
        ld hl,t_shapes
        call print
        pop af
        or a
        call verdict
        ld hl,t_colours
        call print
        pop af
        or a
        call verdict

        ld hl,t_roms            ; the third ROM like the first, the fourth like the second
        call print
        ld hl,$0000
        ld de,$2000
        call same
        ld a,($1000)
        cp 'V'
        jr z,.roms
        ld c,1
.roms:  ld a,c
        or a
        call verdict
        ld hl,t_port
        call print
        in a,(CONTROL)
        call hex

        ld hl,t_disk
        call print
        ld hl,$0000
        ld de,$C000
        call same
        ld a,c
        or a
        jr z,.box
        ld hl,t_none
        call print
        jr .sounds
.box:   ld a,1
        ld (BOX),a
        ld a,$55                ; its controller's registers
        ld (TRACK),a
        cpl
        ld (SECTOR),a
        ld b,0
.settle: djnz .settle
        ld a,(TRACK)
        cp $55
        jr nz,.box2
        ld a,(SECTOR)
        cp $AA
.box2:  call verdict
        ld hl,t_loops
        call print
        ld a,(DISKS)
        ei
        call count_loops

.sounds:
        ld hl,t_letters
        call print
        ld a,32                 ; from the ROM
.letter: push af
        call putc
        pop af
        inc a
        cp 96
        jr nz,.letter
        ld hl,$1100             ; and from the RAM: white on black, and wider
        ld de,SHAPES
        ld bc,$0200
.white: ld a,(hl)
        cpl
        ld (de),a
        inc hl
        inc de
        dec c
        jr nz,.white
        djnz .white
        ld hl,$1100
        ld bc,$0200
.wide:  ld a,(hl)
        rrca
        and $7F
        or (hl)
        ld (de),a
        inc hl
        inc de
        dec c
        jr nz,.wide
        djnz .wide
        ld hl,SCREEN+9*40
        ld a,128
.upper: ld (hl),a
        inc hl
        inc a
        jr nz,.upper
        ld hl,COLOURS+7*40      ; (the screen starts at $4400: colour 0)
        ld b,220
        ld c,0
.paint: ld a,c
        rrca
        ld (hl),a
        inc hl
        inc c
        djnz .paint

        ld c,20                 ; the tape's output
.pitch: ld d,120
.click: ld a,d
        and 1
        out (CONTROL),a
        ld b,c
.hold:  djnz .hold
        dec d
        jr nz,.click
        ld a,c
        add a,30
        ld c,a
        cp 110
        jr nz,.pitch

        ld hl,t_sound
        call print
        call ay_check
        call verdict
        ld hl,ay_song
        call ay_play

        ld hl,backgrounds       ; and the upper characters from the ROM
        ld d,6
.ground: ld a,(hl)
        inc hl
        out (CONTROL),a
        ld b,8
        call wait
        dec d
        jr nz,.ground
        call dots
        ld hl,SCREEN+23*40
        ld (CURSOR),hl
        ld hl,t_done
        call print
        call sticks_there
.look:  call keys_look
        jr .look

; C is 0 if the 4K at HL and those at DE are the same (the last bytes are the program's end: nothing)
same:   ld bc,$1000
.byte:  ld a,(de)
        cp (hl)
        jr nz,.not
        inc hl
        inc de
        dec bc
        ld a,b
        or c
        jr nz,.byte
        ld c,0
        ret
.not:   ld c,1
        ret

; ---- time ----
count_loops:
        ld a,(TICKS)
        ld l,a
.sync:  ld a,(TICKS)
        cp l
        jr z,.sync
        ld l,a
        ld de,0
.loop:  inc de
        ld a,(TICKS)
        cp l
        jr z,.loop
        ex de,hl
        jp hex16

wait:   push de                 ; B times about a fiftieth of a second
.one:   ld de,1700
.loop:  dec de
        ld a,d
        or e
        jr nz,.loop
        djnz .one
        pop de
        ret

; ---- the picture ----
registers:
        ld b,16                 ; the 6845's, the last one first
.next:  ld a,b
        dec a
        out (CRTREG),a
        ld a,(hl)
        inc hl
        out (CRTDATA),a
        djnz .next
        ret

putscr: push hl
        push de
        ld hl,(CURSOR)
        cp 13
        jr z,.new
        ld (hl),a
        inc hl
        ld a,(COLUMN)
        inc a
        cp 40
        jr nz,.put
        xor a
        jr .put
.new:   ld a,(COLUMN)
        ld e,a
        ld a,40
        sub e
        ld e,a
        ld d,0
        add hl,de
        xor a
.put:   ld (COLUMN),a
        ld (CURSOR),hl
        pop de
        pop hl
        ret

dots:   ld hl,DOTS
        ld b,102                ; lines
.line:  ld a,b
        rrca
        rrca
        rrca
        and 7
        ld de,.shades
        add a,e
        ld e,a
        ld a,(de)
        ld c,40
.byte:  ld (hl),a
        inc hl
        dec c
        jr nz,.byte
        djnz .line
        ld hl,DOTS              ; a line down the page
        ld b,102
        ld a,$C0
.down:  push af
        xor (hl)
        ld (hl),a
        ld de,40
        add hl,de
        pop af
        rrca
        rrca
        jr nc,.same
        inc hl
.same:  djnz .down
        ld hl,dot_registers
        call registers
        ld a,$20
        out (CONTROL),a
        ld b,25
        call wait
        ld hl,text_registers
        call registers
        xor a
        out (CONTROL),a
        ret
.shades: db $00,$E4,$55,$1B,$AA,$33,$FF,$CC

; ---- the keys ----
; Lines 0 to 7 are the keyboard's, 8 to 10 the keypads' columns, two in each, and 11 the sticks: to the right and up in the
; upper half, to the left and down in the lower.
read_line:
        push hl
        push de
        ld a,c
        cp 8
        jr nc,.sticks
        inc a
        ld e,a
        xor a
        scf
.bit:   rla
        dec e
        jr nz,.bit
        ld l,a
        ld h,KEYS>>8
        ld a,(hl)
        jr .done
.sticks: jr z,.first
        cp 10
        jr z,.third
        jr nc,.levers
        ld de,$FBF7
        jr .pads
.first: ld de,$FDFE
        jr .pads
.third: ld de,$DFEF
.pads:  ld a,d
        call .select
        cpl
        and 15
        rlca
        rlca
        rlca
        rlca
        ld d,a
        ld a,e
        call .select
        cpl
        and 15
        or d
        jr .done
.levers: ld a,48
        call .select
        and $F0
        ld d,a
        ld a,16
        call .select
        cpl
        and $F0
        rrca
        rrca
        rrca
        rrca
        or d
.done:  pop de
        pop hl
        ret
.select: push de
        ld e,14
        call ay_write
        inc e
        call ay_read
        pop de
        ret

; Without the interface nothing pulls the port down, and its lines have no keys
sticks_there:
        ld a,$3F
        call read_line.select
        inc a
        ret nz
        ld hl,key_wanted+8
        ld (hl),a
        inc hl
        ld (hl),a
        inc hl
        ld (hl),a
        inc hl
        ld (hl),a
        ret

at_line:
        ld a,c                  ; two to a row
        rrca
        and 7
        add a,15
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld d,h
        ld e,l
        add hl,hl
        add hl,hl
        add hl,de
        ld a,c
        rrca
        sbc a,a
        and 10
        inc a
        ld e,a
        ld d,SCREEN>>8
        add hl,de
        ld (CURSOR),hl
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
        in a,(AYDATA)
        ret

        include ../common/z80_ram_test.asm
        include ../common/z80_report.asm
        include ../common/z80_ay.asm

text_registers:                 ; from R15 down
        db $D0,$07,0,$04,7,$67,7,0,31,25,0,38,150,52,40,70
dot_registers:
        db 0,0,0,$10,0,32,1,0,116,102,31,126,150,52,40,70
wanted: db $FF,$FF,$FF,$F7,$FF,$FF,$FF,$9B,$FF,$FF,$FF,$FF
backgrounds: db $04,$40,$80,$C0,$18,$00

t_title: db "TEST ROM - COLOUR GENIE",13,0
t_pages: db " PAGES OF RAM ",0
t_shapes: db 13,"SHAPES ",0
t_colours: db ", COLOURS ",0
t_roms: db 13,"ROMS ",0
t_port: db ", PORT ",0
t_disk: db 13,"DISK BOX ",0
t_none: db "NONE",0
t_loops: db ", LOOPS ",0
t_letters: db 13,13,0
t_sound: db 13,13,13,13,13,13,"SOUND ",0
t_done: db "DONE",0

        org $1000
        db "VITRINE'S OWN"
        org $1000+32*8
        font 8
        org $1FFF
        db 0
