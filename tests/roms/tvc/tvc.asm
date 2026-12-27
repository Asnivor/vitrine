; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Videoton TV-Computer: 8K of program, the lower half of the main ROM, and 8K with the
; characters, the upper half and the extension ROM too. The disk interface's 16K is both. It tests the RAM in all four pages
; and the picture's memory, with the 64+'s four banks, the ROMs in the pages they appear in, and the disk interface; counts
; loops between two interrupts of the 6845's and between two of the tone generator's; plays tones; and then shows every key
; and both sticks. The 6845's cursor, moved twice in each frame, divides the picture: letters in two colours, a pattern in
; four, bars in all sixteen, each with a border of its own.
        cpu z80
BORDER  equ $00
PAGES   equ $02                 ; bits 3 and 4 the first page, 5 the third, 6 and 7 the last
KEYLINE equ $03
PITCH   equ $04
TONE    equ $05                 ; bits 0 to 3 the pitch's top, 4 sound, 5 interrupts
MODE    equ $06                 ; bits 0 and 1 the colours, 2 to 5 the volume
READY   equ $07
BANKS   equ $0F                 ; bits 0 and 1 in the first page, 2 and 3 in the third, 4 and 5 on the screen
FDC     equ $10
DRIVES  equ $14
CARDROM equ $18
TAPE    equ $50
KEYS    equ $58
STATUS  equ $59                 ; bit 4 low: an interrupt
CARDS   equ $5A
DIVIDER equ $5B
PALETTE equ $60
CRTREG  equ $70
CRTDATA equ $71

ROM_RAM equ $A0                 ; the ROM, and RAM in the other three
ROM_PIC equ $80                 ; the ROM, RAM, the picture and RAM
ALL_RAM equ $B0
PIC_LOW equ $98                 ; the picture in the first page
CARD    equ $C0                 ; the ROM, RAM, the picture, and the card with the extension ROM
TWICE   equ $40                 ; the ROM at both ends

VARS    equ $4000
COLUMN  equ VARS+8
PHASE   equ VARS+9              ; the picture's part that comes next
VOLUME  equ VARS+10
PLUS    equ VARS+11             ; not 0: there are four banks of the picture's memory
key_wanted equ VARS+32
REPORT  equ $4040
MOVED   equ $4600               ; the RAM test, away from the first page
STACK   equ $4800
SCREEN  equ $8000
SHAPES  equ $2000
EXTRA   equ $E000
KEYLINES equ 10
FIRST   equ 45*64-1             ; the last character of each part
SECOND  equ 52*64-1
THIRD   equ 60*64-1

        org $0000
        di
        im 1
        ld a,ROM_RAM
        out (PAGES),a
        ld d,$40                ; three pages of RAM
        ld c,$C0
        ld ix,.main
        jp ram_test
.main:  ld sp,STACK
        push de
        ld hl,ram_test
        ld de,MOVED
        ld bc,ram_test_end-ram_test
        ldir
        ld hl,first_page
        ld de,MOVED+$80
        ld bc,first_page_end-first_page
        ldir
        jr start

        org $0038
        push af
        push hl
        ld a,(PHASE)
        rlca
        rlca
        rlca
        ld hl,phases
        add a,l
        ld l,a
        ld a,(VOLUME)
        or (hl)
        out (MODE),a
        inc l
        ld a,(hl)
        out (BORDER),a
        inc l
        ld a,14                 ; where the next one is
        out (CRTREG),a
        ld a,(hl)
        out (CRTDATA),a
        inc l
        ld a,15
        out (CRTREG),a
        ld a,(hl)
        out (CRTDATA),a
        inc l
        ld a,(hl)
        ld (PHASE),a
        or a
        jr nz,.same
        ld hl,TICKS
        inc (hl)
.same:  out (READY),a
        pop hl
        pop af
        ei
        ret

start:  pop de
        ld a,e
        push af                 ; three pages' faults
        call MOVED+$80
        pop af
        or e
        push af
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,wanted
        ld de,key_wanted
        ld bc,KEYLINES
        ldir

        xor a                   ; the picture's memory
        out (BANKS),a
        ld a,ROM_PIC
        out (PAGES),a
        ld d,$80
        ld c,$40
        call test_ram
        ld a,e
        push af
        ld hl,crt_values        ; from now on it shows
        ld b,0
.crt:   ld a,b
        out (CRTREG),a
        ld a,(hl)
        inc hl
        out (CRTDATA),a
        inc b
        ld a,b
        cp 16
        jr nz,.crt
        ld hl,colours
        ld bc,$0400+PALETTE
