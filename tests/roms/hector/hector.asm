; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Interact and the Hectors that followed it, in the place of their ROMs: the first 2K for
; the Interact's 8080, 4K for the first Hectors, and 16K for those with pages, which page0.asm, page1.asm and page2.asm
; make from this file, alike but for the number at MARKER. The words are drawn in low resolution, and stand at TEXT too,
; 32 to a line:
;   line 0  the title
;   line 1  the RAM from $4000: the page past its end, and whether every bit of it works
;   line 2  loops counted between two interrupts, and again with the slower clock
; and with 4K or more, after the high resolution picture and the MX 80c's 80 columns have been shown for 20 fields each:
;   line 3  the RAM behind the high resolution picture's
;   line 4  the Disc II's processor, which runs disc2.asm: three bytes sent there and back, and its controller's status
;   line 5  the mini disc's controller: three registers
;   line 6  the number of the ROM page there after each way of changing it
; then for all:
;   line 7  the keyboard's first seven rows, 1 = pressed, each key kept once it has been seen
;   line 8  the eighth, the joysticks; the two fire buttons in the same way; the two paddles as they stand
        cpu z80                 ; only the 8080's part of it, for the Interact
RAM_FIRST equ $40
RAM_END equ $C0
SCREEN  equ $4000               ; 32 bytes a line, four dots each
COLOURA equ $1000               ; colours 0 and 2, and the tape's motor
COLOURB equ $1800               ; colours 1 and 3, and in bit 7 the simple sound, 1 = off
CHOICE  equ $3000               ; the mixer, and what is read there
KEYBOARD equ $3800
FAST    equ $0800               ; written to: 5 MHz, and the picture's RAM at $C000
SLOW    equ $0804               ; 1.75 MHz, low resolution, the same RAM
PLAIN   equ $0808               ; 5 MHz, the program's RAM at $C000
HIGH    equ $C000
FRAMES  equ $5000
CURSOR  equ $5002               ; in TEXT
PLACE   equ $5004               ; on the screen
LOOKING equ $5006               ; whether the interrupt looks at the keys
ROWS    equ $5008               ; of a letter still to draw
SEEN    equ $5010               ; eight rows of keys, the fire buttons, the paddles
TEXT    equ $5400
STACK   equ $5400

        org $0000
        di
        jp start

        org $0038               ; 50 times a second
        push af
        push hl
        ld hl,(FRAMES)
        inc hl
        ld (FRAMES),hl
        ld a,(LOOKING)
        or a
        call nz,look
        pop hl
        pop af
        ei
        ret

start:  ld a,$80+3+7*8
        ld (COLOURB),a          ; quiet; yellow and white
        ld a,4+2*8
        ld (COLOURA),a          ; on blue; green
        include "../common/ram8080.asm"
        ld hl,SCREEN
.clear: ld (hl),0
        inc hl
        ld a,h
        cp hi(TEXT+$200)
        jp nz,.clear
        ld sp,STACK
        push bc
        ld a,(EXTENDED)
        cp $42
        call z,pictures

        ld a,0
        call at
        ld hl,t_title
        call print
        ld a,1
        call at
        ld hl,t_ram
        call print
        pop bc
        ld a,b
        call hex
        ld a,' '
        call putc
        ld a,c
        or a
        call verdict
        ld hl,SCREEN+73*32      ; all four colours, below the words
        ld c,5*32
.bars:  ld (hl),%11100100
        inc hl
        dec c
        jp nz,.bars
        ld a,2
        call at
        ld hl,t_loops
        call print
        call loops
        ld a,(EXTENDED)
        cp $42
        call z,extras
        call sounds

; ---- the controls, for ever ----
        ld a,1
        ld (LOOKING),a
.show:  ld a,7
        call at
        ld hl,SEEN
        ld b,7
.line:  ld a,(hl)
        inc hl
        call hex
        dec b
        jp nz,.line
        ld a,8
        call at
        ld a,(hl)
        inc hl
        call hex
        ld a,' '
        call putc
        ld a,(hl)
        inc hl
        call hex
        ld a,' '
        call putc
        ld a,(hl)
        inc hl
        call hex
        ld a,(hl)
        call hex
        jp .show

look:   push bc
        push de
        ld hl,KEYBOARD
        ld de,SEEN
        ld b,8
