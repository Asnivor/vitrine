; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the HomeLab 3 and 4 and the BraiLab: 16K in the place of their four chips, and 4K more in the
; place of the BraiLab's fifth. It writes:
;   the RAM's end and whether it is good, the same for the screen's 2K, and what is at D000 beside the screen;
;   what an address without a key gives; loops counted while the picture is drawn and in the pause after it;
;   on a BraiLab, that its speech chip took a vowel and a hiss;
;   the keyboard's sixteen lines, each the last that wasn't FF; and all the 256 characters.
        cpu z80
ALL_RAM equ $7F                 ; ports
WITH_SCREEN equ $FF
SPEECH  equ $F8
SPEECH_COMMAND equ $F9
FIFTH   equ $D000
KEYS    equ $E800
BLANK   equ $E802               ; bit 0: between two pictures. A look here also sets the output high
LOW     equ $E880               ; and one here low
OPEN    equ $E810
SCREEN  equ $F800
COLUMNS equ 64
VAR     equ $4100
CURSOR  equ VAR
LINE    equ VAR+2               ; where the cursor's line starts
KEYSAT  equ VAR+6               ; where the keys are shown
SEEN    equ VAR+8               ; the keyboard's lines

        org $0000
        di
        ld hl,$8000             ; 16K or 48K
        ld (hl),$55
        ld a,(hl)
        cp $55
        ld hl,$4000
        ld de,$4000
        jr nz,.size
        ld de,$C000
.size:  exx
        ld hl,$8000
        ld a,(hl)
        cp $55
        ld hl,$4000
        ld de,$4000
        jr nz,.test
        ld de,$C000
.test:  exx
        ld ix,tested
        jp ramtest
tested: ld sp,VAR               ; HL is where the RAM ends
        push hl
        push af
        ld a,1
        out (WITH_SCREEN),a
        ld hl,SCREEN
        ld de,$0800
        exx
        ld hl,SCREEN
        ld de,$0800
        exx
        ld ix,.screen
        jp ramtest
.screen:
        push af
        ld hl,SCREEN
.clear: ld (hl),' '
        inc hl
        ld a,h
        or a
        jr nz,.clear
        ld hl,SCREEN
        ld (CURSOR),hl
        ld (LINE),hl
        ld hl,t_title
        call print
        pop bc
        pop de
        pop hl
        push bc
        push de
        call hexword
        ld a,' '
        call putc
        pop af
        call verdict
        ld hl,t_screen
        call print
        pop af
        call verdict
        ld hl,t_fifth
        call print
        ld hl,FIFTH
        ld a,(hl)
        cp 'F'
        jr nz,.no_rom
        call print
        jr .open
.no_rom:
        ld b,(hl)               ; RAM, or nothing
        ld a,b
        cpl
        ld (hl),a
        cp (hl)
        ld hl,t_ram
        jr z,.found
        ld hl,t_nothing
.found: call print
.open:  ld hl,t_open
        call print
        ld a,(OPEN)
        call hex

; ---- the picture's time and the pause's ----
        ld hl,t_loops
        call print
        ld hl,BLANK
.end:   bit 0,(hl)
        jr z,.end
.first: bit 0,(hl)
        jr nz,.first
        ld de,0
.drawn: inc de                  ; 30 cycles
        bit 0,(hl)
        jr z,.drawn
        ld bc,0
.pause: inc bc
        bit 0,(hl)
        jr nz,.pause
        ld h,d
        ld l,e
        call hexword
        ld a,' '
        call putc
        ld h,b
        ld l,c
        call hexword

; ---- three tones ----
        ld hl,t_sound
        call print
        ld c,3
        ld a,120
.tone:  push af
        ld e,a
        ld d,200
.wave:  ld a,(BLANK)
        ld b,e
.high:  djnz .high
        ld a,(LOW)
        ld b,e
.low:   djnz .low
        dec d
        jr nz,.wave
        pop af
        srl a
        dec c
        jr nz,.tone

; ---- the BraiLab's voice ----
        ld a,(FIFTH)
        cp 'F'
        jr nz,characters
        ld hl,t_speech
        call print
        ld a,$1A                ; stop, and no frame twice
        out (SPEECH_COMMAND),a
        ld hl,speech
        ld b,speech_end-speech
.byte:  ld de,0
.wait:  in a,(SPEECH_COMMAND)
        and $80
        jr nz,.ready
        inc de
        ld a,d
        or e
        jr nz,.wait
        ld hl,t_fault           ; it never took it
        jr .said
.ready: ld a,(hl)
        out (SPEECH),a
        inc hl
        djnz .byte
        ld hl,t_good
.said:  call print

characters:
        ld hl,SCREEN+16*COLUMNS
        xor a
.all:   ld (hl),a
        inc hl
        inc a
        jr nz,.all

        ld hl,SEEN
        ld b,16
.none:  ld (hl),$FF
        inc hl
        djnz .none
        ld hl,t_keys
        call print
        ld hl,(CURSOR)
        ld (KEYSAT),hl
        ld hl,t_done
        call print

keys:   ld a,(BLANK)            ; once a picture
        rra
        jr c,keys
.wait:  ld a,(BLANK)
        rra
        jr nc,.wait
        ld hl,(KEYSAT)
        ld (CURSOR),hl
        ld ix,SEEN
        ld de,KEYS
        ld b,16
.line:  ld a,e                  ; the first contact of two lines is no key: the blanking's and the tape's
        cp 2
        ld c,1
        jr z,.look
        cp 3
        jr z,.look
        ld c,0
.look:  ld a,(de)
        or c
        cp $FF
        jr z,.idle
        ld (ix+0),a
.idle:  ld a,(ix+0)
        call hex
        ld a,' '
        call putc
        inc ix
        inc e
        djnz .line
        jr keys

putc:   push hl
        push de
        push af
        cp 10
        jr z,.next
        ld hl,(CURSOR)
        ld (hl),a
        inc hl
        jr .set
.next:  ld hl,(LINE)
        ld de,COLUMNS
        add hl,de
        ld (LINE),hl
.set:   ld (CURSOR),hl
        pop af
        pop de
        pop hl
        ret

; The pitch, then frames of four bytes: three filters' widths and frequencies, loudness, length and pitch step.
speech: db 60
        db $FF,$90,$87,$E0      ; 64 ms of a vowel, twice
        db $FF,$90,$87,$E0
        db $FF,$EC,$F7,$F0      ; and of a hiss
        db $FF,$EC,$F7,$F0
        db $FF,$EC,$F0,$10      ; to silence
speech_end:

t_title: db "VITRINE TEST ROM - HOMELAB 3, 4 AND BRAILAB",10,10,"RAM 4000 TO ",0
t_screen: db 10,"SCREEN AT F800 ",0
t_fifth: db 10,"D000 ",0
t_ram:  db "RAM",0
t_nothing: db "NOTHING",0
t_open: db 10,"NO KEY: ",0
t_loops: db 10,"LOOPS ",0
t_sound: db 10,"SOUND: THREE TONES",0
t_speech: db 10,"SPEECH ",0
t_keys: db 10,"KEYS ",0
t_done: db 10,10,"DONE",0

        include "../common/z80_print.asm"
        include "../common/z80_ram.asm"

        org $4000               ; the BraiLab's fifth chip, which it has at D000
        db "FIFTH ROM",0
