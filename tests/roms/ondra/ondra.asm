; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Ondra: 16K in the place of its two chips, whose first 2K each are enough for the smaller
; ones. It draws what it finds:
;   line 0      the title
;   lines 2-3   the RAM beside the ROM, with the picture's, and the RAM under it
;   line 4      loops counted between two frame interrupts, with no picture, half a picture and a whole one: while its
;               picture is drawn the processor stands
;   line 5      the seven tones, then three on the Melodik box in the printer's socket
;   lines 7-8   the keyboard's ten lines, in hexadecimal: each keeps the last code that wasn't its first
        cpu z80
CONTROL equ $F7                 ; each output has an address line of its own, low
OUTPUTS equ $FE
SOCKET  equ $FD
PICTURE equ 1                   ; the bits of CONTROL
RAM     equ 2
INPUTS  equ 4
KEYS    equ $E000
VAR     equ $4100
FRAMES  equ VAR                 ; frame interrupts so far
CURSOR  equ VAR+2
IDLE    equ VAR+$10             ; what each line gives with no key down
SEEN    equ VAR+$20             ; and the last that was something else
COPY    equ $5000               ; the text on the screen, 64 to a line
TOP     equ 240                 ; the picture's lines are counted down to its bottom: the text's first
RAM_FIRST equ $40
RAM_END equ 0
LOW_RUN equ $4200
LOW_END equ $40
LOW_PORT equ CONTROL
LOW_RAM equ RAM
LOW_ROM equ 0

        org $0000
        di
        im 1
        xor a
        out (CONTROL),a
        jp start

        org $0038               ; the interrupt lasts 128 cycles, and this has to take longer
        push af
        push hl
        ld hl,(FRAMES)
        inc hl
        ld (FRAMES),hl
        ld a,10
.wait:  dec a
        jr nz,.wait
        pop hl
        pop af
        ei
        ret

start:  xor a
        out (OUTPUTS),a
        include "../common/ram8080.asm"
        ld sp,VAR
        push bc                 ; C = a fault, B = where the RAM ends
        ld hl,0
        ld (FRAMES),hl
        call clear_copy
        ld hl,$D800
.clear: ld (hl),0
        inc hl
        ld a,h
        or l
        jr nz,.clear
        call lowram
        push bc

        ld de,0
        ld hl,t_title
        call print_at
        ld de,$0200
        ld hl,t_ram
        call print_at
        pop de                  ; E = a fault under the ROM
        pop bc
        push de
        ld a,b
        call hex
        ld a,' '
        call putc
        ld a,c
        or a
        call verdict
        ld de,$0300
        ld hl,t_under
        call print_at
        pop de
        ld a,e
        or a
        call verdict

; ---- the frame interrupt. An input from a port sets the picture's height: its address, turned one bit to the left ----
        ei
        ld de,$0400
        ld hl,t_loops
        call print_at
        xor a
        call count
        call hex4
        ld a,' '
        call putc
        in a,($40)              ; 128 lines
        ld a,PICTURE
        call count
        call hex4
        ld a,' '
        call putc
        in a,($FF)              ; 255 lines
        ld a,PICTURE
        call count
        call hex4

; ---- the seven tones ----
        ld de,$0500
        ld hl,t_sound
        call print_at
        ld a,$20
.tone:  push af
        out (OUTPUTS),a
        call wait
        pop af
        add a,$20
        jr nz,.tone
        out (OUTPUTS),a
; ---- the Melodik takes what is on the socket while the strobe is high ----
        ld a,$08
        out (OUTPUTS),a
        ld hl,melodik
.box:   ld a,(hl)
        inc hl
        or a
        jr z,.quiet
        cp 1
        jr z,.long
        out (SOCKET),a
        jr .box
.long:  call wait
        jr .box
.quiet: xor a
        out (OUTPUTS),a

; ---- the keyboard, for ever: a look a frame ----
        ld hl,IDLE
        call look
        ld hl,IDLE
        ld de,SEEN
        ld bc,10
        ldir
        ld de,$0A00
        ld hl,t_done
        call print_at
keys:   halt
        ld hl,LOOK
        call look
        ld b,10                 ; what isn't the first look's is kept
        ld hl,LOOK
        ld de,IDLE
        ld ix,SEEN
.keep:  ld a,(de)
        cp (hl)
        jr z,.idle
        ld a,(hl)
        ld (ix+0),a
.idle:  inc hl
        inc de
        inc ix
        djnz .keep
        ld hl,$0700
        ld (CURSOR),hl
        ld hl,SEEN
        ld b,10
.show:  ld a,(hl)
        inc hl
        call hex
        ld a,' '
        call putc
        djnz .show
        jr keys
LOOK    equ VAR+$30

; the ten lines, to HL. The keyboard hides the picture's memory from the processor while it is switched on
look:   di
        ld a,PICTURE+INPUTS
        out (CONTROL),a
        ld de,KEYS
        ld b,10
.next:  ld a,(de)
        and $7F                 ; the highest bit is the tape's
        ld (hl),a
        inc hl
        inc de
        djnz .next
        ld a,PICTURE
        out (CONTROL),a
        ei
        ret

; HL = the loops of 35 cycles in the next whole frame, with CONTROL as A says
count:  out (CONTROL),a
        ld a,(FRAMES)
        ld l,a
.sync:  ld a,(FRAMES)
        cp l
        jr z,.sync
        ld l,a
        ld de,0
.loops: inc de
        ld a,(FRAMES)
        cp l
        jr z,.loops
        ex de,hl
        ret

; eight frames
wait:   push bc
        ld b,8
.frame: halt
        djnz .frame
        pop bc
        ret

; line D, column E. The memory holds columns from the left at $FF00 down; within one, a line's low address is its count
; from the bottom, turned one bit to the right
glyph:  ld a,$FF
        sub e
        ld b,a
        ld a,d
        add a,a
        add a,a
        add a,a
        ld c,a
        ld a,TOP
        sub c
        ld c,a
        ld e,8
.row:   ld a,(hl)
        inc hl
        push bc
        rrc c
        ld (bc),a
        pop bc
        dec c
        dec e
        jr nz,.row
        ret

; HL's text at line D, column E
print_at:
        ld (CURSOR),de
        jp print

; for the SN76489: 440, 880 and 220 Hz of 2 MHz over 32, a pause after each (1), and 0 for the end
melodik: db $8E,$08,$90,1, $87,$04,1, $8C,$11,1, $9F,$BF,$DF,$FF,0

t_title: db "VITRINE TEST ROM - ONDRA",0
t_ram:  db "RAM FROM 40 TO ",0
t_under: db "RAM UNDER THE ROM ",0
t_loops: db "LOOPS ",0
t_sound: db "SOUND: SEVEN TONES, MELODIK",0
t_done: db "DONE",0

        include "../common/screen8080.asm"
        include "../common/text8080.asm"
        include "../common/lowram.asm"

        org $2000               ; the second chip
        include "../common/font.asm"
