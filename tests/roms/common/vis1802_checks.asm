; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What the machines with a CDP1802 and a CDP1869 all have to say after their names: whether the memory was good (RB, from
; ram1802.asm), how many loops the processor makes in a picture, and the backgrounds, the four ways of colour, the tone's
; ranges and the noise. It is put into the program where it runs, at the start of a page.

        sep r4
        db "RAM ",0
        ldi BASE
        plo rd
        sep r4
        db 2,1,"00 TO ",0
        ghi rb
        plo rd
        sep r4
        db 2,1,"00 ",0
        glo rb
        bnz .bad
        sep r4
        db "GOOD",0
        br .count
.bad:   sep r4
        db "FAULT",0
.count: ldi 0
        plo rd
        phi rd
.first: bn1 .first
.then:  b1 .then
.dark:  inc rd
        bn1 .dark
.light: inc rd
        b1 .light
        glo rd
        phi ra
        ghi rd
        plo rd
        sep r4
        db 10,"LOOPS ",2,1,0
        ghi ra
        plo rd
        sep r4
        db 2,1,10,"COLOURS ",96,97,98,99,96+128,97+128,98+128,99+128,0
        sex r3
        db SELECT,$30,VIS3,$A0
        sep r4
        db 3,0
        sex r3
        db SELECT,$30,VIS3,$C1
        sep r4
        db 3,0
        sex r3
        db SELECT,$30,VIS3,$8E  ; tones of one colour
        sep r4
        db 3,0
        sex r3
        db SELECT,$30,VIS3,$07  ; twenty characters
        sep r4
        db 3,0
        sex r3
        db SELECT,$30,VIS3,$82
        lbr .sounds

        align 256
.sounds: sep r4
        db 10,"SOUND",0
        ldw ra,$400A            ; the tone: a length, a range and a level
.tone:  sex r3
        db SELECT,$40
        ghi ra
        phi rc
        glo ra
        plo rc
        sex rc
        db VIS4
        sep r4
        db ".",3,0
        glo ra
        adi $10
        plo ra
        ani $80
        bz .tone
        sex r3
        db SELECT,$40
        ldw rc,$0080
        sex rc
        db VIS4
        ldi $0A                 ; the noise, in four rates
        phi ra
.noise: sex r3
        db SELECT,$50
        ghi ra
        phi rc
        ldi $80
        plo rc
        sex rc
        db VIS5
        sep r4
        db ",",3,0
        ghi ra
        adi $20
        phi ra
        ani $80
        bz .noise
        sex r3
        db SELECT,$50
        ldw rc,$8080
        sex rc
        db VIS5
