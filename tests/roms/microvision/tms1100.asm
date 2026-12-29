; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our cartridge for the Microvision with a TMS1100. It is written in the order that it runs in; asm.py --scattered puts it
; where the chip looks for it. A branch to another page goes to that page's first place, which is 0 for the chip.
;
; The display has four bands of four rows. The first shows the three columns of buttons and how long the knob takes to
; answer, the second counts the turns of the program, the third and fourth are a pattern, one row and two of them. The
; buzzer sounds while a button of the first column, 3, 6, 9 or 12, is down.
;
; In the memory each band has its own X: Y 0 to 3 are its columns, 4 to 7 its rows, and 8 its number.

        cpu tms1100
        org 0
        ds $180, $0F

; ---- page 6: sends the band X to the display ----
        org $180
send:   tcy 4
        tma
        call nibble
        tcy 5
        tma
        call nibble
        tcy 6
        tma
        call nibble
        tcy 7
        tma
        call nibble
        tcy 0
        tma
        call nibble
        tcy 1
        tma
        call nibble
        tcy 2
        tma
        call nibble
        tcy 3
        tma
        call nibble
        tcy 6                   ; the pulse, with the clock high
        setr
        rstr
        tcy 8                   ; which band was it?
        tbit1 0
        br odd
        tbit1 1
        br two
        ldx 1
        br send
two:    ldx 3
        br send
odd:    tbit1 1
        br last
        ldx 2
        br send
last:   ldp 7
        db $80                  ; br keys, a page's first place
nibble: tdo
        tcy 7
        rstr
        setr
        retn

; ---- page 7: reads the buttons ----
        org $1C0
keys:   ldx 0
        tcy 8
        setr
        tka
        rstr
        tcy 0
        tam
        tcy 9
        setr
        tka
        rstr
        tcy 1
        tam
        tcy 10
        setr
        tka
        rstr
        tcy 2
        tam
        ldx 1                   ; the turns, in two digits
        tcy 3
        imac
        br carry
        tam
        br sound
carry:  tam
        tcy 2
        imac
        tam
sound:  ldx 0
        tcy 0
        mnez
        br beep
        ldp 8
        db $80                  ; br knob, a page's first place
beep:   ldx 1
        tcy 9
        tbit1 0
        br low
        sbit 0
        tcy 0
        setr
        ldp 8
        db $80                  ; br knob, a page's first place
low:    rbit 0
        tcy 0
        rstr
        ldp 8
        db $80                  ; br knob, a page's first place

; ---- page 8: how long the knob takes, 15 at most ----
        org $200
knob:   ldx 0
        tcy 3
        tcmiy 0
        tcy 2
        setr
wait:   tcy 3
        imac
        br full
        tam
        tka
        tka
        tka
        tka
        knez
        br full
        br wait
full:   tcy 2
        rstr
        ldp 6
        db $80                  ; br send, a page's first place

; ---- the start ----
        org $3C0
        ldx 0
        tcy 0
        tcmiy 0
        tcmiy 0
        tcmiy 0
        tcmiy 0
        tcmiy 15
        tcmiy 0
        tcmiy 0
        tcmiy 0
        tcmiy 0
        ldx 1
        tcy 0
        tcmiy 9
        tcmiy 0
        tcmiy 0
        tcmiy 0
        tcmiy 0
        tcmiy 15
        tcmiy 0
        tcmiy 0
        tcmiy 1
        tcmiy 0
        ldx 2
        tcy 0
        tcmiy 1
        tcmiy 2
        tcmiy 4
        tcmiy 8
        tcmiy 0
        tcmiy 0
        tcmiy 8
        tcmiy 0
        tcmiy 2
        ldx 3
        tcy 0
        tcmiy 15
        tcmiy 9
        tcmiy 6
        tcmiy 1
        tcmiy 0
        tcmiy 0
        tcmiy 0
        tcmiy 5
        tcmiy 3
        tcy 7
        setr
        tcy 6
        setr
        rstr
        ldp 7
        db $80                  ; br keys, a page's first place
