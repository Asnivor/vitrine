; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The ADAM's test ROMs: a disk drive's 6803, with its 4K. Both drives have this one, and a switch says which it is. The file
; that includes this one says what the serial port's clock is (RATED). It tests
; its 1K, which is written at one address and read at another; takes a byte from the WD2793 to it and one back, by an address
; that does both at once; writes and reads the chip's registers; goes to track 5 and back to 0. It answers with a bit for each
; that went wrong, how many interrupts came, the status and its port.
        cpu 6801
        org $F000
        db $D2
        include "../common/names6801.asm"
        include "device.asm"
FAULTY  equ LOCAL
CALLS   equ LOCAL+1
STATUS  equ LOCAL+2
AT      equ LOCAL+4
TO_RAM  equ $0400
STATE   equ $0800
FROM_RAM equ $1400
COMMAND equ $1800
TRACK_IN equ $2800
TRACK   equ $3800
SECTOR_IN equ $4800
SECTOR  equ $5800
DATA_IN equ $6800
TAKE    equ $6C00               ; from the chip and into the RAM
DATA    equ $7800
GIVE    equ $7C00               ; from the RAM and into the chip

begin:  clra
        staa FAULTY
        staa CALLS
        ldaa #$78               ; one side, the drive and its motor
        staa PORT1
        staa DIR1
        ldab PORT1
        ldaa #$83
        tstb
        bpl .first
        inca
.first: staa WHO
        ldx #TO_RAM
.fill:  jsr .value
        staa 0,x
        inx
        cpx #TO_RAM+$400
        bne .fill
        ldx #FROM_RAM
.check: jsr .value
        cmpa 0,x
        beq .good
        ldab #1
        stab FAULTY
.good:  inx
        cpx #FROM_RAM+$400
        bne .check
        ldaa #$5A
        staa DATA
        ldaa TAKE+7
        cmpa #$5A
        bne .bad
        cmpa FROM_RAM+7
        bne .bad
        ldaa #$C3
        staa TO_RAM+9
        ldaa GIVE+9
        ldaa DATA_IN
        cmpa #$C3
        beq .chip
.bad:   ldaa #2
        oraa FAULTY
        staa FAULTY
.chip:  ldaa #$36
        staa TRACK
        coma
        staa SECTOR
        ldaa TRACK_IN
        cmpa #$36
        bne .worse
        coma
        cmpa SECTOR_IN
        beq .move
.worse: ldaa #4
        oraa FAULTY
        staa FAULTY
.move:  ldaa #$08
        bsr .do
        ldaa #5
        staa DATA
        ldaa #$18
        bsr .do
        ldaa TRACK_IN
        cmpa #5
        beq .back
        ldaa #8
        oraa FAULTY
        staa FAULTY
.back:  ldaa #$08
        bsr .do
        staa STATUS
        clra                    ; the drive off
        staa PORT1
        rts
.value: stx AT                  ; the address's halves mixed, by what both places have in common
        ldaa AT
        anda #3
        asla
        asla
        asla
        eora AT+1
        rts
; the command A, up to its interrupt, and the status to A
.do:    ldab CALLS
        staa COMMAND
        ldx #$FFFF
.wait:  cmpb CALLS
        bne .done
        dex
        bne .wait
.done:  ldaa STATE
        anda #$FD               ; not the index hole's
        rts

called: inc CALLS
        rti

answer: ldaa FAULTY
        jsr send
        ldaa CALLS
        jsr send
        ldaa STATUS
        jsr send
        ldaa PORT1
        jmp send

        org $FFF0
        dwbe start,start,start,start,start,start,called,start
