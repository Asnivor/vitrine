; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the IMSAI 8080: 1920 bytes at $D800 in its monitor's place, which the machine shows at 0
; too. The terminal, whose program is the Heathkit's (heathkit/h19.asm), shows:
;   the RAM from 0 up, as far as it goes (it isn't looked for above $D7FF), once the ROM is gone from there
;   the ROM at 0 taken away and put back, and, with RAM as far as that, the ROM at $D800 taken away
;   the disk controller's answer to a read without a disk
;   loops counted while the serial board sends a character: the processor's speed
;   and then each key's code, and S with the switches A8 to A15 when they change
; The front panel's eight lamps for programs have a pattern first, and then the last key's code.
; Only the 8080's instructions are used.
        cpu z80
USART   equ $02                 ; an 8251: the data, then the control and status
ROMS    equ $F3
FIF     equ $FD
LAMPS   equ $FF                 ; read, the switches
NOTHERE equ $80                 ; to ROMS: no ROM at $D800
NOT0    equ $40                 ; and none at 0
RAM_FIRST equ $00
RAM_END equ $D8
STACK   equ $0200
SPARE   equ $0300               ; where a few instructions are copied to
ORDER   equ $0080               ; the controller's first descriptor

        org $D800
        di
        jp start
start:  ld a,NOT0
        out (ROMS),a
        ld a,$55                ; a lamp lights for a 0
        out (LAMPS),a
        include "../common/ram8080.asm"
found:  ld sp,STACK
        push bc
        ld a,1                  ; whatever it was waiting for: three characters and a reset
        out (USART+1),a
        out (USART+1),a
        out (USART+1),a
        ld a,$40
        out (USART+1),a
        ld a,$4E                ; eight bits, one stop bit, sixteen clocks to a bit
        out (USART+1),a
        ld a,$37
        out (USART+1),a
        in a,(USART)            ; nothing from before counts
        ld hl,t_title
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

; ---- the ROM's two places ----
        ld hl,t_at0
        call print
        ld a,$A6
        ld (1),a
        xor a
        out (ROMS),a
        ld a,(1)
        ld b,a
        ld (1),a                ; a ROM doesn't take it
        ld a,NOT0
        out (ROMS),a
        ld a,($D801)
        cp b
        jp nz,.at0
        ld a,(1)
        cp $A6
.at0:   call verdict

        ld hl,t_under
        call print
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
        ld a,b
        cp $5A
        jp nz,.none
        ld a,c
        cp $A5
        call verdict
        jp .disk
.none:  ld hl,t_none
        call print

; ---- the disk controller, which reads its orders from memory ----
.disk:  ld hl,ORDER
        ld (hl),$21             ; read with the first drive
        inc hl
        ld (hl),0               ; the answer comes here
        inc hl
        ld (hl),0
        inc hl
        ld (hl),0               ; track 0
        inc hl
        ld (hl),1               ; sector 1
        inc hl
        ld (hl),$00             ; to $0400
        inc hl
        ld (hl),$04
        ld a,$10                ; where the first descriptor is
        out (FIF),a
        ld a,lo(ORDER)
        out (FIF),a
        ld a,hi(ORDER)
        out (FIF),a
        xor a                   ; carry it out
        out (FIF),a
        ld bc,0                 ; for a while at most
.busy:  dec bc
        ld a,b
        or c
        jp z,.answer
        ld a,(ORDER+1)
        or a
        jp z,.busy
.answer: ld hl,t_disk
        call print
        ld a,(ORDER+1)
        call hex

; Two characters fill the board; the count is of how long it takes for the first of them to leave.
        ld hl,t_loops
        call print
        call space
        ld bc,0
.loops: inc bc
        in a,(USART+1)
        and 1
        jp z,.loops
        ld h,b
        ld l,c
        call hex4
        ld hl,t_done
        call print

        ld b,0                  ; the switches as they were last
keys:   in a,(LAMPS)
        cp b
        jp z,.same
        ld b,a
        ld a,'S'
        call putc
        ld a,b
        call hex
        call space
.same:  in a,(USART+1)
        and 2
        jp z,keys
        in a,(USART)
        call hex
        call space
        cpl
        out (LAMPS),a
        jp keys

; This one is copied to SPARE, so it has no address of its own in it: B and C are what the RAM under the ROM kept.
under:  ld a,NOT0|NOTHERE
        out (ROMS),a
        ld hl,$D900
        ld (hl),$5A
        ld b,(hl)
        ld (hl),$A5
        ld c,(hl)
        ld a,NOT0
        out (ROMS),a
        ret
underend:

space:  push af
        ld a,' '
        call putc
        pop af
        ret
; A to the terminal
putc:   push af
.wait:  in a,(USART+1)
        and 1
        jp z,.wait
        pop af
        out (USART),a
        ret

        include "../common/text8080.asm"

t_title: db "VITRINE TEST ROM - IMSAI 8080",13,10,"RAM TO ",0
t_at0:  db 13,10,"ROM AT 0 ",0
t_under: db 13,10,"RAM UNDER THE ROM ",0
t_none: db "NONE",0
t_disk: db 13,10,"DISK ANSWER ",0
t_loops: db 13,10,"LOOPS A CHARACTER ",0
t_done: db 7,13,10,"DONE",13,10,0
