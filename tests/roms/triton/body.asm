; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Transam Triton: the program, for two addresses. It tests the RAM, the board's and the cards',
; and the picture's; lists the last byte of every EPROM that holds no program; counts loops while the tape's UART sends a
; character; has the video controller move its cursor, erase and scroll; shows every character; sounds the buzzer; and
; writes down each key's code and the three buttons that interrupt. Only instructions of the 8080, in the Z80's names.
KEYBOARD equ 0
STATUS  equ 1
SEND    equ 2
LAMPS   equ 3
SCREEN  equ 5
PANEL   equ 7
RAM_FIRST equ $14
RAM_END equ $C0
STACK   equ $1500
RPTR    equ $1400
BUTTON  equ $1402
REPORT  equ $1500

        jp start
        jp button1
        jp button2
        jp button3

start:  ld a,$01
        out (LAMPS),a
        include "../common/ram8080.asm"
        ld sp,STACK
        push bc
        ld hl,$1000             ; the picture's own, seen while it is tested
        ld b,$14
        call region
        push af
        ld hl,REPORT
        ld (RPTR),hl
        xor a
        ld (BUTTON),a
        ld hl,title
        call print
        pop af
        call verdict
        ld hl,t_ram
        call print
        pop bc
        ld a,b
        call hex
        ld a,' '
        call putc
        ld a,c
        or a
        call verdict

        ld hl,t_roms
        call print
        ld hl,$0BFF
        call chip
        ld hl,$0FFF
        call chip
        ld hl,$C3FF
        ld b,16
.chips: call chip
        ld a,h
        add a,4
        ld h,a
        dec b
        jp nz,.chips

        ld a,$03
        out (LAMPS),a
        ld hl,t_loops
        call print
        ld a,$55                ; one to begin with, then one that waits for its 11 bits
        out (SEND),a
        call empty
        out (SEND),a
        call empty
        call hex4

        ld hl,t_first           ; what is at the screen's first place now?
        call print
        ld a,($1000)
        cp 'T'
        call verdict
        ld hl,t_moves           ; the cursor's commands
        call print
        ld b,20                 ; the page goes up
.scroll: ld a,10
        call screen
        dec b
        jp nz,.scroll
        ld hl,t_scrolled        ; the first place is another row's now
        call print
        ld hl,($1000+4*64)
        ld a,l
        cp ' '
        call verdict

        ld hl,t_codes
        call print
        ld b,0
.code:  ld a,b
        cp 8
        jp c,.show
        cp 14
        jp c,.hide
        cp 27
        jp z,.hide
.show:  call screen
        jp .on
.hide:  ld a,' '
        call screen
.on:    inc b
        ld a,b
        cp 128
        jp nz,.code
        ld a,$07
        out (LAMPS),a

        ld b,3                  ; the buzzer
.beep:  ld a,$40
        out (PANEL),a
        call pause
        xor a
        out (PANEL),a
        call pause
        dec b
        jp nz,.beep
        ld hl,t_done
        call print

.keys:  ei
        ld a,(BUTTON)
        or a
        jp z,.none
        call putc
        xor a
        ld (BUTTON),a
.none:  in a,(KEYBOARD)
        rlca
        jp nc,.keys
        rrca
        and $7F
        call hex
.held:  in a,(KEYBOARD)
        rlca
        jp c,.held
        jp .keys

; Each comes as an RST of its own while its button is down
button1: push af
        ld a,'C'
        jp button
button2: push af
        ld a,'I'
        jp button
button3: push af
        ld a,'M'
button: ld (BUTTON),a
        call pause              ; until it is up again
        call pause
        pop af
        ret

chip:   ld a,(hl)
        call hex
        ld a,' '
        jp putc

; Waits until the UART can take a character; HL = how often it looked
empty:  ld hl,0
.look:  inc hl
        in a,(STATUS)
        and $10
        jp z,.look
        ret

pause:  push bc
        ld bc,$0900
.on:    dec bc
        ld a,b
        or c
        jp nz,.on
        pop bc
        ret

; A character or a command, by a latch and a strobe
screen: push af
        out (SCREEN),a
        or $80
        out (SCREEN),a
        pop af
        ret

; ... which is written down too, but for the commands
putc:   push af
        call screen
        cp 32
        jp nc,.keep
        cp 13
        jp nz,.end
        ld a,10
        call screen
        ld a,' '
.keep:  push hl
        ld hl,(RPTR)
        ld (hl),a
        inc hl
        ld (RPTR),hl
        pop hl
.end:   pop af
        ret

title:  db 12,"TEST ROM - TRITON",13,"PICTURE ",0
t_ram:  db ", RAM TO ",0
t_roms: db 13,"ROMS ",0
t_loops: db 13,"LOOPS ",0
t_first: db ", CODES ",0
; down and to the right, up, to the left; a row erased; the rest of one erased
t_moves: db 13,10,"DOWN",10,"DOWN",11,11,"UP",9,9,"RIGHT",8,8,8,8,8,"L",13,10,10,10
        db "THIS GOES",27,13,"THIS STAYS, NOT THIS",8,8,8,8,8,8,8,8,8,8,13,0
t_scrolled: db "SCROLLED ",0
t_codes: db 13,0
t_done: db 13,"DONE ",0

        include "../common/region8080.asm"
        include "../common/text8080.asm"
