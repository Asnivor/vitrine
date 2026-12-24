; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Bally Astrocade: 8K in the place of its ROM, whichever of the three it is. The words on
; the screen stand in RAM too, 20 to a line from TEXT:
;   line 0   the title
;   line 1   the 4K of RAM
;   line 2   the memory box: for each 4K from $5000 the page that answers there, or a dot
;   line 3   the box's RAM, every byte of it
;   line 4   the box's two ports (INS8154)
;   line 5   the magic functions: plain, shift by 1 and 3, expand, flop, OR, XOR with their intercepts, rotate
;   line 6   loops counted between two interrupts of the same line, in ROM and then with a read of RAM in each
;   line 7   the sound: each tone, the vibrato, the noise
;   line 8   the keypad's four columns, 1 = pressed, each key kept once it has been seen
;   line 9   the four hand controls in the same way
;   line 10  the four knobs as they stand
; The left half's colours differ from the right's, and both change at line 96 and again at line 200.
        cpu z80
RAM     equ $4000
LINES   equ 88                  ; of the picture; the rest of the RAM is the program's
SCRATCH equ RAM+LINES*40
TEXT    equ $4E00
FRAMES  equ $4EE0               ; fields so far
CURSOR  equ $4EE2               ; in TEXT
PLACE   equ $4EE4               ; in the picture
SEEN    equ $4EE8               ; four bytes of keys, four of hand controls
KNOBS   equ $4EF0
STACK   equ $5000

        org $0000
        di
        im 2
        ld a,hi(VECTORS)
        ld i,a

; ---- the RAM, before there is a stack: E = 1 for a fault ----
        ld e,0
        ld hl,RAM
.fill:  ld a,l                  ; its address's bytes mixed, so that a stuck address line shows
        xor h
        ld (hl),a
        inc hl
        bit 4,h                 ; until $5000
        jr z,.fill
        ld hl,RAM
.check: ld a,l
        xor h
        cp (hl)
        jr z,.good
        ld e,1
.good:  cpl                     ; then every bit the other way
        ld (hl),a
        cp (hl)
        jr z,.good2
        ld e,1
.good2: ld (hl),0
        inc hl
        bit 4,h
        jr z,.check
        ld sp,STACK
        push de

; ---- the picture: 88 lines, the boundary in the middle ----
        ld a,2*LINES
        out ($0A),a
        ld a,20
        out ($09),a
        ld hl,COLOURS1
        call colours
        ld hl,TEXT
        ld (CURSOR),hl
        ld hl,0
        ld (PLACE),hl
        ld hl,t_title
        call print
        ld a,1
        call at
        ld hl,t_ram
        call print
        pop de
        bit 0,e
        call verdict

; ---- the memory box ----
        ld a,2
        call at
        ld hl,t_box
        call print
        ld h,$50
        ld l,$23
.mark:  ld a,h                  ; each page gets its own number
        rrca
        rrca
        rrca
        rrca
        ld (hl),a
        ld a,h
        add a,$10
        ld h,a
        jr nc,.mark
        ld h,$50
.show:  ld a,(hl)
        inc a
        jr z,.none
        dec a
        call digit
        jr .next
.none:  ld a,'.'
        call putc
.next:  ld a,h
        add a,$10
        ld h,a
        jr nc,.show

        ld a,3
        call at
        ld hl,t_box_ram
        call print
        ld de,0                 ; E = 1 for a fault, D = pages
        ld h,$50
.page:  ld l,$23
        ld a,h
        rrca
        rrca
        rrca
        rrca
        cp (hl)                 ; only where the page is really there
        jr nz,.skip
        inc d
        push hl
        call page
        pop hl
.skip:  ld a,h
        add a,$10
        ld h,a
        jr nc,.page
        ld a,d
        or a
        jr nz,.boxed
        ld hl,t_none
        call print
        jr .ports
.boxed: ld a,d
        call digit
        ld a,' '
        call putc
        bit 0,e
        call verdict

.ports: ld a,4
        call at
        ld hl,t_ports
        call print
        ld a,$FF                ; port A all outputs
        out ($A2),a
        in a,($A2)              ; which can't be read; the port can
        ld a,$5A
        out ($A0),a
        in a,($A0)
        cp $5A
        jr z,.there
        ld hl,t_none
        call print
        jr .magic
.there: ld e,0
        out ($90),a             ; sets bit 0 of port A by itself
        out ($81),a             ; and clears bit 1
        in a,($A0)
        cp $59
        jr z,.bits
        ld e,1
.bits:  xor a                   ; port A all inputs: nothing drives them
        out ($A2),a
        in a,($A0)
        or a
        jr z,.inputs
        ld e,1
.inputs: bit 0,e
        call verdict

