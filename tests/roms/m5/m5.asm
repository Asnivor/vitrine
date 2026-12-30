; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Sord M5, 8K. It tests the RAM, that of a module and what a module has behind the ROM, and
; the picture's memory; shows the sixteen colours, sprites and each of the picture's modes; counts loops in a frame, and
; the interrupts of the picture and of a timer, both by the CTC; talks to the FD-5's own processor (fd5.asm); plays the
; sound chip; sends a line to a printer; and shows every key.
        cpu z80
CTC     equ $00
CTC_PICTURE equ CTC+3           ; the channel that the picture's interrupt triggers
CTC_TIMER equ CTC
CTC_SLOW equ CTC+1
CTC_COUNTER equ CTC+2           ; an eighth of the processor's clock
VIDEO   equ $10
VIDEOC  equ $11
SOUND   equ $20
KEYS    equ $30
PRINTER equ $40
CONTROL equ $50                 ; 1 the tape's output and the printer's strobe, 2 the motor
LINK    equ $70                 ; the 8255 between the M5 and the FD-5
VARS    equ $7000
TIMES   equ VARS+12
REPORT  equ $7100
VECTORS equ $7E00
STACK   equ $7E00
LOW_RUN equ $7C00
LOW_END equ $20
LOW_PORT equ $6C
LOW_RAM equ 1
LOW_ROM equ 0
KEYROW  equ 16
KEYLINES equ 8

        org 0
        di
        ld d,$70
        ld c,$10
        ld ix,.done
        jp ram_test
.done:  ld sp,STACK
        ld a,e
        push af
        ld hl,REPORT
        ld (RPTR),hl
        call sn_quiet
        call vdp_memory
        push af
        call vdp_screen
        ld hl,t_title
        call print
        ld hl,$2000             ; a module with our own ROM in it is tested by that (module.asm)
        ld a,(hl)
        cp 'V'
        jr nz,.itself
        inc hl
        ld a,(hl)
        cp 'M'
        ld ix,print
        ld iy,hex
        jp z,$2002
.itself:
        pop bc
        pop af
        push bc
        or a
        call verdict
        ld hl,t_upper
        call print
        ld d,$80
        ld c,$80
        call module
        ld hl,t_middle
        call print
        ld d,$20
        ld c,$50
        call module
        ld hl,t_low
        call print
        ld hl,$2000             ; only the module with RAM there has some behind the ROM
        ld a,(hl)
        cpl
        ld (hl),a
        cp (hl)
        ld hl,t_none
        jr nz,.no_low
        call lowram
        ld a,c
        or a
        call verdict
        jr .video
.no_low: call print
.video: ld hl,t_video
        call print
        pop af
        call verdict
        call vdp_modes
        ld hl,t_loops
        call print
        call vdp_loops

        ld hl,t_interrupts
        call print
        call ctc_interrupts
        ld hl,t_counters
        call print
        call ctc_counters

        ld hl,t_disk
        call print
        call disk_unit

; ---- the printer, whose strobe is the tape's output ----
        ld hl,t_paper
.paper: ld a,(hl)
        inc hl
        or a
        jr z,.printed
        out (PRINTER),a
        ld a,1
        out (CONTROL),a
        dec a
        out (CONTROL),a
.busy:  in a,(CONTROL)
        and 2
        jr nz,.busy
        jr .paper
.printed:
        ld hl,t_sound
        call print
        call sn_play
        ld hl,t_done
        call print
.keys:  call keys_look
        jr .keys

; C pages from D, if there is RAM
module: ld h,d
        ld l,0
        ld a,(hl)
        cpl
        ld (hl),a
        cp (hl)
        ld hl,t_none
        jp nz,print
        ld ix,.done
        jp ram_test
.done:  ld a,e
        or a
        jp verdict

; ---- the FD-5: it answers each byte with one of its own ----
disk_unit:
        ld a,$C1                ; port A both ways with a handshake, B out
        out (LINK+3),a
        ld a,$40                ; its NMI at rest
        out (LINK+1),a
        in a,(LINK+2)
        inc a
        ld hl,t_none
        jp z,print
        ld b,0
.next:  ld hl,0                 ; it may still be testing its RAM
.wait:  in a,(LINK+2)
        bit 7,a                 ; high once the last byte was taken
        jr nz,.send
        dec hl
        ld a,h
        or l
        jr nz,.wait
.dead:  ld hl,t_silent
        jp print
.send:  ld a,b
        out (LINK),a
        ld de,20
        ld hl,0
.reply: in a,(LINK+2)
        bit 5,a                 ; high when there is a byte
        jr nz,.there
        dec hl
        ld a,h
        or l
        jr nz,.reply
        dec e
        jr nz,.reply
        jr .dead
.there: in a,(LINK)
        call hex
        inc b
        ld a,b
        cp 8
        jr nz,.next
        ret

pause:  ld b,8
        jp vdp_wait

sn_write:
        out (SOUND),a
        ret

read_line:
        push bc
        ld a,c
        add a,KEYS
        ld c,a
        in a,(c)
        pop bc
        ret

key_wanted: db $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF

t_title: db "VITRINE TEST ROM - M5",13,13,"RAM ",0
t_upper: db 13,"FROM 8000 ",0
t_middle: db ", FROM 2000 ",0
t_low:  db 13,"BEHIND THE ROM ",0
t_none: db "NONE",0
t_silent: db " SILENT",0
t_video: db 13,"PICTURE MEMORY ",0
t_loops: db 13,"LOOPS IN A FRAME ",0
t_interrupts: db 13,"INTERRUPTS IN 32 FRAMES ",0
t_counters: db 13,"CTC COUNTERS ",0
t_disk: db 13,"FD-5 ",0
t_sound: db 13,"SOUND ",0
t_done: db "DONE",13,0
t_paper: db "VITRINE",13,10,0

        include "../common/z80_ram_test.asm"
        include "../common/lowram.asm"
        include "../common/z80_report.asm"
        include "../common/z80_vdp_ports.asm"
        include "../common/z80_vdp.asm"
        include "../common/z80_ctc_vdp.asm"
        include "../common/z80_sn76489.asm"
        include "../common/font.asm"
