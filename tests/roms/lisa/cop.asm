; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The I/O board's COP421. It turns the machine on when the switch is pressed, takes orders from the 68000, and hands on
; what the keyboard sends. To the 68000 it answers as Apple's does: a byte on the L lines with a rising edge on SO, held
; until CA2 falls because it was read; an order is taken while the ready line is low. The one order it knows is 02, read
; the clock: 80, E and the year, and five bytes of day, hour, minute, second and tenth. The clock doesn't run.
;
; An instruction takes a cycle of 4.07 us for each of its bytes.
        cpu cop400
; the outputs, by the digit in B: 1 power, 2 and 4 which lines G has (6: the keyboard's), 8 not ready for an order
        org 0
        clra
        ogi 15          ; G is only read
        rc
        lei 1           ; SIO counts CA2's falls, SK is still
        xas
        lbi 0,0
        obd
.off:   skgbz 3         ; the switch
        jp .off
main:   lbi 0,7
        obd             ; an order, please
        lbi 3,2
        jsrp wait13
        jsrp wait13
        jsrp wait13
        inl             ; its high half in 3,2, its low half in A
        lbi 0,15
        obd
        aisc 13         ; 2 becomes 15, and 3 and more would carry
        jp .second
        jp .none
.second: aisc 1
        jp .none
        lbi 3,2
        clra
        ske
        jp .none
        jmp clock
.none:  jsrp wait13
        jmp keys

; ---- called from everywhere ----
        org $80
wait13: nop
        nop
wait11: nop
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        ret

; A has a byte's high half and RAM its low one.
send:   camq
        lei 5           ; on the lines, with SO low
        rc
        clra
        aisc 8
        xas             ; the count
        lei 13          ; SO goes up
.wait:  clra
        aisc 8
        xas
        aisc 8          ; still 8: it hasn't been read
        jp .read
        jp .wait
.read:  lei 1
        ret

; ---- the keyboard ----
        org $100
keys:   lbi 3,0
        stii 0
        stii 0
        sc
        xas             ; SK pulls the line low
        nop
        nop
        nop
        nop
        nop
        nop
        rc
        xas
        clra
.look:  skgbz 0
        jp .high
        jp .low
.high:  aisc 1
        jp .look
        jmp main        ; nothing to say
; The keyboard's bits are 16 of our cycles long. The middle of the first is 24 after its line went low, seen up to five late.
.low:   nop
        nop
        nop
        nop
        lbi 3,0
        jsrp wait13
        skgbz 0
        smb 0
        jsrp wait13
        skgbz 0
        smb 1
        jsrp wait13
        skgbz 0
        smb 2
        jsrp wait13
        skgbz 0
        smb 3
        lbi 3,1
        jsrp wait11
        skgbz 0
        smb 0
        jsrp wait13
        skgbz 0
        smb 1
        jsrp wait13
        skgbz 0
        smb 2
        jmp .last
.last:  jsrp wait11
        skgbz 0
        smb 3
        jsrp wait13     ; till it lets the line go
        jsrp wait13
        ldd 3,1
        lbi 3,0
        jsrp send
        jmp main

; ---- the clock's digits, each number's lowest first from 1,1: seconds, minutes, hours, the day, the year ----
        org $200
clock:  clra
        aisc 8
        lbi 2,0
        jsrp send
        clra
        aisc 14
        lbi 1,10
        jsrp send
        ldd 1,9
        lbi 1,8
        jsrp send
        ldd 1,7
        lbi 1,6
        jsrp send
        ldd 1,5
        lbi 1,4
        jsrp send
        ldd 1,3
        lbi 1,2
        jsrp send
        ldd 1,1
        lbi 2,0
        jsrp send
        jmp keys
