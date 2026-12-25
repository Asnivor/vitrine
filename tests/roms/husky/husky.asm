; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the first Husky: 32K in the place of its four chips of 8K, each of which answers in a window of
; 4K, half at a time. The display is the start of the RAM, eight bytes to a character. It writes:
;   the RAM of the first 32K, tested without using any of it, and how many banks of 32K there are
;   that each window's two halves come
;   the clock chip, and loops counted between two of timer 1's interrupts
;   the keyboard's four lines, ten keys in each, 1 = pressed, each kept once it has been seen
; After every key it beeps. PWR turns it off then, and on again, which finds its RAM kept.
; Not tried: the serial port, which needs another computer.
        cpu z80
SCREEN  equ $4000
CELLS   equ 32*4
VARS    equ $4400
REPORT  equ $4500
MAGIC   equ $46F0
ROOM    equ $46F4               ; how many characters more to show, and one; 0: any number
STACK   equ $47F0
COPY    equ $4800               ; what runs while the other halves are in the windows
KEYLINES equ 8                  ; four lines, and the two parts of each

PAGE16  equ $85                 ; the chips' other halves, and the RAM's bank with PAGE17
PAGE17  equ $86
CURSOR_OFF equ $82

        org $0000
        jp start
        org $003C
        jp tick
        org $0066
        retn

start:  di
        ld sp,STACK
        im 1
        ld a,1
        out (OUT_HOLD),a
        out (CURSOR_OFF),a
        out (PORT_C),a          ; the beeper off
        ld a,$0F                ; port A's lines 0 to 3 choose a row of keys
        out (DIR_A),a
        xor a
        out (DIR_B),a
        out (PAGE16),a
        out (PAGE17),a
        inc a
        out (DIR_C),a
        ld hl,(MAGIC)
        ld de,$5AA5
        or a
        sbc hl,de
        jp z,again

        ld hl,SCREEN
        ld de,$4000
        exx
        ld hl,SCREEN
        ld de,$4000
        exx
        ld ix,.fixed
        jp ramtest
.fixed: ld sp,STACK
        push af
        call clear
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,copied
        ld de,COPY
        ld bc,copied_end-copied
        ldir
        ld hl,t_title
        call print
        pop af
        or a
        call verdict

        ld hl,t_banks
        call print
        call COPY+banks-copied
        ld a,b
        call hex
        ld hl,t_rom
        call print
        call COPY+halves-copied
        call verdict
        ld a,13
        call putc
        call clock_test

        ld a,AGAIN
        out (T1_MODE),a
        xor a
        out (T1_LOW),a
        ld a,$40                ; 61 times a second
        out (T1_HIGH),a
        out (T1_START),a
        ld a,RSTA
        out (MASK),a
        ei
        call speed_test
        ld hl,t_keys
        call print

.keys:  call keys_look
        ld a,(ALLSEEN)
        or a
        jr z,.keys

        xor a                   ; the beeper, which has an oscillator of its own
        out (PORT_C),a
        ld b,40
        call ticks
        ld a,1
        out (PORT_C),a
        ld hl,$5AA5
        ld (MAGIC),hl
        ld hl,t_power
        call print
.held:  in a,(PORT_B)
        rlca
        jr nc,.held
        xor a
        out (OUT_HOLD),a
.off:   jr .off

; B ticks
ticks:  ld a,(TICKS)
        ld c,a
.wait:  ld a,(TICKS)
        cp c
        jr z,.wait
        djnz ticks
        ret

again:  ld hl,0
        ld (MAGIC),hl
        ld hl,CELLS-32
        ld (CURSOR),hl
        ld hl,t_on
        call print
.stop:  jr .stop

tick:   push af
        push hl
        out (T1_STOP),a         ; which takes the interrupt away
        ld hl,TICKS
        inc (hl)
        out (T1_START),a
        pop hl
        pop af
        ei
        ret

; ---- the display ----
clear:  pop de
        ld hl,SCREEN            ; and the variables
        ld (hl),0
        ld bc,$7BF
.next:  inc hl
        ld (hl),0
        dec bc
        ld a,b
        or c
        jr nz,.next
        push de
        ret

