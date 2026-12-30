; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the TRS-80 Models I, III and 4 and the machines that are like them. It is 4K, which each gets as
; often as its sockets need; test.json puts 16 bytes from names.asm at 0040: what kind of machine it is, and its name.
; It tests all of the RAM, whatever there is of it; shows the characters and blocks in 64 and 32 columns; counts loops
; between the timer's interrupts, if there are any; asks the disk controller and the printer; plays through the cassette
; port and an AY; and shows the keyboard. Then there is what a machine has of its own:
;   Model 4       the fast clock, RAM under the ROM, two more banks, 80 columns, reversed and other characters, the sound port, the
;                 graphics board
;   LNW80         its graphics RAM in the ROM's place, and each mode
;   Aster CT-80   the fast clock, RAM everywhere, CP/M's map, 80 columns, the RAM disk
;   CP-500        the ROM's other halves
;   Meritum       the timers, the serial and parallel chips, and the disk unit's first word
        cpu z80
KIND    equ $40
THREE   equ 0                   ; its bits: the Model III's ports
FOUR    equ 1
PORTABLE equ 2
LNW     equ 4
ASTER   equ 5
CP500   equ 6
MERITUM equ 7
VARS    equ $4100
NMIS    equ VARS+8
SIZE    equ VARS+9
HELD    equ VARS+32
REPORT  equ $4200
RUN     equ $4800
STACK   equ $5000
SCREEN  equ $3C00
PITCH   equ 64
COLUMNS equ 64
ROWS    equ 12
LINES   equ 8
AYPORTS equ 0
FIELD   equ 1

        org 0
        di
        xor a
        jp start
        ds $38-$,0
        jp interrupt
        ds $66-$,0
        push af
        push hl
        in a,($E4)
        ld hl,NMIS
        inc (hl)
        pop hl
        pop af
        retn
interrupt:
        push af
        push hl
        ld a,($37E0)            ; each machine's way to say that it was seen
        in a,($E0)
        in a,($EC)
        ld hl,TICKS
        inc (hl)
        pop hl
        pop af
        ei
        ret

start:  ld hl,KIND
        bit ASTER,(hl)
        jr z,.basic
        ld a,$10                ; out of its boot ROM
        out ($FE),a
.basic: ld d,$40                ; 4K, which all have
        ld c,$10
        ld ix,.first
        jp ram_test
.first: ld d,$50                ; and how much more?
        ld l,0
.more:  ld h,d
        ld a,$5A
        ld (hl),a
        cp (hl)
        jr nz,.all
        cpl
        ld (hl),a
        cp (hl)
        jr nz,.all
        ld a,d
        add a,$10
        ld d,a
        jr nz,.more
.all:   ld a,d
        sub $50
        jr z,.tested
        ld c,a
        ld b,e
        ld a,b
        ld sp,STACK
        push af
        ld d,$50
        ld ix,.second
        jp ram_test
.second: pop af
        or e
        ld e,a
        ld a,c
.tested:
        ld sp,STACK
        add a,$10
        rrca
        rrca
        ld (SIZE),a             ; in K
        ld hl,REPORT
        ld (RPTR),hl
        push de
        ld a,(KIND)
        bit FOUR,a
        call nz,eighty
        ld hl,SCREEN
        ld de,SCREEN+1
        ld bc,PITCH*ROWS-1
        ld (hl),' '
        ldir
        ex de,hl
        xor a
.characters:                    ; all of them
        ld (hl),a
        inc hl
        inc a
        jr nz,.characters

        ld hl,t_title
        call print
        ld hl,KIND+1
        call print
        ld hl,t_ram
        call print
        ld a,(SIZE)
        call hex
        ld a,' '
        call putc
        pop de
        ld a,e
        or a
        call verdict
        ld a,(KIND)
        bit MERITUM,a
        call nz,timers
        ld hl,t_loops
        call print
        call timer
        ld hl,t_none
        push af
        call z,print
        pop af
        call nz,loops
        ld hl,t_disk
        call print
        call disk
        ld hl,t_printer
        call print
        call printer

        ld a,(KIND)
        bit FOUR,a
        push af
        call nz,four
        pop af
        bit LNW,a
        push af
        call nz,lnw
        pop af
        bit ASTER,a
        push af
        call nz,aster
        pop af
        bit CP500,a
        push af
        call nz,cp500
        pop af
        bit MERITUM,a
        call nz,meritum

        ld hl,t_sound
        call print
        ld hl,$0140             ; the cassette port's two bits
        call tone
        ld hl,$00A0
        call tone
        ld hl,$0060
        call tone
        call ay_check
        jr nz,.no_ay
        ld hl,t_ay
        call print
        ld hl,ay_song
        call ay_play
