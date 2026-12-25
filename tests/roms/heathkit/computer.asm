; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The test of the Heathkit computers, which each monitor's file includes. Its words go to the terminal (h19.asm):
;   the RAM from $2000 up, as far as it goes, and that at 0 when it is let through under the ROM
;   PANEL   the front panel's nine digits, its lamps, beeper and keys, and its clock's interrupt
;   DISKS   the controller's ROM, its 1K of RAM and that RAM's lock, and the first drive's track 0 switch
;   TAPE    how long the cassette's interface takes for a character
;   USART   the serial line is an 8251's, not an 8250's
;   loops counted between two of the clock's interrupts, 2 ms apart: the processor's speed
;   the single-step interrupt
;   and then each key's code as the terminal sends it, and P with what the panel gives for its own
; Only the 8080's instructions are used.
DISK    equ $7C
SERIAL  equ $E8                 ; the 8250
CONTROL equ $F0                 ; the front panel
SEGMENT equ $F1
GENERAL equ $F2
CASSETTE equ $F8                ; an 8251
CONSOLE equ $FA                 ; the other 8251
CLOCK   equ $02                 ; at GENERAL, without a front panel
STEP    equ $01
RAMAT0  equ $20
; the front panel's control: stepping off, its lamp on, clock on, beeper off, with a digit's number below
QUIET   equ $D0

RAM_FIRST equ $20
RAM_END equ 0
VARS    equ $2000
TICKS   equ VARS                ; the clock's interrupts
STEPS   equ VARS+1
DIGIT   equ VARS+2              ; the one lit last
BASE    equ VARS+3              ; for CONTROL
KEY     equ VARS+4
HAVEKEY equ VARS+5
HELD    equ VARS+6              ; what the panel's keys gave last
DIGITS  equ VARS+7              ; nine digits' segments
STACK   equ VARS+$100
SPARE   equ $3000               ; where a few instructions are copied to

        org $0000
        di
        jp start
        org $0008               ; the 2 ms clock
        jp clock
        org $0010               ; a single step
        jp step
        org $0018               ; the serial line
        push af
        jp console

clock:  push af
        push hl
        ld hl,TICKS
        inc (hl)
        ld a,PANEL
        or a
        jp nz,.panel
        ld a,CLOCK
        out (GENERAL),a         ; which ends the interrupt
        jp .done
.panel: ld hl,DIGIT
        ld a,(hl)
        inc a
        cp 10
        jp c,.digit
        ld a,1
.digit: ld (hl),a
        push af
        inc hl                  ; BASE
        or (hl)
        out (CONTROL),a         ; which ends it too
        pop af
        add a,lo(DIGITS)-1
        ld l,a
        ld a,(hl)
        out (SEGMENT),a
.done:  pop hl
        pop af
        ei
        ret

step:   push af
        ld a,(STEPS)
        inc a
        ld (STEPS),a
        call plain
        pop af
        ei
        ret

console:
        call take
        ld (KEY),a
        ld a,1
        ld (HAVEKEY),a
        pop af
        ei
        ret

; ---- memory ----
start:
; the 8251 first, for the terminal may be ready before the memory is tested, and it holds the character that says so
        ld a,USART
        or a
        jp z,.tested
        out (CONSOLE+1),a       ; whatever it was waiting for: three characters and a reset
        out (CONSOLE+1),a
        out (CONSOLE+1),a
        ld a,$40
        out (CONSOLE+1),a
        ld a,$4E                ; eight bits, one stop bit, sixteen clocks to a bit
        out (CONSOLE+1),a
        ld a,$37
        out (CONSOLE+1),a
.tested:
        include "../common/ram8080.asm"
found:
        ld sp,STACK
        push bc
        ld hl,VARS
        ld b,7
.zero:  ld (hl),0
        inc hl
        dec b
        jp nz,.zero
        ld de,segments
        ld b,9
.digits: ld a,(de)
        inc de
        ld (hl),a
        inc hl
        dec b
        jp nz,.digits
        ld a,QUIET
        ld (BASE),a

; ---- the serial line, at the speed the switches say ----
        ld a,USART
        or a
        jp nz,.open
        ld a,$83
        out (SERIAL+3),a
        in a,(GENERAL)
        and $40
        ld a,6
        jp nz,.fast
        ld a,12
.fast:  out (SERIAL),a
        xor a
        out (SERIAL+1),a
        ld a,3
        out (SERIAL+3),a
        out (SERIAL+4),a
        xor a
        out (SERIAL+1),a
.open:  call waiting            ; until the terminal is there
        jp z,.open
        call take
        cp $11
        jp nz,.open

        ld hl,t_title
        call print
        ld hl,t_ram
        call print
        pop bc
        ld h,b                  ; the last address of the RAM
        ld l,0
        dec hl
        call hex4
        call space
        ld a,c
        or a
        call verdict

; ---- the RAM at 0, which a routine in RAM looks at ----
        ld hl,under
        ld de,SPARE
        ld b,underend-under
.copy:  ld a,(hl)
        ld (de),a
        inc hl
        inc de
        dec b
        jp nz,.copy
        call SPARE
        ld hl,t_at0
        call print
        ld a,b
        cp $5A
        jp nz,.not0
        ld a,c
        cp $A5
        jp nz,.not0
        ld a,(0)                ; and the ROM is back
        cp $F3
        call verdict
        jp .was0
.not0:  ld hl,t_none
        call print
.was0:

; ---- the disk's ROM, RAM and first drive ----
        ld a,DISKS
        or a
        jp z,nodisks
        ld hl,t_rom
        call print
        ld a,($1800)
        cp 'V'
        jp nz,.rom
        ld a,($1FFF)
        cp 'H'
