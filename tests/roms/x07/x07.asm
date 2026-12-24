; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A test ROM for the Canon X-07, at B000 to FFFF. It tests the RAM, the T6834's clock, memory and dots, the divider's
; interrupts, the serial unit as the cassette's, the printer and the buzzer. Then it shows the code of each key. The Off key
; turns it off, and On starts it again.
; What it writes on the display is in RAM too, 20 characters to a line from COPY.
        cpu z80

P_ICR   equ $BB
P_MODE  equ $F0
P_SUB   equ $F1
P_COUNT equ $F2                 ; read: what is ready
P_CTL   equ $F4
P_STB   equ $F5
P_SIO   equ $F6
P_DATA  equ $F7

RST_B   equ $0034
RST_A   equ $003C
VAR     equ $0100
PLACE   equ VAR                 ; where in COPY the next character goes
COLUMN  equ VAR+2
ROW     equ VAR+3
TICKS   equ VAR+4               ; of the divider, two bytes
KEYS    equ VAR+6               ; how many came, and the last
LASTKEY equ VAR+7
EVENT   equ VAR+8
REPLIES equ VAR+9               ; how many came, and where they are
REPLY   equ VAR+16
STACK   equ $0800
COPY    equ $1000
RAM_FIRST equ 0
RAM_END equ $40

        org $B000
        ds $C3C3-$B000
        di
        xor a
        out (P_MODE),a
        out (P_CTL),a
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
        ld bc,$07FF
        ld (hl),' '
        ldir
        ld hl,COPY
        ld (PLACE),hl
        ld a,$C3                ; the interrupts' addresses are in RAM
        ld (RST_A),a
        ld (RST_B),a
        ld hl,irq_a
        ld (RST_A+1),hl
        ld hl,irq_b
        ld (RST_B+1),hl
        ld a,$97
        out (P_STB),a
        ld a,$FE
        out (P_ICR),a
        ei
        ld a,$2E                ; an empty display
        call sub

        ld hl,t_title
        call print
        call newline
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
        call newline

; the clock's eight bytes
        ld hl,t_clock
        call print
        ld a,$01
        ld b,8
        call ask
        ld hl,REPLY
        ld b,7
.time:  ld a,(hl)
        call hex
        inc hl
        djnz .time
        call newline

; the T6834's memory, and a line of dots
        ld hl,t_sub
        call print
        ld a,$06
        call sub
        ld a,$5A
        call sub
        ld a,$F0
        call sub
        ld a,$07
        call sub
        ld a,$05
        call sub
        ld a,$F0
        call sub
        ld a,$07
        ld b,1
        call ask
        ld a,(REPLY)
        cp $5A
        call verdict
        ld hl,dots
        ld b,dots_end-dots
.dots:  ld a,(hl)
        call sub
        inc hl
        djnz .dots
        ld a,$10
        call sub
        ld a,60
        call sub
        ld a,31
        ld b,1
        call ask
        ld hl,t_dots
        call print
        ld a,(REPLY)
        call hex
        call newline

; half a second of 440 Hz, counted by the divider's interrupts
        ld hl,t_ticks
        call print
        ld a,$20
        out (P_MODE),a
        ld hl,435
        ld a,l
        out (P_COUNT),a
        ld a,h
        out (P_COUNT+1),a
        ld a,$CE
        out (P_CTL),a
        ld bc,0
.ticks: inc bc
        ld a,b
        or c
        jr z,.ticked
        ld hl,(TICKS)
        ld de,440
        or a
        sbc hl,de
        jr c,.ticks
.ticked:
        xor a
        out (P_CTL),a
        out (P_MODE),a
        ld a,b
        or c
        sub 1                   ; carry: they never came
        sbc a,a
        call verdict
        call newline

; the serial unit: a byte as the cassette's tones at 1200 baud
        ld hl,t_serial
        call print
        ld hl,319
        ld a,l
        out (P_COUNT),a
        ld a,h
        out (P_COUNT+1),a
        ld a,$C9
        out (P_CTL),a
        ld a,$84
        out (P_SIO),a
        ld a,$04
        out (P_STB),a
        ld a,$11
        out (P_SIO),a
        ld a,$55
        out (P_DATA),a
        ld a,$08
        out (P_STB),a
        in a,(P_SIO)
        and $04
        ld c,a                  ; not empty yet
        ld hl,$1000
