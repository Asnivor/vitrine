; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The hard disk card's firmware, for slot 7: it starts the first disk, and is ProDOS's driver for both (ProDOS 8 Technical
; Reference Manual, 6.3). Our own. After a change:
;   python tools/testrom/asm.py src/devices/bus/apple2/block_card/firmware.asm firmware.bin --size 256
; and put the bytes in firmware.h.

        cpu 6502

; ProDOS's request to a driver
command equ $42                 ; 0 status, 1 read, 2 write, 3 format
unit    equ $43                 ; bit 7 for the second disk, the slot in bits 4 to 6
buffer  equ $44
block   equ $46

; the card's ports
run     equ $c0f0               ; write: do the command; read: how it went, 0 or ProDOS's error
drive   equ $c0f2
number  equ $c0f3
data    equ $c0f5               ; the block's 512 bytes one after the other
blocks  equ $c0f6               ; the disk's size

        org $c700
        ldx #$20                ; the ROMs and ProDOS know a disk card by bytes 1, 3, 5 and 7
        ldy #$00
        lda #$03
        lda #$3c
        lda #$01                ; block 0 to $0800
        sta command
        lda #$70
        sta unit
        lda #$08
        sty buffer
        sta buffer+1
        sty block
        sty block+1
        jsr driver
        bcs none
        lda $0801               ; a disk that starts has a program there
        beq none
        ldx #$70
        jmp $0801
none:   jmp $faba               ; the ROM's search goes on with the next slot

driver: lda unit
        sta drive
        lda block
        sta number
        lda block+1
        sta number+1
        lda command
        sta run
        beq status
        lda run
        bne failed
        ldx command
        dex
        beq read
        dex
        bne done                ; there is nothing to do to format it

        ldx #2                  ; write
        ldy #0
.loop:  lda (buffer),y
        sta data
        iny
        bne .loop
        inc buffer+1
        dex
        bne .loop
        beq both

read:   ldx #2
        ldy #0
.loop:  lda data
        sta (buffer),y
        iny
        bne .loop
        inc buffer+1
        dex
        bne .loop
both:   dec buffer+1
        dec buffer+1
        lda run                 ; a write has happened by now
        bne failed
done:   lda #0
        clc
        rts

status: ldx blocks
        ldy blocks+1
        lda run
        beq done
failed: sec
        rts

        ds $c7fc-$
        dw 0                    ; its size is asked for
        db $17                  ; two disks, which can be asked, read and written
        db lo(driver)
