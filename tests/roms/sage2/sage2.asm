; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A ROM of our own for the Sage II. It sets the terminal's line up, sizes and tests the memory before it has a stack, then
; reads the switches, times a loop by both timers through the 8259, asks for the 8255's and the 8251's interrupts, prints
; a character and waits for the printer's acknowledge, lets the disk controller go and asks it about its drives, rings
; the terminal's bell and shows every character that the terminal sends. All it finds is written on the terminal.
;
; After a reset the ROM is at 0 too; the first instruction, at its own address, puts the RAM there.
        cpu 68000

; ---- the machine: each device is on the odd bytes ----
baud equ $FFC001        ; 8253 U75: counters 0 to 2, then the control word, two bytes apart
switches equ $FFC021    ; 8255: J7, J6, the drives' lines, control
pic equ $FFC041         ; 8259
fdc equ $FFC051         ; uPD765: status, then data
ports equ $FFC061       ; 8255: the printer's data, status, the control lines, control
term equ $FFC071        ; 8251: data, then status and control
timers equ $FFC081      ; 8253 U74

; ---- memory ----
vars equ $400
ticks equ vars          ; interrupts of the 8259's input 0
ticks6 equ vars+2       ; and of its input 6
softs equ vars+4        ; of its input 7
acks equ vars+6         ; of its input 5
disks equ vars+8        ; of the disk controller, at level 6
others equ vars+10      ; of any other input
sents equ vars+14       ; of its input 2
key equ vars+12         ; the terminal's last character
have equ vars+13
stack equ $1000

        org $FE0000
        dwbe 0,stack
        dwbe start>>16,start&$FFFF

start:  move.w #$2700,sr
        move.b #$92,switches+6  ; A and B in, C out
        move.b #$B8,switches+4  ; the controller held in reset, no drive, the motors off
        move.b #$82,ports+6       ; the printer's data out, the status in
        move.b #$F1,ports+4     ; nothing asked of the printer or of the 8259
        move.b #$0C,ports+6     ; and no acknowledge left from the strobe line's first moments
        move.b #$0D,ports+6
; the terminal's line: 8 bits, no parity, 19200 baud from 615 kHz
        move.b #0,term+2
        move.b #0,term+2
        move.b #0,term+2
        move.b #$40,term+2
        move.b #$4E,term+2
        move.b #$27,term+2
        move.b #$76,baud+6
        move.b #2,baud+2
        move.b #0,baud+2

; the memory: its size by a word in every 128K, then every long word with its own address
        moveq #0,d7             ; what went wrong
        lea 0,a0
.size:  move.w #$A5A5,(a0)
        cmp.w #$A5A5,(a0)
        bne .sized
        move.w #$5A5A,(a0)
        cmp.w #$5A5A,(a0)
        bne .sized
        adda.l #$20000,a0
        cmpa.l #$80000,a0
        bne .size
.sized: move.l a0,d6
        lea 0,a1
.fill:  move.l a1,(a1)+
        cmpa.l a0,a1
        bne .fill
        lea 0,a1
.check: move.l (a1),d0
        cmp.l a1,d0
        bne .bad
        addq.l #4,a1
        cmpa.l a0,a1
        bne .check
        bra .good
.bad:   moveq #1,d7
.good:  lea stack,sp
        lea 8,a1
        moveq #61,d0
.vector: move.l #unexpected,(a1)+
        dbra d0,.vector
        move.l #irq1,$64
        move.l #irq5,$74
        move.l #irq6,$78
        lea vars,a1
        moveq #7,d0
.clear: clr.w (a1)+
        dbra d0,.clear

        lea t_title,a0
        bsr print
        lea t_memory,a0
        bsr print
        move.l d6,d0
        lsr.l #8,d0
        lsr.l #2,d0
        bsr hex4
        lea t_kilobytes,a0
        bsr print
        lea t_good,a0
        tst.w d7
        beq .memory
        lea t_bad,a0
.memory: bsr print

        lea t_switches,a0
        bsr print
        move.b switches,d0
        bsr hex2
        move.b switches+2,d0
        bsr hex2
        bsr newline

; the timers: U74's counter 1 makes 1 kHz of the 64 kHz for its counter 2, which asks every 50 ms at input 0; U75's
; counter 0 makes 1 kHz for U74's counter 0, which asks every 20 ms at input 6
        move.b #$12,pic         ; edges, alone, no fourth word
        move.b #$00,pic+2
        move.b #$BE,pic+2       ; inputs 0 and 6
        move.b #$76,timers+6
        move.b #64,timers+2
        move.b #0,timers+2
        move.b #$B4,timers+6
        move.b #50,timers+4
        move.b #0,timers+4
        move.b #$36,baud+6
        move.b #64,baud
        move.b #0,baud
        move.b #$34,timers+6
        move.b #20,timers
        move.b #0,timers
        move.w #$2000,sr
.first: tst.w ticks
        beq .first
        move.w ticks,d1
        moveq #0,d2
        clr.w ticks6
.count: addq.l #1,d2
        cmp.w ticks,d1
        beq .count
        move.w ticks6,d3
        move.b #$5F,pic+2       ; inputs 5 and 7 from here
        lea t_timers,a0
        bsr print
        move.w d2,d0
        bsr hex4
        move.w d3,d0
        bsr hex2
        bsr newline

; the 8255's own line to input 7
        lea t_software,a0
        bsr print
        move.b #$05,ports+6
        nop
        nop
        move.w softs,d0
        bsr verdict

