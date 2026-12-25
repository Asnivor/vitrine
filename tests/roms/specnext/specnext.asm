; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the ZX Spectrum Next: 16K, in the 48K Spectrum's ROM's place. It writes what it finds on
; the screen and, as characters, in RAM at LOG:
;   the RAM that it sees, tested before anything is drawn, and all 224 pages; the Z80N's own instructions; a copy by the
;   DMA; divMMC's RAM, and an empty card socket; a timer;
;   loops counted between two interrupts at each of the four speeds; then a picture with every layer in
;   it: Layer 2, sprites, tiles, and a border whose colours the copper changes; the three sound chips, a DAC and the
;   beeper; then the keys, each kept once it has been seen.
        cpu z80
LOG     equ $B800               ; everything printed
VARS    equ $BE00
FRAMES  equ VARS                ; frame interrupts so far
CURX    equ VARS+2
CURY    equ VARS+3
LOGP    equ VARS+4
SEEN    equ VARS+8              ; eleven bytes: keys seen
STACK   equ VARS
COPY    equ $A000
SLOT    equ $C000               ; the pages are looked at here
SPRITES equ $303B
PATTERNS equ $5B
DMA     equ $6B
TIMER   equ $183B

        org $0000
        di
        jp begin

        org $0038
        push af
        push hl
        ld hl,(FRAMES)
        inc hl
        ld (FRAMES),hl
        pop hl
        pop af
        ei
        ret

        org $0080
begin:  db $ED,$91,$07,3        ; NEXTREG $07,3: 28 MHz
        ld a,7
        out ($FE),a
; ---- memory, before there is a stack ----
        ld hl,$4000
        ld de,$8000
        exx
        ld hl,$4000
        ld de,$8000
        exx
        ld ix,.tested
        jp ramtest
.tested:
        ld sp,STACK
        push af

; ---- a clear screen ----
        ld hl,$4000
        ld de,$4001
        ld bc,$17FF
        ld (hl),0
        ldir
        inc hl
        inc de
        ld (hl),$38             ; black on white
        ld bc,$02FF
        ldir
        ld hl,LOG
        ld de,LOG+1
        ld bc,$03FF
        ld (hl),0
        ldir
        ld hl,VARS
        ld b,$40
.zero:  ld (hl),0
        inc hl
        djnz .zero
        ld hl,LOG
        ld (LOGP),hl
        im 1

        ld hl,t_title
        call print
        ld hl,t_ram
        call print
        pop af
        call verdict
        ld hl,t_pages
        call print
        call pages
        call verdict
        ld hl,t_cpu
        call print
        call instructions
        call verdict
        ld hl,t_dma
        call print
        call dma_copy
        call verdict
        ld hl,t_divmmc
        call print
        call divmmc
        call verdict
        ld hl,t_timer
        call print
        call timer
        call verdict

; ---- how many times a loop goes round between two interrupts, at each speed ----
        ld hl,t_loops
        call print
        ei
        xor a
.speed: db $ED,$92,$07          ; NEXTREG $07,A
        push af
        call count
        call hexword
        ld a,32
        call putc
        pop af
        inc a
        cp 4
        jr nz,.speed

        call layer2
        call sprites
        call tiles
        call copper
        call sound
        ld hl,t_done
        call print
        db $ED,$91,$07,0        ; NEXTREG $07,0

; ---- the keys, for ever ----
keys:   halt
        ld hl,SEEN
        ld bc,$FEFE
.row:   in a,(c)
        cpl
        and $1F
        or (hl)
        ld (hl),a
        inc hl
        rlc b
        jr c,.row
        ld a,$B0                ; the keys that are two, by themselves
        call read_register
        or (hl)
        ld (hl),a
        inc hl
        ld a,$B1
        call read_register
        or (hl)
        ld (hl),a
        inc hl
        in a,($1F)              ; and the joystick
        or (hl)
        ld (hl),a
        ld hl,(LOGP)
        push hl
        ld a,13
        ld (CURY),a
        xor a
        ld (CURX),a
        ld hl,SEEN
        ld b,11
