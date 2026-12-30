; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the 64K Exelmemoire, 8K at $D000. The memory's program (cram.asm) comes here. It fills volume A with each
; address's halves, one over the other, and volume B with the same turned round; then it looks at both.

        cpu tms7000
PRINT   equ $FFE8
VERDICT equ $FFEB
VOLUME  equ $0138               ; a read has A in, a write B
FIRST   equ $8100
; Registers: these two as main.asm has them
TEXT    equ 5
FAULT   equ 10
HERE    equ 21
END     equ 22
TURN    equ 23

        org $D000
        db $D0,$D9,$55,$AA
        ds 12
start:  movd %t_ram,r(TEXT)
        call @PRINT
        clr r(FAULT)
        clr r(TURN)
        lda @VOLUME
        call @fill
        mov %$FF,r(TURN)
        sta @VOLUME
        call @fill
        clr r(TURN)
        lda @VOLUME
        call @check
        mov %$FF,r(TURN)
        sta @VOLUME
        call @check
        lda @VOLUME
        mov r(FAULT),a
        br @VERDICT

fill:   movd %FIRST,r(HERE)
.next:  call @byte
        sta *r(HERE)
        call @step
        jne .next
        rets
check:  movd %FIRST,r(HERE)
.next:  call @byte
        cmpa *r(HERE)
        jeq .good
        mov %1,r(FAULT)
.good:  call @step
        jne .next
        rets
byte:   mov r(HERE-1),a
        xor r(HERE),a
        xor r(TURN),a
        rets
step:   inc r(HERE)             ; Z at $C000
        jne .more
        inc r(HERE-1)
        cmp %$C0,r(HERE-1)
.more:  rets

t_ram:  db 10,"EXELMEMOIRE 32K ",0
