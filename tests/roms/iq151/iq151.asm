; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the IQ 151: 4K in the place of its monitor, with letters for either text module (font32.asm,
; font64.asm). It writes what it finds:
;   line 0      the title
;   lines 2-3   how far the RAM goes and whether it is good; the text module's memory, tested before anything is written
;   line 4      GRAFIK's memory, whose pattern stays below the text
;   lines 5-6   loops counted between two frame interrupts, and the same with a look at the text's memory in each, for
;               which the processor waits while a line is drawn
;   line 7      the speaker: a low, a middle and a high tone
;   lines 9-10  the keyboard's eight lines, in hexadecimal: each keeps the last code that wasn't its first
; Only instructions of the 8080, in the Z80's names.
        cpu z80
STARTING equ $80                ; bit 0 takes the ROM's second half away from 0
PPI     equ $84
FRAMES  equ $0300               ; frame interrupts so far
CURSOR  equ $0302               ; the address in the text module
WIDTH   equ $0304               ; its characters to a line
TEXT    equ $0306               ; its first address
IDLE    equ $0310               ; what each line of keys gives with none down
SEEN    equ $0320               ; and the last that was something else
LOOK    equ $0330
RAM_FIRST equ 0
RAM_END equ $E0

        org $F000
        ds $30,$FF
        push af                 ; $F030: the interrupt controller calls here for its input 6, the picture's end
        push hl
        ld hl,(FRAMES)
        inc hl
        ld (FRAMES),hl
        ld a,$20
        out ($88),a
        pop hl
        pop af
        ei
        ret

; what is used after the start
putc:   push hl
        ld hl,(CURSOR)
        ld (hl),a
        inc hl
        ld (CURSOR),hl
        pop hl
        ret

; HL's text at the start of line A
print_at:
        push hl
        push de
        push af
        ld hl,(WIDTH)
        ex de,hl
        ld hl,(TEXT)
        pop af
.line:  or a
        jp z,.there
        add hl,de
        dec a
        jp .line
.there: ld (CURSOR),hl
        pop de
        pop hl
        jp print

; a tone: DE half periods, each of 24 cycles times B and 44 more
tone:   ld a,$07                ; bit 3 of port C on
        out (PPI+3),a
        ld c,b
.high:  dec c
        nop
        nop
        jp nz,.high
        ld a,$06
        out (PPI+3),a
        ld c,b
.low:   dec c
        nop
        nop
        jp nz,.low
        dec de
        ld a,d
        or e
        jp nz,tone
        ret

; the eight lines' codes, to HL: port B drives them and port A reads
look:   ld b,8
        ld c,$FE
.next:  ld a,c
        out (PPI+1),a
        in a,(PPI)
        ld (hl),a
        inc hl
        ld a,c
        rlca
        ld c,a
        dec b
        jp nz,.next
        ret

t_title: db "VITRINE TEST ROM - IQ 151",0
t_ram:  db "RAM TO ",0
t_video: db "TEXT RAM ",0
t_dots: db "GRAFIK ",0
t_none: db "NONE",0
t_loops: db "LOOPS A FRAME ",0
t_shared: db "WITH THE TEXT ",0
t_sound: db "SOUND: THREE TONES",0
t_done: db "DONE",0
        include "../common/text8080.asm"

        org $F800               ; what is at 0 after a reset
        di
        jp start
start:  ld a,1
        out (STARTING),a
        ld a,$98                ; A and the upper half of C are inputs; the speaker and the motors rest
        out (PPI+3),a
        include "../common/ram8080.asm"
        ld sp,FRAMES
        push bc                 ; C = a fault, B = where the RAM ends
        ld hl,0
        ld (FRAMES),hl

; ---- which text module: its port says so ----
which:  ld hl,$EC00
        ld de,32
        in a,($FC)
        cp $FE
        jp nz,.module
        ld hl,$E800
        ld de,64
.module: ld (TEXT),hl
        ex de,hl
        ld (WIDTH),hl
        ld hl,(TEXT)
        ld c,0
.fill:  ld a,l
        xor h
        ld (hl),a
        inc hl
        ld a,h
        cp $F0
        jp nz,.fill
        ld hl,(TEXT)
