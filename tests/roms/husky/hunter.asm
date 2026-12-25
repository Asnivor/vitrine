; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Husky Hunters: 64K in the place of their two chips. It writes, with the display's own
; character mode and our letters where the core looks for them in either system's ROM:
;   the RAM under &C000 that is always there, tested without using any of it
;   how many banks of 48K there are, one of them tested in full, and that both halves of the upper ROM come
;   the clock chip, and loops counted between two of timer 1's interrupts
;   an NMI from timer 0 while a bank of RAM hides the ROM
;   the keyboard's seven lines, bit 0 to 7, 1 = pressed, each kept once it has been seen
; After every key it beeps, once a tick for a while. PWR turns it off then, and on again, which finds its RAM kept.
; Not tried: the serial port, which needs another computer.
        cpu z80
VARS    equ $C000
REPORT  equ $C100
MAGIC   equ $C2F0
NMIS    equ $C2F2
COPY    equ $C400               ; what runs while a bank of RAM hides the ROM
STACK   equ $C3F0
KEYLINES equ 7

LCD     equ $20
LCD_REG equ $21
SPEAKER equ $86
BANK    equ $E0
SCREEN  equ 40*8

        org $0000
        jp start
        org $003C
        jp tick
        org $0066
        jp COPY+nmi-copied

start:  di
        ld sp,STACK
        im 1
        ld a,$7F                ; port B's lines 0 to 6 choose a row of keys
        out (DIR_B),a
        ld a,1
        out (OUT_HOLD),a
        xor a
        out (DIR_A),a
        out (DIR_C),a
        out (BANK),a
        call lcd_on
        ld hl,(MAGIC)
        ld de,$5AA5
        or a
        sbc hl,de
        jp z,again

        ld hl,VARS
        ld de,$4000
        exx
        ld hl,VARS
        ld de,$4000
        exx
        ld ix,.fixed
        jp ramtest
.fixed: ld sp,STACK
        push af
        ld hl,VARS              ; nothing kept
        ld de,VARS+1
        ld bc,$3BF
        ld (hl),0
        ldir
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
        ld a,32
        call putc
        ld a,c
        or a
        call verdict

        ld hl,t_rom             ; the upper chip's halves have a word each
        call print
        ld hl,($B000)
        ld de,$1234
        or a
        sbc hl,de
        ld b,1
        jr nz,.rom
        ld a,1
        out (BANK),a
        ld hl,($B000)
        ld de,$5678
        or a
        sbc hl,de
        jr nz,.rom
        dec b
.rom:   xor a
        out (BANK),a
        or b
        call verdict
        ld hl,t_nmi
        call print
        call COPY+nmi_test-copied
        ld a,(NMIS)
        xor 1
        call verdict
        ld a,13
        call putc
        call clock_test

        ld a,AGAIN
        out (T1_MODE),a
        xor a
        out (T1_LOW),a
        ld a,$FF                ; 61 times a second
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

        ld b,30                 ; ticks of a note
.beep:  ld a,(TICKS)
        ld c,a
.tone:  ld d,90
        call .half
        ld d,90
        call .half
        ld a,(TICKS)
        cp c
        jr z,.tone
        djnz .beep
        ld hl,$5AA5
        ld (MAGIC),hl
        ld hl,t_power
        call print
.held:  in a,(PORT_C)
        and $20
        jr nz,.held
        xor a
        out (OUT_HOLD),a
.off:   jr .off
.half:  ld a,(LEVEL)
        xor 1
        ld (LEVEL),a
        out (SPEAKER),a
.wait:  dec d
        jr nz,.wait
        ret
LEVEL   equ MAGIC+3

again:  ld hl,0
        ld (MAGIC),hl
        ld hl,0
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
lcd_on: ld hl,lcd_values
.next:  ld a,(hl)
        inc hl
        cp $FF
        jr z,.clear
        out (LCD_REG),a
        ld a,(hl)
        inc hl
        out (LCD),a
        jr .next
.clear: ld a,$0C
        out (LCD_REG),a
        ld bc,SCREEN
.blank: ld a,32
        out (LCD),a
        dec bc
        ld a,b
        or c
        jr nz,.blank
        ret
lcd_values:
        db 0,$30,1,$75,2,39,3,63,4,7,8,0,9,0,10,0,11,0,$FF