.rom:   call verdict
        ld hl,t_diskram
        call print
        ld a,$80
        out (DISK+3),a
        ld hl,$1400
        ld c,0
.fill:  ld a,l
        xor h
        ld (hl),a
        inc hl
        ld a,h
        cp $18
        jp nz,.fill
        xor a
        out (DISK+3),a          ; locked, and so nothing here changes it
        ld hl,$1400
.check: ld a,l
        xor h
        ld b,a
        cpl
        ld (hl),a
        ld a,b
        cp (hl)
        jp z,.good
        ld c,1
.good:  inc hl
        ld a,h
        cp $18
        jp nz,.check
        ld a,c
        or a
        call verdict
        ld hl,t_drive           ; on track 0, a step in, a step out again
        call print
        ld a,$12
        call drive
        ld a,$72
        call drive
        ld a,$32
        call drive
        ld a,$52
        call drive
        xor a
        out (DISK+3),a
nodisks:

; ---- the clock and the processor ----
        call plain
        ei
        ld hl,TICKS
        ld a,(hl)
.sync:  cp (hl)
        jp z,.sync
        ld a,(hl)
        ld bc,0
.loops: inc bc
        cp (hl)
        jp z,.loops
        di
        ld hl,t_loops
        call print
        ld h,b
        ld l,c
        call hex4

; ---- one instruction and an interrupt ----
        ld a,PANEL
        or a
        jp z,.general
        ld a,QUIET&$EF
        out (CONTROL),a
        jp .steps
.general: ld a,CLOCK|STEP
        out (GENERAL),a
.steps: ei
        nop
        nop
        nop
        nop
        di
        call plain
        ld hl,t_step
        call print
        ld a,(STEPS)
        cp 1
        call verdict

; ---- a character on its way to the tape: 300 baud ----
        ld a,TAPE
        or a
        jp z,.notape
        xor a
        out (CASSETTE+1),a
        out (CASSETTE+1),a
        out (CASSETTE+1),a
        ld a,$40
        out (CASSETTE+1),a
        ld a,$4E
        out (CASSETTE+1),a
        ld a,$01
        out (CASSETTE+1),a
        ld a,$55
        out (CASSETTE),a
        ld hl,0
.sending: inc hl
        in a,(CASSETTE+1)
        and 4                   ; nothing left to send
        jp z,.sending
        push hl
        ld hl,t_tape
        call print
        pop hl
        call hex4
.notape:

; ---- the panel's beeper, or else the terminal's bell ----
        ei
        ld a,PANEL
        or a
        jp z,.bell
        ld a,QUIET&$7F
        ld (BASE),a
        ld a,(TICKS)
        add a,100               ; a fifth of a second
        ld hl,TICKS
.beep:  cp (hl)
        jp nz,.beep
        ld a,QUIET
        ld (BASE),a
.bell:  ld a,7
        call putc
        ld hl,t_done
        call print

; ---- the keys, for ever ----
        ld a,USART
        or a
        jp nz,keys
        ld a,1                  ; the 8250 interrupts for each character
        out (SERIAL+1),a
keys:   ld hl,HAVEKEY
        ld a,(hl)
        or a
        jp z,.panel
        ld (hl),0
        ld a,(KEY)
        call hex
        call space
.panel: ld a,PANEL
        or a
        jp z,keys
        in a,(CONTROL)
        ld hl,HELD
        cp (hl)
        jp z,keys
        ld (hl),a
        ld (DIGITS+8),a         ; and as it is on the last digit
        cp $FF
        jp z,keys
        push af
        ld a,'P'
        call putc
        pop af
        call hex
        call space
        jp keys

; ---- the parts used above ----
; the clock on, no stepping and no interrupt left from either
plain:  ld a,CLOCK
        out (GENERAL),a
        ld a,PANEL              ; where there is none, touching it calls the monitor
        or a
        ret z
        ld a,QUIET
        out (CONTROL),a
        ret

; This one is copied to SPARE, so it has no address of its own in it: B and C are what the RAM at 0 kept.
under:  ld a,RAMAT0
        out (GENERAL),a
        ld hl,$0100
        ld (hl),$5A
        ld b,(hl)
        ld (hl),$A5
        ld c,(hl)
        xor a
        out (GENERAL),a
        ret
underend:

; A to the drives, and what they answer
drive:  out (DISK+3),a
        in a,(DISK+3)
        call hex
space:  ld a,' '

; A to the terminal
putc:   push af
        ld a,USART
        or a
        jp nz,.usart
.uart:  in a,(SERIAL+5)
        and $20
        jp z,.uart
        pop af
        out (SERIAL),a
        ret
.usart: in a,(CONSOLE+1)
        and 1
        jp z,.usart
        pop af
        out (CONSOLE),a
        ret

; Z clear when a character has come
waiting:
        ld a,USART
        or a
        jp nz,.usart
        in a,(SERIAL+5)
        and 1
        ret
.usart: in a,(CONSOLE+1)
        and 2
        ret

; that character
take:   ld a,USART
        or a
        jp nz,.usart
        in a,(SERIAL)
        ret
.usart: in a,(CONSOLE)
        ret

        include "../common/text8080.asm"

; 1 to 9, and a point: a 0 lights a segment
segments: db $F3,$C8,$E0,$B2,$A4,$84,$F1,$80,$20
t_ram:  db 13,10,"RAM TO ",0
t_at0:  db 13,10,"RAM AT 0 ",0
t_none: db "NONE",0
t_rom:  db 13,10,"DISK ROM ",0
t_diskram: db 13,10,"DISK RAM ",0
t_drive: db 13,10,"DRIVE ",0
t_loops: db 13,10,"LOOPS A TICK ",0
t_step: db 13,10,"STEP ",0
t_tape: db 13,10,"TAPE ",0
t_done: db 13,10,"DONE",13,10,0