.digits: ld a,(hl)
        inc hl
        call hex
        djnz .digits
        pop hl
        ld (LOGP),hl
        jr keys

; the value of register A
read_register:
        push bc
        ld bc,$243B
        out (c),a
        inc b
        in a,(c)
        pop bc
        ret

; ---- every page of RAM keeps its own number in its last byte ----
pages:  ld a,223
.mark:  db $ED,$92,$56          ; NEXTREG $56,A
        ld (SLOT+$1FFF),a
        dec a
        cp $FF
        jr nz,.mark
        ld e,0
        ld a,223
.check: db $ED,$92,$56          ; NEXTREG $56,A
        ld hl,SLOT+$1FFF
        cp (hl)
        jr z,.good
        inc e
.good:  dec a
        cp $FF
        jr nz,.check
        ld a,e
        ret

; ---- some of the instructions that a Z80 hasn't ----
instructions:
        ld c,0
        ld de,$0C0D
        db $ED,$30              ; MUL D,E
        ld a,e
        cp 156
        call nz,.wrong
        ld a,$1E
        db $ED,$23              ; SWAPNIB
        cp $E1
        call nz,.wrong
        db $ED,$24              ; MIRROR A
        cp $87
        call nz,.wrong
        ld hl,$12F0
        ld a,$20
        db $ED,$31              ; ADD HL,A
        ld a,h
        cp $13
        call nz,.wrong
        ld de,$0101
        ld b,4
        db $ED,$28              ; BSLA DE,B
        ld a,d
        cp $10
        call nz,.wrong
        ld a,$0F
        db $ED,$27,$F0          ; TEST n: no bit in both
        call nz,.wrong
        ld de,$48E5
        db $ED,$93              ; PIXELDN
        ld de,$2010
        db $ED,$94              ; PIXELAD: line 32, column 16
        ld a,h
        cp $40
        call nz,.wrong
        ld a,l
        cp $82
        call nz,.wrong
        ld a,c
        ret
.wrong: inc c
        ret

; ---- the DMA copies 256 bytes of this ROM ----
dma_copy:
        xor a                   ; the RAM's test left something here
        ld (COPY+256),a
        ld hl,.program
        ld b,.end-.program
        ld c,DMA
        otir
        ld hl,$0100
        ld de,COPY
        ld b,0
        ld c,0
.check: ld a,(de)
        cp (hl)
        jr z,.good
        ld c,1
.good:  inc hl
        inc de
        djnz .check
        ld a,(COPY+256)         ; and no more than those
        or a
        jr z,.exact
        ld c,1
.exact: ld a,c
        ret
.program:
        db $C3                  ; reset
        db $7D,$00,$01,$00,$01  ; from A to B, A = $0100, 256 bytes
        db $14                  ; A is memory and goes up
        db $10                  ; and so is B
        db $AD,$00,$A0          ; without a pause, B = $A000
        db $82                  ; and stop
        db $CF,$87              ; load, go
.end:

; ---- divMMC's RAM comes into the lowest 16K, so this works from a copy of itself; and no card answers ----
divmmc: ld hl,.program
        ld de,COPY+$200
        ld bc,.end-.program
        ldir
        jp COPY+$200
.program:
        ld c,0
        ld a,$85                ; its page 5 at $2000
        out ($E3),a
        ld hl,$2000
        ld (hl),$55
        ld a,$83                ; page 3
        out ($E3),a
        ld (hl),$33
        ld a,$85
        out ($E3),a
        ld a,(hl)
        cp $55
        jr z,.kept
        inc c
.kept:  ld a,$C3                ; page 3 instead of the ROM as well, and neither takes writes now
        out ($E3),a
        ld (hl),$11
        ld a,($0000)
        cp $33
        jr z,.there
        inc c
.there: xor a                   ; the ROM's place stays taken only while divMMC is in
        out ($E3),a
        in a,($E3)
        cp $40
        jr z,.stays
        inc c
.stays: db $ED,$91,$09,$08      ; NEXTREG $09,$08: no longer
        in a,($E3)
        or a
        jr z,.gone
        inc c
