; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Tiki 100: 8K in the place of its monitor. It tests the 16K of RAM above the picture, then
; all the RAM below with the ROM switched off, and the picture's memory; counts loops between two of the timers'
; interrupts, a frame apart, in plain RAM and in the picture's; plays the sound chip; and shows the keyboard.
; The picture is dots, so what is printed is also written to LOG, where the test looks for it.
; A key held at the start asks for another picture instead: 1 the 1024 dots in two colours, 2 the 512 in four, 3 the 256
; in sixteen, 4 the text scrolled by a quarter.
        cpu z80
SYSTEM  equ $1C                 ; 0 selects: bit 2 the ROM; 1 selects: bit 3 the picture's memory; the lamps are off at 1
ROM_IN  equ $A8                 ; with the picture at $4000
MODE    equ $0C
COLOUR  equ $14
AYREG   equ $16
AYDATA  equ $17
CTC     equ $18
SCREEN  equ $4000               ; the picture's 32K; its first line is at $8000, for the memory goes round

LOW     equ $C000               ; what runs with the ROM off
TABLE   equ $FC00               ; interrupt vectors
VARS    equ $FD00
CURX    equ VARS
CURY    equ VARS+1
INK     equ VARS+2              ; $40, $80 or $C0: which of the colours 1 to 3
LOGP    equ VARS+3
FRAMES  equ VARS+5
F_HIGH  equ VARS+6
F_LOW   equ VARS+7
F_PIC   equ VARS+8
KEYS    equ VARS+16             ; a byte for each of the 12 columns: keys seen
STACK   equ $FC00
LOG     equ $F000

        org $0000
        di
        ld a,ROM_IN
        out (SYSTEM),a
        ld hl,$C000
        ld de,$4000
        exx
        ld hl,$C000
        ld de,$4000
        ld ix,high_done
        jp ramtest
high_done:
        ld sp,STACK
        ld (F_HIGH),a
        ld hl,lowcode           ; the rest of the RAM is behind the ROM and the picture
        ld de,LOW
        ld bc,lowend-lowcode
        ldir
        call LOW

; ---- the picture ----
        ld hl,scroll_off        ; the sound chip's port is the scroll
        call sound
        call clear
        ld a,$20                ; 512 dots, no palette yet
        ld hl,four
        call palette
        ld hl,LOG
        ld (LOGP),hl
        ld hl,0
        ld (CURX),hl
        ld a,$C0
        ld (INK),a
        ld hl,KEYS
        ld b,12
.none:  ld (hl),0
        inc hl
        djnz .none

        call keys               ; what is held at the start
        ld a,(KEYS+1)
        bit 1,a
        jp nz,dots1024
        ld a,(KEYS+2)
        bit 0,a
        jp nz,dots512
        bit 4,a
        jp nz,dots256

        ld hl,t_title
        call print
        ld a,(F_HIGH)
        call verdict
        ld hl,t_low
        call print
        ld a,(F_LOW)
        call verdict
        ld hl,t_picture
        call print
        ld a,(F_PIC)
        call verdict

; ---- the timers: 2 MHz / 156 / 256 is a frame ----
        ld hl,interrupt
        ld (TABLE+4),hl
        ld a,hi(TABLE)
        ld i,a
        im 2
        ld a,lo(TABLE)
        out (CTC),a             ; the vectors
        ld a,$47                ; channel 0 counts
        out (CTC),a
        ld a,156
        out (CTC),a
        ld a,$C7                ; channel 2 counts channel 0's, and interrupts
        out (CTC+2),a
        ld a,0
        out (CTC+2),a
        ei
        ld hl,t_loops
        call print
        ld hl,FRAMES
        ld bc,0
        call count              ; reading plain RAM
        call hexword
        ld hl,t_beside
        call print
        ld bc,SCREEN
        call count              ; reading the picture's memory
        call hexword

; ---- colours ----
        ld hl,t_colours
        call print
        ld a,$40
        ld (INK),a
        ld hl,t_one
        call print
        ld a,$80
        ld (INK),a
        ld hl,t_two
        call print
        ld a,$C0
        ld (INK),a

; ---- other chips ----
        ld hl,t_chips
        call print
        in a,($06)              ; the serial chip's status
        call hex
        ld hl,t_disk
        call print
        in a,($10)
        call hex

