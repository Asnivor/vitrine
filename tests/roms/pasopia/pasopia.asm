; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for Toshiba's Pasopia and Pasopia 7: 32K in the place of T-BASIC, whose first half is the 7's BIOS as
; well. It tells the two apart; tests the RAM, with what is beneath the ROM, and the picture's; shows text in 80 columns and 40
; and each kind of graphics; counts loops in a field, and the CTC's interrupts; tests the PACs; asks the disk unit's controller;
; plays the CTC by the speaker, and the 7's two SN76489s; and shows every key.
        cpu z80
PICTURE equ $00                 ; the first model's picture: address, data out, data in, control
MODES   equ $08                 ; mode, status, the first model's upper address, control
PLANES  equ $0C                 ; the 7's picture: planes, attribute, palette, control
CRTC    equ $10
PAC     equ $18                 ; address low, high, data; the second one's is at 1C
SYSTEM  equ $20
CTC     equ $28
PIO     equ $30
SN      equ $3A
MEMORY  equ $3C                 ; bit 0 the BIOS, 1 RAM, 2 the 7's picture at 8000
FDC     equ $E4
FDCDATA equ $E5
FDCHOW  equ $E6
FIELD_PORT equ MODES+1
FIELD_BIT equ $20
FAR_PORT equ MEMORY
FAR_ROM equ 0
FAR_RUN equ $D000
VARS    equ $C000
SEVEN   equ VARS+8
SNPORT  equ VARS+9
HELD    equ VARS+32
REPORT  equ $C100
STACK   equ $D000
SCREEN  equ 0
PITCH   equ 80
COLUMNS equ 80
ROWS    equ 14
LINES   equ 12

        org 0
        di
        xor a
        out (MEMORY),a
        jp start
        align 16
vectors: dw tick,tick,tick,tick
start:  ld a,$8B                ; A out, B and C in
        out (SYSTEM+3),a
        ld a,$20                ; the tape's motor off
        out (SYSTEM),a
        ld d,$80
        ld c,$80
        ld ix,.tested
        jp ram_test
.tested:
        ld sp,STACK
        ld hl,REPORT
        ld (RPTR),hl
        push de
        ld a,1                  ; the 7 shows the port's two bits
        out (MEMORY),a
        in a,(SYSTEM+2)
        and 1
        ld (SEVEN),a
        xor a
        out (MEMORY),a
        call crtc80
        ld a,$82
        out (MODES+3),a
        ld a,$27
        out (MODES),a
        ld a,(SEVEN)
        or a
        jr z,.first
        ld a,$20                ; text in 80 columns
        out (MODES),a
        call memory7
        jr .picture
.first: ld a,$20
        out (MODES),a
        call memory1
.picture:
        push de
        ld hl,80*25-1
.clear: ld a,' '
        call cell
        dec hl
        bit 7,h
        jr z,.clear
        ld hl,t_title
        call print
        ld a,(SEVEN)
        or a
        ld hl,t_seven
        call nz,print
        ld hl,t_ram
        call print
        pop hl
        pop de
        push hl
        ld a,e
        or a
        call verdict
        ld hl,t_beneath
        call print
        ld a,2
        ld d,0
        ld c,$80
        call far_test
        call far_say
        ld hl,t_picture
        call print
        pop de
        ld a,e
        or a
        call verdict

        ld hl,t_loops
        call print
        call count_field
        ld hl,t_ctc             ; one interrupt each 65536 cycles for 32 fields
        call print
        ld a,vectors/256
        ld i,a
        im 2
        ld a,vectors&$FF
        out (CTC),a
        ld a,$A7
        out (CTC+2),a
        xor a
        out (CTC+2),a
        ld (TICKS),a
        ei
        ld b,32
        call wait
        di
        ld a,3
        out (CTC+2),a
        ld a,(TICKS)
        call hex
        ld hl,t_pac
        call print
        ld c,PAC
        call pac
        ld a,(SEVEN)
        or a
        jr nz,.disk
        ld a,','
        call putc
        ld c,PAC+4
        call pac
