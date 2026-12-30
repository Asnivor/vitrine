; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test cartridge for the Mega Duck, of 64K: the Game Boy's (../gameboy/gameboy.asm) for the Mega Duck's order of
; the registers and its banks. What it says is on the panel and, for the test, from LOG on in the RAM. The rows:
;   0  the title
;   1  the RAM
;   2  the picture's RAM
;   3  the cartridge's banks, changed in both ways
;   4  the timer's interrupts in sixteen pictures
;   5  the lines' interrupts in sixteen pictures: one each, after 100 lines, which moves the lines below by four dots
;   6  the voices: each on the left, on the right and on both sides, and the third at its three levels
;   9  the buttons that have been held since the start
; Below are objects of both palettes, turned about, and the window over the last sixteen lines.
        cpu sm83
JOYP    equ $FF00
TIMA    equ $FF05
TMA     equ $FF06
TAC     equ $FF07
IFLAG   equ $FF0F
NR50    equ $FF44
NR51    equ $FF46
NR52    equ $FF45
LCDC    equ $FF10
STAT    equ $FF11
SCX     equ $FF13
LY      equ $FF18
LYC     equ $FF19
DMA     equ $FF1A
BGP     equ $FF1B
OBP0    equ $FF14
OBP1    equ $FF15
WY      equ $FF16
WX      equ $FF17
NR32    equ $FF2C
IE      equ $FFFF

OBJECTS equ $C000
LOG     equ $C100
FIRST   equ $C300               ; of the RAM that is tested

AT      equ $FF81               ; where the next letter goes, on the panel
LOGAT   equ $FF83               ; and in the log
FRAMES  equ $FF85
TIMES   equ $FF86
LINES   equ $FF87
SEEN    equ $FF88
SHOWN   equ $FF89
DMACODE equ $FF90

        org $0000
        di
        jp start
        ds $40-$
        jp blank
        ds 5
        jp line
        ds 5
        jp timer
        ds $100-$
start:  ld sp,$FFFE
        xor a
        ldh [IE],a
        ldh [FRAMES],a
        ldh [SEEN],a
        ldh [SHOWN],a
        ldh [SCX],a
        ldh [TAC],a
        ldh [NR52],a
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
        db "VITRINE TEST",0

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
.bank:  ld a,d                  ; the upper half
        ld [$0001],a
        ld a,[$4000]
        xor d
        or e
        ld e,a
        dec d
        jr nz,.bank
        xor a                   ; 0 chooses bank 1
        ld [$0001],a
        ld a,[$4000]
        xor $01
        or e
        push af
        ld hl,both              ; and both halves, from the RAM
        ld de,$C400
        ld bc,theend-both
.over:  ld a,[hl+]
        ld [de],a
        inc de
        dec bc
        ld a,b
        or c
        jr nz,.over
        call $C400
        ld e,a
        pop af
        or e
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
        ld a,$F9                ; everything on, the window's map the second one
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
.voice: ld e,[hl]               ; its bits for both sides
        inc hl
        ld b,5
.regs:  ld a,[hl+]              ; a register and what goes into it
        ld c,a
        ld a,[hl+]
        ldh [c],a
        dec b
        jr nz,.regs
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
        ld a,$44                ; the third again, all of it, a half and a quarter
        ldh [NR51],a
        ld a,$60
        ldh [NR32],a
        call .six
        ld a,$40
        ldh [NR32],a
        call .six
        ld a,$20
        ldh [NR32],a
        call .six
        xor a
        ldh [NR52],a
        ret
.six:   ld b,6
        jr frames
notes:  db $11,$20,$16,$22,$80,$21,$3F,$23,$00,$24,$C5
        db $22,$26,$00,$25,$40,$27,$1A,$28,$80,$29,$C6
        db $44,$2A,$80,$2B,$00,$2C,$60,$2E,$00,$2D,$87
        db $88,$46,$00,$40,$00,$42,$2F,$41,$33,$43,$80

; It runs in the RAM: all 32K become those that hold 2 and 3, and come back. A is 0 if they did.
both:   ld a,1
        ld [$B000],a
        ld a,[$4000]
        xor 3
        ld e,a
        ld a,[$0100]            ; that half's mark
        xor $A5
        or e
        ld e,a
        xor a
        ld [$B000],a
        ld a,[$4000]
        xor 1
        or e
        ret
theend:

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
        org $8100
        db $A5
        org $C000
        db 3