; ---- sound: a tone on each channel, then noise under an envelope ----
        ld hl,t_sound
        call print
        ld hl,tone_a
        call sound
        ld b,8
        call wait
        ld hl,tone_b
        call sound
        ld b,8
        call wait
        ld hl,tone_c
        call sound
        ld b,8
        call wait
        ld hl,noise
        call sound
        ld b,16
        call wait
        ld hl,silence
        call sound
        ld hl,t_done
        call print

        ld a,(KEYS+3)           ; 4: a quarter of the picture further
        bit 0,a
        jr z,.watch
        ld a,14
        out (AYREG),a
        ld a,64
        out (AYDATA),a
.stay:  halt
        jr .stay

; ---- the keyboard, for ever: a look a frame, each key kept once it has been seen ----
.watch: ld hl,interrupt_keys
        ld (TABLE+4),hl
        ld hl,(LOGP)
        push hl
        ld hl,(CURX)
        push hl
.look:  halt
        pop hl
        ld (CURX),hl
        pop de
        ld (LOGP),de
        push de
        push hl
        ld hl,KEYS
        ld b,12
.show:  ld a,(hl)
        inc hl
        call hex
        ld a,' '
        call putc
        djnz .show
        jr .look

; the 12 columns: bits that are 0 are down
keys:   ld hl,KEYS
        ld b,12
        out ($00),a             ; back to the first column
.column:
        in a,($00)
        cpl
        or (hl)
        ld (hl),a
        inc hl
        djnz .column
        ret

; the loops until the next interrupt in HL; BC is what each also reads
count:  ld a,(FRAMES)
        ld l,a
.sync:  ld a,(FRAMES)
        cp l
        jr z,.sync
        ld l,a
        ld de,0
.loop:  inc de
        ld a,(bc)
        ld a,(FRAMES)
        cp l
        jr z,.loop
        ex de,hl
        ret

; B interrupts
wait:   halt
        djnz wait
        ret

interrupt:
        push af
        ld a,(FRAMES)
        inc a
        ld (FRAMES),a
        pop af
        ei
        reti

interrupt_keys:
        push af
        push bc
        push hl
        call keys
        pop hl
        pop bc
        pop af
        ei
        reti

; ---- whole pictures ----
; HL: sixteen colours; A: the mode register without the bit that writes them. An entry is written at the end of each line
; for as long as that bit is set.
palette:
        push af
        ld b,0
        ld d,a
.entry: ld a,(hl)
        inc hl
        out (COLOUR),a
        ld a,d
        or b
        or $80
        out (MODE),a
        ld c,60                 ; two lines and more
.line:  dec c
        jr nz,.line
        ld a,d
        or b
        out (MODE),a
        inc b
        bit 4,b
        jr z,.entry
        pop af
        out (MODE),a
        ret

clear:  ld hl,SCREEN
        ld de,SCREEN+1
        ld bc,$7FFF
        ld (hl),0
        ldir
        ret

dots1024:
        ld a,$10
        ld hl,two
        call palette
        ld c,1
        jr bars
dots512:
        ld c,2
        jr bars
dots256:
        ld a,$30
        ld hl,sixteen
        call palette
        ld c,3
; Bars of every colour above, and below them every byte there is. C: which bars
bars:   ld hl,SCREEN
.byte:  ld a,h
        cp $80                  ; line 128 and below
        jr c,.fine
        ld a,l
        and $7F                 ; the byte in the line
        dec c
        jr z,.one
        dec c
        jr z,.pair
        inc c
        inc c
        rrca                    ; eight bytes a bar
        rrca
        rrca
        and 15
        ld b,a
        rlca
        rlca
        rlca
        rlca
        or b
        jr .put
.one:   inc c
        rrca                    ; four bytes a bar
        rrca
        and 1
        neg
        jr .put
.pair:  inc c
        inc c
        rrca                    ; eight bytes a bar
        rrca
        rrca
        and 3
        ld b,a
        rlca
        rlca
        or b
        ld b,a
        rlca
        rlca
        rlca
        rlca
        or b
        jr .put
.fine:  ld a,h                  ; the byte in the line, turned over by the line
        rlca
        xor l
.put:   ld (hl),a
        inc hl
        ld a,h
        cp $C0
        jr nz,.byte
.stay:  jr .stay