.disk:  ld hl,t_disk
        call print
        ld a,$C0
        out (FDCHOW),a
        ld a,$40
        out (FDCHOW),a
        in a,(FDC)
        inc a
        jr nz,.unit
        ld hl,t_none
        call print
        jr .shows
.unit:  call fdc_test

.shows: ld a,(SEVEN)
        or a
        jr z,.old
        call show7
        jr .sound
.old:   call show1
.sound: ld hl,t_sound
        call print
        ld a,$0F                ; the PIO's A out, bit 7 lets the CTC's second channel through to the speaker
        out (PIO+2),a
        ld a,$4F
        out (PIO+3),a
        ld a,$80
        out (PIO),a
        ld c,200
.note:  ld a,$07                ; the first channel's timer of 16 cycles, and the second counts two of that
        out (CTC),a
        ld a,c
        out (CTC),a
        ld a,$47
        out (CTC+1),a
        ld a,2
        out (CTC+1),a
        call pause
        ld a,c
        sub 50
        ld c,a
        jr nz,.note
        ld a,3
        out (CTC),a
        out (CTC+1),a
        ld a,(SEVEN)
        or a
        jr z,.done
        ld a,SN
        ld (SNPORT),a
        call sn_quiet
        ld a,SN+1
        ld (SNPORT),a
        call sn_quiet
        call sn_play
        ld a,SN
        ld (SNPORT),a
        call sn_play
.done:  ld hl,t_done
        call print
        jp matrix

tick:   push af
        push hl
        ld hl,TICKS
        inc (hl)
        pop hl
        pop af
        ei
        reti

sn_write:
        push bc
        ld bc,(SNPORT)
        out (c),a
        pop bc
        ret
pause:  push af
        push bc
        ld b,8
        call wait
        pop bc
        pop af
        ret
readline:                       ; bits 0 to 3 of A choose one of four lines, 4 to 6 which four
        push bc
        ld a,c
        and 3
        ld b,a
        inc b
        ld a,$80
.line:  rlca
        djnz .line
        ld b,a
        ld a,c
        cp 4
        ld a,$10
        jr c,.group
        rlca
        bit 3,c
        jr z,.group
        rlca
.group: or b
        out (PIO),a
        pop bc
        in a,(PIO+1)
        ret

; Sets the 6845 for 80 columns, or 40
crtc40: ld hl,narrow
        jr crtc
crtc80: ld hl,broad
crtc:   ld b,16
        ld c,0
.next:  ld a,c
        out (CRTC),a
        ld a,(hl)
        out (CRTC+1),a
        inc hl
        inc c
        ld a,c
        cp 4
        jr nz,.on
        ld hl,rest
.on:    djnz .next
        ret
broad:  db 113,80,91,$3A
narrow: db 56,40,46,$35
rest:   db 31,6,25,28,0,7,$20,0,0,0,0,0

; The PAC whose first port is C
pac:    ld hl,0
        ld a,$5A
        call .put
        ld a,$A5
        call .put
        call .get
        cp $A5
        jr nz,.rom
        ld de,$0040             ; how large is it? 40, 80, or all 100 pages
.size:  ld h,e
        ld a,e
        call .put
        ld h,0
        call .get
        cp e
        jr z,.sized
        sla e
        jr nc,.size
.sized: ld hl,0                 ; now all of it
.write: ld a,h
        cpl
        xor l
        call .put
        inc hl
        ld a,h
        cp e
        jr nz,.write
        ld d,0
        ld hl,0
.read:  call .get
        xor h
        cpl
        xor l
        or d
        ld d,a
        inc hl
        ld a,h
        cp e
        jr nz,.read
        ld a,e
        dec a                   ; 00 for 100
        call hex
        ld a,'F'
        call putc
        ld a,'F'
        call putc
        ld a,' '
        call putc
        ld a,d
        or a
        jp verdict
.rom:   ld hl,1
        call .get
        cp $FF
        jr nz,.kanji
        ld hl,t_none
        jp print
.kanji: call hex
        ld hl,$8001
        call .get
        jp hex
.put:   out (c),l
        inc c
        out (c),h
        inc c
        out (c),a
        dec c
        dec c
        ret
