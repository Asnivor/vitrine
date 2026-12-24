; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROMs for the Excalibur 64, in one file: 24K in BASIC's place, 4K of characters and the 32 bytes of
; the colour PROM. It draws what it finds:
;   the RAM, all 64K, tested without using any; the screen's RAM and the defined characters', which stand over it; the
;   ROM's other parts
;   40 and 80 columns, both sets of colours, the ROM's characters and defined ones
;   the 8253's counter and three tones of it, and how often a loop goes round between two pictures
;   the keyboard's eight lines, bit 0 to 7, 1 = pressed, each kept once it has been seen
        cpu z80
VARS    equ $F000
REPORT  equ $F100
STACK   equ $EFF0
STUB    equ $D000               ; where what takes this ROM away runs
KEYLINES equ 8

KEYS    equ $00
TIMER   equ $20
CRTCREG equ $30
CRTCDATA equ $31
STATUS  equ $50                 ; bit 4: a horizontal or a vertical pulse
PORTB   equ $61                 ; the keyboard's lines
PORTC   equ $62
PPICTRL equ $63
MODE    equ $70                 ; 1 the picture's memory, 2 all RAM, 4 80 columns, 8 the other colours, $20 the ROM's
SCREEN  equ $2000               ; second part
ATTRS   equ $2800
SETS    equ $3000
DEFINED equ $4000

        org $0000
        di
        jp start

start:
        ld d,$40
        ld c,$C0
        ld ix,.tested
        jp ram_test
.tested: ld a,e
        ld sp,STACK
        push af                 ; a fault above $4000
        ld hl,low_test
        ld de,STUB
        ld bc,low_test_end-low_test
        ldir
        call STUB
        push de                 ; E: below it
        ld a,1
        out (MODE),a
        ld d,SCREEN/256
        ld c,$20
        call test_ram
        push de                 ; in the screen's
        ld d,DEFINED/256        ; up to the page whose last byte always reads $FE
        ld c,$5F
        call test_ram
        push de                 ; in the characters'
        xor a
        out (MODE),a
        ld hl,REPORT
        ld (RPTR),hl
        ld a,$81                ; the 8255: C's lower half is the only input
        out (PPICTRL),a
        ld a,$10                ; the printer's strobe up
        out (PORTC),a

; ---- pictures: every character in every colour ----
        ld hl,SCREEN            ; characters, colours, and which of the six sets of defined ones
        ld de,ATTRS
        ld bc,SETS
.cells: ld a,l
        ld (hl),a
        and $FE                 ; the ROM's characters
        xor h
        and $FE
        ld (de),a
        ld a,l
        and 3
        add a,4
        ld (bc),a
        inc hl
        inc de
        inc bc
        bit 3,h
        jr z,.cells
        ld hl,crtc_80
        call crtc
        ld a,4
        call show
        ld a,4+8
        call show
        ld a,1                  ; defined ones: our letters in the first set, and patterns in the others
        out (MODE),a
        ld hl,DEFINED
.patterns: ld a,h
        rlca
        rlca
        xor l
        ld (hl),a
        inc hl
        ld a,h
        cp $A0
        jr nz,.patterns
        ld hl,font
        ld de,DEFINED+32*16
.letter: ld bc,8
        ldir
        ld b,8
        xor a
.blank: ld (de),a
        inc de
        djnz .blank
        ld a,d
        cp (DEFINED+96*16)/256
        jr nz,.letter
        ld hl,ATTRS
.own:   set 0,(hl)
        inc hl
        ld a,h
        cp SETS/256
        jr nz,.own
        ld a,4
        call show
        ld hl,crtc_40
        call crtc
        ld a,8
        call show
        xor a
        call show

; ---- the results, 40 columns ----
        ld hl,SCREEN
.clear: ld (hl),' '
        inc hl
        bit 3,h
        jr z,.clear
