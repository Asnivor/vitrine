; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Sprinter, 8K over and over in its 256K. At power on it sends the logic 4096 bytes in place of its
; configuration, after which the machine starts again. Then it makes the table of ports, as it likes them; tests 32K of RAM and
; looks for the rest, tests the fast RAM and RAM in the ROM's place; draws text, dots in 256 and 16 colours and a Spectrum's
; characters; has the accelerator fill, copy and join; tries both speeds, the timers, the disks' controllers, the clock
; and the mouse; plays the AY, the Covox and the beeper; and shows the keys, as a Spectrum's and as they are sent, and
; both joypads.
        cpu z80
; The ports, as our table has them: only bits 0 to 2 and 5 to 7 count
FLOPPY  equ $00
BETA    equ $04
PAD     equ $05
IDE     equ $20
CABLE   equ $42
CLOCK   equ $45                 ; read, address, write
KEYS    equ $60
AYREAD  equ $61
KEMPSTON equ $62
COVOX   equ $63
AYREG   equ $65
AYDATA  equ $66
ROMPAGE equ $67
P1FFD   equ $80
BORDER  equ $82
ALLMODE equ $83                 ; bit 0: the accelerator, and no Spectrum's screen
LINE    equ $84                 ; which line of the picture pages 50 to 5F show
LOWMODE equ $86                 ; bit 1: bit 0 is the speed. Bit 6 of the port: RAM at 0 can't be written
MODE    equ $C6
TOPPAGE equ $A3
LOWPAGE equ $A4
SOUND   equ $C0
CTC     equ $10
SIOA    equ $18
SIOB    equ $1A
PIOA    equ $1C
PIOB    equ $1E

VARS    equ $8000
SCANNED equ VARS+8              ; the last byte from the keyboard
PADS    equ VARS+16             ; three for each joypad
HELD    equ VARS+32
REPORT  equ $8100
BLOCK   equ $8800
RUN     equ $B000
STACK   equ $BF00
COLUMNS equ 80
ROWS    equ 20
LINES   equ 15
AYPORTS equ 0
FIELD   equ 1
MARK    equ $A55A

        org 0
        di
        jp start
        ds $38-$,0
        push af                 ; the picture's
        push hl
        ld hl,TICKS
        inc (hl)
        pop hl
        pop af
        ei
        ret
        ds $66-$,0
        retn

start:  ld hl,($C000)           ; page 40, before any port has been read
        ld de,MARK
        or a
        sbc hl,de
        jr z,loaded
        ld ($C000),de
        ld a,2                  ; the processor's chip select ends at 3FFF, and what is past it is the logic's
        out ($EE),a
        ld a,3
        out ($EF),a
        ld hl,0
        ld de,$4000
        ld bc,$1000
        ldir                    ; the last one starts the machine again
loaded: ld hl,0
        ld ($C000),hl
        ld d,$40
        ld c,$80
        ld ix,.tested
        jp ram_test
.tested:
        ld sp,STACK
        push de
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,ports             ; the table: a block of 128, and all the others the same
.port:  ld a,(hl)
        inc hl
        cp $FF
        jr z,.filled
        ld c,a
        and $67
        bit 7,c
        jr z,.low
        or 8
.low:   ld e,a
        ld d,BLOCK/256
        ld a,(hl)
        inc hl
        ld (de),a
        set 4,e
        ld (de),a
        jr .port
.filled: ld de,$C000
.copy:  ld hl,BLOCK
        ld bc,128
        ldir
        ld a,d
        or a
        jr nz,.copy
        in a,(CLOCK)            ; now ports work
        ld a,1
        out (ALLMODE),a
        ld a,3                  ; 21 MHz
        out (MODE),a
        call accelerate
        push af
        call pages
        push af
        call picture
        im 1
        ei

        ld hl,t_title
        call print
        pop bc
        pop hl
        pop de
        push hl
        push bc
        ld a,e
        or a
        call verdict
        ld hl,t_pages
        call print
        pop af
        call hex
        ld hl,t_fast
        call print
        di
        ld hl,fast
        call from_ram
        ei
        or a
        call verdict
        ld hl,t_low
        call print
        di
        ld hl,low
        call from_ram
        ei
        or a
        call verdict
        ld hl,t_accelerator
        call print
        pop af
        or a
        call verdict
        ld hl,t_loops
        call print
        ld a,2
        out (MODE),a
        call count_loops
        ld a,3
        out (MODE),a
        ld a,' '
        call putc
        call count_loops
        ld hl,t_timer
        call print
        ld a,$07                ; channel 1, from its own clock
        out (CTC+1),a
        xor a
        out (CTC+1),a
        in a,(CTC+1)
        ld e,a
        ld b,0
