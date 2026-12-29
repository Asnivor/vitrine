; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A test cartridge for the Virtual Boy: the processor's sums, floating point, strings of bits and exceptions, the
; memories, the timer against the mirrors, all four kinds of world, the sound and every button.
; python tools/testrom/asm.py tests/roms/vboy/vboy.asm tests/roms/vboy/vboy.vb --size 0x2000

        cpu v810
        org $07000000

MAP equ $00020000                        ; the first map, 64 characters wide
PARAMETERS equ $00030000
WORLDS equ $0003D800
COLUMNS equ $0003DC00
OBJECTS equ $0003E000
VIP equ $0005F800
CHARACTERS equ $00078000
SOUND equ $01000000
PORTS equ $02000000
RAM equ $05000000                        ; the text again, 48 bytes a line
SPARE equ $05001000
KEPT equ $06000000
STACK equ $0500FFFC

; r9 counts faults. The interrupts have r20 to r25: r21 counts frames, r22 pictures drawn, r23 the timer, r25 traps.
start:
        mov #STACK, sp
        mov #$1000, r1
        ldsr r1, psw                     ; no interrupts yet
        movea $2, r0, r1
        ldsr r1, chcw                    ; the cache on
        mov 0, r9
        mov 0, r25

; ---- the memory ----
        mov #RAM, r6
        mov #$8000, r7
.fill:  st.h r7, 0[r6]
        add 2, r6
        add -1, r7
        bne .fill
        mov #RAM, r6
        mov #$8000, r7
.look:  ld.h 0[r6], r1
        andi $FFFF, r1, r1
        cmp r7, r1
        be .same
        add 1, r9
.same:  st.h r0, 0[r6]
        add 2, r6
        add -1, r7
        bne .look
        mov #KEPT, r6
        mov #$1234ABCD, r2
        st.w r2, 16[r6]
        ld.w 16[r6], r1
        call check

; ---- the picture: nothing on it, our letters as the characters 32 to 95 ----
        mov #MAP, r6
        mov #$20000, r7
.clear: st.w r0, 0[r6]
        add 4, r6
        add -4, r7
        bne .clear
        mov #COLUMNS, r6
        mov #$200, r7
        movea $3C, r0, r1
.table: st.h r1, 0[r6]
        add 2, r6
        add -1, r7
        bne .table
        mov #letters, r6
        mov #CHARACTERS+32*16, r7
        movea 64*8, r0, r8
.letter: ld.b 0[r6], r1
        mov 0, r2
        mov 8, r5
.dot:   shl 2, r2                        ; the rightmost dot first, which ends up highest
        andi 1, r1, r10
        be .paper
        add 3, r2
.paper: shr 1, r1
        add -1, r5
        bne .dot
        st.h r2, 0[r7]
        add 1, r6
        add 2, r7
        add -1, r8
        bne .letter

        mov #title, r10
        mov 0, r11
        call print
        mov #ram_good, r10
        mov #ram_bad, r12
        mov 2, r11
        call verdict

; ---- the processor ----
        mov #$7FFFFFFF, r1
        add 1, r1
        stsr psw, r1
        andi 15, r1, r1
        mov 6, r2                        ; negative, too large
        call check
        mov #-100000, r1
        mov #70000, r4
        mul r4, r1
        mov #$5EC47A00, r2
        mov r30, r5
        call check
        mov r5, r1
        mov -2, r2
        call check
        mov #-100, r1
        mov 7, r4
        div r4, r1
        mov -14, r2
        call check
        mov r30, r1
        mov -2, r2
        call check
        mov #$12345678, r1
        xb r1
        xh r1
        mov #$78561234, r2
        call check
        rev r1, r1
        mov #$2C486A1E, r2
        call check
        movea 1000, r0, r1
        mov -3, r4
        mpyhw r4, r1
        movea -3000, r0, r2
        call check
        mov #sums_good, r10
        mov #sums_bad, r12
        mov 3, r11
        call verdict

        mov #$3FC00000, r1               ; 1.5
        mov #$40100000, r4               ; 2.25
        mulf.s r4, r1
        mov #$40580000, r2               ; 3.375
        call check
        mov #$3F400000, r4               ; 0.75
        divf.s r4, r1
        mov #$40900000, r2               ; 4.5
        call check
        mov #$3FC00000, r4
        subf.s r4, r1
        cvt.sw r1, r1
        mov 3, r2
        call check
        cvt.ws r1, r4                    ; 1 / 3
        mov #$3F800000, r1
        divf.s r4, r1
        mov #$3EAAAAAB, r2
        call check
        stsr psw, r1
        andi $3F0, r1, r1
        movea $10, r0, r2                ; not exact
        call check
        mov #float_good, r10
        mov #float_bad, r12
        mov 4, r11
        call verdict

        mov #SPARE, r30
        mov #$89ABCDEF, r1
        st.w r1, 0[r30]
        mov #$01234567, r1
        st.w r1, 4[r30]
        mov 4, r27
        mov #SPARE+16, r29
        mov 8, r26
        movea 40, r0, r28
        movbsu
        mov #SPARE, r6
        ld.w 16[r6], r1
        mov #$9ABCDE00, r2
        call check
        ld.w 20[r6], r1
        mov #$5678, r2
        call check
        mov #SPARE+16, r30               ; the first one in the copy
        mov 0, r27
        movea 64, r0, r28
        mov 0, r29
        sch1bsu
        mov r29, r1
        movea 9, r0, r2
        call check
        mov #strings_good, r10
        mov #strings_bad, r12
        mov 5, r11
        call verdict

        ldsr r0, psw
        mov 5, r1
        div r0, r1
        trap 3
        trap 19
        dw $6C00                         ; an instruction that there isn't
        mov r25, r1
        movea $1111, r0, r2
        call check
        mov #traps_good, r10
        mov #traps_bad, r12
        mov 6, r11
        call verdict