.no_ay: ld a,8                  ; 32 columns
        out ($FF),a
        ld a,4
        out ($EC),a
        ld b,30
        call wait
        xor a
        out ($FF),a
        out ($EC),a
        ld hl,t_done
        call print
        jp matrix

; Lets the timer interrupt. Z: there is none, as in a Model I without its interface, where 37E0 is a byte of the ROM
timer:  ld a,(KIND)
        and 1<<THREE|1<<MERITUM
        jr nz,.on
        ld b,4
        call wait
        ld hl,$37E0             ; it has come by now, and the first look clears it
        ld a,(hl)
        cp (hl)
        ret z
.on:    im 1
        ld a,4
        out ($E0),a
        ei
        ld b,20
        call wait
        ld a,(TICKS)
        or a
        ret

; The loops between two interrupts, at both speeds if there are two
loops:  call count_loops
        ld a,(KIND)
        bit FOUR,a
        jr z,.aster
        ld a,$40
        out ($EC),a
        call .again
        xor a
        out ($EC),a
        ret
.aster: bit ASTER,a
        ret z
        ld a,$11
        out ($FE),a
        call .again
        ld a,$10
        out ($FE),a
        ret
.again: ld a,' '
        call putc
        jp count_loops

; B times a hundredth of a second or so, on the slowest
wait:   push bc
        ld bc,680
.loop:  dec bc
        ld a,b
        or c
        jr nz,.loop
        pop bc
        djnz wait
        ret

; HL: how long half a wave is
tone:   ld e,120
.wave:  ld a,1
        out ($FF),a
        call .half
        ld a,2
        out ($FF),a
        call .half
        dec e
        jr nz,.wave
        xor a
        out ($FF),a
        ret
.half:  ld b,h
        ld c,l
.loop:  dec bc
        ld a,b
        or c
        jr nz,.loop
        ret

; The disk controller: a Model III's at F0, the others' in memory at 37EC
disk:   ld a,(KIND)
        bit THREE,a
        jr z,.memory
        ld a,1
        out ($F4),a
        ld a,$55
        out ($F1),a
        ld b,40
.wait:  djnz .wait
        in a,($F1)
        cp $55
        jr nz,.none
        ld a,$80                ; it makes NMIs
        out ($E4),a
        ld c,$F0
        call wd_test
        xor a
        out ($E4),a
        ld hl,t_nmi
        call print
        ld a,(NMIS)
        jp hex
.memory:
        ld a,1
        ld ($37E0),a
        ld hl,$37ED
        ld (hl),$55
        inc hl
        ld (hl),$AA
        ld b,40
.wait2: djnz .wait2
        ld a,(hl)
        cp $AA
        jr nz,.none
        dec hl
        ld a,(hl)
        cp $55
        call verdict
        ld a,' '
        call putc
        ld a,($37EC)
        jp hex
.none:  ld hl,t_none
        jp print

printer:
        ld a,(KIND)
        bit THREE,a
        in a,($F8)
        jp nz,hex
        in a,($FD)
        call hex
        ld a,($37E8)
        jp hex

; Runs what is between HL and BC from RAM, then the RAM test, which is copied after it
from_ram:
        ld de,RUN
        push de
        push hl
        ld h,b
        ld l,c
        pop bc
        or a
        sbc hl,bc
        push bc
        ld b,h
        ld c,l
        pop hl
        ldir
        ld hl,ram_test
        ld de,RUN+$100
        ld bc,ram_test_end-ram_test
        ldir
        ret

; ---- the Model 4 ----
; Before there is any text: 80 columns, all the characters in the 2K
eighty: ld a,$84
        call .fill
        ld a,$04
        call .fill
        call .wait
        ld a,$0C                ; reversed
        call .show
        ld a,$08                ; the other characters from C0
        out ($EC),a
        ld a,$04
        call .show
        ld a,12                 ; from another place in the RAM
        out ($88),a
        ld a,2
        out ($89),a
        ld a,13
        out ($88),a
        ld a,85
        out ($89),a
        call .wait
        xor a
        out ($89),a
        ld a,12
        out ($88),a
        xor a
        out ($89),a
        ld a,4                  ; and twice as wide
        out ($EC),a
        call .wait
        xor a
        out ($EC),a
        out ($84),a
        ret
.fill:  out ($84),a
        ld hl,SCREEN
.next:  ld a,l
        add a,h
        ld (hl),a
        inc hl
        bit 6,h
        jr z,.next
        ret
.show:  out ($84),a
.wait:  ld b,16
        jp wait

four:   ld hl,t_low             ; the RAM that the ROM hides, up to the keyboard
        call print
        di
        ld a,$40
        out ($EC),a
        ld hl,.low
        ld bc,.low_end
        call from_ram
        call RUN
        ei
        ld a,e
        or a
        call verdict
        ld hl,t_banks
        call print
        ld hl,$8000             ; the upper half can be two others
        xor a
        call .mark
        ld a,$20
        call .mark
        ld a,$30
        call .mark
        xor a
        out ($84),a
        ld a,(hl)
        or a
        ld a,1
        jr nz,.one
        ld a,3
