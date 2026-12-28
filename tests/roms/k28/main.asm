; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for the K-2-8's TMS1400. It reads the keys, sends what it finds to the display's processor in two messages, the row
; and the column, and then speaks: a key of the first row the module's first word, any other the machine's. OFF switches it off.
; At the start it speaks once by itself.
;
; File 2 of the RAM: 0 the address's digit that is sent, 1 the column, 2 the row, 3 and 4 the time that a message stands.
; File 3: the address of the word, the lowest digit first.

        cpu tms1100
        org 0
        ds $40, $0F

; ---- page 1: speaks the word at the address in file 3 ----
        org $40
        call pulse              ; RESET
        ldx 2
        tcy 0
        tcmiy 0
digit:  tcy 3                   ; LOAD ADDRESS: CTL2
        setr
        call pulse
        tcy 3
        rstr
        ldx 2
        tcy 0
        tmy
        ldx 3
        tbit1 2
        br four
        br send
four:   tcy 2                   ; CTL4
        setr
send:   call pulse
        tcy 2
        rstr
        ldx 2
        tcy 0
        imac
        br more
more:   tam
        tay
        ynec 5
        br digit
        tcy 1                   ; SPEAK: CTL8 and CTL2
        setr
        tcy 3
        setr
        call pulse
        tcy 1
        rstr
        tcy 3
        rstr
        ldp 4
        db $80
pulse:  tcy 0
        setr
        rstr
        retn

; ---- page 2: looks for a key ----
        org $80
        tcy 0                   ; the status latch is 0, for the outputs
        cla
        ynea
scan:   ldx 2
        tcy 1
        tma
        tdo
        tay
        ynec 8
        br read
        tcy 5                   ; the ninth column
        setr
read:   tka
        tcy 5
        rstr
        ldx 2
        tcy 2
        tam
        mnez
        br found
        tcy 1
        imac
        br next
next:   tam
        tay
        ynec 9
        br scan
        ldx 2
        tcy 1
        tcmiy 0
        br scan
found:  ldp 3
        db $80

; ---- page 3: what a key does ----
        org $C0
        ldx 2
        tcy 1
        mnez
        br on
        tcy 2                   ; is it OFF?
        tbit1 0
        br off
on:     ldx 2                   ; the row
        tcy 2
        tma
        ldp 6
        db $C0                  ; call message
        ldx 2                   ; the column
        tcy 1
        tma
        ldp 6
        db $C0
        ldx 3
        tcy 3
        tcmiy 0
        ldx 2
        tcy 2
        tbit1 0
        br module
        ldp 1
        db $80
module: ldx 3                   ; its speech is at $4000
        tcy 3
        tcmiy 4
        ldp 1
        db $80
off:    tcy 6
        rstr
stop:   br stop

; ---- page 4: waits for the end of the speech ----
        org $100
        tcy 1                   ; TEST TALK: CTL8, CTL4 and CTL2
        setr
        tcy 2
        setr
        tcy 3
        setr
        tcy 0
        setr
        rstr
        tcy 1
        rstr
        tcy 2
        rstr
        tcy 3
        rstr
        cla                     ; no key may answer now
        tay
        iyc
        ynea                    ; 1 to the status latch: no column is asked
        tdo
        tcy 0                   ; the chip's turn on CTL
        setr
        rstr
        tka
        ldx 2
        tcy 2
        tam
        tcy 0                   ; and ours again
        setr
        rstr
        tcy 2
        tbit1 0
        br again
        ldp 2
        db $80
again:  ldp 4
        db $80

; ---- page 6: sends A to the display's processor, on R7 to R10 ----
        org $180
        ldx 2
        tcy 5
        tam
        tbit1 0
        br one
        br not1
one:    tcy 7
        setr
        tcy 5
not1:   tbit1 1
        br two
        br not2
two:    tcy 8
        setr
        tcy 5
not2:   tbit1 2
        br three
        br not3
three:  tcy 9
        setr
        tcy 5
not3:   tbit1 3
        br last
        br stand
last:   tcy 10
        setr
stand:  tcy 3
        imac
        br high
        tam
        br stand
high:   tam
        tcy 4
        imac
        br taken
        tam
        br stand
taken:  tam
        tcy 7
rest:   rstr
        iyc
        ynec 11
        br rest
quiet:  tcy 3                   ; as long again without
        imac
        br high2
        tam
        br quiet
high2:  tam
        tcy 4
        imac
        br done
        tam
        br quiet
done:   tam
        retn

; ---- page 15: the start ----
        org $3C0
        tcy 6                   ; stay on
        setr
        ldx 3
        tcy 0
        tcmiy 0
        tcmiy 0
        tcmiy 0
        tcmiy 0
        tcmiy 0
        ldp 1
        db $80
