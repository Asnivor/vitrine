; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Exeldisk, 8K. The main ROM (main.asm) knows the unit by the first byte, at $8000, and calls $C800,
; where the ROM's second 2K always are. This tests the unit's 40K and its paging, and then reads three sectors of our disk
; (disk.asm), writes one and reads it again. It puts words with the main ROM's routines.

        cpu tms7000
PRINT   equ $FFE8
VERDICT equ $FFEB
BUFFER  equ $C500
; Registers: these two as main.asm has them
TEXT    equ 5
FAULT   equ 10
HERE    equ 21
END     equ 22
SIDE    equ 23
SECTOR  equ 24
VALUE   equ 25
; The unit's ports: the control latch, whose lowest two bits name the disk controller's register; a write to it; the fetch
; of what it has, and that.
CONTROL equ 64
WRITE   equ 65
FETCH   equ 66
FETCHED equ 67
DRIVE   equ $04                 ; and with the unit's ROM and RAM in

        org $C000
        db $5A,"OUR OWN EXELDISK ROM"

        org $C800
start:  movd %t_ram,r(TEXT)
        call @PRINT
        clr r(FAULT)
        movp %DRIVE,p(CONTROL)
        movd %$0200,r(HERE)
        mov %$80,r(END)
        call @fill
        movd %$D000,r(HERE)
        mov %$F0,r(END)
        call @fill
        movp %DRIVE+$70,p(CONTROL)      ; ROM out, both RAMs out
        lda @$8000
        cmp %$5A,a
        jeq .wrong
        lda @$D001
        cmp %$D1,a
        jeq .wrong
        lda @$0200
        cmp %$02,a
        jne .out
.wrong: mov %1,r(FAULT)
.out:   movp %DRIVE,p(CONTROL)
        movd %$0200,r(HERE)
        mov %$80,r(END)
        call @check
        movd %$D000,r(HERE)
        mov %$F0,r(END)
        call @check
        mov r(FAULT),a
        call @VERDICT

        movd %t_disk,r(TEXT)
        call @PRINT
        clr r(FAULT)
        clr r(SIDE)
        dint
        clr a                   ; to track 0
        call @command
        mov %1,r(SECTOR)
        mov %$01,r(VALUE)
        call @read_same
        mov %$80,r(SIDE)
        mov %3,r(SECTOR)
        mov %$13,r(VALUE)
        call @read_same
        clr r(SIDE)
        mov %$50,a              ; a step in, and the track register with it
        call @command
        mov %5,r(SECTOR)
        mov %$25,r(VALUE)
        call @read_same

        movd %BUFFER,r(HERE)    ; a sector of ours over it
.make:  mov r(HERE),a
        xor %$3C,a
        sta *r(HERE)
        inc r(HERE)
        jne .make
        mov %$A0,a
        call @transfer
        call @read
        movd %BUFFER,r(HERE)
.same:  mov r(HERE),a
        xor %$3C,a
        cmpa *r(HERE)
        jeq .good
        mov %1,r(FAULT)
.good:  inc r(HERE)
        jne .same
        eint
        mov r(FAULT),a
        br @VERDICT

; memory from HERE to END's page: each byte its address's halves, one over the other
fill:   mov r(HERE-1),a
        xor r(HERE),a
        sta *r(HERE)
        inc r(HERE)
        jne fill
        inc r(HERE-1)
        cmp r(END),r(HERE-1)
        jne fill
        rets
check:  mov r(HERE-1),a
        xor r(HERE),a
        cmpa *r(HERE)
        jeq .good
        mov %1,r(FAULT)
.good:  inc r(HERE)
        jne check
        inc r(HERE-1)
        cmp r(END),r(HERE-1)
        jne check
        rets

; a sector that is VALUE all through
read_same: call @read
        movd %BUFFER,r(HERE)
.next:  lda *r(HERE)
        cmp r(VALUE),a
        jeq .good
        mov %1,r(FAULT)
.good:  inc r(HERE)
        jne .next
        rets

; the command A, to its end
command: call @tell
.wait:  btjzp %$08,p(CONTROL),.wait
        br @status
tell:   mov a,b
        mov %DRIVE,a
        or r(SIDE),a
        movp a,p(CONTROL)
        movp b,p(WRITE)
        rets
; a fault, unless the controller has none
status: mov %DRIVE,a
        or r(SIDE),a
        movp a,p(CONTROL)
        movp p(FETCH),a
        movp p(FETCHED),a
        and %$18,a
        jeq .good
        mov %1,r(FAULT)
.good:  rets

read:   mov %$80,a
; SECTOR to or from the buffer, by the command A
transfer: push a
        mov %DRIVE+2,a
        or r(SIDE),a
        movp a,p(CONTROL)
        mov r(SECTOR),a
        movp a,p(WRITE)
        movd %BUFFER,r(HERE)
        pop a
        push a
        call @tell
        mov %DRIVE+3,a
        or r(SIDE),a
        movp a,p(CONTROL)
        pop a
        btjo %$20,a,.write
.read:  btjop %$08,p(CONTROL),status
        btjzp %$02,p4,.read
        movp p(FETCH),a
        movp p(FETCHED),a
        sta *r(HERE)
        inc r(HERE)
        jne .read
.end:   btjzp %$08,p(CONTROL),.end
        jmp status
.write: btjop %$08,p(CONTROL),status
        btjzp %$02,p4,.write
        lda *r(HERE)
        movp a,p(WRITE)
        inc r(HERE)
        jne .write
        jmp .end

t_ram:  db 10,"EXELDISK 40K ",0
t_disk: db 10,"DISK ",0
