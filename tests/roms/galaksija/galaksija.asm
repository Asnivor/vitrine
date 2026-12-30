; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Galaksija and the Galaksija Plus: ROM A, ROM B, the Plus's ROM C and the characters, 4K, 4K, 4K
; and 2K. The processor draws the picture, as in the real machine: the refresh address picks the character while it runs
; through instructions of four cycles, 32 in each line. The ROM tests the RAM and finds how much there is, looks for ROM B
; and ROM C, plays the tape's output and the Plus's sound chip, shows its characters and shows every key. The Plus also
; draws a picture in dots.
        cpu z80
SCREEN  equ $2800
KEYS    equ $2000
LATCH   equ $2078               ; bits 2 to 5 the character's line, 7 address bit 7 the other way up, 1 dots; 6 the tape's
                                ; output with bit 2, at rest while they differ
BLANK   equ $78                 ; a line that no character uses
VARS    equ $2A00
PAGES   equ VARS+8
MODE    equ VARS+9              ; not 0: dots
SAVED   equ VARS+10
REPORT  equ $2A20
STACK   equ $3000
DOTS    equ $4000               ; the Plus's picture in dots, 208 lines of 32 bytes
LINES   equ $6000               ; where each of them is
KEYLINES equ 7

        org $0000
        di
        im 1
        jp begin

; The interrupt, 320 lines apart. It returns to frame's caller.
        org $0038
        pop af
        ld a,(MODE)
        or a
        jp nz,dots_line
        ld (SAVED),sp
        ld hl,11
.wait:  dec hl
        ld a,h
        or l
        jr nz,.wait
        nop
        nop
        ld de,LATCH
        ld hl,$3028             ; H counts 208 up to 256
        ld sp,table
.line:  pop bc                  ; C goes to R, B to the latch
        ld a,c
        ld r,a
        ld a,b
        ld (de),a
        inc h                   ; 32 instructions of four cycles
        ld a,d
        add a,d
        add a,l
        add a,h                 ; carry: the lower half, on the screen's second page
        sbc a,a
        ld b,a
        ld a,l
        sub b
        ld b,a
        ld a,h
        or a
        ld a,e
        db 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0                 ; NOPs
        db 0,0
        ld (de),a               ; the 32nd: its fetch shows the last character
        ld a,b
        ld i,a
        nop
        jp nz,.line
        ld a,SCREEN>>8
        ld i,a
        ld sp,(SAVED)
        ret

frame:  ei
        halt
        jr frame                ; (not reached)

wait:   push bc                 ; B pictures
        push de
        push hl
        call frame
        pop hl
        pop de
        pop bc
        djnz wait
        ret

table:
        dw $C07E,$847E,$C87E,$8C7E,$D07E,$947E,$D87E,$9C7E,$E07E,$A47E,$E87E,$AC7E,$F07E
        dw $C01E,$841E,$C81E,$8C1E,$D01E,$941E,$D81E,$9C1E,$E01E,$A41E,$E81E,$AC1E,$F01E
        dw $C03E,$843E,$C83E,$8C3E,$D03E,$943E,$D83E,$9C3E,$E03E,$A43E,$E83E,$AC3E,$F03E
        dw $C05E,$845E,$C85E,$8C5E,$D05E,$945E,$D85E,$9C5E,$E05E,$A45E,$E85E,$AC5E,$F05E
        dw $407E,$047E,$487E,$0C7E,$507E,$147E,$587E,$1C7E,$607E,$247E,$687E,$2C7E,$707E
        dw $401E,$041E,$481E,$0C1E,$501E,$141E,$581E,$1C1E,$601E,$241E,$681E,$2C1E,$701E
        dw $403E,$043E,$483E,$0C3E,$503E,$143E,$583E,$1C3E,$603E,$243E,$683E,$2C3E,$703E
        dw $405E,$045E,$485E,$0C5E,$505E,$145E,$585E,$1C5E,$605E,$245E,$685E,$2C5E,$705E
        dw $C07E,$847E,$C87E,$8C7E,$D07E,$947E,$D87E,$9C7E,$E07E,$A47E,$E87E,$AC7E,$F07E
        dw $C01E,$841E,$C81E,$8C1E,$D01E,$941E,$D81E,$9C1E,$E01E,$A41E,$E81E,$AC1E,$F01E
        dw $C03E,$843E,$C83E,$8C3E,$D03E,$943E,$D83E,$9C3E,$E03E,$A43E,$E83E,$AC3E,$F03E
        dw $C05E,$845E,$C85E,$8C5E,$D05E,$945E,$D85E,$9C5E,$E05E,$A45E,$E85E,$AC5E,$F05E
        dw $407E,$047E,$487E,$0C7E,$507E,$147E,$587E,$1C7E,$607E,$247E,$687E,$2C7E,$707E
        dw $401E,$041E,$481E,$0C1E,$501E,$141E,$581E,$1C1E,$601E,$241E,$681E,$2C1E,$701E
        dw $403E,$043E,$483E,$0C3E,$503E,$143E,$583E,$1C3E,$603E,$243E,$683E,$2C3E,$703E
        dw $405E,$045E,$485E,$0C5E,$505E,$145E,$585E,$1C5E,$605E,$245E,$685E,$2C5E,$705E

