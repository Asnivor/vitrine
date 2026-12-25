; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A test ROM for the Epson PX-8, at 0000 to 7FFF. It tests the RAM, that under the ROM as well, the free-running counter and
; its interrupt, the clock, the serial chip, and through the second processor the display, the characters, the graphics, the
; ROM capsules, the disk drives, the printer and the loudspeaker. Then it shows the code of each key. The switch turns it off.
; What it writes on the screen is in RAM too, 80 characters to a line from COPY.
        cpu z80

P_CTL1  equ $00                 ; written: bit 0 RAM at 0000. Read: the counter
P_CMD   equ $01
P_MASK  equ $04
P_SIO   equ $06
P_UART  equ $0C
P_SLAVE equ $0E                 ; read: status. Written: a parameter
P_SLCMD equ $0F                 ; read: data. Written: a command

VAR     equ $8000
CURSOR  equ VAR                 ; column and line
TICKS   equ VAR+2               ; overflows of the counter
KEYS    equ VAR+4               ; codes that came
LASTKEY equ VAR+5
CLOCK   equ VAR+8               ; eight digits of the time
FIRST   equ VAR+$10             ; a capsule's first eight bytes
CODE    equ $8100
COPY    equ $8800
VECTORS equ $8700
STACK   equ $8700
RAM_FIRST equ $80
RAM_END equ 0

        org $0000
        di
        xor a
        out (P_MASK),a
        out (P_CTL1),a
        include "../common/ram8080.asm"
        ld sp,STACK
        push bc                 ; C = a fault, B = where the RAM ends
        ld hl,VAR
        ld de,VAR+1
        ld bc,$00FF
        ld (hl),0
        ldir
        ld hl,COPY
        ld de,COPY+1
        ld bc,80*8-1
        ld (hl),' '
        ldir

; the display: text at 8400, graphics at 8900, characters 20 to 5F our own
        ld hl,screen
        ld b,17
        call send
        call answer
        ld c,$20
        ld hl,font
.char:  ld a,$30
        out (P_SLCMD),a
        ld a,c
        out (P_SLAVE),a
        ld b,8
.line:  ld a,(hl)
        srl a                   ; six dots to a character
        out (P_SLAVE),a
        inc hl
        djnz .line
        call answer
        inc c
        ld a,c
        cp $60
        jr nz,.char
        ld hl,clear
        ld b,5
        call send
        call answer
        ld hl,textmode
        ld b,2
        call send
        call answer

        ld de,$0000
        ld hl,t_title
        call print_at
        ld de,$0100
        ld hl,t_ram
        call print_at
        pop bc
        ld a,b
        call hex
        ld a,' '
        call putc
        ld a,c
        or a
        call verdict

; the RAM under the ROM, from a program above it
        ld hl,low
        ld de,CODE
        ld bc,low_end-low
        ldir
        call CODE
        ld hl,t_low
        call print
        ld a,c
        or a
        call verdict

; the counter: 100h of its counts are 1024 clocks
        in a,(P_CTL1)
        ld l,a
        in a,(P_CTL1+1)
        ld h,a
        ld b,64                 ; 13 clocks each and 8 at the end
.wait:  djnz .wait
        in a,(P_CTL1)
        ld e,a
        in a,(P_CTL1+1)
        ld d,a
        ex de,hl
        or a
        sbc hl,de
        push hl
        ld de,$0200
        ld hl,t_counter
        call print_at
        pop hl
        ld a,h
        call hex
        ld a,l
        call hex

; the interrupts
        ld hl,VECTORS+$F0
        ld de,on_key
        call vector
        ld hl,VECTORS+$F8
        ld de,on_overflow
        call vector
        ld a,VECTORS/256
        ld i,a
        im 2
        ld a,$04
        out (P_CMD),a
        ld a,$10
        out (P_MASK),a
        ei
.first_one:                     ; count from an overflow on
        ld a,(TICKS)
        or a
        jr z,.first_one
        xor a
        ld (TICKS),a
        ld hl,0                 ; 65536 times 26 clocks: 6.5 overflows
.loop:  dec hl
        ld a,h
        or l
        jr nz,.loop
        ld hl,t_overflow
        call print
        ld a,(TICKS)
        call hex

