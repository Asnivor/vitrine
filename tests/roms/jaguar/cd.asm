; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What the test does when the Jaguar CD's ROM is in the cartridge's place (unit.bin), with disc.bundle in the drive. It says:
;   EEPROM      a word written into the unit's own memory and read back
;   DRIVE       the answers to: is there a disc, how many sessions, double speed and data
;   SESSIONS    of each its first and last track and its end: minutes, seconds, frames
;   TRACK       the second session's: number and start
;   DATA        read from two frames before the third track through the queue: its marker, then 256 long words and a text
;   CALLS       of the queue, eight long words at a time
;   PAIRS       of samples that the DSP gets at single speed, in 8 fields; it plays them, the left one an octave lower
CD      equ $DFFF00
BUFFER  equ $30000
READER  equ $2F000
LONGS   equ 1600
MARKER  equ $56545243

cd_test:
        lea $800000,a0
        bsr print
        lea t_eeprom,a0
        moveq #8,d0
        bsr line
        bsr cd_eeprom
        bsr verdict

        lea t_drive,a0
        moveq #9,d0
        bsr line
        move.l #$00020000,CD            ; the drive's controller begins again
        move.l #0,CD
        move.w #$5000,d0
        bsr cd_say
        move.w #$5400,d0
        bsr cd_say
        move.w #$150A,d0
        bsr cd_say

        lea t_sessions,a0
        moveq #10,d0
        bsr line
        move.w #$0300,d0
        bsr cd_session
        move.w #$0301,d0
        bsr cd_session

        lea t_track,a0
        moveq #11,d0
        bsr line
        move.w #$1401,d0
        moveq #1,d4                     ; two tracks
        bsr cd_command
        bra .number
.track: bsr cd_answer
.number:
        bsr hex2
        bsr cd_answer                   ; what it is
        bsr cd_answer
        move.w d0,d5
        bsr hex2
        bsr cd_answer
        move.w d0,d6
        bsr hex2
        bsr cd_answer
        move.w d0,d7
        bsr hex2
        bsr space
        dbra d4,.track

; the third track, whose start is in D5 to D7
        lea t_data,a0
        moveq #12,d0
        bsr line
        lea cd_read,a1                  ; from the DRAM: this ROM is too slow to keep up with double speed
        lea READER,a2
        move.w #(cd_read_end-cd_read)/2-1,d0
.move:  move.w (a1)+,(a2)+
        dbra d0,.move
        subq.w #2,d7
        bsr cd_go
        move.w #$2700,sr
        move.l #5,CD+$10
        move.w #$0101,JERRY+$20
        move.l #3,CD
        lea BUFFER,a0
        move.w #LONGS/8-1,d2
        moveq #0,d3
        jsr READER
        move.l #0,CD
        move.l #0,CD+$10
        move.w #$2000,sr
        lea BUFFER,a0
        move.w #LONGS-300,d0
.search:
        cmp.l #MARKER,(a0)+
        beq .found
        dbra d0,.search
        moveq #1,d7
        bra .said
.found: moveq #14,d0                    ; fifteen more
        moveq #0,d7
.marker:
        cmp.l #MARKER,(a0)+
        beq .marked
        moveq #1,d7
.marked:
        dbra d0,.marker
        move.l #$01234567,d1
        move.w #255,d0
.word:  cmp.l (a0)+,d1
        beq .right
        moveq #1,d7
.right: add.l #$1357ABCF,d1
        dbra d0,.word
        move.l a0,-(sp)
        bsr verdict
        bsr space
        movea.l (sp)+,a0
        bsr print
        bra .calls
.said:  bsr verdict
.calls: lea t_calls_cd,a0
        moveq #13,d0
        bsr line
        move.w d3,d0
        bsr hex4

; the first track, to be heard
        lea t_pairs,a0
        moveq #14,d0
        bsr line
        move.l #0,$F1A114
        lea cd_dsp,a0
        lea $F1B000,a1
        move.w #(cd_dsp_end-cd_dsp)/4,d0
.dsp:   move.l (a0)+,(a1)+
        dbra d0,.dsp
        move.l #$F1B000,$F1A110
        move.l #1,$F1A114
        move.w #$1501,d0
        bsr cd_command
        move.w #$7001,d0
        bsr cd_command
        move.w #$51FF,d0
        bsr cd_command
        move.l #3,CD+$10
        moveq #0,d5
        moveq #2,d6
        moveq #0,d7
        bsr cd_go
        moveq #1,d0
        bsr wait
        move.l COUNTED,d5
        moveq #8,d0
        bsr wait
        move.l COUNTED,d0
        sub.l d5,d0
        bsr hex4