; ---- the picture's parts ----
        mov #worlds, r6
        mov #WORLDS+27*32, r7
        movea 5*16, r0, r8
        call copy
        mov #objects, r6
        mov #OBJECTS, r7
        movea 4*4, r0, r8
        call copy
        mov #PARAMETERS, r7              ; eight lines, each further along, less so for the right eye
        mov 0, r1
.bias:  st.h r1, 0[r7]
        mov r1, r2
        shr 1, r2
        st.h r2, 2[r7]
        add 4, r7
        add 1, r1
        cmp 8, r1
        bne .bias
        mov #PARAMETERS+$200, r7         ; 48 lines at twice the size, leaning
        mov 0, r1
.lean:  st.h r1, 0[r7]
        mov 3, r2
        st.h r2, 2[r7]
        mov r1, r2
        shl 2, r2
        st.h r2, 4[r7]
        movea $100, r0, r2
        st.h r2, 6[r7]
        movea $20, r0, r2
        st.h r2, 8[r7]
        addi 16, r7, r7
        add 1, r1
        movea 48, r0, r2
        cmp r2, r1
        bne .lean
        mov #VIP, r6
        mov #registers, r5
.set:   ld.h 0[r5], r7                   ; which, and what goes there
        cmp 0, r7
        be .shown
        add r6, r7
        ld.h 2[r5], r1
        st.h r1, 0[r7]
        add 4, r5
        br .set
.shown: mov 0, r21
        mov 0, r22
        ldsr r0, psw

; ---- the timer: every 10 ms, for ten frames of 20 ----
        mov #PORTS, r6
        movea 99, r0, r1
        st.b r1, $18[r6]
        st.b r0, $1C[r6]
        mov 9, r1
        st.b r1, $20[r6]
        call frame
        mov 0, r23
        movea 10, r0, r4
.ten:   call frame
        add -1, r4
        bne .ten
        mov r23, r10
        st.b r0, $20[r6]
        mov 7, r11
        call number
        mov #timer_text, r10
        call print
        mov #drawn_good, r10
        cmp 10, r22
        bge .drawn
        mov #drawn_bad, r10
.drawn: mov 8, r11
        call print

; ---- the sound: a voice, one that slides, noise that fades ----
        mov #SOUND, r6
        mov 1, r1
        st.b r1, $580[r6]
        mov r6, r7
        mov 0, r1
.wave:  st.b r1, 0[r7]
        st.b r1, $80[r7]
        add 4, r7
        add 2, r1
        movea 64, r0, r2
        cmp r2, r1
        bne .wave
        mov #voices, r5
.voice: ld.h 0[r5], r7
        cmp 0, r7
        be .plays
        add r6, r7
        ld.h 2[r5], r1
        st.b r1, 0[r7]
        add 4, r5
        br .voice
.plays: mov #sound_text, r10
        mov 9, r11
        call print

; ---- the buttons ----
        mov #PORTS, r6
        mov 0, r18
.keys:  call frame
        movea $84, r0, r1
        st.b r1, $28[r6]
.busy:  ld.b $28[r6], r1
        andi 2, r1, r1
        bne .busy
        ld.b $14[r6], r1
        ld.b $10[r6], r2
        shl 8, r1
        andi $FF, r2, r2
        or r2, r1
        andi $FFFF, r1, r1
        or r1, r18
        mov #$FFFE, r2
        cmp r2, r18
        bne .keys
        mov #keys_text, r10
        mov 11, r11
        call print
        mov 1, r1                        ; quiet
        mov #SOUND, r6
        st.b r1, $580[r6]
.end:   halt
        br .end

; ---- what the parts above use ----
; Waits for the mirrors' next frame.
frame:
        mov r21, r2
.wait:  halt
        cmp r2, r21
        be .wait
        ret

; r1 against r2.
check:
        cmp r2, r1
        be .good
        add 1, r9
.good:  ret

; r8 halfwords from r6 to r7.
copy:
        ld.h 0[r6], r1
        st.h r1, 0[r7]
        add 2, r6
        add 2, r7
        add -1, r8
        bne copy
        ret

