; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Compis's keyboard, an 8748. Each row that has changed goes to the computer as two bytes: the row's number, with bits 4
; and 5 for its ninth and tenth contact, and its eight others, a set bit for a closed one. Row 9 is the four keys on port 2,
; in the second byte's high half.
; A byte from the computer comes back with its bits turned round, after twenty turns of the loudspeaker with that byte for
; its pitch, or none for 0.
;
; The bus has the row in its low half, the loudspeaker on bit 5 and the line on bit 7. A bit is 100 cycles, 1,344 a second.
        cpu mcs48
seen equ $20                    ; what was sent of each row, and its number with two contacts
numbers equ $2A
rows equ 10
idle equ $80
        org 0
start:
        mov a,#idle
        outl bus,a
        mov r0,#seen
        mov r2,#rows
        clr a
.clear:
        mov @r0,a
        inc r0
        djnz r2,.clear
        mov r2,#rows            ; now at `numbers`
.number:
        mov @r0,a
        inc r0
        inc a
        djnz r2,.number

scan:
        mov r0,#seen
        mov r1,#numbers
        mov r3,#0
.row:
        jni receive
        mov a,r3
        inc a
        orl a,#idle
        outl bus,a
        in a,p1
        cpl a
        mov r5,a                ; the contacts
        in a,p2
        cpl a
        mov r4,a
        mov a,r3
        xrl a,#rows-1
        jnz .plain
        mov a,r4                ; the last row is the keys on port 2
        anl a,#$F0
        mov r5,a
        mov r4,#0
.plain:
        mov a,r4
        anl a,#3
        swap a
        orl a,r3
        mov r4,a                ; the number
        xrl a,@r1
        jnz .changed
        mov a,r5
        xrl a,@r0
        jz .next
.changed:
        mov a,r4
        mov @r1,a
        call send
        mov a,r5
        mov @r0,a
        call send
.next:
        inc r0
        inc r1
        inc r3
        mov a,r3
        xrl a,#rows
        jnz .row
        jmp scan

send:
        mov r6,#9
        mov r7,a
        clr a                   ; the start
        outl bus,a
.bit:                           ; 100 cycles from one outl to the next
        mov r2,#41              ; 2 + 82
        djnz r2,$
        mov a,r7                ; 1
        jb0 .one                ; 2
        clr a                   ; 1
        nop                     ; 1
        jmp .set                ; 2
.one:
        mov a,#idle             ; 2
        jmp .set                ; 2
.set:
        djnz r6,.more           ; 2
        mov a,#idle             ; two stop bits
        outl bus,a
        mov r2,#100
        djnz r2,$
        ret
.more:
        outl bus,a              ; 2
        mov a,r7                ; 1
        rr a                    ; 1
        mov r7,a                ; 1
        jmp .bit                ; 2: 100 altogether

receive:
        mov r2,#70              ; to the middle of the first bit
        djnz r2,$
        mov r3,#8
        mov r4,#0
.bit:                           ; 100 cycles from one jni to the next
        clr c                   ; 1
        jni .low                ; 2
        clr c                   ; 1
        cpl c                   ; 1
        jmp .shift              ; 2
.low:
        nop                     ; 1
        nop                     ; 1
        nop                     ; 1
        nop                     ; 1
.shift:
        mov a,r4                ; 1
        rrc a                   ; 1
        mov r4,a                ; 1
        mov r2,#43              ; 2
        djnz r2,$               ; 86
        djnz r3,.bit            ; 2: 100 altogether
        mov a,r4
        jz .answer
        mov r6,#40
        mov r5,#idle
.beep:
        mov a,r5
        xrl a,#$20
        mov r5,a
        outl bus,a
        mov a,r4
        mov r2,a
        djnz r2,$
        djnz r6,.beep
.answer:
        mov a,#idle
        outl bus,a
        mov a,r4
        cpl a
        call send
        jmp scan
