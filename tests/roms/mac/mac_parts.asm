; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What every Macintosh with a VIA has: the clock, the SCSI, serial and disk controllers, and the Desktop Bus. It needs VIA,
; SCSI, SCCR, SCCW, IWM, FIELDS, LATEST, MOUSEX and MOUSEY, and the texts' and the RAM test's files.

; All of them, from row D6 on
chips:  bsr clock
        bsr scsi
        bra serial

; A text on row D6, and one row on
row:    move.w d6,d0
        addq.w #1,d6
        bra line

; The clock's seconds, and a byte of its memory
clock:         lea t_clock,a0
        bsr row
        moveq #$35,d0           ; it may be written
        moveq #0,d1
        bsr tell
        moveq #$41,d0
        move.b #$A6,d1
        bsr tell
        move.b #$C1,d0
        bsr ask
        cmp.b #$A6,d0
        beq .kept
        addq.w #1,d7
.kept:  bsr verdict
        lea t_seconds,a0
        bsr print
        moveq #3,d2
.byte:  move.w d2,d0
        lsl.w #2,d0
        or.b #$81,d0
        bsr ask
        bsr hex2
        dbra d2,.byte
        rts
; The 5380's own bus
scsi:   lea t_scsi,a0
        bsr row
        lea SCSI,a1
        move.b #$A5,(a1)
        move.b #1,$10(a1)
        move.b (a1),d1
        move.b #$5A,(a1)
        move.b (a1),d2
        move.b #0,$10(a1)
        cmp.b d1,d2
        beq .none
        cmp.b #$A5,d1
        beq .scsi
        addq.w #1,d7
.scsi:  cmp.b #$5A,d2
        beq .scsi2
        addq.w #1,d7
.scsi2: bra verdict
.none: lea t_none,a0
        bra print
; The 8530's register 12, and the disk controller's mode
serial: lea t_scc,a0
        bsr row
        lea SCCW+2,a0
        move.b SCCR+2,d0
        move.b #9,(a0)          ; reset
        nop
        move.b #$C0,(a0)
        nop
        move.b #12,(a0)
        nop
        move.b #$5A,(a0)
        nop
        move.b #12,(a0)
        nop
        cmp.b #$5A,SCCR+2
        beq .scc
        addq.w #1,d7
.scc:   bsr verdict
        lea t_iwm,a0
        bsr row
        lea IWM,a0
        tst.b $1000(a0)         ; the motor off
        tst.b $1A00(a0)         ; Q6 on
        move.b #$1F,$1E00(a0)   ; (and Q7: the mode)
        tst.b $1C00(a0)
        moveq #0,d0
        move.b $1A00(a0),d0
        move.b d0,d1
        and.b #$1F,d1
        cmp.b #$1F,d1
        beq .iwm
        addq.w #1,d7
.iwm:   bsr verdict
        bsr space
        bsr hex2
        tst.b $1800(a0)
        rts

; The last twelve codes, on row D0
codes:  lea t_keys,a0
        bsr line
        lea LATEST,a0
        moveq #11,d1
.show:  move.b (a0)+,d0
        bsr hex2
        bsr space
        dbra d1,.show
        rts

; The Desktop Bus: the keyboard is at 2 and the mouse at 3. Negative for no new code
bus:    moveq #$3C,d0
        bsr talk
        bmi .keyboard
        lsl.b #1,d1             ; the low seven bits of each are how far
        asr.b #1,d1
        ext.w d1
        sub.w d1,MOUSEY
        move.b d0,d1
        lsl.b #1,d1
        asr.b #1,d1
        ext.w d1
        add.w d1,MOUSEX
.keyboard: moveq #$2C,d0
        bsr talk
        bmi .nothing
        move.b d1,-(sp)
        move.b d0,d1
        move.b (sp)+,d0
        bsr note
        move.b d1,d0
        cmp.b #$FF,d0
        beq .once
        bsr note
.once:  moveq #0,d0
.nothing: rts

; D0 goes on the bus; D1 and D0 come back, or a negative result where nobody had anything to say
talk:   move.b #$C7,VIA         ; a command
        bsr send
        move.b #$D7,VIA         ; the first byte
        bsr receive
        move.b d0,d1
        move.b VIA,d2
        move.b #$E7,VIA         ; the second
        bsr receive
        move.b #$F7,VIA
        btst #3,d2
        beq .nobody
        moveq #0,d2
        rts
.nobody: moveq #-1,d2
        rts

note:   movem.l d1/a0,-(sp)     ; D0 is the newest code
        lea LATEST,a0
        moveq #10,d1
.move:  move.b 1(a0),(a0)+
        dbra d1,.move
        move.b d0,(a0)
        movem.l (sp)+,d1/a0
        rts
; The keyboard's clock shifts D0 out, and its answer in. It has half a second
send:   move.b #$1C,VIA+$1600
        move.b d0,VIA+$1400
        move.b #0,VIA+$1800
        bra shifted
receive: move.b #$0C,VIA+$1600
        move.b VIA+$1400,d0
        bsr shifted
        move.b VIA+$1400,d0
        rts
shifted: move.w d1,-(sp)
        move.w FIELDS,d1
        add.w #30,d1
.wait:  btst #2,VIA+$1A00
        bne .done
        cmp.w FIELDS,d1
        bne .wait
.done:  move.w (sp)+,d1
        rts

; D0 is a command for the clock, and D1 what goes with it; or D0 is what comes back
tell:   bsr clocked
        move.b d1,d0
        bsr clocked
        bra leave
ask:    bsr clocked
        move.b #$F6,VIA+$400    ; the clock drives the line
        moveq #7,d1
        moveq #0,d0
.bit:   move.b #$F2,VIA
        move.b #$F0,VIA
        move.b VIA,-(sp)
        lsl.b #1,d0
        btst #0,(sp)+
        beq .low
        addq.b #1,d0
.low:   dbra d1,.bit
leave:  move.b #$F7,VIA
        move.b #$F7,VIA+$400
        rts
clocked: movem.l d1-d2,-(sp)
        moveq #7,d1
.bit:   move.b #$F0,d2
        lsl.b #1,d0
        bcc .low
        addq.b #1,d2
.low:   or.b #2,d2
        move.b d2,VIA
        and.b #$F1,d2
        move.b d2,VIA
        dbra d1,.bit
        movem.l (sp)+,d1-d2
        rts
wait:   move.w d1,-(sp)         ; D0 fields
        add.w FIELDS,d0
.wait:  move.w FIELDS,d1
        cmp.w d0,d1
        bne .wait
        move.w (sp)+,d1
        rts

t_clock: db "CLOCK ",0
t_seconds: db "  SECONDS ",0
t_scsi: db "SCSI ",0
t_none: db "NONE",0
t_scc:  db "SERIAL CHIP ",0
t_iwm:  db "DISK CONTROLLER ",0
t_done: db "DONE",0
t_ready: db "READY",0
t_keys: db "KEYS ",0
t_mouse: db "MOUSE ",0
        align 2
