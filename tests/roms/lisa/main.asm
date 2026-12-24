; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A boot ROM of our own for the Lisa. It tests the segments' registers and the memory before it has a stack, then the processor,
; the memory management, the parity, both VIAs, the retrace, the SCC, the disk controller, the COP421's clock, the contrast
; and the speaker, writes what it found on the screen, and shows every byte that the keyboard sends.
;
; In setup mode only addresses with bit 14 set reach memory: that is where the stack and the variables are.
        cpu 68000

; ---- the machine ----
registers equ $8000     ; a segment's limit, and 8 further its origin
context_low_on equ $FCE00A
context_low_off equ $FCE008
context_high_on equ $FCE00E
context_high_off equ $FCE00C
setup_on equ $FCE010
setup_off equ $FCE012
parity_test_off equ $FCE004
parity_test_on equ $FCE006
soft_test_off equ $FCE000
base equ $FCC1F7          ; where the memory starts, over 128 KB
kept equ $FCC1F9
marker equ $FCC1FD        ; in the memory that a battery keeps
soft_test_on equ $FCE002
soft_off equ $FCE014
soft_on equ $FCE016
retrace_off equ $FCE018
retrace_on equ $FCE01A
parity_off equ $FCE01C
parity_on equ $FCE01E
screen_latch equ $FCE800
parity_address equ $FCF000
status equ $FCF801
cops equ $FCDD81        ; the VIA beside the COP421, a register every 2 bytes
parallel equ $FCD901    ; the other, every 8
disk equ $FCC001        ; the controller's memory, a byte in every word
scc_b equ $FCD241
scc_a equ $FCD243

; ---- memory ----
vars equ $4000
frames equ vars         ; retraces, a long word
saved_sp equ vars+4
resume equ vars+8
ticks_a equ vars+12     ; interrupts of each VIA and of the disk controller
ticks_b equ vars+14
ticks_disk equ vars+16
line_at equ vars+18     ; of the screen
at equ vars+22
text_at equ vars+26
fault_a equ vars+30     ; the parity error's address
nmis equ vars+32
column equ vars+34
text equ $5000          ; everything that was written, for test.json
stack equ $7FF0
screen equ $18000
other_screen equ $10000
scratch equ $20000

        org $FE0000
        dwbe 0,stack
        dwbe start>>16,start&$FFFF
        ds $400-8,0     ; no fault is expected before there are vectors in the memory

start:  move.w #$2700,sr
        moveq #0,d7             ; what went wrong
        move.w #$0900,$FC8000   ; the COP421's first byte may come at once: CA1 up, CA2 a handshake
        clr.w $FC8008
        move.b #$09,cops+24
; the registers: every segment of the first context, then the I/O space's and the ROM's, then the other three contexts
        moveq #0,d6
        lea .first,a6
        jmp regtest
.first: moveq #0,d2             ; where the memory starts: at 0, 512 KB or 1 MB
.probe: move.w #$0700,registers
        move.w d2,registers+8
        move.w #$55AA,vars
        cmp.w #$55AA,vars
        beq .found
        add.w #$0400,d2
        cmp.w #$0C00,d2
        bne .probe
.found: lea registers,a0
        move.w d2,d0
        moveq #15,d1
.map:   move.w #$0700,(a0)
        move.w d0,8(a0)
        add.w #$100,d0
        adda.l #$20000,a0
        dbra d1,.map
        move.w #$0900,$FC8000
        clr.w $FC8008
        lsr.w #8,d2
        move.b d2,base
        move.w #$0F00,$FE8000
        clr.w $FE8008
        moveq #1,d6
        tst.b context_low_on
        lea .second,a6
        jmp regtest
.second: moveq #2,d6
        tst.b context_low_off
        tst.b context_high_on
        lea .third,a6
        jmp regtest
.third: moveq #3,d6
        tst.b context_low_on
        lea .fourth,a6
        jmp regtest
.fourth: tst.b context_low_off
        tst.b context_high_off
        tst.b setup_off

; the first time through, a double bus fault, which the board makes a reset; without that the machine stops here
        cmp.b #$5A,marker
        beq .restarted
        move.b #$5A,marker
        lea kept,a1             ; the keyboard says who it is only once
        moveq #1,d1