putscr: push hl
        push de
        push bc
        ld b,a
        ld a,(ROOM)
        or a
        jr z,.show
        dec a
        jr z,.out
        ld (ROOM),a
.show:  ld a,b
        ld hl,(CURSOR)
        cp 13
        jr z,.line
        push hl
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,SCREEN
        add hl,de
        push hl
        sub 32
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,letters
        add hl,de
        pop de
        ld bc,8
        ldir
        pop hl
        inc hl
        jr .done
.line:  ld a,l
        and $E0
        add a,32
        ld l,a
.done:  ld (CURSOR),hl
.out:   pop bc
        pop de
        pop hl
        ret

; Line C of the keys: the first part of a row at column 20 and what is left of it after that.
at_line:
        push bc
        xor a
        ld (ROOM),a
        ld a,c
        ld hl,CELLS-32
        cp KEYLINES
        jr z,.set
        rrca
        rrca
        rrca
        rrca
        and $60
        add a,22
        bit 0,c
        jr z,.first
        add a,8
        ld l,a
        ld a,3                  ; a row's last two keys end the line
        ld (ROOM),a
        ld a,l
.first: ld l,a
        ld h,0
.set:   ld (CURSOR),hl
        pop bc
        ret

; Line C: row C / 2, its keys 0 to 7, or 8 and 9.
read_line:
        push bc
        ld b,c
        srl b
        inc b
        ld a,$7F
        rlca
.next:  dec b
        jr z,.out
        rlca
        jr .next
.out:   out (PORT_A),a
        in a,(PORT_A)
        rrca
        rrca
        rrca
        rrca
        and 15
        ld b,a
        in a,(PORT_B)
        bit 0,c
        jr nz,.second
        rlca                    ; keys 4 to 7
        rlca
        rlca
        rlca
        and $F0
        or b
        jr .keep
.second:
        rrca
        rrca
        rrca
        rrca
        or $FC
.keep:  cpl
        pop bc
        ret
key_wanted: db $FF,3,$FF,1,$FF,3,$FF,3   ; a key less in the second row

        include "ports.asm"
        include "../common/z80_report.asm"
        include "../common/z80_ram.asm"

; ---- what runs in the RAM ----
copied:
; B: the banks of 32K from &8000, which begin with the first 32K's other half.
banks:  ld b,4
.mark:  ld a,b
        dec a
        call COPY+bank-copied
        ld ($8000),a
        cpl
        ld ($FFFF),a
        djnz .mark
.read:  ld a,b
        call COPY+bank-copied
        ld c,a
        ld a,($8000)
        cp c
        jr nz,.last
        inc b
        ld a,b
        cp 4
        jr nz,.read
.last:  xor a
bank:   out (PAGE16),a
        rrca
        out (PAGE17),a
        rlca
        ret

; Z: the word at the end of each window is the right one with either half.
halves: ld b,8
        ld hl,$0FFE
        ld e,0
.next:  ld a,e
        and 1
        out (PAGE16),a
        ld a,(hl)
        cp e
        jr nz,.bad
        inc hl
        ld a,(hl)
        cpl
        cp e
        jr nz,.bad
        dec hl
        inc e
        bit 0,e
        jr nz,.same
        ld a,h
        add a,$10
        ld h,a
.same:  djnz .next
.bad:   xor a
        out (PAGE16),a
        or b                    ; the halves left to look at
        ret
copied_end:

t_title: db "HUSKY RAM ",0
t_banks: db 13,"BANKS ",0
t_rom:  db " ROM ",0
t_keys: db " KEYS?",0
t_power: db ". PWR: OFF, ON",0
letters: font 8, narrow, mirror

        org $0FFE               ; window 0's first half, and its second
        db 0,$FF
        org $1FFE
        db 1,$FE
        org $2FFE               ; window 1's
        db 2,$FD
        org $3FFE
        db 3,$FC
        org $4FFE
        db 4,$FB
        org $5FFE
        db 5,$FA
        org $6FFE
        db 6,$F9
        org $7FFE
        db 7,$F8