; as the chip wants them, inverted: RRRGGGBB
two:    db $FC,$00,$FC,$00,$FC,$00,$FC,$00,$FC,$00,$FC,$00,$FC,$00,$FC,$00 ; blue and white
four:   db $FF,$1F,$E3,$00,$FF,$1F,$E3,$00,$FF,$1F,$E3,$00,$FF,$1F,$E3,$00 ; black, red, green, white
sixteen: db $FF,$B6,$6D,$24,$1F,$8F,$E3,$F1,$FC,$FE,$03,$1C,$E0,$0F,$A5,$00

; ---- sound: pairs of a register and its value, up to $FF ----
sound:  ld a,(hl)
        inc hl
        cp $FF
        ret z
        out (AYREG),a
        ld a,(hl)
        inc hl
        out (AYDATA),a
        jr sound
scroll_off: db 7,$7F,14,0,8,0,9,0,10,0,$FF
tone_a: db 0,$1C,1,1,7,$7E,8,15,$FF
tone_b: db 8,0,2,$BE,3,0,7,$7D,9,12,$FF
tone_c: db 9,0,4,$5F,5,0,7,$7B,10,10,$FF
noise:  db 10,0,6,12,7,$77,11,0,12,8,13,14,8,16,$FF
silence: db 7,$7F,8,0,$FF

; ---- a character of ours in A, eight dots of the 512: 64 a line and 32 lines ----
putc:   push hl
        push de
        push bc
        push af
        ld hl,(LOGP)
        ld (hl),a
        inc hl
        ld (LOGP),hl
        cp 10
        jr z,.newline
        sub font_first
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,font
        add hl,de               ; the letter's rows
        ld a,(CURY)
        rlca
        rlca
        or $80
        bit 6,a
        jr z,.top
        and $7F                 ; from line 128 on
.top:   ld d,a
        ld a,(CURX)
        add a,a
        ld e,a
        ld b,8
.row:   ld c,(hl)
        inc hl
        call .half
        ld (de),a
        inc e
        call .half
        ld (de),a
        ld a,e                  ; 128 bytes a line
        add a,127
        ld e,a
        jr nc,.same
        inc d
.same:  djnz .row
        ld hl,CURX
        inc (hl)
        bit 6,(hl)
        jr z,.done
.newline:
        ld hl,CURX
        ld (hl),0
        inc hl
        inc (hl)
.done:  pop af
        pop bc
        pop de
        pop hl
        ret
; four of C's dots, from the left, as a byte: the first dot is in its lowest bits
.half:  push hl
        ld a,(INK)
        ld l,a
        ld h,4
        push de
        ld e,0
.dot:   srl e
        srl e
        sla c
        sbc a,a
        and l
        or e
        ld e,a
        dec h
        jr nz,.dot
        ld a,e
        pop de
        pop hl
        ret

; ---- copied to LOW: the RAM behind the ROM and the picture ----
lowcode:
        ld a,$A4                ; RAM everywhere
        out (SYSTEM),a
        ld hl,0
        ld de,$C000
        exx
        ld hl,0
        ld de,$C000
        ld ix,LOW+.ram-lowcode
        jr ramtest
.ram:   ld (F_LOW),a
        ld a,$AC                ; the picture's 32K, from 0 with the ROM off
        out (SYSTEM),a
        ld hl,0
        ld de,$8000
        exx
        ld hl,0
        ld de,$8000
        ld ix,LOW+.picture-lowcode
        jr ramtest
.picture:
        ld (F_PIC),a
        ld a,ROM_IN
        out (SYSTEM),a
        ret
        include "../common/z80_ram.asm"
lowend:

        include "../common/z80_print.asm"
        include "../common/font.asm"

t_title: db "VITRINE TEST ROM - TIKI 100",10,10,"RAM, UPPER 16K ",0
t_low:  db 10,"RAM, LOWER 48K ",0
t_picture: db 10,"PICTURE MEMORY ",0
t_loops: db 10,10,"LOOPS A FRAME ",0
t_beside: db "  READING THE PICTURE ",0
t_colours: db 10,"COLOURS ",0
t_one:  db "RED ",0
t_two:  db "GREEN ",0
t_chips: db "WHITE",10,"SERIAL ",0
t_disk: db "  DISK ",0
t_sound: db 10,"SOUND: THREE TONES AND NOISE",0
t_done: db 10,"DONE",10,10,"KEYS ",0