.white: ld (hl),$F0
        inc hl
        ld a,h
        cp SETS/256
        jr nz,.white
        ld hl,SCREEN
        ld (CURSOR),hl
        ld hl,t_title
        call print
        pop bc                  ; C: the characters'
        pop de                  ; E: the screen's
        pop hl                  ; L: the RAM's below $4000
        pop af                  ; A: above
        push bc
        push de
        or l
        ld hl,t_ram
        push af
        call print
        pop af
        or a
        call verdict
        ld hl,t_screen
        call print
        pop de
        bit 0,e
        call verdict
        ld hl,t_defined
        call print
        pop bc
        bit 0,c
        call verdict
        ld hl,t_apart
        call print
        call apart
        call verdict
        ld hl,t_rom
        call print
        call other_roms
        call verdict
        ld hl,t_timer
        call print
        call timer
        call verdict
        ld hl,t_loops
        call print
        call count_loops
        ld hl,t_sound
        call print
        ld a,$36                ; a square wave
        out (TIMER+3),a
        ld hl,2273
        call tone
        ld hl,1136
        call tone
        ld hl,568
        call tone
        ld a,$30                ; quiet
        out (TIMER+3),a
        ld hl,SCREEN+22*40      ; the sixteen colours, on each of the eight papers
        ld b,40
.all:   ld (hl),'0'
        set 3,h
        ld a,b
        rlca
        rlca
        rlca
        xor b
        and $FE
        ld (hl),a
        res 3,h
        inc hl
        djnz .all
keys:   call field
        call keys_look
        jr keys

show:   out (MODE),a            ; A's picture for four fields
        ld b,4
wait:   push bc
        call field
        pop bc
        djnz wait
        ret

tone:   ld a,l
        out (TIMER),a
        ld a,h
        out (TIMER),a
        ld b,8
        jr wait

; Waits until a vertical pulse is over. A horizontal one lasts 32 T-states at the most, a vertical 4096.
field:  call pulse
        jr z,field
.end:   in a,(STATUS)
        and $10
        jr nz,.end
        ret
pulse:                          ; NZ: a vertical pulse
        in a,(STATUS)
        and $10
        ret z
        ld b,8
.delay: djnz .delay
        in a,(STATUS)
        and $10
        ret

; Prints how often a loop goes round in a picture: the processor's speed.
count_loops:
        call field
        ld de,0
.loop:  inc de
        call pulse
        jr z,.loop
        ex de,hl
        jp hex16

test_ram:
        ld ix,.back
        jp ram_test
.back:  ret

; The picture's memory is another than the RAM at the same addresses.
apart:                          ; Z: good
        ld hl,$5000
        ld (hl),$5A
        ld a,1
        out (MODE),a
        ld a,(hl)
        ld (hl),$A5
        ld b,(hl)
        ld (hl),a
        xor a
        out (MODE),a
        ld a,b
        cp $A5
        ret nz
        ld a,(hl)
        cp $5A
        ret

; The ROM's second part comes to $0000 with bit 5 of the mode, the third is always at $2000 then.
other_roms:                     ; Z: good
        ld hl,read_second
        ld de,STUB
        ld bc,read_second_end-read_second
        ldir
        call STUB
        ld hl,STUB+$100
        ld de,second_copy
        call .same
        ret nz
        ld hl,$2000
        ld de,third_copy
.same:  ld b,8
.next:  ld a,(de)
        cp (hl)
        ret nz
        inc hl
        inc de
        djnz .next
        ret
second_copy: db "ROMPART2"
third_copy: db "ROMPART3"

; The 8253's first counter goes down.
timer:                          ; Z: good
        ld a,$34                ; mode 2, both bytes
        out (TIMER+3),a
        xor a
        out (TIMER),a
        ld a,$F0
        out (TIMER),a
        call .read
        ex de,hl
        ld b,100
.delay: djnz .delay
        call .read              ; about 380 microseconds later
        ex de,hl                ; HL the first, DE the second
        or a
        sbc hl,de
        ld a,h
        cp 1
        ret