.one:   push af
        call hex
        pop af
        dec a
        jr z,.banked
        ld a,' '
        call putc
        ld a,$20
        call .bank
        push de
        ld a,$30
        call .bank
        pop bc
        ld a,c
        or e
        push af
        xor a
        out ($84),a
        pop af
        call verdict
.banked: xor a
        out ($EC),a
        ld hl,200               ; its own sound port
.wave:  ld a,l
        out ($90),a
        ld b,150
.half:  djnz .half
        dec hl
        ld a,h
        or l
        jr nz,.wave
        out ($90),a
        jp graphics
.mark:  out ($84),a
        ld (hl),a
        ret
.bank:  out ($84),a
        ld d,$80
        ld c,$80
        ld ix,.end
        jp ram_test
.end:   ret
.low:   ld a,1
        out ($84),a
        xor a
        out ($9C),a             ; the portable's boot ROM
        ld d,0
        ld c,$38
        ld ix,RUN+.lowest-.low
        jp RUN+$100
.lowest: ld a,1
        out ($9C),a
        xor a
        out ($84),a
        ret
.low_end:

; The graphics board: X, Y, the byte there and the options at 80 to 83, the first column and line at 8C and 8D, 8E mixes
graphics:
        ld a,$F0                ; X and Y stay where they are
        out ($83),a
        xor a
        out ($80),a
        out ($81),a
        ld a,$A5
        out ($82),a
        in a,($82)
        cp $A5
        ret nz
        ld hl,t_graphics
        call print
        ld a,$B0                ; X goes on after each write
        out ($83),a
        ld c,0
.line:  ld a,c
        out ($81),a
        xor a
        out ($80),a
        ld b,80
.byte:  ld a,b
        rlca
        rlca
        xor c
        out ($82),a
        djnz .byte
        inc c
        ld a,c
        cp 240
        jr nz,.line
        ld a,$31
        out ($83),a
        ld a,4
        out ($84),a
        ld b,16
        call wait
        ld a,10                 ; moved, and with the text
        out ($8C),a
        ld a,20
        out ($8D),a
        ld a,1
        out ($8E),a
        ld b,16
        call wait
        xor a
        out ($84),a
        ld b,16
        call wait
        xor a
        out ($83),a
        out ($8C),a
        out ($8D),a
        out ($8E),a
        ret

; ---- the LNW80 ----
lnw:    ld hl,t_graphics
        call print
        di
        ld hl,.fill
        ld bc,.end
        call from_ram
        call RUN
        ei
        or a
        call verdict
        ld hl,.modes
.mode:  ld a,(hl)
        out ($FE),a
        inc hl
        ld b,20
        call wait
        dec hl
        ld a,(hl)
        inc hl
        cp 4
        jr nz,.mode
        ret
.modes: db 2,3,6,1,4            ; dots, reversed, dots in colour, and text reversed and in colour
; Six dots a byte, or two colours, in place of 0 to 3FFF. A = 0: good
.fill:  ld a,8
        out ($FE),a
        ld e,0
.pass:  ld hl,0
.byte:  ld a,l                  ; both colours from the column, and not black
        rrca
        and 7
        cp 7
        jr nz,.colour
        xor a
.colour: ld d,a
        rlca
        rlca
        rlca
        or d
        ld d,a
        bit 0,e
        jr nz,.look
        ld (hl),d
.look:  ld a,(hl)
        and $3F
        cp d
        jr z,.good
        set 7,e
.good:  inc hl
        bit 6,h
        jr z,.byte
        inc e
        bit 1,e
        jr z,.pass
        xor a
        out ($FE),a
        ld a,e
        and $80
        ret
.end:

; ---- the Aster CT-80 ----
aster:  ld hl,t_low
        call print
        di
        ld hl,.low
        ld bc,.low_end
        call from_ram
        call RUN
        ei
        ld a,e
        or a
        call verdict
        ld hl,t_cpm             ; CP/M's map: the same text further up
        call print
        ld a,$18
        out ($FE),a
        ld hl,($FC00)
        ld a,$10
        out ($FE),a
        ld de,(SCREEN)
        or a
        sbc hl,de
        call verdict
        ld hl,t_ramdisk
        call print
        ld e,$5A                ; two bytes on either side of 64K
        call .place
        ld a,e
        out ($D1),a
        cpl
        out ($D1),a
        call .place
        in a,($D1)
        cp e
        ld hl,t_none
        jr nz,.no_disk
        in a,($D0)
        cpl
        cp e
        ld hl,t_good
        jr z,.no_disk
        ld hl,t_fault
