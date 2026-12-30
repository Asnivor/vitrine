; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A test ROM for the Poly-8813, in place of the first of its disk system (0400-07FF): our monitor (poly88.asm) goes
; to it. It writes what it finds on the screen at 1800 and,
; as plain text, in the board's own RAM from 0D00: the sectors' interrupts, track 0 and the step inwards, a sector
; read from the disk in drive 1 (system.asm: its text is shown), one written and read back, and the single step's
; interrupt.
;
;   python tools/testrom/asm.py disk.asm disk.bin --size 1024

        cpu 8080

SCREEN  equ $1800               ; 16 lines of 64; bit 7 makes a byte a letter
COLUMNS equ 64
LOG     equ $0D00
AT      equ $0C00               ; where the next letter goes on the screen
LOGAT   equ $0C02
HOLES   equ $0C08               ; how many sectors have passed
SECTOR  equ $0C09               ; the last one's port B
STEPS   equ $0C0A               ; how many instructions ran in the single step
STACK   equ $0E00               ; the board's RAM again: its top is 0DFF
BUFFER  equ $2000

SSDA    equ $20                 ; the MC6852: control and status
BYTES   equ $21                 ; and its bytes
DRIVE   equ $28                 ; the 8255
HOLE    equ $29
LINES   equ $2A
SETBIT  equ $2B

        org $0400
        jmp start
        jmp irq2                ; a sector's hole
        jmp irq7                ; the single step

start:  lxi sp,STACK
        lxi h,SCREEN
.clear: mvi m,$A0
        inx h
        mov a,h
        cpi $1C
        jnz .clear
        lxi h,LOG
        shld LOGAT
        xra a
        sta HOLES
        sta STEPS
        lxi h,SCREEN
        shld AT
        lxi d,t_name
        call print

        mvi a,$86               ; port B is strobed
        out SETBIT
        mvi a,$0B               ; eight bits, two bytes at a time
        out SSDA
        mvi a,$18
        out BYTES
        mvi a,$40               ; two sync bytes, which the chip finds itself
        out SSDA
        mvi a,$0C
        out BYTES
        mvi a,$80               ; and are E6
        out SSDA
        mvi a,$E6
        out BYTES
        mvi a,1                 ; drive 1, its motor and the interrupt
        out DRIVE
        mvi a,7
        out SETBIT
        mvi a,5
        out SETBIT

        lxi h,SCREEN+COLUMNS
        shld AT
        lxi d,t_holes
        call print
        ei
.wait:  lda HOLES
        cpi 12
        jc .wait
        di
        lxi d,t_good
        call print

        lxi h,SCREEN+COLUMNS*2  ; the head starts on track 0, and leaves it with a step
        shld AT
        lxi d,t_track
        call print
        lda SECTOR
        ani $10
        jz .off
        mvi a,13
        out SETBIT
        mvi a,15
        out SETBIT
        mvi a,14
        out SETBIT
        lda HOLES
        adi 2
        mov b,a
        ei
.pass:  lda HOLES
        cmp b
        jnz .pass
        di
        lda SECTOR
        ani $10
        lxi d,t_good
        jz .on
.off:   lxi d,t_fail
.on:    call print

        lxi h,SCREEN+COLUMNS*3  ; track 1, sector 2: a text
        shld AT
        lxi d,t_read
        call print
        mvi c,2
        call read
        cnz bad
        lxi d,BUFFER
        call print

        lxi h,SCREEN+COLUMNS*4  ; track 1, sector 5, written and read again
        shld AT
        lxi d,t_write
        call print
        lxi h,BUFFER
.fill:  mov a,l
        xri $5A
        mov m,a
        inr l
        jnz .fill
        mvi c,5
        call write
        mvi m,0                 ; so that it must come from the disk
        mvi c,5
        call read
        cnz bad
        lxi h,BUFFER
        lxi d,t_good
.same:  mov a,l
        xri $5A
        cmp m
        cnz bad
        inr l
        jnz .same
        call print

        lxi h,SCREEN+COLUMNS*5  ; one instruction after the return, then the interrupt
        shld AT
        lxi d,t_step
        call print
        mvi a,4                 ; without the disk's in between, or those that wait
        out SETBIT
        in HOLE
        lxi h,.one
        push h
        ei
        nop
        nop
        out $0C
        ret
.one:   mvi b,1
        mvi b,2
        mvi b,3
        di
        lda STEPS
        cpi 1
        lxi d,t_good
        cnz bad
        call print
idle:   jmp idle

bad:    lxi d,t_fail
        ret

; Waits for the hole of the sector before C, and gives the program the holes from there on.
before: mov a,c
        adi 9
        daa
        ani $0F
        mov b,a
.next:  in LINES
        rrc
        jnc .next
        in HOLE
        ani $0F
        cmp b
        jnz .next
        ret

; Reads sector C of this track to the buffer. Not zero if its number or its sum is wrong.
read:   call before
        mvi a,$CB
        out SSDA
        mvi a,$C0
        out SSDA
        mvi a,11                ; from the next hole on
        out SETBIT
.hole:  in LINES
        rrc
        jnc .hole
        in HOLE
        call pair
        mov a,e
        xri $80
        cmp c
        push psw
        lxi h,BUFFER
        lxi b,0
.next:  call pair
        mov m,e
        inx h
        mov m,d
        inx h
        xchg
        dad b
        mov b,h
        mov c,l
        xchg
        mov a,l
        ora a
        jnz .next
        call pair               ; the sum's other half
        xchg
        dad b
        inx h
        mvi a,10
        out SETBIT
        pop psw
        rnz
        mov a,h
        ora l
        ret
pair:   in SSDA
        rrc
        jnc pair
        in BYTES
        mov e,a
        in BYTES
        mov d,a
        ret

; Writes the buffer to sector C of track 1.
write:  call before
        mvi a,$CB
        out SSDA
        mvi a,$C0
        out SSDA
        mvi a,9
        out SETBIT
        lxi d,0
        mvi b,5
.zeros: call send
        dcr b
        jnz .zeros
        lxi d,$E6E6
        call send
        mov a,c
        ori $80
        mov e,a
        mvi d,1
        call send
        lxi h,BUFFER
        lxi b,0
.next:  mov e,m
        inx h
        mov d,m
        inx h
        call send
        xchg
        dad b
        mov b,h
        mov c,l
        xchg
        mov a,l
        ora a
        jnz .next
        mov a,c
        cma
        mov e,a
        mov a,b
        cma
        mov d,a
        call send
        mvi a,8
        out SETBIT
        lxi h,BUFFER
        ret
send:   in SSDA
        ani 2
        jz send
        mov a,e
        out BYTES
        mov a,d
        out BYTES
        ret

; Writes the text at DE on the screen and in the log.
print:  ldax d
        ora a
        rz
        call put
        inx d
        jmp print
put:    push h
        push psw
        lhld AT
        ori $80
        mov m,a
        inx h
        shld AT
        pop psw
        lhld LOGAT
        mov m,a
        inx h
        shld LOGAT
        pop h
        ret

irq2:   push psw
        push h
        in HOLE
        sta SECTOR
        lxi h,HOLES
        inr m
        pop h
        pop psw
        ei
        ret

irq7:   push psw
        mov a,b
        sta STEPS
        pop psw
        ret

t_name: db "POLY-8813 TEST ROM",0
t_holes: db "HOLES",0
t_track: db "TRACK 0",0
t_read: db "READ ",0
t_write: db "WRITE",0
t_step: db "STEP",0
t_good: db " GOOD",0
t_fail: db " FAIL",0

        ds $0800-$,$FF