; the clock
        ld a,$07
        call sub
        ld hl,CLOCK
        ld b,8
        jr .first
.digit: xor a
        call sub
.first: ld (hl),a
        inc hl
        djnz .digit
        ld hl,t_clock
        call print
        ld hl,CLOCK
        ld a,(hl)               ; the year's tens and units
        rlca
        rlca
        rlca
        rlca
        inc hl
        or (hl)
        ld b,4
        jr .part0
.part:  inc hl
        ld a,(hl)
.part0: call hex
        djnz .part

; the serial chip: its transmitter is ready once it is on
        xor a
        out (P_UART+1),a
        out (P_UART+1),a
        out (P_UART+1),a
        ld a,$40
        out (P_UART+1),a
        ld a,$4E
        out (P_UART+1),a
        ld a,$05
        out (P_UART+1),a
        ld hl,t_serial
        call print
        in a,(P_UART+1)
        and $05
        xor $05
        call verdict

; the first eight bytes of each capsule
        ld de,$0300
        ld hl,t_capsules
        call print_at
        ld hl,capsule1
        call capsule
        ld hl,capsule2
        call capsule

; the disk drives: a reset
        ld hl,t_disk
        call print
        ld hl,disk
        ld b,8
        call send
        call answer
        ld c,a
        or a
        jr nz,.show
        ld b,7                  ; what follows the return code, the last the unit's result
.reply: call answer
        djnz .reply
        ld b,a
        ld a,c
        call hex
        ld c,b
.show:  ld a,c
        call hex
.nodisk:

; the printer
        ld de,$0400
        ld hl,t_printer
        call print_at
        ld hl,t_title
.paper: ld a,(hl)
        or a
        jr z,.printed
        ld c,a
        ld a,$63
        out (P_SLCMD),a
        ld a,c
        out (P_SLAVE),a
        call answer
        inc hl
        jr .paper
.printed: or a
        call verdict

; a tone of 440 Hz for two tenths of a second
        ld hl,t_tone
        call print
        ld hl,tone
        ld b,4
        call send
        call answer
        or a
        call verdict

; the graphics: a line, then the byte it went through
        ld hl,erase
        ld b,5
        call send
        call answer
        ld hl,graphics          ; the display changes to them, and clears them
        ld b,2
        call send
        call answer
        ld hl,line
        ld b,12
        call send
        call answer
        ld b,20
.look:  halt                    ; the overflow's
        djnz .look
        ld hl,readline
        ld b,4
        call send
        call answer
        call answer
        push af
        ld hl,textmode
        ld b,2
        call send
        call answer
        ld hl,t_graphics
        call print
        pop af
        cp $0F                  ; it is on the last row for its last four dots: 479/63 = 7.6 to a row, a half at each end
        call verdict

        ld de,$0600
        ld hl,t_keys
        call print_at
        ld a,$02                ; what waits goes first: the status
        call sub
        ld a,$01
        out (P_MASK),a
        ld de,$0700
        ld hl,t_done
        call print_at

.idle:  halt
        ld a,(LASTKEY)
        or a
        jr z,.idle
        ld c,a
        xor a
        ld (LASTKEY),a
        ld de,$0606
        ld a,(KEYS)
        dec a
        and $1F
        ld b,a
        add a,a
        add a,e
        ld e,a
        ld (CURSOR),de
        ld a,c
        call hex
        jr .idle

; ---- the interrupts
on_overflow:
        push af
        push hl
        ld a,$04
        out (P_CMD),a
        ld hl,TICKS
        inc (hl)
        pop hl
        pop af
        ei
        ret

on_key: push af
        push hl
        ld a,$02
        call sub
        cp $C0                  ; a status without the switch: it was moved to off
        jr c,.key
        and $01
        jr nz,.seen
        ld a,$01
        call sub
.off:   jr .off
.key:   ld (LASTKEY),a
        ld hl,KEYS
        inc (hl)
.seen:  pop hl
        pop af
        ei
        ret

vector: ld (hl),e
        inc hl
        ld (hl),d
        ret

; ---- the RAM at 0000 to 7FFF: C = 0 if it holds its own addresses
low:    ld a,$01
        out (P_CTL1),a
        ld hl,0