; ---- memory, before there is a stack ----
begin:  ld a,BLANK
        ld (LATCH),a
        ld a,SCREEN>>8
        ld i,a
        ld h,$28                ; how much RAM? A page at a time
.size:  ld l,0
        ld (hl),$5A
        ld a,(hl)
        cp $5A
        jr nz,.found
        ld (hl),$A5
        ld a,(hl)
        cp $A5
        jr nz,.found
        inc h
        jr nz,.size
.found: ld a,h
        sub $28
        ld c,a
        exx
        ld d,a
        exx
        ld d,$28
        ld ix,.tested
        jp ram_test
.tested:
        ld sp,STACK
        exx
        ld a,d
        exx
        ld d,a
        push de                 ; pages, faults
        ld hl,SCREEN
        ld b,2
.clear: ld (hl),32
        inc l
        jr nz,.clear
        inc h
        djnz .clear
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,SCREEN+1          ; the first column stays empty: the logic hides a character at the start of a row, unless
        ld (CURSOR),hl          ; R stands still there
        ld hl,t_title
        call print
        pop de
        ld a,d
        ld (PAGES),a
        push de
        call hex
        ld hl,t_pages
        call print
        pop de
        ld a,e
        or a
        call verdict

        ld hl,t_rom_b
        call print
        ld hl,rom_b
        call there
        ld hl,t_rom_c
        call print
        ld hl,$E000
        call there
        push af                 ; Z: the Plus

; ---- sound: the tape's output at three pitches, then the chip ----
        ld hl,t_sound
        call print
        ld c,20
.pitch: ld d,60
.tone:  ld a,$38                ; the output swings both ways about its rest
        ld (LATCH),a
        call .half
        ld a,$7C
        ld (LATCH),a
        call .half
        dec d
        jr nz,.tone
        ld a,c
        add a,20
        ld c,a
        cp 80
        jr nz,.pitch
        jr .toned
.half:  ld b,c
.half1: djnz .half1
        ret
.toned: ld a,BLANK
        ld (LATCH),a
        pop af
        push af
        ld hl,chip
        call z,ay_play

; ---- the characters ----
        ld hl,SCREEN+$E0
        ld b,64
        ld a,32
.char:  push af
        call code
        ld (hl),a
        pop af
        inc a
        inc hl
        djnz .char
        pop af
        jr nz,.text

; ---- the Plus's picture in dots ----
        call dots
.text:  ld hl,SCREEN+$1E1
        ld (CURSOR),hl
        ld hl,t_done
        call print
.keys:  ld b,1
        call wait
        call keys_look
        jr .keys

; Z if the text at HL is this ROM's
there:  ld a,(hl)
        cp 'V'
        push af
        ld hl,t_there
        jr z,.said
        ld hl,t_none
.said:  call print
        pop af
        ret

; A character's code on the screen: $80 to $9F for the letters
code:   cp 64
        ret c
        add a,64
        ret

putscr: push hl
        push de
        ld hl,(CURSOR)
        cp 13
        jr z,.new
        push af
        call code
        ld (hl),a
        pop af
        inc hl
        jr .put
.new:   ld a,l
        or 31
        ld l,a
        inc hl
        inc hl
.put:   ld (CURSOR),hl
        pop de
        pop hl
        ret

; Line C of the keyboard: eight addresses, bit 0 clear for a key that is down
read_line:
        push hl
        push de
        ld a,c
        add a,a
        add a,a
        add a,a
        add a,7
        ld l,a
        ld h,KEYS>>8
        ld e,8
        ld d,0