.gone:  ld a,($0000)
        cp $F3                  ; this ROM's first instruction
        jr z,.rom
        inc c
.rom:   ld a,$FE
        out ($E7),a
        ld a,$40
        out ($EB),a
        in a,($EB)
        inc a
        jr z,.none
        inc c
.none:  ld a,$FF
        out ($E7),a
        ld a,c
        ret
.end:

; ---- the first timer: it counts down, and starts again ----
timer:  ld bc,TIMER
        ld a,$27                ; a timer of 256 clocks a count, and its constant next
        out (c),a
        ld a,200
        out (c),a
        ld b,0
.wait:  djnz .wait
        ld bc,TIMER
        in e,(c)
        ld b,0
.again: djnz .again
        ld bc,TIMER
        in a,(c)
        ld d,3
        out (c),d               ; stop it
        cp e
        ld a,1
        ret z
        xor a
        ret

; The loops from one interrupt to the next, in HL.
count:  ld a,(FRAMES)
        ld l,a
.sync:  ld a,(FRAMES)
        cp l
        jr z,.sync
        ld l,a
        ld de,0
.loop:  inc de
        ld a,(FRAMES)
        cp l
        jr z,.loop
        ex de,hl
        ret

; ---- Layer 2: every colour, in a window at the right ----
layer2: ld a,16                 ; its first page
.page:  db $ED,$92,$56          ; NEXTREG $56,A
        push af
        ld hl,SLOT
.fill:  ld a,h                  ; the line and the column, a colour for each 8 of both
        add a,a
        and $F0
        ld e,a
        ld a,l
        rrca
        rrca
        rrca
        and $0F
        or e
        ld (hl),a
        inc hl
        ld a,h
        cp $E0
        jr nz,.fill
        pop af
        inc a
        cp 22
        jr nz,.page
        db $ED,$91,$1C,1        ; NEXTREG $1C,1
        db $ED,$91,$18,128      ; NEXTREG $18,128
        db $ED,$91,$18,255      ; NEXTREG $18,255
        db $ED,$91,$18,104      ; NEXTREG $18,104
        db $ED,$91,$18,167      ; NEXTREG $18,167
        db $ED,$91,$69,$80      ; NEXTREG $69,$80
        ret

; ---- sprites: one of 256 colours, larger ones from it, one turned, and one that goes with it ----
sprites:
        ld bc,SPRITES
        xor a
        out (c),a
        ld b,0
.draw:  ld a,b                  ; an arrow head
        and $0F
        ld e,a
        ld a,b
        rrca
        rrca
        rrca
        rrca
        and $0F
        cp e
        ld a,$E3                ; transparent
        jr c,.put
        ld a,b
.put:   out (PATTERNS),a
        inc b
        ld a,b
        or a
        jr nz,.draw
        ld hl,.attributes
        ld b,.end-.attributes
        ld c,$57
        otir
        db $ED,$91,$15,$03      ; NEXTREG $15,$03: on, over the border too
        ret
.attributes:
        db 16,200,0,$80         ; at the lower left
        db 40,200,2,$80         ; turned
        db 64,200,8,$80         ; the other way round
        db 88,200,0,$C0,$0A     ; twice the size, and its neighbour, 34 pixels on
        db 34,0,0,$C0,$40
.end:

; ---- tiles: a row of eight in sixteen colours, over the ULA ----
tiles:  ld hl,$6000             ; the first is transparent, the second has a stripe of each colour
        ld b,32
.clear: ld (hl),$FF
        inc hl
        djnz .clear
        ld b,8
.tile:  ld (hl),$12
        inc hl
        ld (hl),$34
        inc hl
        ld (hl),$56
        inc hl
        ld (hl),$78
        inc hl
        djnz .tile
        ld hl,$6C00
        ld bc,40*32*2
.map:   ld (hl),0
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,.map
        ld hl,$6C00+22*80+8
        ld b,8
        ld c,0
