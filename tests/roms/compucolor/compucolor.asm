; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Compucolor II: 16K in the place of its ROM, V8.79 or V6.78. A character takes two bytes
; of the screen's memory, so the words stand in RAM once more, 64 to a row from TEXT. The picture starts at the memory's
; second row, and its first is the last one shown:
;   row 1    the title
;   row 3    the RAM: the page past its end, and whether every bit of it works
;   row 4    the screen's 4K, and its mirror
;   row 5    the timing PROM, which only V6.78's machine has: its own words
;   row 6    four timers loaded together, each with less time than the one before: the order they interrupt in
;   row 7    loops counted in 255 counts of a timer, and between two blinks, 32 fields
;   row 8    loops while the serial port sends a byte at 9600 baud
;   row 10   the keyboard's sixteen rows and the modifiers, 1 = pressed, each key kept once it has been seen
;   rows 13-20  every ink on every paper, plain, blinking and two rows high; every pattern of blocks; all characters
        cpu z80                 ; only the 8080's part of it
SCREEN  equ $6000
RAM_FIRST equ $80
RAM_END equ 0
CURSOR  equ $8000               ; the next cell, in the screen's memory
LOOK    equ $8002               ; a character's second byte
NEXT    equ $8004               ; where the next interrupt is noted
NOTES   equ $8008
SEEN    equ $8020               ; seventeen rows of keys
CODE    equ $8040               ; IN and RET, whose port changes
TEXT    equ $8400
STACK   equ $8400

        org $0000
        di
        jp start
; the TMS5501's interrupts: RST 0 to 7, of which the first is the reset's too
        org $0008
        push af
        ld a,'2'                ; timer 2
        jp note
        org $0010
        push af
        ld a,'S'                ; the sensor input, which blinks
        jp note
        org $0018
        push af
        ld a,'3'
        jp note
        org $0020
        push af
        ld a,'R'
        jp note
        org $0028
        push af
        ld a,'T'
        jp note
        org $0030
        push af
        ld a,'4'
        jp note
        org $0038
        push af
        ld a,'5'
note:   push hl
        ld hl,(NEXT)
        ld (hl),a
        inc hl
        ld (hl),0
        ld (NEXT),hl
        pop hl
        pop af
        ei
        ret

start:
        include "../common/ram8080.asm"
        ld sp,STACK
        push bc

; ---- the video chip: 93 characters by 268 lines, 64 by 32 of them shown ----
video:  ld a,92
        out ($60),a
        ld a,$42
        out ($61),a
        ld a,$3B                ; 8 lines to a row, 64 characters
        out ($62),a
        ld a,$1F
        out ($63),a
        ld a,6
        out ($64),a
        ld a,$1E
        out ($65),a
        ld a,30
        out ($66),a
        out ($6B),a             ; twice on by a row: row 0 is the last, so row 1 is at the top
        out ($6B),a
        ld a,20                 ; the cursor
        out ($6C),a
        ld a,1
        out ($6D),a
        out ($6E),a

; ---- the screen's memory: C = 1 for a fault in it, 2 in its mirror ----
        ld c,0
        ld hl,SCREEN
.fill:  ld a,l
        xor h
        ld (hl),a
        inc hl
        ld a,h
        cp $70
        jp nz,.fill
        ld hl,SCREEN
.check: ld a,l
        xor h
        cp (hl)
        jp z,.good
        ld c,1
.good:  cpl
        ld (hl),a
        cp (hl)
        jp z,.good2
        ld c,1
.good2: inc hl
        ld a,h
        cp $70
        jp nz,.check
        ld a,$A6
        ld ($7123),a
        ld hl,$6123
        cp (hl)
        jp z,.mirror
        ld c,3
.mirror: ld hl,SCREEN           ; blank, white on black
.blank: ld (hl),32
        inc hl
        ld (hl),7
        inc hl
        ld a,h
        cp $70
        jp nz,.blank
        ld hl,TEXT
.words: ld (hl),0
        inc hl
        ld a,h
        cp hi(TEXT+$800)
        jp nz,.words
        push bc

        ld a,3
        ld (LOOK),a
        ld b,1
        call row
        ld hl,t_title
        call print
        ld a,7
        ld (LOOK),a
        ld b,3
        call row
        ld hl,t_ram
        call print
        pop de                  ; E = the screen's faults
        pop bc
        ld a,b
        call hex
        ld hl,t_00
        call print
        ld a,c
        or a
        call verdict
        ld b,4
        call row
        ld hl,t_screen
        call print
        ld a,e
        and 1
        call verdict
        ld hl,t_mirror
        call print
        ld a,e
        and 2
        call verdict

; ---- the timing PROM, by a program in RAM, as the port is part of the instruction ----
        ld b,5
        call row
        ld hl,t_prom
        call print
        ld a,$DB
        ld (CODE),a
        ld a,$C9
        ld (CODE+2),a
        ld b,$80
.prom:  ld a,b
        ld (CODE+1),a
        call CODE
        cp $FF
        jp z,.no_prom
        call putc
        inc b
        ld a,b
        cp $A0
        jp nz,.prom
        jp .timers
.no_prom: ld hl,t_none
        call print