putscr: push hl
        push de
        ld hl,(CURSOR)
        cp 13
        jr z,.line
        push af
        ld a,10
        out (LCD_REG),a
        ld a,l
        out (LCD),a
        ld a,11
        out (LCD_REG),a
        ld a,h
        out (LCD),a
        ld a,12
        out (LCD_REG),a
        pop af
        out (LCD),a
        inc hl
        jr .done
.line:  ld de,40                ; the start of the next line
        push hl
        ld hl,0
.find:  add hl,de
        ex (sp),hl
        or a
        sbc hl,de
        ex (sp),hl
        jr nc,.find
        pop de
.done:  ld (CURSOR),hl
        pop de
        pop hl
        ret

; Line C of the keys is in line C + 1, at the right.
at_line:
        push bc
        ld hl,280
        ld a,c
        cp KEYLINES
        jr z,.set
        ld hl,72
        ld de,40
        or a
        jr z,.set
        ld b,a
.add:   add hl,de
        djnz .add
.set:   ld (CURSOR),hl
        pop bc
        ret

read_line:
        push bc
        ld b,c
        inc b
        ld a,$7F
        rlca                    ; 0 in bit 0, going up
.next:  dec b
        jr z,.out
        rlca
        jr .next
.out:   out (PORT_B),a
        in a,(PORT_A)
        cpl
        pop bc
        ret
key_wanted: db $FF,$FF,$FF,$FF,$FF,$FF,$FF

        include "ports.asm"
        include "../common/z80_report.asm"
        include "../common/z80_ram.asm"

; ---- what runs in the RAM ----
; B: the banks; C: 1 for a fault. Each bank says its number at three places; the first is tested in full.
copied:
banks:  ld a,$80
        out (BANK),a
        ld hl,0
        ld de,VARS
        exx
        ld hl,0
        ld de,VARS
        exx
        ld ix,COPY+.tested-copied
        jp COPY+copied_ramtest-copied
.tested:
        ld c,a
        ld b,16
.mark:  ld a,b
        dec a
        or $80
        out (BANK),a
        ld ($0000),a
        cpl
        ld ($BFFF),a
        djnz .mark
        ld d,0
.read:  ld a,d
        or $80
        out (BANK),a
        ld e,a
        ld a,($0000)
        cp e
        jr nz,.last
        ld a,($BFFF)
        cpl
        cp e
        jr nz,.last
        inc d
        ld a,d
        cp 16
        jr nz,.read
.last:  ld b,d
        xor a
        out (BANK),a
        ret

nmi_test:
        ld a,AGAIN
        out (T0_MODE),a
        ld a,$84                ; 900 clocks
        out (T0_LOW),a
        ld a,3
        out (T0_HIGH),a
        ld a,$80
        out (BANK),a
        out (T0_START),a
        ld b,0
.wait:  ld a,(NMIS)
        or a
        jr nz,.came
        ex (sp),hl
        ex (sp),hl
        djnz .wait
.came:  out (T0_STOP),a
        xor a
        out (BANK),a
        ret

nmi:    push af
        out (T0_STOP),a
        ld a,(NMIS)
        inc a
        ld (NMIS),a
        pop af
        retn
copied_ramtest:
.fill:  ld a,l
        xor h
        xor $55
        ld (hl),a
        inc hl
        dec de
        ld a,d
        or e
        jr nz,.fill
        exx
        ld b,0
.check: ld a,l
        xor h
        xor $55
        cp (hl)
        jr z,.good
        ld b,1
.good:  inc hl
        dec de
        ld a,d
        or e
        jr nz,.check
        ld a,b
        jp (ix)
copied_end:

t_title: db "VITRINE TEST ROM: HUNTER",13,"FIXED RAM ",0
t_banks: db 13,"BANKS OF 48K: ",0
t_rom:  db 13,"ROM ",0
t_nmi:  db " NMI ",0
t_keys: db 13,"PRESS EVERY KEY",0
t_power: db ". PWR: OFF AND ON",0

        org $B000
        dw $1234
        org $B43A               ; where 9G06h and 9G+ have their letters
        font 7, narrow, mirror
        org $B70C               ; and 9G08h
        font 7, narrow, mirror
        org $F000               ; $B000 in the second half
        dw $5678