.fill:  ld a,l
        xor h
        ld (hl),a
        inc hl
        bit 7,h
        jr z,.fill
        ld hl,0
        ld c,0
.check: ld a,l
        xor h
        cp (hl)
        jr z,.same
        ld c,1
.same:  inc hl
        bit 7,h
        jr z,.check
        xor a
        out (P_CTL1),a
        ret
low_end:

; ---- a byte to the uPD7508 and the one it gives back, in A
sub:    out (P_SIO),a
        ld a,$02
        out (P_CMD),a
.wait:  in a,(P_CTL1+5)
        and $08
        jr z,.wait
        in a,(P_SIO)
        ret

; ---- a command from HL with B bytes in all
send:   ld a,(hl)
        out (P_SLCMD),a
        jr .next
.byte:  ld a,(hl)
        out (P_SLAVE),a
.next:  inc hl
        djnz .byte
        ret
; ---- a byte that comes back
answer: in a,(P_SLAVE)
        and $02
        jr z,answer
        in a,(P_SLCMD)
        ret

capsule:
        ld b,5
        call send
        call answer
        ld b,8                  ; all of them before the next command
        ld hl,FIRST
.byte:  call answer
        ld (hl),a
        inc hl
        djnz .byte
        ld hl,FIRST
        ld b,8
.show:  ld a,(hl)
        call hex
        inc hl
        djnz .show
        ld a,' '
        jp putc

; ---- text
print_at:
        ld (CURSOR),de
print:  ld a,(hl)
        or a
        ret z
        call putc
        inc hl
        jr print

putc:   push hl
        push de
        push bc
        ld c,a
        ld de,(CURSOR)
        ld a,$35
        out (P_SLCMD),a
        ld a,e
        out (P_SLAVE),a
        ld a,d
        out (P_SLAVE),a
        ld a,1
        out (P_SLAVE),a
        ld a,c
        out (P_SLAVE),a
        call answer
        ld l,d                  ; 80 = 64 + 16
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        ld b,h
        ld a,l
        add hl,hl
        add hl,hl
        add a,l
        ld l,a
        ld a,h
        adc a,b
        ld h,a
        ld a,e
        add a,l
        ld l,a
        jr nc,.page
        inc h
.page:  ld a,h
        add a,COPY/256
        ld h,a
        ld (hl),c
        inc e
        ld (CURSOR),de
        pop bc
        pop de
        pop hl
        ret

verdict:
        ld hl,t_good
        jr z,.good
        ld hl,t_fault
.good:  jp print

hex:    push af
        rrca
        rrca
        rrca
        rrca
        call .digit
        pop af
        push af
        call .digit
        pop af
        ret
.digit: and $0F
        add a,'0'
        cp '9'+1
        jr c,.put
        add a,7
.put:   jp putc

; ---- what goes to the second processor
screen: db $10,$84,$00,$89,$00,0,0,0,0,0,0,0,$20,0,0,0,0
clear:  db $1A,1,' ',0,8
erase:  db $1A,0,0,0,64
textmode: db $12,1
graphics: db $12,0
line:   db $29,0,0,0,0,1,$DF,0,63,$FF,$FF,2       ; from corner to corner
readline: db $24,59,63,1
capsule1: db $71,0,$00,$00,8
capsule2: db $71,0,$80,$00,8
disk:   db $64,1,0,$31,$22,$0D,0,0
tone:   db $73,$02,$BA,2

t_title: db "VITRINE TEST ROM - EPSON PX-8",0
t_ram:  db "RAM FROM 80 TO ",0
t_low:  db "  UNDER THE ROM ",0
t_counter: db "COUNTER ",0
t_overflow: db "  OVERFLOWS ",0
t_clock: db "  CLOCK ",0
t_serial: db "  SERIAL ",0
t_capsules: db "CAPSULES ",0
t_disk: db "DISK ",0
t_printer: db "PRINTER ",0
t_tone: db "  TONE ",0
t_graphics: db "  GRAPHICS ",0
t_keys: db "KEYS",0
t_done: db "DONE",0
t_good: db "GOOD",0
t_fault: db "FAULT",0
        include "../common/font.asm"
