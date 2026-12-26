; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A test ROM for the ET-3400 and ET-3400A, in place of Heath's monitor (FC00-FFFF). It says in memory, from 0040, how
; much RAM there is and whether it keeps what is written, shows "3400" and the number of keys seen so far on the
; display, and adds "KEYS GOOD" when all sixteen scanned keys have been pressed. RESET starts it again.
;
;   python tools/testrom/asm.py et3400.asm et3400.bin --size 1024

        cpu 6800

KEYS0   equ $C006               ; a column of keys with its address line low
KEYS1   equ $C005
KEYS2   equ $C003
DIGIT6  equ $C160               ; the left-hand digit's eight latches; the others follow downwards, 16 apart
DIGIT5  equ $C150
DIGIT4  equ $C140
DIGIT3  equ $C130
DIGIT2  equ $C120
DIGIT1  equ $C110

SEEN    equ $10                 ; three bytes: the keys seen in each column
LOGAT   equ $14
COUNT   equ $16
SAID    equ $17
PTR     equ $18
LOG     equ $40
TRIED   equ $80                 ; to $BF: the RAM that is tried
STACK   equ $00FF

        org $FC00
start:  sei
        lds #STACK
        ldx #LOG
        stx LOGAT
        clr SEEN
        clr SEEN+1
        clr SEEN+2
        clr SAID
        ldx #t_ram
        jsr print
        ldaa #$5A               ; is the second pair of chips there?
        staa $0100
        clr $0101
        cmpa $0100
        bne .small
        ldx #t_512
        bra .sized
.small: ldx #t_256
.sized: jsr print
        ldx #TRIED
.fill:  stx PTR
        ldaa PTR+1
        coma
        staa 0,x
        inx
        cpx #TRIED+$40
        bne .fill
        ldx #TRIED
.check: stx PTR
        ldaa PTR+1
        coma
        cmpa 0,x
        bne .bad
        inx
        cpx #TRIED+$40
        bne .check
        ldx #t_good
        bra .tried
.bad:   ldx #t_fail
.tried: jsr print
        ldaa #$79               ; 3
        ldx #DIGIT6
        jsr show
        ldaa #$33               ; 4
        ldx #DIGIT5
        jsr show
        ldaa #$7E               ; 0
        ldx #DIGIT4
        jsr show
        ldaa #$FE               ; 0 and its point
        ldx #DIGIT3
        jsr show

scan:   ldaa KEYS0
        coma
        oraa SEEN
        staa SEEN
        ldaa KEYS1
        coma
        oraa SEEN+1
        staa SEEN+1
        ldaa KEYS2
        coma
        oraa SEEN+2
        staa SEEN+2
        clr COUNT               ; how many so far
        ldx #SEEN
.byte:  ldaa 0,x
        ldab #8
.bit:   lsra
        bcc .none
        inc COUNT
.none:  decb
        bne .bit
        inx
        cpx #SEEN+3
        bne .byte
        ldaa COUNT
        lsra
        lsra
        lsra
        lsra
        bsr shape
        ldx #DIGIT2
        bsr show
        ldaa COUNT
        anda #$0F
        bsr shape
        ldx #DIGIT1
        bsr show
        ldaa COUNT
        cmpa #16
        bne scan
        tst SAID
        bne scan
        inc SAID
        ldx #t_keys
        bsr print
        bra scan

; A digit's shape for the number in A.
shape:  ldx #shapes
        tsta
        beq .found
.next:  inx
        deca
        bne .next
.found: ldaa 0,x
        rts

; Sets the eight latches at X from A: bit 0 the middle segment (g), then f to a, and bit 7 the point.
show:   ldab #8
.latch: staa 0,x
        lsra
        inx
        decb
        bne .latch
        rts

; Adds the text at X to the log.
print:  ldaa 0,x
        beq .done
        inx
        stx PTR
        ldx LOGAT
        staa 0,x
        inx
        stx LOGAT
        ldx PTR
        bra print
.done:  rts

shapes: db $7E,$30,$6D,$79,$33,$5B,$5F,$70,$7F,$7B,$77,$1F,$4E,$3D,$4F,$47
t_ram:  db "RAM ",0
t_512:  db "512 ",0
t_256:  db "256 ",0
t_good: db "GOOD ",0
t_fail: db "FAIL ",0
t_keys: db "KEYS GOOD",0

        ds $FFF8-$,$FF
        dwbe start,start,start,start