.colour: ld a,(hl)
        inc hl
        out (c),a
        inc c
        djnz .colour
        ld hl,SCREEN
        ld (CURSOR),hl
        call pattern
        out (READY),a
        ei

        ld hl,t_title
        call print
        pop bc
        pop af
        push bc
        or a
        call verdict
        ld hl,t_picture
        call print
        pop af
        or a
        call verdict
        call banks_test

        ld hl,t_roms            ; the ROM in the last page, and the extension
        call print
        di
        ld a,TWICE
        out (PAGES),a
        ld hl,$0000
        ld de,$C000
        call same
        ld a,CARD
        out (PAGES),a
        push bc
        ld hl,SHAPES
        ld de,EXTRA
        call same_low
        pop hl
        ld a,l
        or c
        ld c,a
        ld a,ROM_PIC
        out (PAGES),a
        ei
        ld a,c
        or a
        call verdict
        call card_test

        ld hl,t_loops
        call print
        call count_loops
        call tone_test

        ld hl,t_letters
        call print
        ld a,32
.letter: push af
        call putscr
        pop af
        inc a
        cp 96
        jr nz,.letter

        ld b,60                 ; the tape's output
.click: out (TAPE),a
        ld c,b
.hold:  dec c
        jr nz,.hold
        djnz .click

        ld hl,t_sound
        call print
        ld hl,tones
        ld d,5
.tone:  ld a,(hl)
        inc hl
        out (PITCH),a
        ld a,(hl)
        inc hl
        out (TONE),a
        ld a,(hl)
        inc hl
        ld (VOLUME),a
        in a,(DIVIDER)
        ld b,8
        call wait
        dec d
        jr nz,.tone
        xor a
        ld (VOLUME),a
        out (TONE),a
        ld hl,t_done
        call print
.look:  call keys_look
        jr .look

test_ram:                       ; as ram_test, with a stack
        ld ix,.back
        jp ram_test
.back:  ret

; The first page's RAM, from the RAM. E is 0 if all is well.
first_page:
        ld a,ALL_RAM
        out (PAGES),a
        ld d,0
        ld c,$40
        ld ix,MOVED+$80+.back-first_page
        jp MOVED
.back:  ld a,ROM_RAM
        out (PAGES),a
        ret
first_page_end:

; Whether there are four banks of the picture's memory, and if so whether each keeps its own.
banks_test:
        ld hl,t_banks
        call print
        di
        ld a,1                  ; the second bank in the first page
        out (BANKS),a
        ld hl,.look
        ld de,MOVED+$80
        ld bc,.look_end-.look
        ldir
        ld hl,$3FF0
        ld a,$A6
        call MOVED+$80
        ei
        cp $A6
        jr z,.four
        ld hl,t_one
        jp print
.four:  ld a,1
        ld (PLUS),a
        di
        ld b,3                  ; the other three, in the third page
        ld e,0
.bank:  ld a,b
        rlca
        rlca
        out (BANKS),a
        push bc
        push de
        ld d,$80
        ld c,$40
        call test_ram
        ld a,e
        pop de
        or e
        ld e,a
        pop bc
        ld a,b
        ld (SCREEN+$3FFF),a
        djnz .bank
        ld b,3
.kept:  ld a,b
        rlca
        rlca
        out (BANKS),a
        ld a,(SCREEN+$3FFF)
        cp b
        jr z,.good
        inc e
.good:  djnz .kept
        xor a
        out (BANKS),a
        ei
        ld hl,t_four
        call print
        ld a,e
        or a
        jp verdict
.look:  push af                 ; A to HL in the picture's memory, and what is there then
        ld a,PIC_LOW
        out (PAGES),a
        pop af
        ld (hl),a
        ld b,(hl)
        ld a,ROM_PIC
        out (PAGES),a
        ld a,b
        ret
.look_end:

; The disk interface: its number, its ROM's banks, its RAM and its controller.
card_test:
        ld hl,t_card
        call print
        in a,(CARDS)
        call hex
        in a,(CARDS)
        cp 2
        ld hl,t_none
        jp nz,print
        di
        xor a
        out (KEYLINE),a         ; its slot
        ld a,CARD
        out (PAGES),a
        ld a,$20
        out (CARDROM),a
        ld hl,SHAPES
        ld de,$C000
        call same_low
        xor a
        out (CARDROM),a
        push bc
        ld hl,$0000
        ld de,$C000
        call same_low
        pop hl
        ld a,l
        or c
        ld c,a
        ld a,$3C                ; the same 4K of RAM three times
        ld ($D123),a
        cpl
        ld ($DFFF),a
        ld a,($D123)
        cp $3C
        jr z,.ram
        ld c,1
.ram:   ld a,($DFFF)
        cp $C3
        jr z,.ram2
        ld c,1
.ram2:  ld a,ROM_PIC
        out (PAGES),a
        ei
        ld a,c
        or a
        call verdict
        ld a,$61                ; the first drive, turning
        out (DRIVES),a
        ld a,' '
        call putc
        ld c,FDC
        call wd_test
        xor a
        out (DRIVES),a
        ret

; C is 0 if the 8K, or for same_low 4K, at HL and at DE are the same
same_low:
        ld bc,$1000
        jr same.byte
same:   ld bc,$2000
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