.check: ld a,l
        xor h
        cp (hl)
        jp z,.good
        ld c,1
.good:  ld (hl),' '
        inc hl
        ld a,h
        cp $F0
        jp nz,.check
        push bc

        xor a
        ld hl,t_title
        call print_at
        ld a,2
        ld hl,t_ram
        call print_at
        pop de
        pop bc
        ld a,b
        call hex
        ld a,' '
        call putc
        ld a,c
        or a
        call verdict
        ld a,3
        ld hl,t_video
        call print_at
        ld a,e
        or a
        call verdict

; ---- GRAFIK: 64 bytes to a line, chosen by its own PPI's ports A (column) and B (line). The first 64 lines,
; which are the picture's lowest, get a pattern
        ld a,4
        ld hl,t_dots
        call print_at
        ld a,$80
        out ($D3),a
        ld a,$89                ; selected, shown, a byte at a time
        out ($D2),a
        ld bc,0                 ; B = line, C = column
        ld a,b
        out ($D1),a
        out ($D0),a
        ld a,$5A
        out ($D4),a
        in a,($D4)
        cp $5A
        ld hl,t_none
        jp nz,.no_dots
        ld e,0
        ld b,0
.dots:  ld a,b
        out ($D1),a
        ld c,0
.byte:  ld a,c
        out ($D0),a
        call pattern
        out ($D4),a
        ld d,a
        in a,($D4)
        cp d
        jp z,.dot_good
        ld e,1
.dot_good:
        inc c
        ld a,c
        cp 64
        jp nz,.byte
        inc b
        jp nz,.dots
        ld a,e
        or a
        ld hl,t_good
        jp z,.no_dots
        ld hl,t_fault
.no_dots:
        call print

; ---- the frame interrupt ----
        ld a,$12                ; one controller, calls eight bytes apart from $F000
        out ($88),a
        ld a,$F0
        out ($89),a
        ld a,$BF
        out ($89),a
        ei
        ld a,5
        ld hl,t_loops
        call print_at
        ld a,(FRAMES)
        ld l,a
.sync:  ld a,(FRAMES)
        cp l
        jp z,.sync
        ld l,a
        ld de,0
.loops: inc de
        ld a,(FRAMES)
        cp l
        jp z,.loops
        ex de,hl
        call hex4
        ld a,6
        ld hl,t_shared
        call print_at
        ld a,(FRAMES)
        ld l,a
.sync2: ld a,(FRAMES)
        cp l
        jp z,.sync2
        ld l,a
        ld de,0
.loops2: inc de
        ld a,($EFFF)
        ld a,(FRAMES)
        cp l
        jp z,.loops2
        ex de,hl
        call hex4

; ---- the speaker ----
        ld a,7
        ld hl,t_sound
        call print_at
        di
        ld b,190                ; 186 Hz: the refresh takes a sixth of the time
        ld de,60
        call tone
        ld b,94                 ; 372 Hz
        ld de,120
        call tone
        ld b,46                 ; 740 Hz
        ld de,240
        call tone
        ei

; ---- the keyboard, for ever: a look a frame ----
        ld hl,IDLE
        call look
        ld hl,SEEN
        call look
        ld a,12
        ld hl,t_done
        call print_at
keys:   halt
        ld hl,LOOK
        call look
        ld b,8                  ; what isn't the first look's is kept
        ld hl,LOOK
        ld de,IDLE
.keep:  ld a,(de)
        cp (hl)
        jp z,.idle
        ld c,(hl)
        push hl
        ld a,l
        sub LOOK-SEEN
        ld l,a
        ld (hl),c
        pop hl
.idle:  inc hl
        inc de
        dec b
        jp nz,.keep
        ld a,9
        ld hl,t_none+4          ; an empty text
        call print_at
        ld hl,SEEN
        ld b,8
.show:  ld a,(hl)
        inc hl
        call hex
        ld a,' '
        call putc
        dec b
        jp nz,.show
        jp keys

; the dots of GRAFIK's byte at line B, column C
pattern:
        ld a,b
        cp 64
        ld a,0
        ret nc
        ld a,b
        xor c
        ret