; The text at r10, or at r12 if there was a fault, on the line r11.
verdict:
        cmp 0, r9
        be print
        mov r12, r10
        mov 0, r9
print:
        movea 48, r0, r14
        mulu r11, r14
        mov #RAM, r13
        add r13, r14
        mov r11, r15
        shl 7, r15
        mov #MAP+4, r13
        add r13, r15
.next:  ld.b 0[r10], r13
        cmp 0, r13
        be .done
        cmp 1, r13                       ; the number's place
        be .skip
        st.b r13, 0[r14]
        st.h r13, 0[r15]
.skip:  add 1, r10
        add 1, r14
        add 2, r15
        br .next
.done:  ret

; r10, two digits from the seventh character of line r11.
number:
        movea 48, r0, r14
        mulu r11, r14
        mov #RAM+6, r13
        add r13, r14
        mov r11, r15
        shl 7, r15
        mov #MAP+4+12, r13
        add r13, r15
        movea 10, r0, r13
        divu r13, r10
        addi '0', r10, r10
        st.b r10, 0[r14]
        st.h r10, 0[r15]
        addi '0', r30, r10
        st.b r10, 1[r14]
        st.h r10, 2[r15]
        ret

; ---- interrupts and exceptions ----
picture:
        mov #VIP, r24
        ld.h 0[r24], r20
        st.h r20, 4[r24]
        andi $10, r20, r24
        be .drawn
        add 1, r21
.drawn: andi $4000, r20, r24
        be .done
        add 1, r22
.done:  reti
tick:
        mov #PORTS, r24
        mov 8, r20
        st.b r20, $20[r24]
        mov 12, r20
        st.b r20, $20[r24]
        mov 9, r20
        st.b r20, $20[r24]
        add 1, r23
        reti
divided:
        addi $1000, r25, r25
        br over
unknown:
        addi $100, r25, r25
over:                                    ; the instruction that did it
        stsr eipc, r20
        add 2, r20
        ldsr r20, eipc
        reti
trapped:
        addi 1, r25, r25
        reti
trapped_high:
        addi $10, r25, r25
        reti

; ---- what is where ----
title:  db "VITRINE VIRTUAL BOY TEST", 0
ram_good: db "RAM GOOD", 0
ram_bad: db "RAM FAULT", 0
sums_good: db "SUMS GOOD", 0
sums_bad: db "SUMS FAULT", 0
float_good: db "FLOATS GOOD", 0
float_bad: db "FLOATS FAULT", 0
strings_good: db "STRINGS GOOD", 0
strings_bad: db "STRINGS FAULT", 0
traps_good: db "TRAPS GOOD", 0
traps_bad: db "TRAPS FAULT", 0
timer_text: db "TIMER ", 1, 1, " IN TEN FRAMES", 0
drawn_good: db "PICTURES GOOD", 0
drawn_bad: db "PICTURES FAULT", 0
sound_text: db "THREE VOICES", 0
keys_text: db "ALL KEYS SEEN", 0
        align 4
; The worlds 27 to 31: the end, objects, a leaning one, a shifted one, the text.
worlds:
        dw $0040, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
        dw $F000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
        dw $E000, 240, 0, 160, 0, 0, 0, 127, 47, $8100, 0, 0, 0, 0, 0, 0
        dw $D000, 16, 2, 168, 0, 0, 0, 239, 7, $8000, 0, 0, 0, 0, 0, 0
        dw $C000, 0, 0, 0, 0, 0, 0, 383, 159, 0, 0, 0, 0, 0, 0, 0
; Across, eyes and depth, down, look.
objects:
        dw 40, $C000, 200, 'A'
        dw 60, $C004, 200, $4000 | 'B'
        dw 80, $FFFC, 200, $A000 | 'C'
        dw 100, $8000, 200, $D000 | 'D'
registers:
        dw $24, 32, $26, 64, $28, 32, $2A, 0, $2E, 0
        dw $48, 3, $4A, 3, $4C, 1023, $4E, 3
        dw $60, $E4, $62, $E4, $64, $E4, $66, $E4, $68, $E4, $6A, $90, $6C, $D8, $6E, $54, $70, 0
        dw $04, $E01F, $02, $4010, $22, $0302, $42, $0002, 0, 0
voices:
        dw $404, $FA, $408, $9D, $40C, $06, $410, $F0, $414, 0, $418, 0, $400, $80
        dw $504, $48, $508, $00, $50C, $07, $510, $F0, $514, $40, $51C, $B5, $518, 1, $500, $80
        dw $544, $88, $548, $00, $54C, $07, $550, $F3, $554, $21, $540, $80, 0, 0
        align 4
letters:
        font 8

        org $07001E10
        jr tick
        org $07001E40
        jr picture
        org $07001F80
        jr divided
        org $07001F90
        jr unknown
        org $07001FA0
        jr trapped
        org $07001FB0
        jr trapped_high
        org $07001FF0
        jr start