; the terminal's 8251 asks at input 2 as each character leaves its buffer, though that is at once
        lea t_serial,a0
        bsr print
.idle:  btst #2,term+2
        beq .idle
        move.b #$5B,pic+2
        nop                     ; the 8259 remembers the characters before this one
        nop
        clr.w sents
        move.b #32,term
        nop
        nop
        move.b #$5F,pic+2
        move.w sents,d0
        bsr verdict

; the printer: a character, a strobe, and its acknowledge at input 5
        lea t_printer,a0
        bsr print
        move.b ports+2,d0
        bsr hex2
        move.b #$53,ports
        move.b #$08,ports+6
        move.b #$09,ports+6
        nop
        nop
        move.w acks,d0
        bsr verdict

; the disk controller: let go with its drives ready, it says so four times; then the left drive
        lea t_disk,a0
        bsr print
        move.b #$BA,switches+4
        move.b #$3A,switches+4
        bsr fdc_wait
        move.b #$05,switches+6  ; its interrupt reaches the 68000
        nop
        nop
        move.w disks,d0
        bsr hex2
        moveq #3,d4
.ready: moveq #8,d0
        bsr fdc_put
        bsr fdc_get
        bsr hex2
        bsr fdc_get
        dbra d4,.ready
        move.b #$12,switches+4  ; the left drive, its motor on
        moveq #4,d0
        bsr fdc_put
        moveq #0,d0
        bsr fdc_put
        bsr fdc_get             ; the drive's own status
        bsr hex2
        moveq #7,d0
        bsr fdc_put
        moveq #0,d0
        bsr fdc_put
        bsr fdc_wait            ; the head is at track 0
        moveq #8,d0
        bsr fdc_put
        bsr fdc_get
        bsr hex2
        bsr fdc_get
        bsr hex2
        move.b #$3A,switches+4
        bsr newline

        lea t_others,a0
        bsr print
        move.w others,d0
        bsr hex2
        bsr newline
        moveq #7,d0             ; the bell
        bsr letter
        lea t_keys,a0
        bsr print
.keys:  tst.b have
        beq .keys
        move.w #$2700,sr
        move.b key,d0
        clr.b have
        move.w #$2000,sr
        bsr hex2
        bra .keys

; "GOOD" for one interrupt, and no other number
verdict: lea t_good,a0
        cmp.w #1,d0
        beq print
        lea t_bad,a0

; a0 the text, which ends with 0
print:  move.b (a0)+,d0
        beq .end
        bsr letter
        bra print
.end:   rts

newline: lea t_newline,a0
        bra print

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

; d0 a character for the terminal, once the last has gone
letter: btst #2,term+2
        beq letter
        move.b d0,term
        rts

; d0 to the controller when it asks for a byte
fdc_put: move.w #$FFFF,d1
.wait:  move.b fdc,d2
        and.b #$C0,d2
        cmp.b #$80,d2
        beq .give
        dbra d1,.wait
        rts
.give:  move.b d0,fdc+2
        rts

; d0 from the controller, or FF when it has none
fdc_get: move.w #$FFFF,d1
.wait:  move.b fdc,d2
        and.b #$C0,d2
        cmp.b #$C0,d2
        beq .take
        dbra d1,.wait
        move.b #$FF,d0
        rts
.take:  move.b fdc+2,d0
        rts

; waits for the controller's INT, which the second 8255 shows, for a second at most
fdc_wait: move.l #$40000,d1
.wait:  btst #0,ports+2
        bne .done
        subq.l #1,d1
        bne .wait
.done:  rts

; ---- the interrupts ----
; The 8259 gets no acknowledge from the 68000: its poll command says which input it was.
irq1:   move.l d0,-(sp)
        move.b #$0C,pic
        move.b pic,d0
        and.w #7,d0
        bne .six
        addq.w #1,ticks
        bra .done
.six:   cmp.w #6,d0
        bne .seven
        addq.w #1,ticks6
        bra .done
.seven: cmp.w #7,d0
        bne .five
        addq.w #1,softs
        move.b #$04,ports+6     ; the line down again
        bra .done
.five:  cmp.w #2,d0
        bne .ack
        addq.w #1,sents
        bra .done
.ack:   cmp.w #5,d0
        bne .other
        addq.w #1,acks
        move.b #$0C,ports+6     ; the acknowledge cleared
        move.b #$0D,ports+6
        bra .done
.other: addq.w #1,others
.done:  move.b #$20,pic
        move.l (sp)+,d0
        rte

irq5:   move.b term,key
        move.b #1,have
        rte

irq6:   move.b #$04,switches+6  ; no more of them
        addq.w #1,disks
        rte

unexpected: move.w #$2700,sr
        lea t_unexpected,a0
        bsr print
.stop:  stop #$2700
        bra .stop

t_title: db "VITRINE SAGE II TEST",13,10,0
t_memory: db "MEMORY ",0
t_kilobytes: db "KB HEX ",0
t_good: db "GOOD",13,10,0
t_bad:  db "BAD",13,10,0
t_switches: db "SWITCHES ",0
t_timers: db "TIMERS ",0
t_software: db "8255 INTERRUPT ",0
t_printer: db "PRINTER ",0
t_serial: db "8251 INTERRUPT ",0
t_disk: db "DISK ",0
t_others: db "OTHER INTERRUPTS ",0
t_keys: db "KEYS ",0
t_unexpected: db " UNEXPECTED",0
t_newline: db 13,10,0