.no_disk: call print
        ld a,$10                ; 80 columns, of another set of characters
        ld hl,.eighty
        call .screen
        ld b,24
        call wait
        ld a,$20
        ld hl,.sixtyfour
.screen: ld d,a
        ld e,0
.register: ld a,d
        or e
        out ($FC),a
        ld a,(hl)
        inc hl
        out ($FD),a
        inc e
        ld a,e
        cp 16
        jr nz,.register
        ret
.eighty: db 113,80,88,14,25,2,25,25,0,9,32,9,0,0,0,85
.sixtyfour: db 95,64,71,14,25,2,18,22,0,11,32,11,4,0,4,0
.place: ld a,$FF
        out ($D2),a
        out ($D4),a
        ld a,0
        out ($D6),a
        ret
.low:   ld a,$30
        out ($FE),a
        ld d,0
        ld c,$40
        ld ix,RUN+.lowest-.low
        jp RUN+$100
.lowest: ld a,$10
        out ($FE),a
        ret
.low_end:

; ---- the CP-500: each read of F4 changes which half of each 4K the ROM shows ----
cp500:  ld hl,t_rom
        call print
        di
        ld hl,.look
        ld bc,.end
        call from_ram
        call RUN
        ei
        ld hl,$0800
        cp (hl)
        jr nz,.said
        ld hl,0
        cp (hl)
        jr z,.bad
        xor a
        jr .said
.bad:   or 1
.said:  jp verdict
.look:  in a,($F4)
        ld a,(0)
        ld b,a
        in a,($F4)
        ld a,b
        ret
.end:

; ---- the Meritum ----
timers: ld a,$74                ; counter 1 interrupts 40 times a second
        out ($FB),a
        ld a,25000&$FF
        out ($F9),a
        ld a,25000/256
        out ($F9),a
        ld a,$36
        out ($FB),a
        xor a
        out ($F8),a
        out ($F8),a
        ret
meritum:
        ld hl,t_timer
        call print
        ld hl,$F8F8
        call .timer
        ld e,a
        ld b,0
.time:  djnz .time
        call .timer
        sub e
        jr z,.bad
        xor a
.said:  call verdict
        ld hl,t_serial
        call print
        in a,($FD)
        call hex
        ld hl,t_ports
        call print
        ld a,$80                ; the printer's: all out
        out ($F7),a
        ld a,$A5
        out ($F5),a
        in a,($F5)
        cp $A5
        call verdict
        ld a,$B4                ; the disk unit's, with handshakes
        out ($F3),a
        ld hl,t_unit
        call print
        ld b,200
.unit:  in a,($F2)
        cp $FF
        ld hl,t_none
        jp z,print
        bit 5,a
        jr nz,.word
        push bc
        ld b,1
        call wait
        pop bc
        djnz .unit
.word:  in a,($F0)
        jp hex
.bad:   or 1
        jr .said
.timer: xor a                   ; hold counter 0
        out ($FB),a
        in a,($F8)
        in a,($F8)
        ret

ay_write:
        push af
        ld a,e
        out ($1F),a
        pop af
        out ($1E),a
        ret
ay_read:
        ld a,e
        out ($1F),a
        in a,($1E)
        ret

readline:
        push hl
        ld a,c
        inc a
        ld l,a
        ld a,$80
.select: rlca
        dec l
        jr nz,.select
        ld l,a
        ld h,$38
        ld a,(hl)
        pop hl
        cpl
        ret

cell:   ld (hl),a
        ret

t_title: db "VITRINE TESTS THE ",0
t_ram:  db 13,"RAM ",0
t_loops: db "  LOOPS ",0
t_none: db "NONE",0
t_disk: db 13,"DISK ",0
t_nmi:  db " NMI ",0
t_printer: db "  PRINTER ",0
t_low:  db 13,"LOW RAM ",0
t_banks: db "  BANKS ",0
t_graphics: db 13,"GRAPHICS ",0
t_cpm:  db "  CP/M ",0
t_ramdisk: db "  RAM DISK ",0
t_rom:  db 13,"ROM ",0
t_timer: db 13,"TIMER ",0
t_serial: db "  SERIAL ",0
t_ports: db "  PORTS ",0
t_unit: db "  DISK UNIT ",0
t_sound: db 13,"SOUND",0
t_ay:   db " AY",0
t_done: db " DONE",13,0
        include "../common/z80_ram_test.asm"
        include "../common/z80_loops.asm"
        include "../common/z80_wd.asm"
        include "../common/z80_ay.asm"
        include "../common/z80_matrix.asm"
        include "../common/z80_text.asm"
        include "../common/z80_report.asm"
read_line:                      ; keys_look isn't used
at_line:
key_wanted equ 0
KEYLINES equ 1
