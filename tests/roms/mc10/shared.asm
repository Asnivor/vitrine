; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What mc10.asm and alice32.asm have in common, behind their own screens: `put`, `picture`, which sets it up, and `modes`,
; which shows what else it can do. The memory begins at RAMSTART.

        include "../common/names6801.asm"
RAMEND  equ RAMSTART+$1000
LATCH   equ $BFFF               ; the keys to read; the sound and the MC6847's mode to write
FRAMES  equ $90
THIS    equ $91

        org $E000
start:  sei
        include "../common/ram6800.asm"
        tba
        ldx #$0080              ; the processor's own 128 bytes, which a bit goes through
inside: ldab #1
.bit:   stab 0,x
        cmpb 0,x
        beq .good
        oraa #1
.good:  aslb
        bne .bit
        inx
        cpx #$0100
        bne inside
        lds #$00FF
        psha
        ldaa #$FF               ; the first port chooses the keyboard's columns
        staa DIR1
        staa PORT1
        clr LATCH
        jsr picture

        clra
        ldx #t_title
        jsr line
        ldaa #2
        ldx #t_ram
        jsr line
        ldd #RAMSTART
        jsr hexword
        ldaa #' '
        jsr put
        pulb
        jsr verdict
        ldaa #3                 ; what follows, 4K at a time
        ldx #t_more
        jsr line
        ldd #RAMEND
        std LIMIT
        clrb
        stab THIS
.more:  ldx LIMIT
        ldaa #$5A
        staa 0,x
        cmpa 0,x
        bne .end
        coma
        staa 0,x
        cmpa 0,x
        bne .end
        ldaa LIMIT
        adda #$10
        staa LIMIT
        cmpa #$B0               ; the memory's end
        bhi .end
        ldab THIS
        jsr ramtest
        stab THIS
        bra .more
.end:   ldd LIMIT
        jsr hexword
        ldaa #' '
        jsr put
        ldab THIS
        jsr verdict

        ldaa #4                 ; the timer, which interrupts every 10000 cycles
        ldx #t_irq
        jsr line
        clr FRAMES
        ldd COUNTER
        addd #10000
        std COMPARE
        ldaa #$08
        staa TIMER
        cli
        ldx #7500
.wait:  dex
        bne .wait
        sei
        clr TIMER
        ldaa FRAMES
        jsr hex

        ldaa #5
        ldx #t_sound
        jsr line
        ldaa #64
.tone:  ldx #250
.wave:  ldab #$80
        stab LATCH
        psha
.high:  deca
        bne .high
        clr LATCH
        pula
        psha
.low:   deca
        bne .low
        pula
        dex
        bne .wave
        lsra
        cmpa #16
        bcc .tone
        ldx #t_done
        jsr print
        jsr modes
        ldaa #9
        ldx #t_ready
        jsr line

; ---- the keys: eight columns, and those that come by the second port ----
keys:   ldaa #10
        ldx #t_keys
        jsr line
        ldab #$FE
.column: stab PORT1
        ldaa LATCH
        jsr hex
        ldaa PORT2
        anda #$02
        adda #'.'               ; . is down and 0 is up
        jsr put
        sec
        rolb
        bcs .column
        bra keys

; A times 16384 cycles
hold:   psha
        ldaa COUNTER
        anda #$C0
        staa THIS
.wait:  ldaa COUNTER
        anda #$C0
        cmpa THIS
        beq .wait
        pula
        deca
        bne hold
        rts

irq:    ldaa TIMER              ; both are the answer
        ldd COMPARE
        addd #10000
        std COMPARE
        inc FRAMES
none:   rti
        include "../common/text6801.asm"

t_ram:  db "RAM ",0
t_more: db "AND TO ",0
t_irq:  db "TIMER ",0
t_sound: db "SOUND ",0
t_done: db "DONE",0
t_ready: db "READY",0
t_keys: db "KEYS  ",0