.row:   ld a,(hl)
        cpl
        ld c,a
        ld a,(de)
        or c
        ld (de),a
        inc hl
        inc de
        dec b
        jp nz,.row
        ld a,$08                ; the first fire button
        call .choose
        rlca
        and 1
        ld c,a
        ld a,$20                ; the second
        call .choose
        rlca
        rlca
        and 2
        or c
        ld c,a
        ld a,(de)
        or c
        ld (de),a
        inc de
        ld a,$10                ; the paddles
        call .choose
        ld (de),a
        inc de
        ld a,$28
        call .choose
        ld (de),a
        pop de
        pop bc
        ret
.choose: ld (CHOICE),a
        ld a,(CHOICE)
        ret

; ---- the sound: the simple one, then the SN76477 ----
sounds: di
        ld de,$8040             ; D = the bit, E = the delay
        ld bc,400               ; half periods
.half:  ld a,d
        xor $80
        ld d,a
        or 3+7*8
        ld (COLOURB),a
        ld h,e
.wait:  dec h
        jp nz,.wait
        dec bc
        ld a,b
        or c
        jp nz,.half
        ld a,$80+3+7*8
        ld (COLOURB),a
        ei
        ld hl,TUNES
        ld c,(TUNES_END-TUNES)/9
.tune:  ld de,$2000
        call .four
        ld de,$2800
        call .four
        ld a,(hl)
        inc hl
        ld (CHOICE),a
        ld b,10
.hold:  call field
        dec b
        jp nz,.hold
        dec c
        jp nz,.tune
        ret
.four:  ld a,(hl)
        inc hl
        ld (de),a
        inc de
        ld a,e
        and 3
        jp nz,.four
        ret

; ---- the parts used above ----
field:  push af
        push hl
        ei
        ld a,(FRAMES)
        ld l,a
.same:  ld a,(FRAMES)
        cp l
        jp z,.same
        pop hl
        pop af
        ret

; counts between two interrupts, and shows it
loops:  call field              ; the first may have waited
        call field
        ld de,0
        ld a,(FRAMES)
        ld l,a
.more:  inc de
        ld a,(FRAMES)
        cp l
        jp z,.more
        ex de,hl
        jp hex4

; the cursor to the start of line A
at:     push hl
        push af
        ld h,a                  ; eight lines of 32 bytes: 256
        add a,hi(SCREEN)
        ld l,0
        push hl
        ld h,a
        ld (PLACE),hl
        pop hl
        ld a,h                  ; and 32 characters
        rrca
        rrca
        rrca
        ld l,a
        and $1F
        add a,hi(TEXT)
        ld h,a
        ld a,l
        and $E0
        ld l,a
        ld (CURSOR),hl
        pop af
        pop hl
        ret

; A at the cursor
putc:   push af
        push bc
        push de
        push hl
        ld hl,(CURSOR)
        ld (hl),a
        inc hl
        ld (CURSOR),hl
        sub font_first
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,font
        add hl,de
        ex de,hl
        ld hl,(PLACE)
        push hl
        ld a,8
.row:   ld (ROWS),a
        ld a,(de)
        ld c,a
        call half
        inc hl
        call half
        push de
        ld de,31
        add hl,de
        pop de
        inc de
        ld a,(ROWS)
        dec a
        jp nz,.row
        pop hl
        inc hl
        inc hl
        ld (PLACE),hl
        pop hl
        pop de
        pop bc
        pop af
        ret
; C's upper four bits as four dots at HL, the leftmost in the low bits
half:   push de
        ld b,4
        ld d,0
.dot:   ld a,c
        rlca
        ld c,a
        ld a,d
        rra
        or a
        rra
        ld d,a
        dec b
        jp nz,.dot
        ld (hl),d
        pop de
        ret

        include "../common/text8080.asm"

t_title: db "VITRINE HECTOR",0
t_ram:  db "RAM TO ",0
t_loops: db "LOOP ",0

; $2000 to $2003, $2800 to $2803: two of the chip's lines in bits 7 and 6 of each; then the mixer
TUNES:  db $00,$00,$00,$00,$00,$00,$00,$00,0
        db $00,$00,$40,$00,$00,$00,$00,$00,0
        db $00,$80,$80,$00,$40,$00,$00,$40,0
        db $00,$00,$00,$00,$00,$80,$00,$00,2
        db $00,$40,$00,$80,$80,$00,$80,$00,4
        db $00,$00,$00,$00,$00,$00,$40,$00,0
TUNES_END:
        include "../common/font.asm"
        ds $0800-$              ; the Interact's ROM ends here; what follows is the Hectors'