.row:   ld (hl),1
        inc hl
        ld (hl),c               ; other colours, mirrored and turned
        inc hl
        ld a,c
        add a,$12
        ld c,a
        djnz .row
        db $ED,$91,$6E,$2C      ; NEXTREG $6E,$2C
        db $ED,$91,$6F,$20      ; NEXTREG $6F,$20
        db $ED,$91,$6B,$80      ; NEXTREG $6B,$80
        ret

; ---- the copper: the white of the border and the paper turns to other colours below the picture ----
copper: db $ED,$91,$62,0        ; NEXTREG $62,0
        db $ED,$91,$61,0        ; NEXTREG $61,0
        ld hl,.list
        ld b,.end-.list
.next:  ld a,(hl)
        db $ED,$92,$60          ; NEXTREG $60,A
        inc hl
        djnz .next
        db $ED,$91,$62,$C0      ; NEXTREG $62,$C0
        ret
.list:  db $43,$00
        db $80,0,$40,23,$41,$B6
        db $80,196,$40,23,$41,$E0
        db $80,200,$40,23,$41,$1C
        db $80,204,$40,23,$41,$03
        db $90,208,$40,23,$41,$FC  ; and one that begins within a line
        db $FF,$FF
.end:

; ---- a note on each of the three chips, a wave from the DACs, and the beeper ----
sound:  ld hl,t_sound
        call print
        db $ED,$91,$08,$1A      ; NEXTREG $08,$1A
        ld a,$FF
        ld hl,.notes
.chip:  ld bc,$FFFD
        out (c),a
        push af
        ld d,0
.next:  ld e,(hl)
        inc hl
        ld bc,$FFFD
        out (c),d
        ld b,$BF
        out (c),e
        inc d
        ld a,d
        cp 11
        jr nz,.next
        pop af
        dec a
        cp $FC
        jr nz,.chip
        ld b,25
.wait:  halt
        djnz .wait
        ld a,$FF
.quiet: ld bc,$FFFD
        out (c),a
        ld e,7
        out (c),e
        ld b,$BF
        ld e,$3F
        out (c),e
        dec a
        cp $FC
        jr nz,.quiet
        ld de,0
.wave:  ld a,e
        out ($DF),a
        ld b,150
.held:  djnz .held
        inc de
        bit 5,d
        jr z,.wave
        ld a,$80
        out ($DF),a
        ld de,600
.beep:  ld a,$17
        out ($FE),a
        call .delay
        ld a,$07
        out ($FE),a
        call .delay
        dec de
        ld a,d
        or e
        jr nz,.beep
        ret
.delay: ld bc,500
.delays: dec bc
        ld a,b
        or c
        jr nz,.delays
        ret
; for each chip its registers 0 to 10: one tone, on one channel
.notes: db $A0,1,0,0,0,0,0,$3E,13,0,0
        db 0,0,$4A,1,0,0,0,$3D,0,13,0
        db 0,0,0,0,$14,1,0,$3B,0,0,13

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
        add hl,de
        ld a,(CURY)
        and $18
        or $40
        ld d,a
        ld a,(CURY)
        rrca
        rrca
        rrca
        and $E0
        ld e,a
        ld a,(CURX)
        or e
        ld e,a
        ld b,8
.row:   ld a,(hl)
        ld (de),a
        inc hl
        inc d
        djnz .row
        ld hl,CURX
        inc (hl)
        bit 5,(hl)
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

t_title: db "VITRINE TEST ROM - SPECTRUM NEXT",10,0
t_ram:  db "RAM FROM 4000 ",0
t_pages: db 10,"224 PAGES ",0
t_cpu:  db 10,"Z80N ",0
t_dma:  db 10,"DMA ",0
t_divmmc: db 10,"DIVMMC ",0
t_timer: db 10,"TIMER ",0
t_loops: db 10,"LOOPS A FRAME ",10,0
t_sound: db 10,"SOUND: THREE CHIPS, DAC, BEEPER",0
t_done: db 10,"DONE",10,0

        include "../common/z80_print.asm"
        include "../common/z80_ram.asm"
        include "../common/font.asm"