.get:   out (c),l
        inc c
        out (c),h
        dec c
        in a,(c)
        ret

; ---- the first model ----
; Puts A with the ninth bit D into the word HL of the picture's 16K, and keeps everything
word:   push af
        push af
        ld a,l
        out (PICTURE),a
        pop af
        out (PICTURE+1),a
        ld a,d
        rrca
        and $80
        or h
        out (MODES+2),a
        or $40
        out (MODES+2),a
        pop af
        ret
; Its 16K of nine bits; E = 0 if they are good
memory1:
        ld a,$89
        out (PICTURE+3),a
        ld e,0
        ld hl,$3FFF
.write: ld a,h
        rlca
        xor l
        ld d,a
        call word
        dec hl
        bit 7,h
        jr z,.write
        ld hl,$3FFF
.read:  ld a,h
        rlca
        xor l
        ld d,a
        call .same
        cpl
        ld d,a
        call word
        call .same
        dec hl
        bit 7,h
        jr z,.read
        ret
.same:  push af
        ld a,h
        or $40
        out (MODES+2),a
        ld a,l
        out (PICTURE),a
        in a,(PICTURE+2)
        cp d
        jr nz,.bad
        in a,(MODES+1)          ; the ninth bit
        rlca
        xor d
        rrca
        jr nc,.good
.bad:   ld e,1
.good:  pop af
        ret

show1:  ld hl,80*15             ; codes F8 to FF colour what follows them
        ld b,8
.code:  ld a,$FF
        sub b
        inc a
        call cell
        inc hl
        ld c,9
.after: ld a,'A'
        call cell
        inc hl
        dec c
        jr nz,.after
        djnz .code
        ld a,$FF
        call cell
        ld hl,80*17             ; words with the ninth bit: two colours, or eight dots, or a character reversed
        ld bc,80*6
.word:  push bc
        push hl
        ld d,1
        ld b,8
.line:  ld a,l
        rrca
        and $77
        call word
        ld a,h
        add a,8
        ld h,a
        djnz .line
        pop hl
        pop bc
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,.word
        ld hl,.modes
.mode:  ld a,(hl)
        inc hl
        out (MODES),a
        call pause
        cp $E0
        jr nz,.mode
        call crtc40
        ld a,$C2                ; 40 columns, and what is behind them green... or red
        out (MODES),a
        call pause
        call crtc80
        ld a,$E0
        out (MODES),a
        ret
.modes: db $21,$A0,$60,$E0

; ---- the 7 ----
; Its three planes, in E
memory7:
        ld a,$80
        out (PLANES+3),a
        ld a,$20
        out (PLANES+2),a
        ld e,0
        ld a,$11
.plane: ld b,a
        out (PLANES),a
        ld a,4
        out (MEMORY),a
        push de
        push bc
        ld d,$80
        ld c,$40
        ld ix,.tested
        jp ram_test
.tested:
        ld a,e
        pop bc
        pop de
        or e
        ld e,a
        ld a,b
        ld ($8000),a            ; to see that they are three
        rlca
        cp $88
        jr nz,.plane
        ld a,b
.again: ld b,a
        out (PLANES),a
        ld a,($8000)
        cp b
        jr z,.same
        ld e,1
.same:  ld a,b
        rrca
        cp $88
        jr nz,.again
        ld a,$44                ; the attributes come with the green plane
        out (PLANES),a
        ld a,$05
        out (PLANES+1),a
        ld ($8123),a
        ld a,$0A
        out (PLANES+1),a
        ld ($8124),a
        ld a,($8123)
        in a,(MODES+1)
        and $07
        cp $05
        jr z,.kept
        ld e,1
.kept:  ld a,($8124)
        in a,(MODES+1)
        and $87
        cp $82
        jr z,.palette
        ld e,1
.palette:
        ld a,$24                ; the palette is written in the picture's place, with no plane chosen
        out (PLANES+2),a
        ld a,$07
        out (PLANES),a
        ld hl,$8000
.colour:
        ld a,l
        and 7
        ld (hl),a
        inc hl
        bit 4,l
        jr z,.colour
        ld a,$20
        out (PLANES+2),a
        ld a,$33                ; nothing in the blue and red
        out (PLANES),a
        ld hl,$8000
