; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Proteus, the server of the Polys: 4K at $F000. It tests its memory and looks for its disk
; controller, and then says over the network how that went, again and again.

        cpu 6809
RAMSTART equ 0
RAMEND  equ $E000
DISK    equ $E018
TIMER   equ $E020
NETWORK equ $E030               ; its registers lie two apart

        org $F000
        bra start
        db 0,0                  ; the serial number
start:  orcc #$50
        include "../common/ram6809.asm"
        lds #$0400
        ldx #0
        lda #$C1                ; both halves of the network's chip off, and its registers 3 and 4: eight bits a byte
        sta NETWORK
        clr NETWORK+2
        lda #$1E
        sta NETWORK+6
        clr TIMER+1             ; the third timer is the network's clock
        lda #$82
        sta TIMER
        ldd #11
        std TIMER+6
        lda #1
        sta TIMER+1
        clr TIMER
        lda #$40                ; it only sends
        sta NETWORK
        lda #$80
        sta NETWORK+2

        ldu #t_disk_good
        lda #$5A
        sta DISK+1
        mul
        mul
        lda DISK+1
        cmpa #$5A
        beq .send
        ldu #t_disk_fault
.send:  lda #1                  ; the first byte is an address
        bsr send
        ldx #t_ram_good
        cmpy #0
        beq .words
        ldx #t_ram_fault
.words: bsr text
        tfr u,x
        bsr text
        clra
        ldb #$40
.last:  bitb NETWORK
        beq .last
        sta NETWORK+6
        ldx #0
.pause: leax 1,x
        cmpx #2000
        bne .pause
        bra .send

text:   lda ,x+
        beq end
        bsr send
        bra text
send:   ldb #$40
.wait:  bitb NETWORK
        beq .wait
        sta NETWORK+4
end:    rts

t_ram_good: db "RAM GOOD",0
t_ram_fault: db "RAM FAULT",0
t_disk_good: db " DISK GOOD",0
t_disk_fault: db " DISK FAULT",0
none:   rti

        org $FFF0
        dwbe none,none,none,none,none,none,none,start
