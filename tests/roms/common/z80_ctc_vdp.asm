; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A Z80 CTC with a TMS9918A's interrupt on one of its channels, for the test ROMs that have z80_vdp.asm. The ROM has CTC, its
; first port; CTC_PICTURE, the channel with the interrupt; CTC_TIMER, another, and CTC_SLOW and CTC_COUNTER, for
; ctc_counters; VECTORS, a page of RAM; and TIMES, a byte. The processor is in its second interrupt mode afterwards.
;   ctc_interrupts  prints how many of the picture's interrupts came in 32 frames, and how many of a timer's that divides
;                   the processor's clock by 65536
;   ctc_counters    prints what a timer by 16 and a counter of the channel's own input are at after a short wait
ctc_interrupts:
        ld hl,VECTORS
        ld b,4
.vector: ld (hl),lo(ctc_time)
        inc hl
        ld (hl),hi(ctc_time)
        inc hl
        djnz .vector
        ld hl,ctc_picture_tick
        ld (VECTORS+(CTC_PICTURE-CTC)*2),hl
        ld a,hi(VECTORS)
        ld i,a
        im 2
        ld a,lo(VECTORS)
        out (CTC),a
        ld a,$A7                ; a timer by 256, interrupts, a count of 0
        out (CTC_TIMER),a
        xor a
        out (CTC_TIMER),a
        ld (TIMES),a
        ld a,$C7                ; a counter of one edge down, interrupts
        out (CTC_PICTURE),a
        ld a,1
        out (CTC_PICTURE),a
        call vdp_interrupts
        ld a,' '
        call putc
        ld a,(TIMES)
        call hex
        ld a,3
        out (CTC_TIMER),a
        out (CTC_PICTURE),a
        ret

ctc_counters:
        ld a,$47
        out (CTC_COUNTER),a
        xor a
        out (CTC_COUNTER),a
        ld a,$07
        out (CTC_SLOW),a
        xor a
        out (CTC_SLOW),a
        ld b,100
.wait:  djnz .wait
        in a,(CTC_SLOW)
        call hex
        ld a,' '
        call putc
        in a,(CTC_COUNTER)
        jp hex

ctc_picture_tick:
        call vdp_tick
        reti
ctc_time:
        push hl
        ld hl,TIMES
        inc (hl)
        pop hl
        ei
        reti