.leave: dec hl
        ld a,h
        or l
        jr nz,.leave
        in a,(P_SIO)
        and $05
        xor $05
        or c
        call verdict
        xor a
        out (P_CTL),a
        out (P_SIO),a

; the printer
        ld hl,t_title
.paper: ld a,(hl)
        or a
        jr z,.printed
        ld c,a
        ld b,8
.bit:   ld a,$20
        rr c
        jr nc,.low
        xor a
.low:   out (P_CTL),a
        ld a,$20
        out (P_STB),a
        djnz .bit
        ld a,$40
        out (P_STB),a
        inc hl
        jr .paper
.printed:
        ld hl,t_done
        call print
        call newline
        ld a,$2D
        call sub
        ld a,$3B                ; the keyboard on
        call sub

.idle:  ei
        halt
        ld a,(EVENT)
        cp $04
        jr z,.off
        ld a,(LASTKEY)
        or a
        jr z,.idle
        ld c,a
        xor a
        ld (LASTKEY),a
        ld a,c
        call hex
        jr .idle
.off:   ld a,$23
        call sub
        jr $

; ---- the interrupts
; a byte from the T6834: what it is, is in bits 6 and 7 of the mode
irq_a:  push af
        push hl
        in a,(P_MODE)
        and $C0
        jr z,.key
        rla
        in a,(P_SUB)
        jr c,.event
        ld hl,(REPLIES)
        ld h,0
        push de
        ld de,REPLY
        add hl,de
        pop de
        ld (hl),a
        ld hl,REPLIES
        inc (hl)
        jr .taken
.event: ld (EVENT),a
        jr .taken
.key:   in a,(P_SUB)
        ld (LASTKEY),a
        ld hl,KEYS
        inc (hl)
.taken: ld a,$01
        out (P_STB),a
        pop hl
        pop af
        ei
        ret

irq_b:  push af
        push hl
        ld hl,(TICKS)
        inc hl
        ld (TICKS),hl
        ld a,$10
        out (P_STB),a
        pop hl
        pop af
        ei
        ret

; ---- a byte to the T6834
sub:    push af
.wait:  in a,(P_COUNT)
        and $02
        jr z,.wait
        pop af
        out (P_SUB),a
        ld a,$02
        out (P_STB),a
        ret

; ---- the last byte of a command, and B replies
ask:    push af
        xor a
        ld (REPLIES),a
        pop af
        call sub
.wait:  ld a,(REPLIES)
        cp b
        jr c,.wait
        ret

; ---- text
print:  ld a,(hl)
        or a
        ret z
        call putc
        inc hl
        jr print

putc:   push hl
        push bc
        ld c,a
        ld hl,(PLACE)
        ld (hl),c
        inc hl
        ld (PLACE),hl
        ld a,$24                ; a character at a place
        call sub
        ld a,(COLUMN)
        call sub
        ld a,(ROW)
        call sub
        ld a,c
        call sub
        ld hl,COLUMN
        inc (hl)
        ld a,(hl)
        cp 20
        call z,newline
        pop bc
        pop hl
        ret

; the next line, for which the display goes up once it is full
newline:
        push hl
        push de
        ld hl,(PLACE)
        ld a,(COLUMN)
        ld e,a
        ld a,20
        sub e
        ld e,a
        ld d,0
        add hl,de
        ld (PLACE),hl
        xor a
        ld (COLUMN),a
        ld hl,ROW
        ld a,(hl)
        cp 3
        jr z,.full
        inc (hl)
        jr .done
.full:  ld a,$08
        call sub
.done:  pop de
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

dots:   db $14,0,31,119,31      ; a line, and a circle
        db $15,110,10,8
dots_end:

t_title: db "VITRINE TEST - X-07",0
t_ram:  db "RAM TO ",0
t_clock: db "TIME ",0
t_sub:  db "SUB ",0
t_dots: db " DOTS ",0
t_ticks: db "TICKS ",0
t_serial: db "SERIAL ",0
t_done: db " DONE",0
t_good: db "GOOD",0
t_fault: db "FAULT",0