; ---- the magic functions ----
.magic: ld a,5
        call at
        ld hl,t_magic
        call print
        ld e,0
        ld ix,CASES
        ld b,(CASES_END-CASES)/8
.case:  ld a,(ix+0)
        out ($0C),a
        ld a,(ix+1)
        out ($19),a
        ld a,(ix+2)             ; what was there
        ld (SCRATCH),a
        ld (SCRATCH+1),a
        in a,($08)              ; clears the intercepts
        ld a,(ix+3)
        ld (SCRATCH-RAM),a
        ld a,(ix+4)
        ld (SCRATCH-RAM+1),a
        ld a,(SCRATCH)
        cp (ix+5)
        jr nz,.wrong
        ld a,(SCRATCH+1)
        cp (ix+6)
        jr nz,.wrong
        in a,($08)
        cp (ix+7)
        jr z,.right
.wrong: ld e,1
.right:
        push de
        ld de,8
        add ix,de
        pop de
        djnz .case

        ld a,4                  ; four bytes in, then their columns out as rows
        out ($0C),a
        ld hl,TURNED
        ld b,4
.in:    ld a,(hl)
        inc hl
        ld (SCRATCH-RAM),a
        djnz .in
        ld b,4
.out:   xor a
        ld (SCRATCH-RAM),a
        ld a,(SCRATCH)
        cp (hl)
        jr z,.turned
        ld e,1
.turned: inc hl
        djnz .out
        bit 0,e
        call verdict

; ---- the interrupt, at line 200 and at line 96 by turns ----
        ld a,6
        call at
        ld hl,t_loops
        call print
        ld a,lo(VECTORS)
        out ($0D),a
        ld a,200
        out ($0F),a
        ld a,8
        out ($0E),a
        ei
        ld hl,(FRAMES)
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
        call hex4
        ld hl,t_shared
        call print
        ld a,(FRAMES)
        ld l,a
.sync2: ld a,(FRAMES)
        cp l
        jr z,.sync2
        ld l,a
        ld de,0
.loops2: inc de
        ld a,(RAM)
        ld a,(RAM)
        ld a,(RAM)
        ld a,(RAM)
        ld a,(FRAMES)
        cp l
        jr z,.loops2
        ex de,hl
        call hex4

; ---- the sound ----
        ld a,7
        call at
        ld hl,t_sound
        call print
        ld hl,TUNES
        ld d,(TUNES_END-TUNES)/8
.tune:  ld bc,$0818             ; eight registers at once, the last first
        otir
        ld b,12
.hold:  call field
        djnz .hold
        dec d
        jr nz,.tune
        ld hl,t_done
        call print

; ---- the keypad and the hand controls, for ever: a look a field ----
        ld a,8
        call at
        ld hl,t_keys
        call print
        ld a,9
        call at
        ld hl,t_hands
        call print
        ld a,10
        call at
        ld hl,t_knobs
        call print
.look:  call field
        ld hl,SEEN
        ld c,$14
.key:   in a,(c)
        or (hl)
        ld (hl),a
        inc hl
        inc c
        bit 3,c                 ; until $18
        jr z,.key
        ld c,$10
.hand:  in a,(c)
        or (hl)
        ld (hl),a
        inc hl
        inc c
        bit 2,c                 ; until $14
        jr z,.hand
        ld c,$1C
.knob:  in a,(c)
        ld (hl),a
        inc hl
        inc c
        bit 5,c                 ; until $20
        jr z,.knob
        ld hl,SEEN
        ld a,8
.line:  push af
        call at
        ld a,6
        call along
        ld b,4
.four:  ld a,(hl)
        inc hl
        call hex
        djnz .four
        pop af
        inc a
        cp 11
        jr nz,.line
        jr .look

; ---- the parts used above ----
; waits for the next field
field:  push af
        push hl
        ld a,(FRAMES)
        ld l,a
.same:  ld a,(FRAMES)
        cp l
        jr z,.same
        pop hl
        pop af
        ret

; the cursor to the start of line A
at:     push bc
        push de
        push hl
        ld hl,TEXT
        ld de,20
        ld b,a
        or a
        jr z,.text
.down:  add hl,de
        djnz .down
.text:  ld (CURSOR),hl
        ld hl,0
        ld de,8*40
        ld b,a
        or a
        jr z,.place
.row:   add hl,de
        djnz .row
.place: ld (PLACE),hl
        pop hl
        pop de
        pop bc
        ret

; the cursor A places on
along:  push de
        push hl
        ld e,a
        ld d,0
        ld hl,(CURSOR)
        add hl,de
        ld (CURSOR),hl
        ld hl,(PLACE)
        add hl,de
        add hl,de
        ld (PLACE),hl
        pop hl
        pop de
        ret

