; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the main processor of Fujitsu's FM-8, FM-7, FM-NEW7 and FM-77AV, in place of their BASIC: it tests the
; memory, the sound and the disk controller, and sends what it found to the display's processor (sub.asm) a line at a time.

        include "ports.asm"
RAMSTART equ $0000
RAMEND  equ $0800
STACK   equ $0800
BUFFER  equ $0200               ; the line to send
SIDE    equ $0300               ; where the test of the RAM under the ROM runs
TICKS   equ $86
FAULTS  equ $88
AT      equ $8A                 ; in the line
SEEN    equ $8C
NUMBERS equ $8D
LAST    equ $8E
MAILBOX equ $FC80
SCREEN  equ 0                   ; (for `line`, which only the display has)
COLUMNS equ 0

MODEL   equ $FD00
MASK    equ $FD02
CAUSE   equ $FD03
EVENTS  equ $FD04
DISPLAY equ $FD05
SWITCH  equ $FD0B
SOUND   equ $FD0D
ROM     equ $FD0F
FIRST   equ $FD10
MODE    equ $FD12
BANK    equ $FD13
FM      equ $FD15
DISK    equ $FD18
COLOUR  equ $FD30
PALETTE equ $FD38
PAGES   equ $FD80
CONTEXT equ $FD90
WINDOW  equ $FD92
MAPPING equ $FD93

        org $8000
start:  orcc #$50
        lda #2                  ; the FM-77AV's first ROM off
        sta FIRST
        include "../common/ram6809.asm"
        clra
        tfr a,dp
        lds #STACK
        sty FAULTS
        ldx #BUFFER
        stx AT
        ldx #vectors
        ldu #$FFF2
.vector: ldd ,x++
        std ,u++
        cmpx #vectorsend
        bne .vector
        lda SWITCH              ; the FM-77AV's display takes another of its ROMs, and starts again
        anda #1
        inca
        sta BANK

        ldx #$8000
        stx LIMIT
        ldx #RAMEND
        ldy FAULTS
        jsr ramtest
        sty FAULTS
        ldx #t_ram
        jsr print
        ldy FAULTS
        jsr verdict
        ldx #under              ; the RAM behind this ROM
        ldu #SIDE
.copy:  ldd ,x++
        std ,u++
        cmpx #underend
        bcs .copy
        ldy #0
        jsr SIDE
        ldx #t_under
        jsr print
        jsr verdict
        jsr newline

        ldx #t_loops            ; the timer, every 2.03 ms
        jsr print
        ldd #0
        std TICKS
        lda #4
        sta MASK
        andcc #$EF
        ldx TICKS
.wait:  cmpx TICKS
        beq .wait
        ldx TICKS
        ldy #0
.count: leay 1,y
        cmpx TICKS
        beq .count
        tfr y,d
        jsr hexword

        ldx #t_disk
        jsr print
        ldy #0
        lda #$D0
        sta DISK
        ldd #$2A15
        std DISK+1
        ldd DISK+1
        cmpd #$2A15
        beq .kept
        leay 1,y
.kept:  jsr verdict
        ldx #t_colours          ; the eight colours upside down for a moment
        jsr print
        ldy #0
        ldx #PALETTE
        lda #7
.colour: sta ,x+
        deca
        bpl .colour
        ldx #PALETTE
        lda #7
.same:  ldb ,x+
        andb #7
        pshs a
        cmpb ,s+
        beq .right
        leay 1,y
.right: deca
        bpl .same
        jsr verdict
        jsr newline
        lda #50
        jsr pause
        ldx #PALETTE
        clra
.back:  sta ,x+
        inca
        cmpa #8
        bne .back
        lda #$60                ; without red and green, and then with them again
        sta $FD37
        lda #25
        jsr pause
        clr $FD37

        lda MODE
        inca
        beq .plain
        jsr wide
.plain: jsr sound

        ldx #t_attention        ; the display calls this processor, and this one it
        jsr print
        clr SEEN
        andcc #$BF
        lda #7
        jsr put
        jsr newline
        lda #100
        jsr pause
        ldx #t_seen
        tst SEEN
        bne .seen
        ldx #t_none
.seen:  jsr print
        jsr newline
.idle:  lda DISPLAY
        bmi .idle
        lda #$40
        sta DISPLAY
        clr DISPLAY
        orcc #$50
        clr MASK
        ldx #t_ready
        jsr print
        jsr newline

; ---- the break key and the sticks; the display's side shows the other keys ----
        ldu #0
keys:   lda EVENTS
        ldb #9                  ; the FM-77AV's own command for a stick
        stb FM
        ldb FM+1
        clr FM
        pshs a,b
        cmpu ,s++
        beq keys
        ldu -2,s
        lda #13
        jsr put
        ldx #t_break
        jsr print
        tfr u,d
        jsr hex
        ldx #t_stick
        jsr print
        tfr u,d
        tfr b,a
        jsr hex
        jsr newline
        bra keys

; ---- the FM-77AV: its pages of 4K, and 4096 colours ----
wide:   ldx #PAGES
        lda #$30
.page:  sta ,x+
        inca
        cmpa #$40
        bne .page
        clr CONTEXT
        lda #$80
        sta MAPPING
        ldy #0
        ldd #$6000
        std LIMIT
        clra
