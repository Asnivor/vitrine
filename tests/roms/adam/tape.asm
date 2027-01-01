; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The ADAM's test ROMs: the tape drives' 6801. It tests its 1K and answers with that and its inputs.
        cpu 6801
        include "../common/names6801.asm"
RATED   equ $04                 ; a sixteenth of the clock
        include "device.asm"
FAULTY  equ LOCAL
BUFFER  equ $0400

begin:  ldaa #$82
        staa WHO
        ldaa #$DE               ; both stopped, going neither way, not writing
        staa PORT1
        ldaa #$FF
        staa DIR1
        clra
        staa DIR4
        staa FAULTY
        ldx #BUFFER
.fill:  bsr .value
        staa 0,x
        inx
        cpx #BUFFER+$400
        bne .fill
        ldx #BUFFER
.check: bsr .value
        cmpa 0,x
        beq .good
        inc FAULTY
.good:  inx
        cpx #BUFFER+$400
        bne .check
        rts
.value: stx LOCAL+2             ; the address's halves mixed
        ldaa LOCAL+2
        asla
        asla
        asla
        eora LOCAL+3
        rts

answer: ldaa FAULTY
        jsr send
        ldaa PORT4
        jmp send

        org $FFF0
        dwbe start,start,start,start,start,start,start,start
