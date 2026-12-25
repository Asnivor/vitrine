; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Xerox 820, the 820-II and the Big Board: 2K in the place of the first monitor ROM, with
; the letters for their character ROMs behind it. The 820 gets the same 2K twice and the 820-II three times, which is how
; it knows the machine. It tests the RAM behind the ROM and the picture's; counts loops between two of the timers' ends
; and while the serial chip sends; tries the disk controller's registers and an empty drive; plays what there is to play;
; shows the 820-II's marked characters and the scroll; and then writes each byte that the keyboard sends.
        cpu z80
BAUD    equ $00
SIOA    equ $04
SIOAC   equ $06
FDC     equ $10
SCROLL  equ $14                 ; the row is on the upper half of the address bus
CTC     equ $18
SYSTEM  equ $1C
SYSTEMC equ $1D
KEYS    equ $1E
KEYSC   equ $1F
SPEAKER equ $28                 ; the 820-II's: here down, the next one up
MARK    equ $34                 ; the 820-II's: blinking, inverse or graphics, and dim
ROM_IN  equ $80
ROWS    equ $3000               ; the picture: rows of 128, 80 of them shown
HIGH    equ $C000               ; what runs with the ROM off
VARS    equ $FE00
CURSOR  equ VARS
ROMS    equ VARS+2
FAULT   equ VARS+3
STACK   equ $FF00

        org $0000
        di
        ld a,$CF                ; the system port: which bits are inputs
        out (SYSTEMC),a
        ld a,$38
        out (SYSTEMC),a
        ld a,ROM_IN
        out (SYSTEM),a
        ld hl,$C000
        ld de,$4000
        exx
        ld hl,$C000
        ld de,$4000
        ld ix,high_done
        jp ramtest
high_done:
        ld sp,STACK
        ld (FAULT),a
        ld hl,lowcode           ; the rest of the RAM is behind the ROM and the picture
        ld de,HIGH
        ld bc,lowend-lowcode
        ldir
        call HIGH
        ld hl,FAULT
        or (hl)
        ld (hl),a
        ld hl,ROWS              ; the picture's own RAM
        ld de,$1000
        exx
        ld hl,ROWS
        ld de,$1000
        ld ix,.picture
        jp ramtest
.picture:
        push af
        ld hl,ROWS
        ld de,ROWS+1
        ld bc,$FFF
        ld (hl),' '
        ldir
        ld bc,23*256+SCROLL     ; so that the first row is the top one
        out (c),b
        ld hl,ROWS
        ld (CURSOR),hl
        ld b,0                  ; how many 2K have this ROM
        ld hl,0
.rom:   ld a,(hl)
        cp $F3
        jr nz,.roms
        inc b
        ld de,$800
        add hl,de
        jr .rom
.roms:  ld a,b
        ld (ROMS),a
        ld hl,t_title
        call print
        ld a,(ROMS)
        ld hl,t_820ii
        cp 3
        jr z,.name
        ld hl,t_820
        cp 2
        jr z,.name
        ld hl,t_bigboard
.name:  call print
        ld a,(FAULT)
        call verdict
        ld hl,t_picture
        call print
        pop af
        call verdict

; ---- the timers: 256 times 16 cycles in one, its ends counted by the next ----
        ld a,$07                ; a timer by 16
        out (CTC+2),a
        ld a,0
        out (CTC+2),a
        ld a,$47                ; and a counter
        out (CTC+3),a
        ld a,100
        out (CTC+3),a
        ld hl,t_loops
        call print
        ld hl,0
        in a,(CTC+3)
        ld b,a
.edge:  in a,(CTC+3)
        cp b
        jr z,.edge
        sub 8                   ; eight ends of the first
        ld b,a
.count: inc hl
        in a,(CTC+3)
        cp b
        jr nz,.count
        call hexword

; ---- the serial chip: ten bits at 1200 baud ----
        ld hl,siosetup
        ld bc,(sioend-siosetup)*256+SIOAC
        otir
        ld a,7
        out (BAUD),a
        ld hl,t_serial
        call print
        ld a,$55
        out (SIOA),a
        ld hl,0
.sent:  inc hl
        ld a,1
        out (SIOAC),a
        in a,(SIOAC)
        rra                     ; all sent
        jr nc,.sent
        call hexword

; ---- the disk controller ----
        ld hl,t_disk
        call print
        ld a,$A5
        out (FDC+1),a
        ld a,$3C
        out (FDC+2),a
        in a,(FDC+1)
        call hex
        in a,(FDC+2)
        call hex
        ld a,ROM_IN|1
        out (SYSTEM),a
        ld a,' '
        call putc
        in a,(FDC)              ; no disk: not ready
        call hex
        ld a,' '
        call putc
        in a,(SYSTEM)
        call hex
        ld a,ROM_IN
        out (SYSTEM),a

