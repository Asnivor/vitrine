; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the RC2014: 8K in the ROM module's place. It finds which serial chip the machine has
; (68B50 ACIA or Z80 SIO/2) and prints through it, tests the RAM, pages the ROM out and back (or the Zed's RAM banks),
; tries the CompactFlash card, the TMS9918A card, the sound card, the digital I/O module and the DS1302 clock, and
; finally takes a key from the terminal through an interrupt. Each line is left in the RAM at $E000 as text.
        cpu z80
SERCTL  equ $80
SERDAT  equ $81
CFB     equ $10
DIO     equ $00
VDPC    equ $99
AYR     equ $D8
AYD     equ $D0
RTCB    equ $C0
TEXT    equ $E000
VARS    equ $F000
CURSOR  equ VARS
IS_SIO  equ VARS+2
RXCHAR  equ VARS+3
RXFLAG  equ VARS+4
PAGES   equ VARS+5
CFMARK  equ VARS+6
CFRD    equ VARS+7
DIOVAL  equ VARS+8
RTCVAL  equ VARS+9
CFBUF   equ $D000
RAMPG   equ $DF00
STACK   equ $FF00

        org $0000
        jp start
        org $0038
        jp keyint

        org $0060
start:  di
        ld sp,STACK
; the Zed: the RAM's banks 2 and 3 in the upper 32K; the other models ignore these ports. First, since until the
; paging is on the Zed's RAM is behind the flash and takes no writes.
        ld a,$22
        out ($7A),a
        ld a,$23
        out ($7B),a
        ld a,1
        out ($7C),a
        ld hl,VARS
        ld de,VARS+1
        ld bc,$003F
        ld (hl),0
        ldir
        ld hl,TEXT
        ld de,TEXT+1
        ld bc,$07FF
        ld (hl),' '
        ldir
        ld hl,TEXT
        ld (CURSOR),hl
; which serial chip? the ACIA's status after power-on is TDRE alone
        in a,(SERCTL)
        cp $02
        jr nz,.sio
        ld a,3
        out (SERCTL),a
        ld a,$16
        out (SERCTL),a
        xor a
        ld (IS_SIO),a
        jr .serdone
.sio:   ld a,0
        out (SERCTL),a
        ld a,4
        out (SERCTL),a
        ld a,$C4
        out (SERCTL),a
        ld a,5
        out (SERCTL),a
        ld a,$EA
        out (SERCTL),a
        ld a,3
        out (SERCTL),a
        ld a,$C1
        out (SERCTL),a
        ld a,1
        out (SERCTL),a
        xor a
        out (SERCTL),a
        ld a,1
        ld (IS_SIO),a
.serdone:
        ld hl,t_title
        call print
; ---- RAM: 8000-DEFF ----
        ld hl,$8000
        ld de,$5F00
        exx
        ld hl,$8000
        ld de,$5F00
        ld ix,.ramdone
        jp ramtest
.ramdone:
        ld hl,t_ram
        call print
        call verdict
; ---- paging: copied to the RAM at DF00 ----
        ld hl,pagecode
        ld de,RAMPG
        ld bc,pageend-pagecode
        ldir
        call RAMPG
        ld a,(PAGES)
        cp $5A
        jr nz,.nopage
        ld hl,t_pageok
        jr .pageprint
.nopage:
        ld hl,t_pagenone
.pageprint:
        call print
; ---- digital I/O ----
        in a,(DIO)
        ld (DIOVAL),a
        ld a,$A5
        out (DIO),a
        ld hl,t_dio
        call print
        ld a,(DIOVAL)
        call hex
; ---- CompactFlash ----
        call cf_test
; ---- TMS9918A ----
        call vdp_test
; ---- sound card ----
        call ay_test
; ---- the clock ----
        call rtc_test
; ---- the keyboard, through an interrupt ----
        call key_test
        ld hl,t_done
        call print
.hang:  jr .hang

; ---- the interrupt handler (IM1: RST 38) ----
keyint: push af
        push hl
        in a,(SERCTL)
        in a,(SERDAT)
        ld (RXCHAR),a
        ld a,1
        ld (RXFLAG),a
        pop hl
        pop af
        ei
        reti

; ---- the paging routine, at home in the RAM ----
pagecode:
        ld a,$38
        out ($38),a       ; the Pro and the Mini CP/M: the ROM out
        ld a,$20
        out ($78),a       ; the Zed: RAM bank 0 in the first window
        ld a,$5A
        ld ($0123),a
        ld a,$A5
        ld ($0124),a
        xor a
        ld a,($0123)
        cp $5A
        jr nz,.no
        ld a,($0124)
        cp $A5
        jr nz,.no
        ld a,$5A
        jr .store
.no:    xor a
.store: ld (PAGES),a
        ld a,$30
        out ($30),a       ; the ROM back
        xor a
        out ($78),a       ; the flash back in the first window
        ret
pageend:

; ---- the CompactFlash card ----
cf_test:
        in a,(CFB+7)
        cp $FF
        jp z,.none        ; no card module on this machine
        ld a,1
        out (CFB+1),a     ; 8-bit transfers
        ld a,$EF
        out (CFB+7),a
        ld a,$EC          ; IDENTIFY DEVICE
        out (CFB+7),a
        call cf_wait
        jp c,.none
        ld hl,CFBUF
        ld bc,512
        call cf_read
        ld a,(CFBUF)
        ld (CFMARK),a
        ld hl,t_cfid
        call print
        ld a,(CFMARK)
        call hex
        ; read sector 0
        ld a,1
        out (CFB+2),a
        xor a
        out (CFB+3),a
        out (CFB+4),a
        out (CFB+5),a
        ld a,$E0
        out (CFB+6),a
        ld a,$20
        out (CFB+7),a
        call cf_wait
        jp c,.none
        ld hl,CFBUF
        ld bc,512
        call cf_read
        ld a,(CFBUF)
        ld (CFRD),a
        ld hl,t_cfrd
        call print
        ld a,(CFRD)
        call hex
        ; write sector 2 with a byte 5A, then read it back
        ld a,1
        out (CFB+2),a
        ld a,2
        out (CFB+3),a
        xor a
        out (CFB+4),a
        out (CFB+5),a
        ld a,$E0
        out (CFB+6),a
        ld a,$30
        out (CFB+7),a
        call cf_wait
        jp c,.none
        ld b,2
.wr:    ld a,$5A
        out (CFB),a
        dec c
        jr nz,.wr
        djnz .wr
.wait:  in a,(CFB+7)
        bit 3,a
        jr nz,.wait       ; DRQ still: the buffer is taking the sector
        bit 0,a
        jr nz,.none
        ld a,1
        out (CFB+2),a
        ld a,2
        out (CFB+3),a
        xor a
        out (CFB+4),a
        out (CFB+5),a
        ld a,$E0
        out (CFB+6),a
        ld a,$20
        out (CFB+7),a
        call cf_wait
        jp c,.none
        ld hl,CFBUF
        ld bc,512
        call cf_read
        ld hl,t_cfwr
        call print
        ld a,(CFBUF)
        call hex
        ret
.none:  ld hl,t_cfnone
        jp print

; waits for DRQ: carry set on error or too long
cf_wait:
        ld de,$0800
.w:     in a,(CFB+7)
        bit 3,a
        jr z,.no_drq
        or a              ; carry clear: the card is ready
        ret
.no_drq:
        bit 0,a
        jr z,.again
        scf
        ret
.again: dec de
        ld a,d
        or e
        jr nz,.w
        scf
        ret

cf_read:
        in a,(CFB)
        ld (hl),a
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,cf_read
        ret

; ---- the TMS9918A card, at the MSX's ports ----
vdp_test:
        ld hl,vdpinit
        ld b,3
.l:     ld a,(hl)
        inc hl
        out (VDPC),a
        ld a,(hl)
        inc hl
        or $80
        out (VDPC),a
        djnz .l
        ld de,$0800
.wait:  in a,(VDPC)
        cp $FF
        jr z,.none
        bit 7,a
        jr nz,.ok
        dec de
        ld a,d
        or e
        jr nz,.wait
.none:  ld hl,t_vdpnone
        jp print
.ok:    ld hl,t_vdpok
        jp print
vdpinit:
        db 0,0
        db $40,1
        db 4,7

; ---- the sound card: a tone on channel A ----
ay_test:
        ld hl,aysetup
        ld b,aysetupend-aysetup
.l:     ld a,(hl)
        inc hl
        out (AYR),a
        ld a,(hl)
        inc hl
        out (AYD),a
        djnz .l
        ret
aysetup:
        db 0,0
        db 1,$01
        db 7,$38
        db 8,$0A
aysetupend:

; ---- the DS1302 clock: read the seconds register ----
rtc_test:
        ld hl,t_rtc
        call print
        ld a,$10
        out (RTCB),a      ; CE high
        ld b,8
        ld c,$81
.send:  ld a,c
        and 1
        jr nz,.one
        ld a,$10
        out (RTCB),a
        ld a,$50
        out (RTCB),a
        ld a,$10
        out (RTCB),a
        jr .next
.one:   ld a,$90
        out (RTCB),a
        ld a,$D0
        out (RTCB),a
        ld a,$90
        out (RTCB),a
.next:  srl c
        djnz .send
        ld d,0
        ld e,1
        ld b,8
.rb:    in a,(RTCB)
        and 1
        jr z,.rb0
        ld a,d
        or e
        ld d,a
.rb0:   ld a,$70
        out (RTCB),a      ; SCLK high, the data line let go
        ld a,$30
        out (RTCB),a      ; SCLK low: the chip puts out the next bit
        sla e
        djnz .rb
        xor a
        out (RTCB),a      ; CE low
        ld a,d
        and $7F
        ld (RTCVAL),a
        call hex
        ret

; ---- the keyboard: enable receive interrupts and wait for one ----
key_test:
        ld hl,t_key
        call print
        ld a,(IS_SIO)
        or a
        jr nz,.sio
        ld a,$96
        out (SERCTL),a    ; the ACIA's receive interrupt on, RTS low
        jr .ready
.sio:   ld a,1
        out (SERCTL),a
        ld a,$10
        out (SERCTL),a    ; the SIO's receive interrupt on every character
        xor a
        out (SERCTL),a
.ready: im 1
        ei
.wait:  ld a,(RXFLAG)
        or a
        jr z,.wait
        di
        ld a,(RXCHAR)
        call hex
        ret

; ---- to the terminal and the text in the RAM ----
putc:   push af
        push hl
        ld hl,(CURSOR)
        cp 10
        jr z,.nl
        ld (hl),a
        inc hl
        ld (CURSOR),hl
        pop hl
        pop af
        jp sendchar
.nl:    ld (hl),' '
        inc hl
        ld (CURSOR),hl
        pop hl
        pop af
        ld a,13
        call sendchar
        ld a,10
        jp sendchar

sendchar:
        push af
        ld a,(IS_SIO)
        or a
        jr nz,.wsio
.wacia: in a,(SERCTL)
        and 2
        jr z,.wacia
        jr .send
.wsio:  in a,(SERCTL)
        and 4
        jr z,.wsio
.send:  pop af
        out (SERDAT),a
        ret

        include "../common/z80_print.asm"
        include "../common/z80_ram.asm"

t_title:   db 10,"TEST ROM - RC2014",10,0
t_ram:     db "RAM ",0
t_pageok:  db 10,"PAGING OK",10,0
t_pagenone: db 10,"PAGING NONE",10,0
t_dio:     db 10,"DIO ",0
t_cfid:    db 10,"CF ID ",0
t_cfrd:    db " CF RD ",0
t_cfwr:    db " CF WR ",0
t_cfnone:  db 10,"CF NONE",10,0
t_vdpok:   db 10,"VDP OK",10,0
t_vdpnone: db 10,"VDP NONE",10,0
t_rtc:     db 10,"RTC ",0
t_key:     db 10,"KEY ",0
t_done:    db 10,"DONE",10,0
        ds $1000-$,0