; How often a loop goes round between two of the tone generator's interrupts, with the 6845's out of the way
tone_test:
        ld hl,t_tone
        call print
        di
        ld a,14
        out (CRTREG),a
        ld a,$3F
        out (CRTDATA),a
        xor a
        out (PITCH),a
        ld a,$28                ; 95 a second, without sound
        out (TONE),a
        in a,(DIVIDER)
        call .next
        call .next
        xor a
        out (TONE),a
        ld (PHASE),a
        ld a,14
        out (CRTREG),a
        ld a,FIRST>>8
        out (CRTDATA),a
        ld a,15
        out (CRTREG),a
        ld a,FIRST&255
        out (CRTDATA),a
        out (READY),a
        ei
        ex de,hl
        jp hex16
.next:  ld de,0
        out (READY),a
.loop:  inc de
        in a,(STATUS)
        and $10
        jr nz,.loop
        ret

; ---- the picture ----
putscr: push af
        push bc
        push de
        push hl
        ld hl,(CURSOR)
        cp 13
        jr z,.new
        push hl
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,SHAPES
        add hl,de
        pop de
        push de
        ld b,8
.line:  ld a,(hl)
        ld (de),a
        inc hl
        ld a,e
        add a,64
        ld e,a
        jr nc,.near
        inc d
.near:  djnz .line
        pop hl
        inc hl
        ld a,l
        and 63
        jr nz,.done
        dec hl
.new:   ld a,l
        and $C0
        ld l,a
        ld de,8*64
        add hl,de
.done:  ld (CURSOR),hl
        pop hl
        pop de
        pop bc
        pop af
        ret

pattern:                        ; 28 lines in four colours, then 32 of sixteen bars
        ld hl,SCREEN+180*64
        ld b,28
.four:  ld c,64
.byte:  ld a,l
        and 63
        rrca
        rrca
        xor b
        and $0F
        push hl
        ld hl,.mixes
        add a,l
        ld l,a
        ld a,(hl)
        pop hl
        ld (hl),a
        inc hl
        dec c
        jr nz,.byte
        djnz .four
        ld b,32
.sixteen: ld c,0
.bar:   ld a,c                  ; bits 3 to 0 to bits 7, 5, 3 and 1, and to 6, 4, 2 and 0
        rlca
        rlca
        rlca
        rlca
        ld d,a
        ld e,0
        ld a,4
.bit:   push af
        rlc d
        ld a,e
        rla
        rlca
        ld e,a
        pop af
        dec a
        jr nz,.bit
        ld a,e
        rrca
        and $55
        ld e,a
        rlca
        or e
        ld (hl),a
        inc hl
        ld (hl),a
        inc hl
        ld (hl),a
        inc hl
        ld (hl),a
        inc hl
        inc c
        ld a,c
        cp 16
        jr nz,.bar
        djnz .sixteen
        ret

        align 32
.mixes: db $00,$0F,$F0,$FF,$A5,$5A,$CC,$C3,$3C,$11,$88,$F1,$1F,$69,$96,$EE
phases: db 1,$88,SECOND>>8,SECOND&255,1,0,0,0           ; four colours
        db 2,$22,THIRD>>8,THIRD&255,2,0,0,0             ; sixteen
        db 0,$0A,FIRST>>8,FIRST&255,0,0,0,0             ; two

; ---- the keys ----
read_line:
        ld a,c
        out (KEYLINE),a
        in a,(KEYS)
        cpl
        ret

at_line:
        ld a,c                  ; six to a row
        ld l,0
.row:   cp 6
        jr c,.there
        sub 6
        inc l
        jr .row
.there: ld h,l                  ; eight lines of 64 bytes
        sla h
        ld l,a                  ; ten columns to each
        rlca
        rlca
        add a,l
        rlca
        ld l,a
        ld de,SCREEN+19*512
        add hl,de
        ld (CURSOR),hl
        ret

        include ../common/z80_ram_test.asm
        include ../common/z80_report.asm
        include ../common/z80_wait.asm
        include ../common/z80_wd.asm

crt_values: db 99,64,75,50,77,2,60,66,0,3,3,3,0,0,FIRST>>8,FIRST&255
colours: db $00,$55,$44,$11             ; black, white, bright red, cyan
wanted: db $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$7F,$7E
tones:  db $00,$1C,$3C                  ; 191 Hz and up, louder and softer
        db $80,$1D,$1C
        db $00,$1E,$0C
        db $00,$1F,$24
        db $C0,$1F,$3C

t_title: db "VITRINE TEST ROM - VIDEOTON TV-COMPUTER",13,13,"RAM ",0
t_picture: db ", PICTURE ",0
t_banks: db 13,"BANKS ",0
t_one:  db "ONE",0
t_four: db "FOUR ",0
t_roms: db 13,"ROMS ",0
t_card: db 13,"CARD ",0
t_none: db " NONE",0
t_loops: db 13,"LOOPS A FRAME ",0
t_tone: db ", A TONE ",0
t_letters: db 13,13,0
t_sound: db 13,"SOUND ",0
t_done: db "DONE",0