; ---- the timers ----
.timers: ld b,6
        call row
        ld hl,t_timers
        call print
        ld a,$09                ; reset, and answer the CPU
        out ($04),a
        call fresh
        ld a,$CA                ; timers 2 to 5
        out ($08),a
        ld a,40
        out ($0A),a
        ld a,30
        out ($0B),a
        ld a,20
        out ($0C),a
        ld a,10
        out ($0D),a
        ei
.four:  ld a,(NEXT)
        cp lo(NOTES+4)
        jp nz,.four
        ld hl,NOTES
        call print
        ld b,7
        call row
        ld hl,t_loops
        call print
        call fresh
        ld de,0
        ld a,255
        out ($0A),a
        call count
        call hex4
        ld hl,t_blinks
        call print
        ld a,$04                ; the sensor input
        out ($08),a
        call fresh
        call count              ; to the first
        call fresh
        ld de,0
        call count
        call hex4
        di

; ---- the serial port ----
        ld b,8
        call row
        ld hl,t_serial
        call print
        ld a,$C0                ; 9600 baud, one stop bit
        out ($05),a
        ld a,$55
        out ($06),a
        out ($06),a             ; waits for the first to go
        ld hl,0
.send:  inc hl
        in a,($03)
        and $10
        jp z,.send
        call hex4

; ---- the picture's parts ----
        ld b,13                 ; inks on papers
        call row
        ld de,$0041             ; D = the look, E = the character
        call inks
        ld de,$4042             ; blinking
        call inks
        ld de,$00C3             ; tall: the upper half on the even row
        ld b,16
        call row
        call inks
        ld de,$00C3
        call inks
        ld b,18                 ; blocks
        call row
        ld bc,$8600             ; cyan ones
        call run
        ld b,22                 ; characters
        call row
        ld bc,$0580             ; magenta, all but the tall
.chars: ld a,c
        and $7F
        call show
        inc c
        jp nz,.chars
        ld b,0
        call row
        ld hl,t_done
        call print

; ---- the keyboard, for ever ----
        ld hl,SEEN
        ld b,17
.zero:  ld (hl),0
        inc hl
        dec b
        jp nz,.zero
.look:  ld hl,SEEN
        ld c,0
.scan:  ld a,c                  ; device 0, the keyboard
        out ($07),a
        in a,($01)
        cpl
        or (hl)
        ld (hl),a
        inc hl
        inc c
        ld a,c
        cp 16
        jp nz,.scan
        ld a,$80
        out ($07),a
        in a,($01)
        xor $70                 ; these three are 0 when pressed, caps lock 1 when on
        and $F0
        or (hl)
        ld (hl),a
        ld b,10
        call row
        ld hl,t_keys
        call print
        ld hl,SEEN
        ld b,17
.line:  ld a,(hl)
        inc hl
        call hex
        dec b
        jp nz,.line
        jp .look

; ---- the parts used above ----
; notes from the start again
fresh:  ld hl,NOTES
        ld (hl),0
        ld (NEXT),hl
        ret

; DE counts until an interrupt is noted; then HL = DE
count:  ei
.loop:  inc de
        ld a,(NEXT)
        cp lo(NOTES)
        jp z,.loop
        ex de,hl
        ret

; the character E in all 64 looks from D
inks:   ld b,64
        ld c,e
.ink:   ld a,d
        ld (LOOK),a
        ld a,c
        call show
        inc d
        dec b
        jp nz,.ink
        ret

; the 256 characters from C, with the look B
run:    ld a,b
        ld (LOOK),a
.code:  ld a,c
        call show
        inc c
        jp nz,.code
        ld a,7
        ld (LOOK),a
        ret

; the cursor to the start of row B
row:    push hl
        push af
        ld a,b                  ; 128 bytes to a row
        rrca
        ld h,a
        and $80
        ld l,a
        ld a,h
        and $7F
        add a,hi(SCREEN)
        ld h,a
        ld (CURSOR),hl
        pop af
        pop hl
        ret

; A at the cursor: putc also puts it into TEXT
show:   push hl
        push af
        ld hl,(CURSOR)
        ld (hl),a
        inc hl
        ld a,(LOOK)
        ld (hl),a
        inc hl
        ld (CURSOR),hl
        pop af
        pop hl
        ret

putc:   push hl
        push de
        push af
        ld hl,(CURSOR)
        ld a,h                  ; half of the place in the screen's memory
        and $0F
        rrca
        ld d,a
        and $80
        ld e,a
        ld a,d
        and $07
        ld d,a
        ld a,l
        and $FE
        rrca
        or e
        ld e,a
        ld hl,TEXT
        add hl,de
        pop af
        ld (hl),a
        pop de
        pop hl
        jp show

        include "../common/text8080.asm"

t_title: db "VITRINE COMPUCOLOR",0
t_ram:  db "RAM TO ",0
t_00:   db "00 ",0
t_screen: db "SCREEN ",0
t_mirror: db " MIRROR ",0
t_prom: db "PROM ",0
t_none: db "NONE",0
t_timers: db "TIMERS ",0
t_loops: db "LOOPS, TIMER ",0
t_blinks: db " BLINK ",0
t_serial: db "SERIAL ",0
t_keys: db "KEYS ",0
t_done: db "DONE",0