.key:   ld a,(hl)
        cpl
        rra
        rl d
        dec l
        dec e
        jr nz,.key
        ld a,c                  ; (the first of all is the tape)
        or a
        ld a,d
        jr nz,.done
        and $FE
.done:  pop de
        pop hl
        ret

at_line:
        ld a,c                  ; two to a row
        rrca
        and 3
        add a,11
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        ld a,c
        rrca
        sbc a,a
        and 12
        inc a
        add a,l
        ld l,a
        ld a,h
        add a,SCREEN>>8
        ld h,a
        ld (CURSOR),hl
        ret

key_wanted: db $FE,$FF,$FF,$FF,$FF,$FF,$3F

; ---- the sound chip: port 0 the register, port 1 its value; it can't be read ----
ay_write:
        push af
        ld a,e
        out (0),a
        pop af
        out (1),a
        ret
ay_play:                        ; the table at HL: register and value, $FE and pictures to wait, $FF at the end
        ld a,(hl)
        inc hl
        cp $FF
        ret z
        cp $FE
        jr z,.wait
        ld e,a
        ld a,(hl)
        inc hl
        call ay_write
        jr ay_play
.wait:  ld b,(hl)
        inc hl
        call wait
        jr ay_play
chip:   db 7,$38,0,200,1,0,8,15,$FE,6, 8,0,2,150,3,0,9,15,$FE,6, 9,0,4,100,5,0,10,15,$FE,6
        db 7,$07,6,10,10,12,$FE,6, 7,$38,10,16,11,0,12,8,13,0,$FE,8, 10,0,$FF

; ---- dots ----
; Squares of 16 dots, and a line from the corner through them, for 30 pictures
dots:   ld hl,DOTS
        ld b,0                  ; the line
.line:  ld c,0                  ; the byte
.byte:  ld a,b
        and 15
        ld a,$FF
        jr z,.put
        ld a,b
        rrca
        rrca
        rrca
        and 31
        cp c
        ld a,0
        jr nz,.side
        ld a,b
        and 7
        inc a
        push bc
        ld b,a
        xor a
        scf
.dot:   rla
        djnz .dot
        pop bc
.side:  bit 0,c
        jr nz,.put
        or 1                    ; the leftmost dot
.put:   cpl
        ld (hl),a
        inc hl
        inc c
        ld a,c
        cp 32
        jr nz,.byte
        inc b
        ld a,b
        cp 208
        jr nz,.line
        ld hl,LINES             ; each line's R and I
        ld de,DOTS
        ld b,208
.where: ld a,e                  ; R counts two before the first byte is shown
        dec a
        dec a
        xor e
        and $7F
        xor e
        ld (hl),a
        inc l
        ld (hl),d
        inc hl
        push hl
        ld hl,32
        add hl,de
        ex de,hl
        pop hl
        djnz .where
        ld a,1
        ld (MODE),a
        ld b,30
        call wait
        xor a
        ld (MODE),a
        ret

dots_line:
        ld (SAVED),sp
        ld hl,10
.wait:  dec hl
        ld a,h
        or l
        jr nz,.wait
        nop
        nop
        db $DD,$2E,208          ; LD IXL,208
        ld de,LATCH
        ld hl,$C200|BLANK
        ld sp,LINES
.line:  pop bc
        ld a,b
        ld i,a
        ld a,c
        ld r,a
        ld a,h
        ld (de),a
        db $DD,$2D              ; DEC IXL: eight cycles
        ld a,l
        db 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0                 ; NOPs
        db 0,0,0,0,0,0,0,0,0,0,0,0
        ld (de),a
        nop
        jp nz,.line
        ld a,SCREEN>>8
        ld i,a
        ld sp,(SAVED)
        ret

        include ../common/z80_ram_test.asm
        include ../common/z80_report.asm

t_title: db "TEST ROM - GALAKSIJA",13,0
t_pages: db " PAGES OF RAM ",0
t_rom_b: db 13,"ROM B ",0
t_rom_c: db ", ROM C ",0
t_there: db "THERE",0
t_none: db "NONE",0
t_sound: db 13,"SOUND",13,0
t_done: db "DONE",0

        org $1000
rom_b:  db "VITRINE'S OWN ROM B"
        org $2000
rom_c:  db "VITRINE'S OWN ROM C"
        org $3000
characters:
        font 128, lines, mirror, inverse
        ds 128*8,$FF
