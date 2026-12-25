; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What the test ROMs of the Psion Organisers do, a page of the small display after another. The stack and the variables are
; in the processor's own RAM. They write:
;   each range of the RAM outside, or that there is none, and in the LZ's the banks
;   loops counted in a second, which the gate array gives as an NMI
;   the keyboard's seven rows in hexadecimal, bit 2 to 6 of port 5 the other way round, 1 = pressed, each kept once it has been seen
; After every key the buzzer sounds. Then the machine switches itself off with the counter two short of its last bit, which
; switches it on again after two seconds; and off once more, until ON is pressed. What it wrote is still in the RAM.
; Not tried: the packs.
PORT5   equ $15
ONKEY   equ $80

KEEPX   equ $40
FROM    equ $42                 ; a range of the RAM
LIMIT   equ $44
RPTR    equ $46                 ; where the next character of the report goes
TABLE   equ $48
SECONDS equ $4A
CURSOR  equ $4B                 ; the characters on the display so far
NUMBER  equ $4C
ALLSEEN equ $4D
STAGE   equ $4E                 ; how often it has switched itself off; anything at first, but then the next doesn't match
STAGE2  equ $4F                 ; the same the other way
SEEN    equ $50                 ; seven rows of keys, and ON
STACK   equ $FF

start:  sei
        lds #STACK
        jsr lcd_on
        ldaa STAGE
        coma
        cmpa STAGE2
        bne fresh
        coma
        cmpa #1
        beq .itself
        cmpa #2
        bne fresh
        ldx #t_again
        jsr print
        clr STAGE
.stop:  bra .stop
.itself: ldx #t_itself
        jsr print
        jsr page
        ldx #t_off
        jsr print
        staa KRESET             ; it won't by itself for half an hour
        ldaa #2
        jmp sleep

; Off, for the time that A counts
sleep:  staa STAGE
        coma
        staa STAGE2
        staa SWITCHOFF
.off:   bra .off

fresh:  ldx #ranges
        stx TABLE
        ldx #SEEN
.clear: clr 0,x
        inx
        cpx #SEEN+8
        bne .clear
        clr ALLSEEN
        clr SECONDS
        ldx #REPORT             ; tested before the first word
        stx RPTR
        ldx ranges
        stx FROM
        ldx ranges+2
        stx LIMIT
        jsr ramtest
        pshb
        ldx #t_title
        jsr print
        jsr page
        pulb
        bra .say
.range: ldx TABLE
        ldx 0,x
        beq .banks
        stx FROM
        ldx TABLE
        ldx 2,x
        stx LIMIT
        ldx FROM                ; is there any?
        ldaa #$A5
        staa 0,x
        cmpa 0,x
        bne .none
        jsr ramtest
.say:   bsr .name
        jsr verdict
        bra .next
.none:  bsr .name
        ldx #t_none
        jsr print
.next:  jsr page
        ldx TABLE
        inx
        inx
        inx
        inx
        stx TABLE
        bra .range
.name:  ldx FROM
        jsr hexword
        ldaa #'-'
        jsr put
        ldx LIMIT
        jsr hexword
        ldaa #' '
        jmp put
.banks: jsr banks

        ldx #t_speed
        jsr print
        staa SECONDS_ON
        ldaa SECONDS
.edge:  cmpa SECONDS
        beq .edge
        ldaa SECONDS
        ldx #0
.count: inx
        psha
        pula
        cmpa SECONDS
        beq .count
        jsr hexword
        jsr page
        ldx #t_keys
        jsr print

; ---- the keyboard ----
look:   ldaa #HALF              ; the second line, or half
        staa CURSOR
        ldx #SEEN
        clrb
        stab ALLSEEN
        ldaa #$7E               ; row 0's line low
.row:   psha
        staa KRESET
        tab
.count: staa KCLOCK
        decb
        bne .count
        ldaa PORT5
        coma
        anda #$7C
        oraa 0,x
        staa 0,x
        cmpa #$7C
        beq .full
        inc ALLSEEN