cd_stay:
        bra cd_stay

; takes D2 + 1 times eight long words from the queue to A0 on, and counts the times in D3
cd_read:
.call:  move.w JERRY+$20,d0
        btst #0,d0
        beq .call
        move.w #$0101,JERRY+$20
        moveq #3,d1
.pair:  move.l CD+$28,(a0)+
        move.l CD+$24,(a0)+
        dbra d1,.pair
        addq.w #1,d3
        dbra d2,.call
        rts
cd_read_end:

; Tells the drive D0 and waits for its answer, which comes back in D0; D1 changes.
cd_command:
        tst.l CD+4
        move.w d0,CD+10
cd_answer:
        move.l CD,d1
        btst #13,d1
        beq cd_answer
        move.w CD+10,d0
        tst.l CD+4
        rts
cd_say: bsr cd_command
        bsr hex4
        bra space
cd_session:
        bsr cd_command
        moveq #4,d4
        bra .show
.next:  bsr cd_answer
.show:  bsr hex2
        dbra d4,.next
        bra space
; to D5, D6, D7: minutes, seconds, frames
cd_go:  move.w d5,d0
        and.w #$FF,d0
        or.w #$1000,d0
        bsr .send
        move.w d6,d0
        and.w #$FF,d0
        or.w #$1100,d0
        bsr .send
        move.w d7,d0
        and.w #$FF,d0
        or.w #$1200,d0
        bra cd_command
.send:  move.w d0,CD+10
.sent:  move.l CD,d1
        btst #12,d1
        beq .sent
        tst.l CD+4
        rts

; ---- the unit's memory: bit 0 selects it, 1 is its clock, 2 goes in, 3 comes out ----
cd_eeprom:
        move.w #$130,d1                 ; writing on
        moveq #9,d2
        bsr .command
        move.w #$145,d1
        moveq #9,d2
        bsr .command
        move.w #$A35C,d1
        moveq #16,d2
        bsr .bits
        move.w #$185,d1
        moveq #9,d2
        bsr .command
        moveq #15,d2
        moveq #0,d3
.read:  move.l #1,CD+$2C
        move.l #3,CD+$2C
        move.l CD+$2C,d0
        lsr.w #3,d0
        and.w #1,d0
        add.w d3,d3
        or.w d0,d3
        dbra d2,.read
        move.l #0,CD+$2C
        cmp.w #$A35C,d3
        beq .good
        moveq #1,d7
.good:  rts
.command:
        move.l #0,CD+$2C
.bits:  move.w d2,d0
        subq.w #1,d0
.bit:   move.w d1,d3
        lsr.w d0,d3
        and.l #1,d3
        lsl.w #2,d3
        or.w #1,d3
        move.l d3,CD+$2C
        or.w #2,d3
        move.l d3,CD+$2C
        dbra d0,.bit
        rts

t_drive:     db "DRIVE     ",0
t_sessions:  db "SESSIONS  ",0
t_track:     db "TRACK     ",0
t_data:      db "DATA      ",0
t_calls_cd:  db "CALLS     ",0
t_pairs:     db "PAIRS     ",0
        align 4

        cpu jrisc
cd_dsp: movei #DSPRAM+cd_dsp_start-cd_dsp,r0
        jump (r0)
        nop
cd_jump_end:
        ds cd_dsp+16-cd_jump_end
        movei #DSPRAM+cd_isr-cd_dsp,r27
        jump (r27)
        nop
cd_isr: movei #$F1A100,r28
        load (r28),r29
        load (r23),r19                  ; the left one comes in where the right one goes out
        load (r22),r20
        store r19,(r22)
        store r20,(r23)
        addq #1,r24
        store r24,(r25)
        load (r31),r26
        bclr #3,r29
        bset #10,r29
        addqt #2,r26
        addqt #4,r31
        jump (r26)
        store r29,(r28)
cd_dsp_start:
        movei #$F1C000,r31
        movei #$F1A14C,r22
        movei #$F1A148,r23
        moveq #0,r24
        movei #COUNTED,r25
        movei #$F1A100,r0
        movei #$0420,r1
        store r1,(r0)
        movei #$F1A154,r0
        moveq #$14,r1                   ; the clock comes from outside
        store r1,(r0)
.stay:  jr .stay
        nop
        align 4
cd_dsp_end:
        cpu 68000