.time:  djnz .time
        in a,(CTC+1)
        cp e
        ld a,0
        jr nz,.runs
        inc a
.runs:  or a
        call verdict
        ld hl,t_clock
        call print
        ld e,9
        call clock
        ld e,8
        call clock
        ld e,7
        call clock
        ld hl,t_floppy
        call print
        ld a,$04
        out (BETA),a
        ld c,FLOPPY
        call wd_test
        ld hl,t_ide             ; the CD-ROM drive's signature
        call print
        out (CABLE),a
        ld bc,$0100+IDE+6
        ld a,$B0
        out (c),a
        inc c
        ld a,$08                ; it resets itself
        out (c),a
        ld b,2
        call wait
        ld bc,IDE+5
        in a,(c)
        call hex
        dec c
        in a,(c)
        call hex
        ld hl,t_mouse
        call print
        call serial
        call hex
        ld hl,t_sound
        call print
        call ay_check
        call verdict
        ld hl,ay_song
        call ay_play
        call covox
        call beep
        ld hl,t_done
        call print
.drain: in a,(SIOA)
        in a,(SIOA+1)
        rrca
        jr c,.drain
        jp matrix

; The routine at HL, in RAM; its length is the word before it
from_ram:
        dec hl
        ld b,(hl)
        dec hl
        ld c,(hl)
        inc hl
        inc hl
        ld de,RUN
        ldir
        ld hl,ram_test          ; and the test
        ld bc,ram_test_end-ram_test
        ld de,RUN+$100
        ldir
        jp RUN

; The fast RAM, four pages at 0
        dw fast_end-fast
fast:   in a,($FB)
        ld bc,$0400
.page:  push bc
        ld a,4
        sub b
        out (ROMPAGE),a
        ld d,0
        ld c,$40
        ld ix,RUN+.tested-fast
        jp RUN+$100
.tested:
        pop bc
        ld a,c
        or e
        ld c,a
        djnz .page
        xor a
        out (ROMPAGE),a
        in a,($7B)
        ld a,c
        ret
fast_end:

; RAM at 0: page 6, as the Spectrum 128 with a disk has it
        dw low_end-low
low:    ld a,6
        out (LOWPAGE),a
        out (TOPPAGE),a
        ld hl,$C123
        ld (hl),$5A
        ld a,1
        out (P1FFD),a
        ld a,3
        out (LOWMODE),a
        ld a,2
        out ($3C),a
        ld hl,$0123
        ld e,(hl)
        ld (hl),$A5
        out ($7C),a             ; (A = 2 still)
        ld a,3
        out (MODE),a
        xor a
        out (P1FFD),a
        ld a,($C123)
        sub $A5
        ret nz
        ld a,e
        sub $5A
        ret
low_end:

; How many pages there are, by a mark in each 256 bytes. 2 and 5 are in use, 40 has the ports, and 50 to 5F are the picture
pages:  call .all
.all:   ld bc,0
.page:  ld a,b
        cp 2
        jr z,.next
        cp 5
        jr z,.next
        cp $40
        jr z,.next
        and $F0
        cp $50
        jr z,.next
        ld a,b
        out (TOPPAGE),a
        ld hl,$C000
        ld e,0
.byte:  ld a,b
        rlca
        rlca
        xor h
        ld d,a
        ld a,(hl)
        cp d
        jr z,.same
        ld e,1
.same:  ld (hl),d
        inc h
        jr nz,.byte
        dec e
        jr z,.next
        inc c
.next:  inc b
        jr nz,.page
        ld a,c
        ret

; The accelerator: 64 bytes filled, 64 copied, and joined with others. A = 0: good
accelerate:
        ld hl,$9000             ; 9000: a pattern
        ld c,64