; HL's text, up to a 0
print:  ld a,(hl)
        inc hl
        or a
        ret z
        call putc
        jr print

; Z clear, so a bit that was set: FAULT
verdict: ld hl,t_good
        jr z,print
        ld hl,t_fault
        jr print

hex4:   ld a,h
        call hex
        ld a,l
hex:    push af
        rrca
        rrca
        rrca
        rrca
        call digit
        pop af
digit:  and 15
        add a,'0'
        cp '9'+1
        jr c,putc
        add a,'A'-'9'-1

; A at the cursor: into TEXT, and drawn through the expand function, a half of each byte a write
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
        ld a,8
        out ($0C),a
        ld a,$0C                ; a 1 becomes colour 3
        out ($19),a
        ld de,(PLACE)
        push de
        ld b,8
.row:   ld a,(hl)
        inc hl
        ld (de),a
        inc de
        ld (de),a
        ld a,e
        add a,39
        ld e,a
        jr nc,.same
        inc d
.same:  djnz .row
        pop de
        inc de
        inc de
        ld (PLACE),de
        pop hl
        pop de
        pop bc
        pop af
        ret

; the 4K from H's page: E = 1 for a fault
page:   push de
        ld a,h
        and $F0
        ld h,a
        ld l,0
        ld d,h
.fill:  ld a,l
        xor h
        ld (hl),a
        inc hl
        ld a,h
        xor d
        and $F0
        jr z,.fill
        ld h,d
        ld l,0
        ld c,0
.check: ld a,l
        xor h
        cp (hl)
        jr z,.good
        ld c,1
.good:  cpl
        ld (hl),a
        cp (hl)
        jr z,.good2
        ld c,1
.good2: inc hl
        ld a,h
        xor d
        and $F0
        jr z,.check
        pop de
        ld a,e
        or c
        ld e,a
        ret

; the eight colours at HL, register 7's first
colours: ld bc,$080B
        otir
        ret

; line 200: a field is over
bottom: push af
        push bc
        push hl
        ld hl,(FRAMES)
        inc hl
        ld (FRAMES),hl
        ld hl,COLOURS1
        call colours
        ld a,lo(VECTORS)+2
        out ($0D),a
        ld a,96
        out ($0F),a
        pop hl
        pop bc
        pop af
        ei
        ret

middle: push af
        push bc
        push hl
        ld hl,COLOURS2
        call colours
        ld a,lo(VECTORS)
        out ($0D),a
        ld a,200
        out ($0F),a
        pop hl
        pop bc
        pop af
        ei
        ret

; colours 7 to 4 of the left half, then 3 to 0 of the right
COLOURS1: db $07,$5C,$A4,$D9,$07,$6C,$2C,$99
COLOURS2: db $77,$5C,$A4,$01,$07,$6C,$2C,$51

; magic, expand, what is there, two bytes written, what they become, the intercept
CASES:  db $00,$00,$00,$1B,$E4,$1B,$E4,$00
        db $01,$00,$00,$1B,$E4,$06,$F9,$00
        db $03,$00,$00,$1B,$E4,$00,$6F,$00
        db $08,$09,$00,$A5,$A5,$99,$66,$00
        db $40,$00,$00,$1B,$12,$E4,$84,$00
        db $10,$00,$0F,$33,$C0,$3F,$CF,$08
        db $20,$00,$0F,$33,$0C,$3C,$03,$4C
CASES_END:
TURNED: db $C0,$30,$0C,$03,$03,$0C,$30,$C0

; the noise's volume, the volumes of A and B, C's and the noise's switches, the vibrato, tones C, B and A, the master
TUNES:  db $00,$0F,$00,$00,$00,$00,$3F,$47
        db $00,$F0,$00,$00,$00,$2F,$00,$47
        db $00,$00,$0F,$00,$1F,$00,$00,$47
        db $00,$0F,$00,$88,$00,$00,$3F,$47
        db $FF,$00,$30,$00,$00,$00,$00,$47
        db $00,$00,$00,$00,$00,$00,$00,$00
TUNES_END:

t_title: db "VITRINE ASTROCADE",0
t_ram:  db "RAM ",0
t_box:  db "BOX ",0
t_box_ram: db "BOX RAM ",0
t_ports: db "PORTS ",0
t_magic: db "MAGIC ",0
t_loops: db "LOOPS ",0
t_shared: db " RAM ",0
t_sound: db "SOUND ",0
t_keys: db "KEYS",0
t_hands: db "HANDS",0
t_knobs: db "KNOBS",0
t_good: db "GOOD",0
t_fault: db "FAULT",0
t_none: db "NONE",0
t_done: db "DONE",0

        include "../common/font.asm"

        org $1F00               ; the light pen's own vector would be the same but for its last four bits
VECTORS: dw bottom,middle
