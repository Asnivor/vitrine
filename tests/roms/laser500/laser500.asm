; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROMs for VTech's Laser 350, 500 and 700, in one file: 32K in BASIC's place, then 8K of characters.
; It draws what it finds:
;   which of the banks 3 to 11 have RAM, each tested without using any; whether they are all different; the ROM's two
;   text in 40 columns with colours and in 80, and the eight graphics modes, each with a border of its own
;   three tones on the speaker, and how often a loop goes round between two interrupts
;   the keyboard's twelve lines and the two joysticks, bit 0 to 7, 1 = pressed, each kept once it has been seen
        cpu z80
VARS    equ $F700               ; between the picture and the text of the picture's bank: a Laser 350 has no other
REPORT  equ $F400
STACK   equ $F6F0
KEYLINES equ 14                 ; the joysticks are the last two
BANKS   equ VARS+8              ; two bytes: bit 8 for bank 3, down to bit 0 for bank 11
key_wanted equ VARS+48

WINDOW1 equ $41
WINDOW2 equ $42
WINDOW3 equ $43
PICTURE equ $44                 ; the mode, and the border's colour above it
COLOURS equ $45                 ; the two of the modes that have no others
IOBANK  equ 2                   ; the keyboard and the switches
SWITCHES equ $A800              ; of which bit 0 is the speaker, bit 3 graphics
SCREEN  equ $C000
TEXT    equ $F800

        org $0000
        di
        im 1
        jp start

        org $0038
        include "../common/z80_tick.asm"

; ---- memory, before there is a stack: the results wait in the other registers ----
start:
        exx
        ld b,3
        ld de,0
.bank:  ld a,b
        out (WINDOW2),a
        exx
        ld hl,$8000
        ld (hl),$5A
        ld a,(hl)
        cp $5A
        ld e,1
        jr nz,.tested
        ld d,$80
        ld c,$40
        ld ix,.tested
        jp ram_test
.tested: ld a,e
        exx
        cp 1                    ; carry: good
        rl e
        rl d
        inc b
        ld a,b
        cp 12
        jr nz,.bank
        ld a,3                  ; the picture's bank
        bit 0,d
        jr nz,.small
        ld a,7
.small: out (WINDOW3),a
        ld sp,STACK
        ld (BANKS),de
        ld hl,REPORT
        ld (RPTR),hl
        ei

; ---- pictures ----
        ld hl,SCREEN            ; the addresses' bytes, mixed
.fill:  ld a,h
        rlca
        rlca
        rlca
        xor l
        ld (hl),a
        inc hl
        ld a,h
        cp REPORT/256
        jr nz,.fill
        ld hl,TEXT
.text:  ld a,h
        xor l
        ld (hl),a
        inc hl
        ld a,h
        or a
        jr nz,.text
        ld a,IOBANK
        out (WINDOW2),a
        ld a,$C3
        out (COLOURS),a
        ld a,$10                ; 40 columns
        call show
        ld a,$21                ; 80 columns
        call show
        ld a,8
        ld (SWITCHES),a
        ld a,$30
.modes: call show
        add a,$11
        cp $B8
        jr nz,.modes
        xor a
        ld (SWITCHES),a

; ---- the results ----
        ld a,$10                ; 40 columns, a blue border
        out (PICTURE),a
        ld hl,TEXT
.clear: ld (hl),' '
        inc hl
        ld (hl),$F1
        inc hl
        ld a,h
        or a
        jr nz,.clear
        ld hl,0
        ld (CURSOR),hl
        ld hl,t_title
        call print
        ld hl,t_banks
        call print
        ld de,(BANKS)
        ld hl,$0301             ; H = the bank, L = its number in decimal, or nearly
        ld b,9
.which: bit 0,d
        jr z,.absent
        ld a,h
        call hex
        ld a,' '
        call putc
.absent: inc h
        sla e
        rl d
        djnz .which
        ld hl,t_different
        call print
        call different
        call verdict
        ld hl,t_rom
        call print
        ld a,1
        out (WINDOW1),a
        ld hl,$4000
        ld de,second_copy
        ld b,8
.rom:   ld a,(de)
        cp (hl)
        jr nz,.wrong
        inc hl
        inc de
        djnz .rom
.wrong: call verdict
        ld hl,t_loops
        call print
        call count_loops
        ld hl,t_sound
        call print
        di
        ld hl,150               ; periods
        ld c,120                ; the delay of half a period
        call tone
        ld hl,300
        ld c,60
        call tone
        ld hl,600
        ld c,30
        call tone
        ei
        ld hl,keys_500          ; which keys there are
        ld a,(BANKS+1)
        bit 0,a
        jr z,.keys
        ld hl,keys_350