.clear: ld (hl),0
        inc hl
        ld a,h
        cp $C0
        jr nz,.clear
        xor a
        out (MEMORY),a
        ret

show7:  ld a,4
        out (MEMORY),a
        ld a,$44                ; letters with each attribute
        out (PLANES),a
        ld hl,$8000+80*15*8
        ld c,0
.attribute:
        ld a,c
        out (PLANES+1),a
        ld b,5*8
.letter:
        ld a,'A'
        ld (hl),a
        inc hl
        djnz .letter
        inc c
        bit 4,c
        jr z,.attribute
        ld a,$08                ; stripes in the three planes, and dots between them
        out (PLANES+1),a
        ld c,$11
        ld d,0
.plane: ld a,c
        out (PLANES),a
        ld hl,$8000+80*17*8
.byte:  push hl
        ld a,l                  ; the column's bits 1 to 3
        rrca
        rrca
        rrca
        rrca
        ld b,d
        inc b
.bit:   rrca
        djnz .bit
        ld hl,0
        sbc a,a
        pop hl
        bit 0,l
        jr z,.solid
        and $AA
.solid: ld (hl),a
        inc hl
        ld a,h
        cp $BA
        jr nz,.byte
        inc d
        rlc c
        ld a,c
        cp $88
        jr nz,.plane
        xor a
        out (PLANES+1),a
        out (MEMORY),a
        ld hl,.modes
.mode:  ld a,(hl)
        inc hl
        out (MODES),a
        call pause
        cp $A0
        jr nz,.mode
        call crtc40
        ld a,$80
        out (MODES),a
        call pause
        call crtc80
        ld a,$28                ; only text
        out (PLANES+2),a
        ld a,$A0
        out (MODES),a
        call pause
        ld a,$24                ; in the palette's upper half, which every other period has, other colours
        out (PLANES+2),a
        ld a,4
        out (MEMORY),a
        ld a,$07
        out (PLANES),a
        ld hl,$8008
.colour:
        ld a,l
        and 7
        cp 4
        ccf
        adc a,a
        and 7
        ld (hl),a
        inc hl
        bit 4,l
        jr z,.colour
        xor a
        out (MEMORY),a
        ld a,$20
        out (PLANES+2),a
        ret
.modes: db $20,$2E,$A9,$A0

; The character A in the cell HL, on each of its eight lines, white
cell:   push bc
        push de
        push hl
        ld c,a
        ld a,(SEVEN)
        or a
        ld b,8
        jr nz,.seven
        ld d,0
.line:  ld a,c
        call word
        ld a,h
        add a,8
        ld h,a
        djnz .line
        jr .done
.seven: ld a,$44
        out (PLANES),a
        ld a,$07
        out (PLANES+1),a
        ld a,4
        out (MEMORY),a
        add hl,hl
        add hl,hl
        add hl,hl
        set 7,h
.put:   ld (hl),c
        inc hl
        djnz .put
        xor a
        out (PLANES+1),a
        out (MEMORY),a
.done:  pop hl
        pop de
        pop bc
        ret

t_title: db "VITRINE TESTS THE PASOPIA",0
t_seven: db " 7",0
t_ram:  db 13,"RAM 32K ",0
t_beneath: db 13,"BENEATH THE ROM ",0
t_picture: db 13,"PICTURE RAM ",0
t_loops: db 13,"LOOPS A FIELD ",0
t_ctc:  db 13,"CTC ",0
t_pac:  db 13,"PAC ",0
t_disk: db 13,"DISK ",0
t_sound: db 13,"SOUND",0
t_done: db " DONE",13,0
        include "../common/z80_ram_test.asm"
        include "../common/z80_far.asm"
        include "../common/z80_report.asm"
        include "../common/z80_text.asm"
        include "../common/z80_field.asm"
        include "../common/z80_upd765.asm"
        include "../common/z80_sn76489.asm"
        include "../common/z80_matrix.asm"
read_line equ readline          ; keys_look isn't used
at_line equ readline
key_wanted equ HELD
KEYLINES equ LINES
