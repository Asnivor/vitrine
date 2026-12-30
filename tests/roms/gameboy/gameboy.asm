; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test cartridge for the Game Boy and the Game Boy Color: Nintendo's MBC5 with 64K of ROM and 8K of RAM.
; What it says is on the panel and, for the test, from LOG on in the RAM. The rows:
;   0  the title, and what the console left in A: 01, FF or 11
;   1  the RAM
;   2  the picture's RAM
;   3  the cartridge's banks, and its RAM
;   4  the timer's interrupts in sixteen pictures
;   5  the lines' interrupts in sixteen pictures: one each, after 100 lines, which moves the lines below by four dots
;   6  the voices: each on the left, on the right and on both sides
;   7  on the Color alone: its other banks of RAM, the double speed and the transfer to the picture's RAM
;   9  the buttons that have been held since the start
; Below are objects of both palettes, turned about, and the window over the last sixteen lines. On the Color, each
; column of the squares in row 12 and 13 has a palette of its own.
        cpu sm83
JOYP    equ $FF00
TIMA    equ $FF05
TMA     equ $FF06
TAC     equ $FF07
IFLAG   equ $FF0F
NR11    equ $FF11
NR50    equ $FF24
NR51    equ $FF25
NR52    equ $FF26
LCDC    equ $FF40
STAT    equ $FF41
SCX     equ $FF43
LY      equ $FF44
LYC     equ $FF45
DMA     equ $FF46
BGP     equ $FF47
OBP0    equ $FF48
OBP1    equ $FF49
WY      equ $FF4A
WX      equ $FF4B
KEY1    equ $FF4D
VBK     equ $FF4F
HDMA1   equ $FF51
HDMA5   equ $FF55
BCPS    equ $FF68
OCPS    equ $FF6A
SVBK    equ $FF70
IE      equ $FFFF

OBJECTS equ $C000
LOG     equ $C100
FIRST   equ $C300               ; of the RAM that is tested

FIRSTA  equ $FF80               ; the high RAM
AT      equ $FF81               ; where the next letter goes, on the panel
LOGAT   equ $FF83               ; and in the log
FRAMES  equ $FF85
TIMES   equ $FF86
LINES   equ $FF87
SEEN    equ $FF88
SHOWN   equ $FF89
DMACODE equ $FF90

        org $0000
        ds $40
        jp blank
        ds 5
        jp line
        ds 5
        jp timer
        ds $100-$
        nop
        jp start
        ds $134-$
        db "VITRINE TEST"
        ds $143-$
        db $80,0,0,0,$1A,1,2,1,$33,0

        ds $14D-$
        org $150
start:  di
        ld sp,$FFFE
        ldh [FIRSTA],a
        xor a
        ldh [IE],a
        ldh [FRAMES],a
        ldh [SEEN],a
        ldh [SHOWN],a
        ldh [SCX],a
        ldh [TAC],a
        ldh [NR52],a
.top:   ldh a,[LY]
        cp 145
        jr nz,.top
        xor a
        ldh [LCDC],a

        ld hl,$8000             ; everything clear
        ld bc,$2000
        call clear
        ld hl,OBJECTS
        ld bc,FIRST-OBJECTS
        call clear
        call letters
        ld a,$E4
        ldh [BGP],a
        ldh [OBP0],a
        ld a,$1B
        ldh [OBP1],a
        ld hl,dmacode
        ld c,lo(DMACODE)
.copy:  ld a,[hl+]
        ldh [c],a
        inc c
        ld a,c
        cp lo(DMACODE)+10
        jr nz,.copy
        ld a,lo(LOG)
        ldh [LOGAT],a
        ld a,hi(LOG)
        ldh [LOGAT+1],a

        ld hl,$9800
        call say
        db "VITRINE TEST - ",0
        ldh a,[FIRSTA]
        call hex

        ld hl,$9820
        call say
        db "RAM ",0
        ld hl,FIRST
        ld bc,$E000-FIRST
        call region
        call verdict

        ld hl,$9840
        call say
        db "VIDEO RAM ",0
        ld hl,$8800
        ld bc,$1000
        call region
        push af
        call letters
        ld hl,$8800
        ld bc,$0600
        call clear
        pop af
        call verdict

        ld hl,$9860
        call say
        db "BANKS ",0
        ld d,3
        ld e,0
