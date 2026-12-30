; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Game Boy's side of Vitrine's Super Game Boy test, 32K. It asks for two players, reads both of their buttons in turns
; and sends what it has found every eighth picture: A1h, a bit for each player seen, the buttons that either has held up
; to now, and a count. A tone goes on, and the count is on the panel.
        cpu sm83
JOYP    equ $FF00
NR11    equ $FF11
NR12    equ $FF12
NR13    equ $FF13
NR14    equ $FF14
NR50    equ $FF24
NR51    equ $FF25
NR52    equ $FF26
LCDC    equ $FF40
LY      equ $FF44
BGP     equ $FF47
IE      equ $FFFF
PACKET  equ $C000
SEEN    equ PACKET+1
HELD    equ PACKET+2
TOLD    equ PACKET+4

        org $0000
        ds $40
        reti                    ; the blank
        ds $100-$
        nop
        jp start
        ds $134-$
        db "VITRINE SGB"
        ds $143-$
        db 0,0,0,3,0,0,0,1,$33,0
        ds $150-$
start:  di
        ld sp,$FFFE
.top:   ldh a,[LY]
        cp 145
        jr nz,.top
        xor a
        ldh [LCDC],a
        ld hl,$8000
        ld bc,$2000
.clear: xor a
        ld [hl+],a
        dec bc
        ld a,b
        or c
        jr nz,.clear
        ld hl,$8000             ; the letters, black
        ld de,font
        ld bc,512
.font:  ld a,[de]
        ld [hl+],a
        ld [hl+],a
        inc de
        dec bc
        ld a,b
        or c
        jr nz,.font
        ld hl,$87C0             ; tiles of each grey
        ld de,greys
        ld b,4
.grey:  ld c,8
.line:  ld a,[de]
        ld [hl+],a
        inc de
        ld a,[de]
        ld [hl+],a
        dec de
        dec c
        jr nz,.line
        inc de
        inc de
        dec b
        jr nz,.grey
        ld hl,$9843
        ld de,t_title
.title: ld a,[de]
        or a
        jr z,.shown
        sub 32
        ld [hl+],a
        inc de
        jr .title
.shown: ld hl,$99C0             ; the greys, each five tiles wide and three high
        ld d,3
.band:  ld e,$7C
        ld b,4
.part:  ld c,5
.tile:  ld a,e
        ld [hl+],a
        dec c
        jr nz,.tile
        inc e
        dec b
        jr nz,.part
        ld bc,12
        add hl,bc
        dec d
        jr nz,.band
        ld hl,PACKET
        ld b,16
        xor a
.empty: ld [hl+],a
        dec b
        jr nz,.empty
        ld a,$E4
        ldh [BGP],a
        ld a,$91
        ldh [LCDC],a
        ld a,1
        ldh [IE],a
        ei
        ld b,20
        call pause

        ld a,$80
        ldh [NR52],a
        ldh [NR11],a
        ld a,$77
        ldh [NR50],a
        ld a,$11
        ldh [NR51],a
        ld a,$A0
        ldh [NR12],a
        ld a,$D6
        ldh [NR13],a
        ld a,$86
        ldh [NR14],a

        ld hl,players
        call send
        ld b,8
        call pause
        ld a,$A1
        ld [PACKET],a
        ld a,$30
        ldh [JOYP],a

; ---- for ever: both players, and every eighth time an answer ----
again:  halt
        nop
        call player
        call player
        ld hl,TOLD+1
        inc [hl]
        ld a,[hl]
        and 7
        jr nz,again
        ld hl,TOLD
        inc [hl]
        ld a,[hl]
        ld hl,$9909
        push af
        swap a
        call digit
        pop af
        call digit
        ld hl,PACKET
        call send
        jr again

digit:  and $0F
        add a,16
        cp 26
        jr c,.low
        add a,7
.low:   ld [hl+],a
        ret

; whose turn it is, and that one's buttons; then it is the other's
player: ldh a,[JOYP]
        and $0F
        xor $0F
        ld e,a                  ; 0 or 1
        ld hl,SEEN
        ld a,1
        jr z,.first
        ld a,2
.first: or [hl]
        ld [hl],a
        ld a,$20
        ldh [JOYP],a
        ldh a,[JOYP]
        ldh a,[JOYP]
        cpl
        and $0F
        ld b,a
        ld a,$30
        ldh [JOYP],a
        ld a,$10
        ldh [JOYP],a
        ldh a,[JOYP]
        ldh a,[JOYP]
        cpl
        and $0F
        swap a
        or b
        ld b,a
        ld a,$30
        ldh [JOYP],a
        ld hl,HELD
        ld d,0
        add hl,de
        ld a,b
        or [hl]
        ld [hl],a
        ret

pause:  halt
        nop
        dec b
        jr nz,pause
        ret

; the sixteen bytes at HL to the console
send:   xor a
        ldh [JOYP],a
        ld a,$30
        ldh [JOYP],a
        ld b,16
.byte:  ld a,[hl+]
        ld d,a
        ld c,8
.bit:   ld a,$20
        rr d
        jr nc,.nought
        ld a,$10
.nought: ldh [JOYP],a
        ld a,$30
        ldh [JOYP],a
        dec c
        jr nz,.bit
        dec b
        jr nz,.byte
        ld a,$20
        ldh [JOYP],a
        ld a,$30
        ldh [JOYP],a
        ret

players: db $89,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0
greys:  db 0,0,$FF,0,0,$FF,$FF,$FF
t_title: db "SUPER GAME BOY",0
font:   font 8