.byte:  btst #1,cops+26
        beq .byte
        moveq #30,d0
.settle: dbra d0,.settle
        move.b cops+2,(a1)
        addq.l #2,a1
        dbra d1,.byte
        lea $1001,sp
        move.w $1001,d0
.restarted: clr.b marker

; the memory: how much, then every long word a different number, turned over, and turned over again
        suba.l a0,a0
        move.l #$55AAAA55,d0
.size:  move.l d0,(a0)
        cmp.l (a0),d0
        bne .sized
        adda.l #$20000,a0
        cmpa.l #$200000,a0
        bcs .size
.sized: move.l a0,d5
        move.l #$10001003,d3
        suba.l a0,a0
        move.l #$13579BDF,d0
.fill:  move.l d0,(a0)+
        add.l d3,d0
        cmpa.l d5,a0
        bcs .fill
        suba.l a0,a0
        move.l #$13579BDF,d0
.turn:  cmp.l (a0),d0
        beq .same
        bset #1,d7
.same:  not.l (a0)+
        add.l d3,d0
        cmpa.l d5,a0
        bcs .turn
        suba.l a0,a0
        move.l #$ECA86420,d0
.again: cmp.l (a0)+,d0
        beq .good
        bset #1,d7
.good:  sub.l d3,d0
        cmpa.l d5,a0
        bcs .again

; the first 128 KB are cleared, and the vectors written
        suba.l a0,a0
        move.l #$7FFF,d1
.clear: clr.l (a0)+
        dbra d1,.clear
        suba.l a0,a0
        move.w #255,d1
.vector: move.l #unexpected,(a0)+
        dbra d1,.vector
        move.l #caught,$8       ; bus error, address error, illegal, division by zero, privilege
        move.l #caught,$C
        move.l #caught,$10
        move.l #caught,$14
        move.l #caught,$20
        move.l #level1,$64
        move.l #level2,$68
        move.l #level7,$7C
        move.l #caught,$BC      ; trap 15
        lea stack,sp
        moveq #screen>>15,d0
        bsr show
        move.l #text,text_at
        move.l #screen+row_bytes*8+2,line_at
        move.l line_at,at

        lea t_title,a0
        bsr print
        lea t_registers,a0
        moveq #0,d0
        bsr verdict
        lea t_memory,a0
        bsr print
        move.l d5,d0
        lsr.l #8,d0
        lsr.l #2,d0
        bsr hex4
        lea t_kilobytes,a0
        moveq #1,d0
        bsr verdict

; ---- the processor ----
        move.w #1234,d0
        mulu #5678,d0
        cmp.l #7006652,d0
        bne .cpu_bad
        moveq #-3,d0
        muls #7,d0
        cmp.l #-21,d0
        bne .cpu_bad
        move.l #100000,d0
        divu #7,d0
        cmp.l #$000537CD,d0
        bne .cpu_bad
        moveq #-100,d0
        divs #7,d0
        cmp.l #$FFFEFFF2,d0
        bne .cpu_bad
        move.l #$87654321,d0
        rol.l #4,d0
        asr.w #3,d0
        swap d0
        cmp.l #$06437654,d0
        bne .cpu_bad
        lea vars+$100,a1
        movem.l d0-d3/a0-a1,-(sp)
        move.l d0,d4
        moveq #0,d0
        moveq #0,d1
        movem.l (sp)+,d0-d3/a0-a1
        cmp.l d0,d4
        bne .cpu_bad
        moveq #0,d4             ; the exceptions, one after the other
        lea .odd,a1
        bsr try
        lea .illegal,a1
        bsr try
        lea .zero,a1
        bsr try
        lea .trap,a1
        bsr try
        cmp.w #4,d4
        beq .cpu_good
.cpu_bad: bset #2,d7
.cpu_good: lea t_processor,a0
        moveq #2,d0
        bsr verdict
        bra segments
.odd:   move.w vars+1,d0
        rts
.illegal: illegal
        rts
.zero:  divu #0,d0
        rts
.trap:  trap #15
        rts