; ---- sound ----
        ld a,(ROMS)
        cp 2
        jr z,.quiet
        ld hl,t_sound
        call print
        ld a,(ROMS)
        cp 3
        jr z,.speaker
        ld b,4                  ; the Big Board's beeper sounds by itself
.beep:  ld a,ROM_IN|$20
        out (SYSTEM),a
        ld a,ROM_IN
        out (SYSTEM),a
        call pause
        djnz .beep
        jr .quiet
.speaker:
        ld d,60                 ; two notes
        call note
        ld d,30
        call note
.quiet:

; ---- marked characters ----
        ld hl,t_marks
        call print
        ld a,(ROMS)
        cp 3
        ld bc,2*256+MARK
        call z,look
        ld bc,8*256+MARK        ; blinking
        call look
        ld bc,4*256+MARK+1      ; inverse
        call look
        ld bc,4*256+MARK+2
        call look

; ---- the scroll ----
        ld b,0
.scroll:
        ld c,SCROLL
        out (c),b
        call pause
        inc b
        ld a,b
        cp 24
        jr nz,.scroll

; ---- the keyboard ----
        ld a,$4F                ; the PIO's second half takes bytes by itself
        out (KEYSC),a
        in a,(KEYS)
        ld hl,t_keys
        call print
key:    in a,(SYSTEM)
        and $08                 ; low: one has come
        jr nz,key
        in a,(KEYS)
        cpl
        call hex
        ld a,' '
        call putc
        jr key

; Shows the marked line in the look of port C for B pauses, with the system port's bit on for all but the graphics.
look:   push bc
        ld a,b
        cp 2
        ld a,ROM_IN
        jr nz,.on
        inc c                   ; graphics are the inverse look with the bit off
        jr .off
.on:    or $40
.off:   out (SYSTEM),a
        ld a,(ROMS)
        cp 3
        jr nz,.wait
        out (c),a
.wait:  call pause
        djnz .wait
        ld a,ROM_IN
        out (SYSTEM),a
        pop bc
        ret

note:   ld e,200
.cycle: out (SPEAKER),a
        call .half
        out (SPEAKER+1),a
        call .half
        dec e
        jr nz,.cycle
        ret
.half:  ld b,d
.wait:  djnz .wait
        ret

pause:  push hl
        ld hl,$1800
.wait:  dec hl
        ld a,h
        or l
        jr nz,.wait
        pop hl
        ret

putc:   push hl
        ld hl,(CURSOR)
        cp 10
        jr z,.line
        ld (hl),a
        inc hl
        ld a,l
        and $7F
        cp 72
        jr nz,.done
.line:  ld a,l
        or $7F
        ld l,a
        inc hl
.done:  ld (CURSOR),hl
        pop hl
        ret

siosetup:
        db $18, 4,$44, 5,$68    ; reset; 16 clocks, a stop bit; eight bits, and send
sioend:

; Copied to HIGH: the 48K behind the ROM. No address of its own but those above. A: the verdict.
lowcode:
        xor a
        out (SYSTEM),a
        ld hl,0
        ld de,$C000
        exx
        ld hl,0
        ld de,$C000
        ld ix,HIGH+lowback-lowcode
        jr ramtest
lowback:
        ld b,a
        ld a,ROM_IN
        out (SYSTEM),a
        ld a,b
        ret
        include "../common/z80_ram.asm"
lowend:
        include "../common/z80_print.asm"

t_title: db "TEST ROM - ",0
t_820:  db "XEROX 820",10,"RAM ",0
t_820ii: db "XEROX 820-II",10,"RAM ",0
t_bigboard: db "BIG BOARD",10,"RAM ",0
t_picture: db 10,"PICTURE ",0
t_loops: db 10,"LOOPS ",0
t_serial: db 10,"SERIAL ",0
t_disk: db 10,"DISK ",0
t_sound: db 10,"SOUND",0
t_marks: db 10,"MARKED: "
        db 'M'|$80,'A'|$80,'R'|$80,'K'|$80,'E'|$80,'D'|$80,10,0
t_keys: db "KEYS",10,0

        ds $800-$,$FF
; ---- character ROMs: 128 characters of eight lines, a dot where a bit is 0. A half K before the letters is not used.
        ds $400,$FF             ; the 820's and the Big Board's: marked characters are blank now and then
        ds $100,$FF
        font 8, inverse, narrow
        ds $100,$FF
        ds $100,$00             ; the 820-II's: inverse letters
        font 8
        ds $100,$00
        ds $100,$FF             ; plain ones
        font 8, inverse
        ds $100,$FF
        ds $100,$55             ; graphics: the letters on their sides will do
        font 8, mirror
        ds $100,$55
        ds $400,$FF
