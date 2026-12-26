; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Sanyo PHC-25: 24K in the place of its three BASIC chips. It writes:
;   whether the 16K of RAM at C000 and the picture's 6K at 6000 are good;
;   three tones on the PSG-01's sound chip, and what its register reads back (FF without the add-on);
;   each of the picture chip's modes for a few fields, and then the text again;
;   loops counted in a field, which pins the processor's speed against the picture's;
;   and the keyboard's nine lines, each the last reading that wasn't FF.
        cpu z80
VIDEO   equ $6000               ; 32 by 16 characters
ATTRIBUTES equ $6800            ; and what each is: inverse, blocks, the other colours
COLUMNS equ 32
MODE    equ $40                 ; written: the picture's mode in bits 4 to 6; read: bit 4 while the picture is shown
SHOWN   equ $10
KEYS    equ $80                 ; nine lines, to $88
PSG_DATA equ $C0
PSG_ADDRESS equ $C1
RAM     equ $C000
STACK   equ $FFF0
VAR     equ $FF00
CURSOR  equ VAR
LINE    equ VAR+2               ; where the cursor's line starts
KEYSAT  equ VAR+4               ; where the keys are shown
SEEN    equ VAR+6               ; the keyboard's lines

        org $0000
start:  di
        xor a
        out (MODE),a
        ld hl,RAM
        ld de,$4000
        exx
        ld hl,RAM
        ld de,$4000
        exx
        ld ix,.tested
        jp ramtest
.tested:
        ld sp,STACK
        push af
        ld hl,VIDEO
        ld de,$1800
        exx
        ld hl,VIDEO
        ld de,$1800
        exx
        ld ix,.video
        jp ramtest
.video: push af

; ---- the picture chip's modes: the bytes of the addresses, mixed, in each ----
        ld hl,VIDEO
.fill:  ld a,h
        rlca
        rlca
        rlca
        xor l
        ld (hl),a
        inc hl
        ld a,h
        cp (VIDEO+$1800)/256
        jr nz,.fill
        ld d,$10
.modes: ld a,d
        out (MODE),a
        ld b,6
        call fields
        ld a,d
        add a,$10
        ld d,a
        cp $80
        jr nz,.modes
        xor a
        out (MODE),a

; ---- the results ----
        ld hl,VIDEO
.clear: ld (hl),' '
        inc hl
        ld a,h
        cp (VIDEO+$200)/256
        jr nz,.clear
        ld hl,ATTRIBUTES
.plain: ld (hl),0
        inc hl
        ld a,h
        cp (ATTRIBUTES+$200)/256
        jr nz,.plain
        ld hl,VIDEO
        ld (CURSOR),hl
        ld (LINE),hl
        ld hl,t_title
        call print
        pop bc                  ; the picture's verdict
        pop af                  ; the RAM's
        push bc
        call verdict
        ld hl,t_video
        call print
        pop af
        call verdict

; ---- three tones on the sound chip's first channel ----
        ld hl,t_sound
        call print
        ld a,7
        out (PSG_ADDRESS),a
        ld a,$3E                ; the first channel's tone alone
        out (PSG_DATA),a
        ld a,8
        out (PSG_ADDRESS),a
        ld a,15
        out (PSG_DATA),a
        ld a,1
        out (PSG_ADDRESS),a
        xor a
        out (PSG_DATA),a
        ld d,$E0
        ld c,3
.tone:  xor a
        out (PSG_ADDRESS),a
        ld a,d
        out (PSG_DATA),a
        ld b,8
        call fields
        srl d
        dec c
        jr nz,.tone
        ld a,8
        out (PSG_ADDRESS),a
        xor a
        out (PSG_DATA),a
        xor a
        out (PSG_ADDRESS),a
        in a,(PSG_ADDRESS)      ; the first register as it was left, or FF
        call hex

; ---- loops in a field ----
        ld hl,t_loops
        call print
        ld b,1
        call fields
        ld de,0
.shown: inc de                  ; while the picture is shown
        in a,(MODE)
        and SHOWN
        jr nz,.shown
.dark:  inc de                  ; and until it is again
        in a,(MODE)
        and SHOWN
        jr z,.dark
        ex de,hl
        call hexword

        ld hl,SEEN
        ld b,9
.none:  ld (hl),$FF
        inc hl
        djnz .none
        ld hl,t_keys
        call print
        ld hl,(CURSOR)
        ld (KEYSAT),hl
        ld hl,t_done
        call print

keys:   ld hl,(KEYSAT)
        ld (CURSOR),hl
        ld ix,SEEN
        ld c,KEYS
.line:  in a,(c)
        cp $FF
        jr z,.idle
        ld (ix+0),a
.idle:  ld a,(ix+0)
        call hex
        inc ix
        inc c
        ld a,c
        cp KEYS+9
        jr nz,.line
        jr keys

; Waits for B fields: for the picture to be shown and then not, each time.
fields: in a,(MODE)
        and SHOWN
        jr z,fields
.shown: in a,(MODE)
        and SHOWN
        jr nz,.shown
        djnz fields
        ret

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

t_title: db "VITRINE TEST ROM - PHC-25",10,10,"RAM AT C000 ",0
t_video: db 10,"PICTURE RAM AT 6000 ",0
t_sound: db 10,"SOUND: THREE TONES ",0
t_loops: db 10,"LOOPS ",0
t_keys: db 10,10,"KEYS ",0
t_done: db 10,10,"DONE",0

        include "../common/z80_print.asm"
        include "../common/z80_ram.asm"