; ---- the memory management, on segment 16, and a program for a user in context 1 ----
segments: moveq #0,d4
        lea $208000,a0
        move.w #$0700,d1
        move.w #$0100,d2
        bsr set_segment
        move.w #$1234,$200000
        move.w scratch,d0
        cmp.w #$1234,d0
        beq .alias
        bset #3,d7
.alias: move.w #$07F0,d1        ; sixteen pages of memory
        bsr set_segment
        lea $201FFE,a2
        bsr try_read            ; good
        lea $202000,a2
        bsr try_read            ; 1
        move.w #$05F0,d1        ; read only
        bsr set_segment
        lea $200000,a2
        bsr try_read
        bsr try_write           ; 2
        move.w #$06F0,d1        ; a stack
        bsr set_segment
        lea $201E00,a2
        bsr try_write
        lea $201DFE,a2
        bsr try_write           ; 3
        move.w #$0C00,d1        ; nothing
        bsr set_segment
        bsr try_read            ; 4
        cmp.w #4,d4
        beq .faults
        bset #3,d7
.faults: tst.b context_low_on
        lea registers,a0
        move.w #$0700,d1
        bsr set_segment
        lea .user,a1            ; to 400 of the user's memory
        lea scratch+$400,a2
        moveq #15,d1
.copy:  move.w (a1)+,(a2)+
        dbra d1,.copy
        lea .enter,a1
        bsr try                 ; 5
        tst.b context_low_off
        move.w scratch+$1000,d0
        cmp.w #$5678,d0
        bne .user_bad
        cmp.w #5,d4
        beq .segments_good
.user_bad: bset #3,d7
.segments_good: lea t_segments,a0
        moveq #3,d0
        bsr verdict
        bra parity
.enter: lea $800,a1
        move.l a1,usp
        move.l #$400,-(sp)
        move.w #$0700,-(sp)
        rte
.user:  move.w #$5678,$1000
        move.w #$2700,sr        ; not for a user

; ---- a word with the wrong parity ----
parity: tst.b parity_on
        tst.b parity_test_on
        move.w #1,scratch+$1234
        tst.b parity_test_off
        move.w scratch+$1234,d0
        nop
        nop
        tst.b parity_off
        move.w scratch+$1236,d0
        lea t_parity,a0
        bsr print
        move.w nmis,d0
        bsr hex2
        move.w fault_a,d0
        bsr hex4
        tst.b parity_test_on    ; now a sound word is an error
        tst.b parity_on
        move.w scratch+$1236,d0
        nop
        tst.b parity_test_off
        tst.b soft_test_on      ; and the soft errors' test
        tst.b soft_on
        move.w scratch+$1236,d0
        nop
        tst.b soft_test_off
        move.w nmis,d0
        bsr hex2
        bsr newline

; ---- the VIAs: loops while a timer runs, then its interrupt ----
        lea t_vias,a0
        bsr print
        move.b #$08,cops+20     ; ACR would be next: the shift register first, silent
        move.b #$00,cops+22
        move.b #$40,cops+26
        move.b #1000&255,cops+8
        move.b #1000>>8,cops+10
        moveq #0,d1
.a:     addq.w #1,d1
        btst #6,cops+26
        beq .a
        move.w d1,d0
        bsr hex4
        move.b #$00,parallel+88
        move.b #1000&255,parallel+32
        move.b #1000>>8,parallel+40
        moveq #0,d1
.b:     addq.w #1,d1
        btst #6,parallel+104
        beq .b
        move.w d1,d0
        bsr hex4
        move.b cops+8,d0        ; which clears the flags
        move.b parallel+32,d0
        move.b #$C0,cops+28
        move.b #$C0,parallel+112
        move.w #$2000,sr
        clr.b cops+10
        clr.b parallel+40
        move.w #2000,d1
.wait:  dbra d1,.wait
        move.w #$2700,sr
        move.b #$40,cops+28
        move.b #$40,parallel+112
        lea t_interrupts,a0
        bsr print
        move.w ticks_a,d0
        bsr hex2
        move.w ticks_b,d0
        bsr hex2
        bsr newline