.bank:  ld a,d
        ld [$2000],a
        ld a,[$4000]
        xor d
        or e
        ld e,a
        dec d
        jr nz,.bank
        ld a,1
        ld [$2000],a
        ld a,$0A
        ld [$0000],a
        push de
        ld hl,$A000
        ld bc,$2000
        call region
        pop de
        or e
        push af
        xor a
        ld [$0000],a
        pop af
        call verdict
        call picture
        call shapes

        xor a
        ldh [IFLAG],a
        ld a,$03                ; the blank's interrupt and the lines'
        ldh [IE],a
        ld a,100
        ldh [LYC],a
        ld a,$40
        ldh [STAT],a
        ld a,$F3                ; everything on, the window's map the second one
        ldh [LCDC],a
        ei

        call frame
        xor a
        ldh [TIMES],a
        ldh [TIMA],a
        ldh [TMA],a
        ld a,$05                ; an interrupt for each 4096 clocks
        ldh [TAC],a
        ld a,$07
        ldh [IE],a
        ld b,16
        call frames
        di
        xor a
        ldh [TAC],a
        ld a,$03
        ldh [IE],a
        ei
        ld hl,$9880
        call say
        db "TIMER ",0
        ldh a,[TIMES]
        call hex

        call frame
        xor a
        ldh [LINES],a
        ld b,16
        call frames
        ld hl,$98A0
        call say
        db "LINES ",0
        ldh a,[LINES]
        call hex

        call voices
        ld hl,$98C0
        call say
        db "VOICES DONE",0

        ldh a,[FIRSTA]
        cp $11
        call z,color

keys:   call frame
        ld a,$20
        call pads
        swap a
        ld b,a
        ld a,$10
        call pads
        or b
        ld b,a
        ld a,$30
        ldh [JOYP],a
        ldh a,[SEEN]
        or b
        ldh [SEEN],a
        ld b,a
        ldh a,[SHOWN]
        cp b
        jr z,keys
        ld a,b
        ldh [SHOWN],a
        ld hl,$9920
        call say
        db "KEYS ",0
        ldh a,[SEEN]
        call hex
        ldh a,[SEEN]
        cp $FF
        jr nz,keys
        ld hl,$9940
        call say
        db "ALL KEYS SEEN",0
        jr keys

; the four buttons that A chooses, held as ones
pads:   ldh [JOYP],a
        ldh a,[JOYP]
        ldh a,[JOYP]
        ldh a,[JOYP]
        ldh a,[JOYP]
        cpl
        and $0F
        ret

; ---- the Color's own ----
color:  xor a
        ldh [IE],a
        ld hl,$98E0
        call say
        db "COLOR ",0
        ld e,0                  ; six more banks of RAM: a number in each, and then whether they are there
        ld d,7
.put:   ld a,d
        ldh [SVBK],a
        ld [$D800],a
        dec d
        jr nz,.put
        ld d,7
.get:   ld a,d
        ldh [SVBK],a
        ld a,[$D800]
        xor d
        or e
        ld e,a
        dec d
        jr nz,.get
        ld a,1
        ldh [SVBK],a

        push de
        ld a,$30                ; twice as fast
        ldh [JOYP],a
        ld a,1
        ldh [KEY1],a
        stop
        pop de
        ldh a,[KEY1]
        cpl
        and $80
        or e
        ld e,a

        ld hl,HDMA1             ; 32 bytes of the letters to the second bank
        ld a,1
        ldh [VBK],a
        ld a,hi(font)
        ld [hl+],a
        ld a,lo(font)
        ld [hl+],a
        ld a,$97
        ld [hl+],a
        ld a,$E0
        ld [hl+],a
.line:  ldh a,[LY]
        cp 144
        jr nz,.line
        ld [hl],1               ; at once
        ldh a,[HDMA5]
        cpl
        or e
        ld e,a
        push de
        ld de,font
        ld hl,$97E0
        ld c,32
        ld b,0
