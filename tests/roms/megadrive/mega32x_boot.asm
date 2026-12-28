; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own code in place of the 32X's three boot ROMs, for the tests: at 0 the 68000's vectors, at $100 the first
; SH-2's 2K, at $900 the second one's 1K. As with Sega's, the 68000's exceptions go to a table of jumps at $880200. The
; first SH-2 waits until the 32X is switched on, copies the program that the cartridge names at $3D4 to the memory, and
; says M_OK; the second one then says S_OK. Each starts where the cartridge says.
        cpu sh2
        org 0
        long 0
        long $880200,$880206,$88020C,$880212,$880218,$88021E,$880224
        long $88022A,$880230,$880236,$88023C,$880242,$880248,$88024E,$880254
        long $88025A,$880260,$880266,$88026C,$880272,$880278,$88027E,$880284
        long $88028A,$880290,$880296,$88029C,$8802A2,$8802A8,$8802AE,$8802B4
        long $8802BA,$8802C0,$8802C6,$8802CC,$8802D2,$8802D8,$8802DE,$8802E4
        long $8802EA,$8802F0,$8802F6,$8802FC,$880302,$880308,$88030E,$880314
        long 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0

        org $100
        long first-$100,$06040000,first-$100,$06040000
first:  mov.l @(registers1,pc),r14
        mov.l @(header1,pc),r13
.off:   mov.w @r14,r0           ; $200 says that it is on
        shlr8 r0
        tst #2,r0
        bt .off
        mov.l @(rom1,pc),r1
        mov.l @r13,r0
        add r0,r1               ; from
        mov.l @(memory1,pc),r2
        mov.l @(4,r13),r0
        add r0,r2               ; to
        mov.l @(8,r13),r3
        shlr2 r3
.copy:  mov.l @r1+,r0
        mov.l r0,@r2
        dt r3
        bf/s .copy
        add #4,r2
        mov.l @(20,r13),r0
        ldc r0,vbr
        mov.l @(12,r13),r1
        mov.l @(ok1,pc),r0
        jmp @r1
        mov.l r0,@(32,r14)
        align 4
registers1: long $20004000
header1: long $220003D4
rom1:   long $22000000
memory1: long $26000000
ok1:    long $4D5F4F4B          ; M_OK
        org $8FF
        db $FF

        org $900
        long second-$900,$0603F800,second-$900,$0603F800
second: mov.l @(registers2,pc),r14
        mov.l @(header2,pc),r13
        mov.l @(first_ok,pc),r1
.wait:  mov.l @(32,r14),r0
        cmp/eq r1,r0
        bf .wait
        mov.l @(24,r13),r0
        ldc r0,vbr
        mov.l @(16,r13),r1
        mov.l @(ok2,pc),r0
        jmp @r1
        mov.l r0,@(36,r14)
        align 4
registers2: long $20004000
header2: long $220003D4
first_ok: long $4D5F4F4B
ok2:    long $535F4F4B          ; S_OK
        org $CFF
        db $FF