; ---- the retrace: a frame in loops, then in loops that read the I/O space, which waits; then how often the sync and the
; serial number's bit are high ----
        lea t_retrace,a0
        bsr print
        tst.b retrace_on
        move.w #$2000,sr
        bsr next_frame
        move.l frames,d2
        addq.l #1,d2
        moveq #0,d1
.count: addq.w #1,d1
        cmp.l frames,d2
        bne .count
        move.w d1,d0
        bsr hex4
        bsr next_frame
        move.l frames,d2
        addq.l #1,d2
        moveq #0,d1
.reads: addq.w #1,d1
        tst.b status
        cmp.l frames,d2
        bne .reads
        move.w d1,d0
        bsr hex4
        bsr next_frame
        moveq #0,d3
        moveq #0,d4
        move.w #999,d1
.sample: btst #5,status
        beq .no_sync
        addq.w #1,d3
.no_sync: tst.w $FE8000
        bpl .no_serial
        addq.w #1,d4
.no_serial: dbra d1,.sample
        move.w d3,d0
        bsr hex4
        move.w d4,d0
        bsr hex4
        bsr newline

; ---- the SCC keeps what it is told ----
        move.b #12,scc_a
        move.b #$5A,scc_a
        move.b #13,scc_b
        move.b #$A5,scc_b
        move.b #12,scc_a
        move.b scc_a,d0
        cmp.b #$5A,d0
        bne .scc_bad
        move.b #13,scc_b
        move.b scc_b,d0
        cmp.b #$A5,d0
        beq .scc_good
.scc_bad: bset #4,d7
.scc_good: lea t_scc,a0
        moveq #4,d0
        bsr verdict

; ---- the disk controller: its number, a sum, and whether a hard disk is there ----
        lea t_disk,a0
        bsr print
        move.b disk+$30,d0
        bsr hex2
        move.b #$21,disk+2
        move.b #$43,disk+4
        move.b #1,disk
        bsr next_frame
        bsr next_frame
        move.b disk+6,d0
        bsr hex2
        move.w ticks_disk,d0
        bsr hex2
        moveq #0,d4             ; it keeps the memory for a while: no answer
        lea disk-1,a2
        move.b #3,disk
        moveq #20,d1
.locks: dbra d1,.locks
        bsr try_read
        btst #3,status          ; the status says so,
        bne .unsaid
        addq.w #1,d4
.unsaid: tst.w parity_address   ; until this is read
        btst #3,status
        beq .kept
        addq.w #1,d4
.kept:  bsr next_frame
        bsr try_read            ; and gives it back
        move.w d4,d0
        bsr hex2
        move.b parallel,d0
        and.w #1,d0
        lea t_connected,a0
        tst.w d0
        beq .connected
        lea t_no_disk,a0
.connected: bsr print
        bsr newline

; ---- the COP421: what the keyboard said first, and the clock ----
        lea t_keyboard,a0
        bsr print
        move.b kept,d0
        bsr hex2
        move.b kept+2,d0
        bsr hex2
        bsr newline
        lea t_clock,a0
        bsr print
        moveq #2,d0
        bsr order
        moveq #6,d3
.clock: bsr get_byte
        bsr hex2
        dbra d3,.clock
        bsr newline

; ---- a card: bars of each width, and a frame round the whole picture ----
        lea screen+row_bytes*(rows-60),a0
        lea patterns,a1
        moveq #7,d2
.card:  move.b (a1)+,d0
        moveq #3,d1
.card_row: move.w #row_bytes-1,d3
.card_byte: move.b d0,(a0)+
        dbra d3,.card_byte
        dbra d1,.card_row
        dbra d2,.card
        lea screen,a0
        move.w #rows-1,d1
.sides: bset #7,(a0)
        bset #0,row_bytes-1(a0)
        adda.l #row_bytes,a0
        dbra d1,.sides
        lea screen,a0
        lea screen+row_bytes*(rows-1),a1
        moveq #row_bytes-1,d1
.ends:  move.b #$FF,(a0)+
        move.b #$FF,(a1)+
        dbra d1,.ends