.full:  jsr hex_screen
        inx
        pula
        sec
        rola
        anda #$7F
        cpx #SEEN+7
        bne .row
        ldaa PORT5
        anda #ONKEY
        oraa SEEN+7
        staa SEEN+7
        bmi .on
        inc ALLSEEN
.on:    ldaa ALLSEEN
        bne look

        jsr page
        ldx #t_all
        jsr print
        ldx #300                ; a note
.tone:  staa BUZZER_ON
        bsr half
        staa BUZZER_OFF
        bsr half
        dex
        bne .tone
        jsr page
.up:    ldaa PORT5              ; ON let go
        bmi .up
        staa KRESET
        ldx #$7FE
.clock: staa KCLOCK
        dex
        bne .clock
        ldaa #1
        jmp sleep

half:   ldab #60
.wait:  decb
        bne .wait
        rts

nmi:    inc SECONDS
        rti

; ---- the display ----
lcd_on: ldx #$4000              ; the chip's own start
.wait:  dex
        bne .wait
        ldaa #$38
        bsr command
        ldaa #$0C
        bsr command
        ldaa #$06
        bsr command
clear:  clr CURSOR
        ldaa #$01
command: psha
.busy:  ldaa LCD
        bmi .busy
        pula
        staa LCD
        rts

; A while to read it, then an empty display
page:   psha
        pshb
        ldx #$6000
.wait:  dex
        nop
        bne .wait
        ldaa #' '               ; between two pages of the report
        bsr store
        bsr clear
        pulb
        pula
        rts

; X's text, up to a 0
print:  ldaa 0,x
        beq .end
        inx
        bsr put
        bra print
.end:   rts

; The character A, on the display and in the report; keeps X and B. 13: the second line, and a space in the report
put:    cmpa #13
        bne .shown
        ldaa #HALF
        staa CURSOR
        ldaa #' '
        bra store
.shown: bsr show
store:  stx KEEPX2
        ldx RPTR
        staa 0,x
        inx
        stx RPTR
        ldx KEEPX2
        rts
KEEPX2  equ $58

; The character A at the cursor; keeps X, B and A
show:   psha
        pshb
        psha
        ldab CURSOR
        inc CURSOR
        jsr place
        oraa #$80
        bsr command
        pula
.busy:  tst LCD
        bmi .busy
        staa LCD+1
        pulb
        pula
        rts

; B is 0: GOOD, otherwise FAULT
verdict: ldx #t_good
        tstb
        beq print
        ldx #t_fault
        bra print

; X, or A, in hexadecimal
hexword: stx NUMBER2
        ldaa NUMBER2
        bsr hex
        ldaa NUMBER2+1
hex:    psha
        bsr high
        bsr put
        pula
        bsr low
        bra put
NUMBER2 equ $5A
; A in hexadecimal, on the display only
hex_screen: psha
        bsr high
        bsr show
        pula
        bsr low
        bra show
high:   lsra
        lsra
        lsra
        lsra
low:    anda #15
        adda #'0'
        cmpa #'9'+1
        bcs .out
        adda #7
.out:   rts

; The RAM from FROM to LIMIT: each byte the one before and 1Dh, and one for a carry, so that a stuck address line shows;
; then every bit the other way. Leaves it clear; B isn't 0 after a fault
ramtest: clrb
        ldx FROM
        ldaa #$A5
.fill:  staa 0,x
        adda #$1D
        adca #0
        inx
        cpx LIMIT
        bne .fill
        ldx FROM
        ldaa #$A5
.check: cmpa 0,x
        beq .good
        orab #1
.good:  coma
        staa 0,x
        cmpa 0,x
        beq .good2
        orab #1
.good2: coma
        clr 0,x
        adda #$1D
        adca #0
        inx
        cpx LIMIT
        bne .check
        rts

t_title: db "VITRINE TEST ROM",0
t_none: db "NONE",0
t_good: db "GOOD",0
t_fault: db "FAULT",0
t_speed: db "LOOPS A SECOND ",0
t_keys: db "PRESS EVERY KEY",0
t_all:  db "ALL KEYS SEEN",0
t_itself: db "ON BY ITSELF",0
t_off:  db "PRESS ON",0
t_again: db "ON AGAIN",0