.next:  sta PAGES+5
        pshs a
        ldx #$5000
        jsr ramtest
        puls a
        sta $5000               ; its number
        inca
        cmpa #$10
        bne .low
        lda #$20
.low:   cmpa #$30
        bne .next
.check: deca
        cmpa #$1F
        bne .high
        lda #$0F
.high:  sta PAGES+5
        cmpa $5000
        beq .apart
        leay 1,y
.apart: tsta
        bne .check
        ldd #$1234              ; the window: 7C00 + 8400 is the first page's start
        std $5000
        lda #$84
        sta WINDOW
        lda #$C0
        sta MAPPING
        ldd $7C00
        cmpd #$1234
        beq .window
        leay 1,y
.window: clr MAPPING
        ldx #t_pages
        jsr print
        jsr verdict

        ldu #0                  ; the colour n is n
.colour: tfr u,d
        std COLOUR
        stb COLOUR+2
        lsrb
        lsrb
        lsrb
        lsrb
        stb COLOUR+3
        sta COLOUR+4
        leau 1,u
        cmpu #$1000
        bne .colour
        ldx #t_analogue
        jsr print
        jsr newline
        lda #100
        jsr pause
        lda #$40
        sta MODE
        lda #250
        jsr pause
        clr MODE
        rts

; ---- the sound: the speaker, a chip's three voices, and the FM-77AV's four operators ----
sound:  ldx #t_sound
        jsr print
        lda #$41
        sta CAUSE
        lda #150
        jsr pause
        ldd #$0055              ; is there a chip?
        jsr chip
        lda #1
        sta SOUND
        ldb SOUND+1
        clr SOUND
        cmpb #$55
        bne .none
        ldx #tones
.write: ldd ,x++
        bmi .wait
        bsr chip
        bra .write
.wait:  incb
        beq .end
        lda #60
        jsr pause
        bra .write
.end:   ldx #t_chip
        jsr print
        lda MODE
        inca
        beq .none
        ldx #operators
.fm:    ldd ,x++
        beq .keyed
        bsr opn
        bra .fm
.keyed: lda #150
        jsr pause
        ldd #$2800
        bsr opn
        ldx #t_fm
        jsr print
.none:  jmp newline
; B to the register A
chip:   sta SOUND+1
        lda #3
        sta SOUND
        clr SOUND
        stb SOUND+1
        lda #2
        sta SOUND
        clr SOUND
        rts
opn:    sta FM+1
        lda #3
        sta FM
        clr FM
        stb FM+1
        lda #2
        sta FM
        clr FM
        rts
tones:  db 7,$38, 8,12, 0,$C0, 1,1, $FF,0, 8,0, 9,12, 2,$60, 3,1, $FF,0, 9,0, 10,12, 4,0, 5,1, $FF,0, 7,7, 6,12, $FF,0
        db 10,0, $FF,$FF
operators: db $30,1, $34,1, $38,1, $3C,1, $40,32, $44,32, $48,32, $4C,4, $50,31, $54,31, $58,31, $5C,31
        db $60,4, $64,4, $68,4, $6C,4, $80,15, $84,15, $88,15, $8C,15, $B0,$32, $A4,$22, $A0,$69, $28,$F0, 0,0

; A times 2 ms
pause:  pshs x
.next:  ldx TICKS
.wait:  cmpx TICKS
        beq .wait
        deca
        bne .next
        puls x
        rts

irq:    lda CAUSE               ; which is the answer
        ldd TICKS
        addd #1
        std TICKS
        rti
firq:   pshs a
        lda EVENTS
        inc SEEN
        puls a
other:  rti

; ---- the text: a character goes to the line, which a new line sends ----
newline: lda #10
put:    pshs a,b,x,u
        ldx AT
        sta ,x+
        stx AT
        cmpa #10
        bne .end
        clr ,x
.busy:  lda DISPLAY
        bmi .busy
        lda #$80
        sta DISPLAY
        ldx #BUFFER
        stx AT
        ldu #MAILBOX+1
.copy:  lda ,x+
        sta ,u+
        bne .copy
        lda #1
        sta MAILBOX
        clr DISPLAY
.end:   puls a,b,x,u
        rts

under:  sta ROM
        ldx #$FC00
        stx LIMIT
        ldx #$8000
        bsr ramtest
        lda ROM
        rts
        include "../common/text6809.asm"
underend:

vectors: dwbe other,other,firq,irq,other,other
vectorsend:
t_ram:  db "MAIN RAM ",0
t_under: db " BEHIND THE ROM ",0
t_loops: db "LOOPS A TIMER INTERRUPT ",0
t_disk: db " DISK CONTROLLER ",0
t_colours: db " COLOURS ",0
t_pages: db "PAGES AND WINDOW ",0
t_analogue: db " 4096 COLOURS",0
t_sound: db "SOUND: SPEAKER",0
t_chip: db ", THREE VOICES",0
t_fm:   db ", FM",0
t_attention: db "ATTENTION ",0
t_seen: db "SEEN",0
t_none: db "NONE",0
t_ready: db "READY",0
t_break: db "BREAK ",0
t_stick: db " STICK ",0