; ---- the contrast down and up, another part of the memory, and three notes ----
        move.b #$90,parallel+16
        move.b #$FF,parallel+24
        move.b #$C0,d1
        bsr contrast
        moveq #4,d1
        bsr pause
        move.b #$80,d1
        bsr contrast
        lea other_screen,a0
        move.w #$1FFF,d1
.other: move.l #$F0F00F0F,(a0)+
        dbra d1,.other
        moveq #other_screen>>15,d0
        bsr show
        moveq #4,d1
        bsr pause
        moveq #screen>>15,d0
        bsr show
        move.b #$81,cops        ; the keyboard's reset and the hard disk's stay high
        move.b #$8F,cops+4
        move.b #$10,cops+22     ; T2 shifts the register round and round
        lea notes,a2
        moveq #2,d3
.note:  move.b (a2)+,cops+16
        move.b (a2)+,cops
        move.b #$0F,cops+20
        moveq #9,d1
        bsr pause
        dbra d3,.note
        move.b #$81,cops
        clr.b cops+22

        lea t_done,a0
        bsr print
        bsr newline

; ---- the keys, for ever ----
        lea t_keys,a0
        bsr print
keys:   bsr get_byte
        bsr hex2
        addq.w #1,column
        cmp.w #16,column
        bne keys
        clr.w column
        bsr newline
        bra keys

; ==== what the above calls ====

; d6 the context: a different number for each of its registers, written and read back
regtest: lea registers,a0
        moveq #127,d1
        move.w d6,d0
        mulu #$0345,d0
.write: move.w d0,(a0)
        move.w d0,d2
        not.w d2
        move.w d2,8(a0)
        adda.l #$20000,a0
        add.w #$11B,d0
        dbra d1,.write
        lea registers,a0
        moveq #127,d1
        move.w d6,d0
        mulu #$0345,d0
.read:  move.w (a0),d2
        eor.w d0,d2
        and.w #$0FFF,d2
        bne .bad
        move.w 8(a0),d2
        not.w d2
        eor.w d0,d2
        and.w #$0FFF,d2
        beq .good
.bad:   bset #0,d7
.good:  adda.l #$20000,a0
        add.w #$11B,d0
        dbra d1,.read
        jmp (a6)

; a0 a segment's registers, d1 its kind and limit, d2 its origin
set_segment: move.w d2,-(sp)
        move.w d1,-(sp)
        moveq #0,d1
        move.b base,d1
        lsl.w #8,d1
        add.w d1,d2
        move.w (sp)+,d1
        tst.b setup_on
        move.w d1,(a0)
        move.w d2,8(a0)
        tst.b setup_off
        move.w (sp)+,d2
        rts

; d0 which 32 KB of our memory the picture is in: the latch wants the real address
show:   move.w d1,-(sp)
        moveq #0,d1
        move.b base,d1
        lsl.w #2,d1
        add.w d1,d0
        move.b d0,screen_latch
        move.w (sp)+,d1
        rts

; Calls a1, and adds one to d4 if it ends in an exception, which comes back to here.
try:    move.l #.thrown,resume
        move.l sp,saved_sp
        jsr (a1)
        rts
.thrown: addq.w #1,d4
        rts
try_read: lea .read,a1
        bra try
.read:  tst.w (a2)
        rts
try_write: lea .write,a1
        bra try
.write: move.w d0,(a2)
        rts
caught: movea.l saved_sp,sp
        move.l resume,-(sp)
        rts

level1: btst #2,status          ; low: the retrace
        bne .timer
        tst.b retrace_off
        tst.b retrace_on
        addq.l #1,frames
.timer: btst #6,parallel+104
        beq .disk
        tst.b parallel+32
        addq.w #1,ticks_b
.disk:  btst #4,cops
        beq .none
        addq.w #1,ticks_disk
        move.b #2,disk
.acknowledged: btst #4,cops
        bne .acknowledged
.none:  rte
level2: tst.b cops+8
        addq.w #1,ticks_a
        rte
level7: move.w parity_address,fault_a
        tst.b parity_test_off
        addq.w #1,nmis
        tst.b parity_off
        tst.b soft_off
        rte