.make:  ld a,l
        add a,a
        xor l
        ld (hl),a
        inc l
        dec c
        jr nz,.make
        ld hl,$9100
        ld de,$9000
        ld bc,$9200
        ld d,d
        ld a,64
        ld c,c                  ; 9100: all 40
        ld (hl),a
        ld l,l                  ; both, in the buffer
        ld a,(de)
        xor (hl)
        ld (bc),a
        ld b,b
        ld b,64
        ld hl,$9200
.look:  ld d,$90
        ld e,l
        ld a,(de)
        xor $40
        cp (hl)
        jr nz,.bad
        inc l
        djnz .look
        ld a,(hl)               ; and no more than that
        ret
.bad:   ld a,1
        ret

; The picture. BC, DE and HL are lost
picture:
        ld a,$50
        out (TOPPAGE),a
        ld e,0                  ; all of it to 0, 256 at a time
.clear: ld a,e
        out (LINE),a
        ld hl,$C000
        ld b,4
.quarter:
        ld d,d
        ld a,0
        ld c,c
        ld (hl),a
        ld b,b
        inc h
        djnz .quarter
        inc e
        jr nz,.clear
.colour: ld a,e                 ; the palettes
        out (LINE),a
        ld hl,$C3E0             ; 256 colours
        and $E0
        ld (hl),a
        inc l
        ld a,e
        rlca
        rlca
        rlca
        ld d,a
        and $E0
        ld (hl),a
        inc l
        ld a,d
        rlca
        rlca
        rlca
        and $C0
        ld (hl),a
        inc l
        inc l
        ld a,e                  ; 16
        rlca
        rlca
        rlca
        rlca
        ld (hl),a
        inc l
        cpl
        ld (hl),a
        inc l
        rlca
        ld (hl),a
        ld l,$F0                ; and a Spectrum's attributes: paper, ink, and both while they flash
        call paper
        call spectrum
        ld a,e
        call spectrum
        ld a,e
        bit 7,e
        call z,paper
        call spectrum
        ld a,e
        bit 7,e
        call nz,paper
        call spectrum
        inc e
        jr nz,.colour

        ld hl,letters           ; characters
        ld c,32
.letter: ld a,c
        out (LINE),a
        push bc
        ld de,$C000
        ld bc,8
        ldir
        pop bc
        inc c
        ld a,c
        cp 96
        jr nz,.letter
        ld a,7                  ; and their colour
        out (LINE),a
        ld ($C018),a
        ld c,0                  ; dots
.dots:  ld a,c
        out (LINE),a
        rlca
        rlca
        rlca
        ld hl,$C040
        ld de,320
.dot:   ld (hl),a
        inc hl
        inc a
        dec e
        jr nz,.dot
        dec d
        jp p,.dot
        inc c
        bit 6,c
        jr z,.dots

        ld c,0                  ; the squares: column C, row B
.column: ld b,0
        ld a,c
        add a,a
        inc a
        ld e,a
        out (LINE),a
        ld hl,$C300
.square: call square
        ld a,e
        inc a
        out (LINE),a
        call square
        ld a,e
        out (LINE),a
        inc l
        inc l
        inc l
        inc l
        inc b
        ld a,b
        cp 40
        jr nz,.square
        inc c
        ld a,c
        cp 56
        jr nz,.column

        xor a                   ; what goes to a Spectrum's screen now makes the seventh group of characters
        out (ALLMODE),a
        ld a,$0E
        out (LINE),a
        ld hl,$4000
.shape: ld a,l
        rrca
        rrca
        xor h
        xor l
        ld (hl),a
        inc l
        bit 7,l
        jr z,.shape
        ld l,0
        inc h
        bit 3,h
        jr z,.shape
        ld h,$58
.attribute:
        ld a,l
        add a,a
        ld (hl),a
        inc l
        jp p,.attribute
        ld a,1
        out (ALLMODE),a
        ret

paper:  ld a,e
        rrca
        rrca
        rrca
        ret
; The colour in A's three low bits, as bright as attribute E says
spectrum:
        and 7
        ld c,a
        bit 1,c
        call .part
        bit 2,c
        call .part
        bit 0,c
        call .part
        inc l
        ret