.same:  call wait
        ld a,[de]
        xor [hl]
        or b
        ld b,a
        inc de
        inc hl
        dec c
        jr nz,.same
        xor a
        ldh [VBK],a
        ld a,b
        pop de
        or e
        push af
        ld a,$30
        ldh [JOYP],a
        ld a,1                  ; and back
        ldh [KEY1],a
        stop
        xor a
        ldh [IFLAG],a
        ld a,$03
        ldh [IE],a
        ei
        pop af
        call verdict

        call frame              ; eight palettes for the background, and for the objects
        di
        ld a,$80
        ldh [BCPS],a
        ldh [OCPS],a
        ld hl,palettes
        ld b,64
.colors: call wait
        ld a,[hl]
        ldh [BCPS+1],a
        ld a,[hl+]
        xor $1F
        ldh [OCPS+1],a
        dec b
        jr nz,.colors
        ld a,1                  ; two squares wide each
        ldh [VBK],a
        ld hl,$9980
        call .row
        ld hl,$99A0
        call .row
        xor a
        ldh [VBK],a
        ei
        ret
.row:   ld b,16
        ld c,0
.cell:  call wait
        ld a,c
        srl a
        ld [hl+],a
        inc c
        dec b
        jr nz,.cell
        ret

palettes:
        dw $7FFF,$001F,$0010,$0000, $7FFF,$03E0,$0200,$0000, $7FFF,$7C00,$4000,$0000, $7FFF,$03FF,$0210,$0000
        dw $7FFF,$7C1F,$4010,$0000, $7FFF,$7FE0,$4200,$0000, $7FFF,$56B5,$294A,$0000, $7FFF,$0C7F,$1996,$0000

; ---- the picture ----
picture: ld hl,$9980            ; squares of the four greys
        call .greys
        ld hl,$99A0
        call .greys
        ld hl,$9C00
        call say
        db "WINDOW",0
        ld a,128
        ldh [WY],a
        ld a,87
        ldh [WX],a
        ret
.greys: ld b,16
        ld c,0
.next:  ld a,c
        and 3
        add a,$7C
        ld [hl+],a
        inc c
        dec b
        jr nz,.next
        ret

; twelve objects in a row, of which ten are to be seen, each turned another way; every other one behind the background
shapes: ld hl,OBJECTS
        ld b,0
.next:  ld a,136                ; the line
        ld [hl+],a
        ld a,b
        add a,a
        add a,a
        add a,b
        add a,a
        add a,12
        ld [hl+],a
        ld a,'R'
        sub 32
        ld [hl+],a
        ld a,b
        rrca
        rrca
        rrca
        rrca
        and $F0
        or b
        ld [hl+],a
        inc b
        ld a,b
        cp 12
        jr nz,.next
        ret

; ---- the voices ----
voices: ld a,$80
        ldh [NR52],a
        ld a,$77
        ldh [NR50],a
        ld hl,$FF30             ; a slope for the third
        ld a,$01
.wave:  ld [hl+],a
        add a,$22
        jr nc,.go
        ld a,$FE
.go:    ld c,a
        ld a,l
        cp $40
        ld a,c
        jr nz,.wave
        ld hl,notes
        ld d,4
.voice: ld a,[hl+]              ; its first register
        ld c,a
        ld b,5
.regs:  ld a,[hl+]
        ldh [c],a
        inc c
        dec b
        jr nz,.regs
        ld e,[hl]               ; its bits for both sides
        inc hl
        ld a,e
        and $F0
        ldh [NR51],a
        call .six
        ld a,e
        and $0F
        ldh [NR51],a
        call .six
        ld a,e
        ldh [NR51],a
        call .six
        dec d
        jr nz,.voice
        xor a
        ldh [NR52],a
        ret
.six:   ld b,6
        jr frames
notes:  db $10,$16,$80,$F3,$00,$C5,$11
        db $15,$00,$40,$A1,$80,$C6,$22
        db $1A,$80,$00,$20,$00,$87,$44
        db $1F,$00,$00,$F2,$33,$80,$88

