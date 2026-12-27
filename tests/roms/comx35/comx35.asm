; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the COMX-35, 16K at 0. Beside what the machines with this video system all do it counts the picture's
; interrupts, and looks for the expansion box, its RAM card and its disk controller; then it shows the keyboard's codes and the
; joysticks.

        cpu cdp1802
BASE    equ $40
LIMIT   equ $C0
SELECT  equ $F8                 ; ldi
VIS3    equ $63
VIS4    equ $64
VIS5    equ $65
VIS6    equ $66
VIS7    equ $67

        org 0
        dis                     ; the display's interrupt is on after a reset
        db 0
        ldw r3,start
        sep r3
start:  ldi 0                   ; EF2 is the standard until Q has been up
        bn2 .pal
        ldi 1
.pal:   phi r9
        seq
        req
        include "../common/ram1802.asm"
        lbr words

        align 256
        include "../common/vis1802.asm"
        align 256
words:
        include "../common/vis1802_start.asm"
        ghi r9
        bnz .ntsc
        sep r4
        db "VITRINE TESTS THE COMX-35 (PAL)",10,10,0
        br .next
.ntsc:  sep r4
        db "VITRINE TESTS THE COMX-35 (NTSC)",10,10,0
.next:  lbr checks
        align 256
checks:
        include "../common/vis1802_checks.asm"
        lbr interrupts

        align 256
interrupts:
        ldi 0
        plo rf
        sex r3
        ret                     ; on
        db $23
        sep r4
        db 10,"INTERRUPTS IN 16 PICTURES ",3,3,0
        sex r3
        dis
        db $23
        glo rf
        plo rd
        sep r4
        db 2,1,10,0

        sep r4                  ; the box has 8K of ROM of its own, at $E000
        db "BOX ",0
        ldw rc,$E000
        ldn rc
        xri $FF
        bz .none
        ldi $08                 ; its RAM card's four banks
        plo ra
.bank:  glo ra
        str r2
        sex r2
        out 1
        dec r2
        ldw rc,$C000
.fill:  glo ra
        str rc
        inc rc
        ghi rc
        xri $E0
        bnz .fill
        ldi $C0
        phi rc
        glo ra
        adi $20
        plo ra
        xri $88
        bnz .bank
        ldi $08
        plo ra
        ldi 0
        plo rf                  ; what is wrong
.check: glo ra
        str r2
        sex r2
        out 1
        dec r2
        ldw rc,$C000
.byte:  glo ra
        sex rc
        xor
        sex r2
        str r2
        glo rf
        or
        plo rf
        inc rc
        ghi rc
        xri $E0
        bnz .byte
        glo ra
        adi $20
        plo ra
        xri $88
        bnz .check
        sep r4
        db "RAM CARD ",0
        glo rf
        bnz .bad
        sep r4
        db "GOOD ",0
        br .disks
.bad:   sep r4
        db "FAULT ",0
.disks: lbr disks
.none:  sep r4
        db "NONE",0
        lbr keys

        align 256
disks:  sex r3
        out 1                   ; the disk card: its ROM, and its controller's track register
        db $02
        ldw rc,$C000
        ldn rc
        plo rd
        sep r4
        db "DISK ROM ",2,1,0
        seq                     ; with Q up OUT 2 writes the latch: register 1
        sex r3
        out 2
        db $01
        req
        out 2
        db $5A
        sex r2
        inp 2
        plo rd
        sep r4
        db " TRACK ",2,1,0
        sex r3
        out 1                   ; and the joysticks' card for what follows
        db $10
keys:   sep r4
        db 10,"DONE",10,10,0
        ldi 0
        plo rf
.show:  ghi r8                  ; over the same row each time
        phi r7
        glo r8
        plo r7
        glo rf
        plo rd
        sep r4
        db "KEY ",2,1,0
        sex r2
        inp 2
        plo rd
        sep r4
        db " STICKS ",2,1,0
        sex r2
        inp 4
        plo rd
        sep r4
        db " ",2,1,0
        bn3 .show
        sex r2
        inp 3
        plo rf
        br .show
        include "../common/letters_narrow.asm"