.part:  ld a,0
        jr z,.dark
        ld a,$C0
        bit 6,e
        jr z,.dark
        ld a,$FF
.dark:  ld (hl),a
        inc l
        ret

; The first bytes of the square at column C and row B, at HL
square: push hl
        push de
        ld d,$F0                ; the border
        ld a,c
        cp 40
        jr nc,.outside
        ld a,b
        cp 32
        jr nc,.outside
        cp 20
        jr c,.text
        cp 28
        jr nc,.spectrum
        ld a,c                  ; dots
        rrca
        rrca
        rrca
        and 7
        inc a
        or $20
        ld d,a
        ld a,b
        sub 20
        rlca
        rlca
        rlca
        ld e,a
        ld a,c
        and 7
        or e
        ld e,a
        ld a,b
        cp 24
        jr c,.put
        cp 26
        jr nc,.large
        ld a,d                  ; 16 colours
        xor $60
        ld d,a
        jr .put
.large: rrca                    ; dots of twice the size: a quarter
        ld a,c
        rla
        and 3
        or 4
        ld (hl),d
        inc l
        ld (hl),e
        inc l
        ld (hl),a
        jr .end
.put:   ld (hl),d
        inc l
        ld (hl),e
        jr .end
.text:  ld de,$1020
        ld (hl),d
        inc l
        ld (hl),e
        inc l
        ld (hl),7
        jr .end
.spectrum:
        ld d,$FC
        ld a,c
        sub 4
        cp 32
        jr nc,.put
        ld e,a
        ld a,b
        sub 28
        rrca
        rrca
        rrca
        or e
        ld (hl),$37
        inc l
        ld (hl),a
        inc l
        ld (hl),a
        jr .end
.outside:
        ld a,b                  ; the interrupt comes where these end
        cp 36
        jr nz,.put
        ld a,c
        cp 48
        jr c,.put
        ld d,$FD
        jr .put
.end:   pop de
        pop hl
        ret

; The clock's register E
clock:  ld a,e
        out (CLOCK+1),a
        in a,(CLOCK)
        jp hex

; Both serial ports; the mouse says M when it gets its power. A = what it said
serial: ld hl,.table
        ld b,.end-.table
        ld c,SIOA+1
        otir
        ld hl,.table
        ld b,.end-.table
        ld c,SIOB+1
        otir
        ld a,5
        out (SIOB+1),a
        ld a,$EA
        out (SIOB+1),a
        ld a,$CF                ; the PIO: A all in, B out
        out (PIOA+1),a
        ld a,$FF
        out (PIOA+1),a
        ld a,$0F
        out (PIOB+1),a
        xor a
        out (PIOB),a
        ld b,30
.wait:  halt
        in a,(SIOB+1)
        rrca
        jr c,.said
        djnz .wait
        ret
.said:  in a,(SIOB)
        ret
.table: db $18, 4,$44, 3,$C1, 5,$68
.end:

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
        in a,(AYREAD)
        ret

covox:  ld e,120                ; sample by sample
.wave:  ld a,$C0
        out (COVOX),a
        ld b,0
.on:    djnz .on
.on2:   djnz .on2
        ld a,$40
        out (COVOX),a
.off:   djnz .off
.off2:  djnz .off2
        dec e
        jr nz,.wave
        ld a,$C9                ; then stereo from its buffer: another tone on each side
        out (SOUND),a
        ld b,128
.fill:  ld a,b
        rlca
        rlca
        rlca
        rlca
        out (COVOX),a
        ld a,b
        rlca
        rlca
        rlca
        out (COVOX),a
        djnz .fill
        ld b,12
        call wait
        xor a
        out (SOUND),a
        ld a,$80
        out (COVOX),a
        ret

beep:   ld e,200
.wave:  ld a,$12
        out (BORDER),a
        ld b,0
.on:    djnz .on
        ld a,2
        out (BORDER),a
.off:   djnz .off
        dec e
        jr nz,.wave
        xor a
        out (BORDER),a
        ret

readline:
        call scan
        ld a,c
        cp 8
        jr z,.pads
        jr nc,.others
        push bc
        ld b,a                  ; a Spectrum's half row
        ld a,$7F
        inc b