; ---- the high resolution picture, then the MX 80c's columns, then low resolution ----
pictures: ld (FAST),a
        ld hl,HIGH
.fill:  ld a,l
        xor h
        ld (hl),a
        inc hl
        ld a,h
        cp $F9
        jp nz,.fill
        ld b,20
.hold:  call field
        dec b
        jp nz,.hold
        out ($49),a
        ld b,20
.hold2: call field
        dec b
        jp nz,.hold2
        out ($41),a             ; ends it, and changes the page too
        out ($40),a
        ld (SLOW),a
        ld (FAST),a
        ret

extras: ld a,' '                ; the loops once more
        call putc
        ld (SLOW),a
        call loops
        ld (FAST),a

        ld a,3
        call at
        ld hl,t_bank
        call print
        ld hl,HIGH+$123
        ld (hl),$A5
        ld (PLAIN),a
        ld (hl),$5A
        ld (FAST),a
        ld a,(hl)
        cp $A5
        jp nz,.no_bank
        ld (PLAIN),a
        ld a,(hl)
        cp $5A
        ld hl,HIGH              ; every bit of the RAM behind
        ld c,0
        jp z,.fill
        ld c,1
.fill:  ld a,l
        xor h
        ld (hl),a
        inc hl
        ld a,h
        or a
        jp nz,.fill
        ld hl,HIGH
.check: ld a,l
        xor h
        cp (hl)
        jp z,.good
        ld c,1
.good:  cpl
        ld (hl),a
        cp (hl)
        jp z,.good2
        ld c,1
.good2: inc hl
        ld a,h
        or a
        jp nz,.check
        ld (FAST),a
        ld a,c
        or a
        call verdict
        jp .disc
.no_bank: ld hl,t_none
        call print

; ---- the Disc II: its processor answers a byte with the opposite of it, and 1 with its controller's status ----
.disc:  ld a,4
        call at
        ld hl,t_disc
        call print
        ld a,$88                ; the 8255: C's upper half in, the rest out
        out ($F3),a
        ld a,$07
        out ($F2),a
        ld c,$5A
        call send
        cp $A5
        jp nz,.no_disc
        ld c,$C3
        call send
        cp $3C
        jp nz,.disc_done
        ld c,1
        call send
        cp $80                  ; it waits for a command
.disc_done: call verdict
        jp .mini
.no_disc: ld hl,t_none
        call print

.mini:  ld a,5
        call at
        ld hl,t_mini
        call print
        ld a,$5A                ; the track, sector and data registers of the WD1793
        out ($05),a
        ld a,$C3
        out ($06),a
        ld a,$A7
        out ($07),a
        in a,($07)
        cp $A7
        jp nz,.no_mini
        in a,($05)
        cp $5A
        jp nz,.no_mini
        in a,($06)
        cp $C3
        jp nz,.no_mini
        call verdict
        jp .pages
.no_mini: ld hl,t_none
        call print

; ---- the pages: this program is in all of them ----
.pages: ld a,6
        call at
        ld hl,t_pages
        call print
        ld hl,MARKER
        out ($40),a
        call mark
        out ($41),a
        call mark
        out ($42),a             ; the MX 80c's
        call mark
        out ($44),a             ; and the MX 40c's
        call mark
        xor a                   ; the mini disc's
        out ($08),a
        call mark
        ld a,$20
        out ($08),a
        call mark
        out ($40),a
        ret

; the page's number, or a dash where the ROM is too short to have one
mark:   ld a,(hl)
        cp $FF
        jp nz,putc
        ld a,'-'
        jp putc

; C to the Disc II; A = its answer, or 0 if none comes
send:   ld a,c
        out ($F0),a
        ld a,$03                ; PC2 low hands it over
        out ($F2),a
        ld a,$07
        out ($F2),a
        ld de,2000
.wait:  in a,($F2)
        and $30                 ; PC5: not taken yet; PC4: an answer
        cp $10
        jp z,.answer
        dec de
        ld a,d
        or e
        jp nz,.wait
        ret
.answer: ld a,$05               ; PC1 low takes it
        out ($F2),a
        ld a,$07
        out ($F2),a
        in a,($F1)
        ret

t_bank: db "BANK ",0
t_disc: db "DISC ",0
t_mini: db "MINI ",0
t_pages: db "PAGES ",0
t_none: db "NONE",0

        org $0FF0
EXTENDED: db $42
        org $1F00
MARKER: db '0'+PAGE