; ---- interrupts ----
blank:  push af
        xor a
        ldh [SCX],a
        ldh a,[FRAMES]
        inc a
        ldh [FRAMES],a
        call DMACODE
        pop af
        reti
line:   push af
        ld a,4
        ldh [SCX],a
        ldh a,[LINES]
        inc a
        ldh [LINES],a
        pop af
        reti
timer:  push af
        ldh a,[TIMES]
        inc a
        ldh [TIMES],a
        pop af
        reti
dmacode: ld a,hi(OBJECTS)
        ldh [DMA],a
        ld a,40
        dec a
        db $20,$FD              ; jr nz to the dec
        ret

frame:  push bc
        ld b,1
        call frames
        pop bc
        ret
; B pictures
frames: ldh a,[FRAMES]
        ld c,a
.same:  halt
        nop
        ldh a,[FRAMES]
        cp c
        jr z,.same
        dec b
        jr nz,frames
        ret

; ---- memory ----
clear:  xor a
        ld [hl+],a
        dec bc
        ld a,b
        or c
        jr nz,clear
        ret
; the BC bytes at HL hold what is written; A is 0 if they do
region: ld e,0
        push hl
        push bc
.write: ld a,l
        xor h
        ld [hl+],a
        dec bc
        ld a,b
        or c
        jr nz,.write
        pop bc
        pop hl
.read:  ld a,l
        xor h
        xor [hl]
        or e
        ld e,a
        ld a,l
        xor h
        cpl
        ld [hl],a
        xor [hl]
        or e
        ld e,a
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,.read
        ld a,e
        ret

; ---- text ----
letters: ld hl,$8000            ; both planes the same, from the space on
        ld de,font
        ld bc,512
.next:  ld a,[de]
        ld [hl+],a
        ld [hl+],a
        inc de
        dec bc
        ld a,b
        or c
        jr nz,.next
        ld hl,$87C0             ; four full squares, of a grey each
        ld b,0
.grey:  ld c,8
.line:  xor a
        bit 0,b
        jr z,.low
        cpl
.low:   ld [hl+],a
        xor a
        bit 1,b
        jr z,.high
        cpl
.high:  ld [hl+],a
        dec c
        jr nz,.line
        inc b
        ld a,b
        cp 4
        jr nz,.grey
        ret

; until the picture's RAM is free
wait:   push af
.busy:  ldh a,[STAT]
        and 2
        jr nz,.busy
        pop af
        ret
; the text after the call, to HL on the panel
say:    ld a,l
        ldh [AT],a
        ld a,h
        ldh [AT+1],a
        ld a,10
        call note
        pop hl
.next:  ld a,[hl+]
        or a
        jr z,.end
        call glyph
        jr .next
.end:   jp hl
hex:    push af
        swap a
        call .digit
        pop af
.digit: and $0F
        add a,'0'
        cp 58
        jr c,glyph
        add a,7
glyph:  push hl
        push af
        ldh a,[AT]
        ld l,a
        ldh a,[AT+1]
        ld h,a
        pop af
        call note
        sub 32
        di
        call wait
        ld [hl+],a
        ei
        ld a,l
        ldh [AT],a
        ld a,h
        ldh [AT+1],a
        pop hl
        ret
note:   push hl
        push af
        ldh a,[LOGAT]
        ld l,a
        ldh a,[LOGAT+1]
        ld h,a
        pop af
        ld [hl+],a
        push af
        ld a,l
        ldh [LOGAT],a
        ld a,h
        ldh [LOGAT+1],a
        pop af
        pop hl
        ret
verdict: or a
        jr nz,.bad
        call then
        db "GOOD",0
        ret
.bad:   call then
        db "FAULT",0
        ret
then:   pop hl
.next:  ld a,[hl+]
        or a
        jr z,.end
        call glyph
        jr .next
.end:   jp hl

        align 16
font:   font 8

        org $4000
        db 1
        org $8000
        db 2
        org $C000
        db 3