.select: rlca
        djnz .select
        ld b,a
        ld c,KEYS
        in a,(c)
        or $E0
        pop bc
        ret
.pads:  call pads
.others:
        ld a,c
        cp 14
        jr z,.mouse
        add a,PADS-8&$FF
        ld l,a
        ld h,PADS/256
        ld a,(hl)
        ret
.mouse: ld a,$FA
        in a,(KEMPSTON)
        ret

; What the keyboard has sent, without the bytes for keys that go up
scan:   in a,(SIOA+1)
        rrca
        ret nc
        in a,(SIOA)
        ld hl,SCANNED
        ld e,(hl)
        ld (hl),a
        cp $F0
        ret z
        inc e
        ld d,a
        ld a,e
        cp $F1
        ret z
        ld a,d
        push bc
        call hex
        pop bc
        ret

; The joypads: after each interrupt they give their buttons a few at a time, as a line goes up and down
pads:   ld a,(TICKS)
        ld l,a
.wait:  push hl
        call scan
        pop hl
        ld a,(TICKS)
        cp l
        jr z,.wait
        ld hl,PADS
        call .read
        ld e,1
        call .phase
        call .read
        ld a,(PADS+1)           ; A and Start; the others say here that it is a joypad
        or $0F
        ld (PADS+1),a
        ld a,(PADS+4)
        or $0F
        ld (PADS+4),a
.next:  inc e
        call .phase
        ld a,e
        cp 6
        jr nz,.next
.read:  in a,(PAD)
        cpl
        or $C0
        ld (hl),a
        inc l
        inc l
        inc l
        in a,(PIOA)
        or $C0
        ld (hl),a
        dec l
        dec l
        ret
.phase: ld a,e
        rrca
        ld a,0
        rra
        out (PIOB),a
        cpl
        and $80
        or $6A
        ld d,a
        ld a,5
        out (SIOB+1),a
        ld a,d
        out (SIOB+1),a
        ret

; The character A at the cursor
putscr: push hl
        cp 13
        jr z,.newline
        push af
        ld a,$50
        out (TOPPAGE),a
        ld a,(CURSOR)
        inc a
        out (LINE),a
        ld a,(CURSOR+1)
        add a,a
        add a,a
        inc a
        ld l,a
        ld h,$C3
        pop af
        ld (hl),a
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
        ret

; Each port and what it is
ports:  db $00,$10, $01,$11, $02,$12, $03,$13, $04,$14, $05,$15, $06,$16, $07,$17
        db $20,$20, $21,$21, $22,$22, $23,$23, $24,$24, $25,$25, $26,$26, $27,$27
        db $40,$28, $41,$2A, $42,$2B, $43,$2C, $44,$2D, $45,$1C, $46,$1D, $47,$1E
        db $60,$40, $61,$52, $62,$58, $63,$88, $65,$90, $66,$91, $67,$8F
        db $80,$C0, $81,$C1, $82,$C2, $83,$C3, $84,$C4, $85,$C5, $86,$C6, $87,$C7
        db $A3,$F0, $A4,$E8, $C0,$89, $C6,$C6, $FF

t_title: db "VITRINE TESTS THE SPRINTER",13,"RAM ",0
t_pages: db "  PAGES ",0
t_fast: db "  FAST RAM ",0
t_low:  db "  RAM AT 0 ",0
t_accelerator: db 13,"ACCELERATOR ",0
t_loops: db "  LOOPS ",0
t_timer: db 13,"TIMER ",0
t_clock: db "  CLOCK ",0
t_floppy: db 13,"FLOPPY ",0
t_ide:  db "  CD ",0
t_mouse: db "  MOUSE ",0
t_sound: db 13,"SOUND ",0
t_done: db " DONE",13,0
        include "../common/z80_ram_test.asm"
        include "../common/z80_wait.asm"
        include "../common/z80_wd.asm"
        include "../common/z80_ay.asm"
        include "../common/z80_matrix.asm"
        include "../common/z80_report.asm"
read_line:                      ; keys_look isn't used
at_line:
key_wanted equ 0
KEYLINES equ 1
letters:
        font 8