unexpected: move.w #$2700,sr
        lea t_unexpected,a0
        bsr print
        move.l 2(sp),d0
        swap d0
        bsr hex4
        swap d0
        bsr hex4
.stop:  bra .stop

next_frame: move.l d0,-(sp)
        move.l frames,d0
.wait:  cmp.l frames,d0
        beq .wait
        move.l (sp)+,d0
        rts
pause:  bsr next_frame
        dbra d1,pause
        rts

contrast: move.b #$10,parallel
        move.b d1,parallel+120
        move.b #$90,parallel
        rts

; d0 a byte from the COP421. It has to see CA2 high for two of its cycles before the read.
get_byte: btst #1,cops+26
        beq get_byte
        moveq #30,d0
.wait:  dbra d0,.wait
        move.b cops+2,d0
        rts
; d0 an order for it: on the lines while it says that it is ready
order:  move.b d0,cops+30
.busy:  btst #6,cops
        beq .busy
.ready: btst #6,cops
        bne .ready
        move.b #$FF,cops+6
.taken: btst #6,cops
        beq .taken
        clr.b cops+6
        rts

; ---- writing ----
; a0 a text, and then GOOD, or BAD if bit d0 of d7 is set
verdict: move.w d0,-(sp)
        bsr print
        move.w (sp)+,d0
        lea t_good,a0
        btst d0,d7
        beq .good
        lea t_bad,a0
.good:  bsr print
newline: add.l #row_bytes*12,line_at
        move.l line_at,at
        clr.b d0
        bra note

print:  move.b (a0)+,d0
        beq .end
        bsr letter
        bra print
.end:   rts

; Each number has a space after it.
hex4:   move.w d0,-(sp)
        lsr.w #8,d0
        bsr digits
        move.w (sp)+,d0
hex2:   bsr digits
        move.l d0,-(sp)
        moveq #32,d0
        bsr letter
        move.l (sp)+,d0
        rts
digits: move.l d0,-(sp)
        lsr.b #4,d0
        bsr digit
        move.l (sp),d0
        bsr digit
        move.l (sp)+,d0
        rts
digit:  and.w #15,d0
        cmp.w #10,d0
        bcs .number
        addq.w #7,d0
.number: add.w #48,d0

; d0 a letter
letter: movem.l d0-d1/a0-a1,-(sp)
        and.w #$7F,d0
        bsr note
        sub.w #font_first,d0
        lsl.w #3,d0
        lea font,a0
        adda.w d0,a0
        movea.l at,a1
        addq.l #1,at
        moveq #7,d1
.row:   move.b (a0)+,(a1)
        adda.l #row_bytes,a1
        dbra d1,.row
        movem.l (sp)+,d0-d1/a0-a1
        rts
note:   move.l a1,-(sp)
        movea.l text_at,a1
        move.b d0,(a1)
        addq.l #1,text_at
        movea.l (sp)+,a1
        rts

t_title: db "VITRINE LISA TEST",0
t_registers: db " SEGMENT REGISTERS ",0
t_memory: db "MEMORY ",0
t_kilobytes: db "KB HEX ",0
t_processor: db "PROCESSOR ",0
t_segments: db "SEGMENTS AND CONTEXTS ",0
t_parity: db "PARITY ",0
t_vias: db "VIA TIMERS ",0
t_interrupts: db "INTERRUPTS ",0
t_retrace: db "FRAME STATUS SYNC SERIAL ",0
t_scc: db "SCC ",0
t_disk: db "DISK CONTROLLER ",0
t_connected: db "WITH HARD DISK",0
t_no_disk: db "NO HARD DISK",0
t_keyboard: db "KEYBOARD ",0
t_clock: db "CLOCK ",0
t_keys: db "KEYS ",0
t_done: db "CONTRAST SCREENS NOTES DONE",0
t_good: db "GOOD",0
t_bad:  db "BAD",0
t_unexpected: db " UNEXPECTED EXCEPTION ",0
patterns: db $AA,$55,$CC,$33,$F0,$0F,$FF,$00
; how long each half is, and the port with the volume in bits 1 to 3
notes:  db 100,$83
        db 70,$89
        db 50,$8F
        include "../common/font.asm"