.read:  xor a                   ; holds the count
        out (TIMER+3),a
        in a,(TIMER)
        ld l,a
        in a,(TIMER)
        ld h,a
        ret

crtc:   ld c,0                  ; registers 0 to 15 from HL
.next:  ld a,c
        out (CRTCREG),a
        ld a,(hl)
        inc hl
        out (CRTCDATA),a
        inc c
        bit 4,c
        jr z,.next
        ret
; 312 lines of 256 T-states, rows of 12 lines; the cursor blinks no more than it has to: it is a line under column 39
crtc_80: db 127,80,98,$38, 25,0,24,24, 0,11,10,11, 0,0, 0,39
crtc_40: db 63,40,49,$34, 25,0,24,24, 0,11,10,11, 0,0, 0,39

; ---- what runs in the RAM at STUB ----
low_test:
        ld a,2
        out (MODE),a
        ld d,$00
        ld c,$40
        ld ix,STUB+low_back-low_test
        include "../common/z80_ram_test.asm"
low_back:
        xor a
        out (MODE),a
        ret
low_test_end:

read_second:
        ld a,$20
        out (MODE),a
        ld hl,$0000
        ld de,STUB+$100
        ld bc,8
        ldir
        xor a
        out (MODE),a
        ret
read_second_end:

; ---- what the common parts want ----
putscr: push hl
        ld hl,(CURSOR)
        cp 13
        jr z,.line
        ld (hl),a
        inc hl
.done:  ld (CURSOR),hl
        pop hl
        ret
.line:  push de
        push bc
        ld b,h
        ld c,l
        ld hl,SCREEN
        ld de,40
.next:  add hl,de               ; the first line past the cursor
        ld a,l
        sub c
        ld a,h
        sbc a,b
        jr c,.next
        ld a,l
        cp c
        jr z,.next
        pop bc
        pop de
        jr .done

at_line:                        ; from line 14 on, two a line
        push bc
        ld hl,SCREEN
        ld de,40
        ld a,c
        srl a
        add a,14
        ld b,a
.down:  add hl,de
        djnz .down
        bit 0,c
        jr z,.left
        ld de,20
        add hl,de
.left:  ld (CURSOR),hl
        pop bc
        ret

read_line:
        push bc
        ld b,c
        inc b
        ld a,$7F
.shift: rlca
        djnz .shift
        out (PORTB),a
        in a,(KEYS)
        cpl
        pop bc
        ret

        include "../common/z80_report.asm"

key_wanted: db $DF,$5F,$5F,$FF,$FF,$FF,$7F,$FF

t_title: db "VITRINE TEST ROM - EXCALIBUR 64",13,0
t_ram:  db "RAM 64K ",0
t_screen: db 13,"SCREEN RAM ",0
t_defined: db 13,"CHARACTER RAM ",0
t_apart: db 13,"APART FROM THE RAM ",0
t_rom:  db 13,"OTHER ROMS ",0
t_timer: db 13,"TIMER ",0
t_loops: db 13,"LOOPS A PICTURE ",0
t_sound: db 13,"SOUND: THREE TONES",0

        include "../common/font.asm"

        org $2000
        db "ROMPART2"
        org $4000
        db "ROMPART3"

; The characters, bit 0 for the leftmost dot and 16 bytes each, of which 12 show.
        org $6000
        ds 32*16
        font 16, mirror
        font 16, mirror, inverse
        font 16, mirror, tall
; The colours: red in bits 0 to 2, blue in 3 to 5, green in 6 and 7.
        org $7000
        db $00,$07,$38,$3F,$C0,$C7,$F8,$52,$2D,$04,$20,$24,$80,$84,$A0,$FF
        db $FF,$F8,$C7,$C0,$3F,$38,$07,$AD,$D2,$FB,$DF,$DB,$7F,$7B,$5F,$24