.keys:  ld de,key_wanted
        ld bc,KEYLINES
        ldir
        ld hl,TEXT+$700+160     ; the last line: colours
        ld b,40
.last:  ld (hl),'0'
        inc hl
        ld a,b
        rlca
        rlca
        rlca
        xor b
        ld (hl),a
        inc hl
        djnz .last
keys:   halt
        call keys_look
        jr keys

show:   out (PICTURE),a         ; A's mode for three frames
        ld b,3
        jp wait

; Each bank gets its number, and still has it when all have theirs.
different:                      ; Z: good
        di
        ld b,3
.mark:  ld a,b
        out (WINDOW2),a
        ld ($8000),a
        inc b
        cp 11
        jr nz,.mark
        ld de,(BANKS)
        ld b,3
        ld c,0
.check: ld a,b
        out (WINDOW2),a
        bit 0,d
        jr z,.next              ; not there
        ld a,($8000)
        cp b
        jr z,.next
        ld c,1
.next:  sla e
        rl d
        inc b
        ld a,b
        cp 12
        jr nz,.check
        ld a,IOBANK
        out (WINDOW2),a
        ei
        ld a,c
        or a
        ret

tone:   ld a,1
        ld (SWITCHES),a
        ld b,c
.out:   djnz .out
        xor a
        ld (SWITCHES),a
        ld b,c
.in:    djnz .in
        dec hl
        ld a,h
        or l
        jr nz,tone
        ret

; ---- what the common parts want ----
; The text's lines are 80 bytes, in eight blocks of 256 with three lines each.
putscr: push hl
        push de
        cp 13
        jr z,.line
        ld hl,(CURSOR)          ; L = the column, H = the line
        ld d,a
        ld a,h
        rrca
        rrca
        rrca
        and 3
        ld e,a
        rlca
        rlca
        add a,e                 ; 80 bytes for each
        rlca
        rlca
        rlca
        rlca
        add a,l
        add a,l
        ld e,a
        ld a,h
        and 7
        add a,TEXT/256
        ld h,a
        ld a,l
        inc a
        ld l,e
        ld (hl),d
        ld (CURSOR),a
        jr .done
.line:  ld hl,(CURSOR)
        ld l,0
        inc h
        ld (CURSOR),hl
.done:  pop de
        pop hl
        ret

at_line:                        ; from line 12 on, two a line
        ld a,c
        srl a
        add a,12
        ld h,a
        ld l,0
        bit 0,c
        jr z,.left
        ld l,20
.left:  ld (CURSOR),hl
        ret

read_line:
        push bc
        push hl
        ld a,c
        cp 12
        jr z,.first
        jr nc,.second
        cp 8
        jr nc,.more
        ld b,c                  ; a nought in A0 to A7
        inc b
        ld a,$7F
.shift: rlca
        djnz .shift
        ld l,a
        ld h,$AC
        jr .keys
.more:  ld a,$A8+11             ; A10 low, and the line from the last in A8 and A9
        sub c
        ld h,a
        ld l,$FF
.keys:  ld a,(hl)
        cpl
        and $7F
        jr .done
.first: in a,($23)              ; both buffers of a joystick, for it and its other button
        jr .stick
.second: in a,($2C)
.stick: cpl
        and $1F
.done:  pop hl
        pop bc
        ret

        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_wait.asm"

keys_500: db $7F,$7F,$7F,$7F,$3F,$4F,$5F,$7F,$3F,$7F,$3F,$3C,$1F,$1F
keys_350: db $7F,$7F,$3F,$3F,$3F,$0F,$5F,$3F,$00,$00,$00,$00,$1F,$1F

t_title: db "VITRINE TEST ROM - LASER 350, 500, 700",13,0
t_banks: db "RAM IN BANKS ",0
t_different: db 13,"ALL DIFFERENT: ",0
t_rom:  db 13,"SECOND ROM BANK ",0
t_loops: db 13,"LOOPS A FRAME ",0
t_sound: db 13,"SOUND: THREE TONES",0
second_copy: db "ROMBANK1"

        org $4000
        db "ROMBANK1"

; The characters, bit 0 for the leftmost dot: the English set, the German and the French. Each has our letters where
; they belong and once more after them, in a way of its own, to tell the three apart.
        org $8000
        ds 32*8
        font 8, mirror
        font 8, mirror, inverse
        ds $9000-$
        ds 32*8
        font 8, mirror
        font 8
        ds $9800-$
        ds 32*8
        font 8, mirror
        font 8, inverse
