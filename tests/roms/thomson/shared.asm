; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What to.asm and mo.asm have in common. Theirs are VIDEO, the 8000 bytes of the picture, of which `dots` and `colours`
; choose the half; IO, the ports; WORK, the page of the variables (and the direct page); INK, a colour byte for white on blue;
; and the routines `ports`, `select`, `frame`, `count`, `interrupts`, `buzzer`, `software` and `keys`.

        include "../common/names6809.asm"
SCREEN  equ WORK*256+$0400      ; the words in ASCII, for whoever reads the memory
COLUMNS equ 40
RAMSTART equ WORK*256
RAMEND  equ WORK*256+$4000
WINDOW  equ RAMEND              ; where the banks of 16K appear
GAME    equ IO+$0C              ; the joysticks' PIA
DISK    equ IO+$10
PALETTE equ IO+$1A
MODE    equ IO+$1C
BORDER  equ IO+$1D
GATE    equ IO+$24
KIND    equ $90                 ; bit 0: the later gate array; 1: with pages; 2: a serial keyboard; 3: the TO7
BANKS   equ $91
THIS    equ $92
PIXEL   equ $94
KEY     equ $96
FRAMES  equ $97
BASE    equ $98

begin:  clr GATE+3              ; no pages yet
        include "../common/ram6809.asm"
        lds #WORK*256+$0300
        lda #WORK
        tfr a,dp
        pshs y

; ---- which machine is this? ----
which:  clr KIND
        lda #$15
        sta PALETTE+1
        lda PALETTE+1
        cmpa #$15
        bne .old
        inc KIND
        lda #$10
        sta GATE+3
        ldd #$0502
        sta GATE+1
        ldb GATE+1
        cmpb #$05
        bne .old
        lda #$0A
        sta GATE+1
        cmpa GATE+1
        bne .old
        lda KIND
        ora #2
        sta KIND
.old:   lda #3
        sta IO+$1E
        clr IO+$1E
        lda IO+$1E
        cmpa #2
        bne .noserial
        lda KIND
        ora #4
        sta KIND
.noserial: jsr ports

; ---- the picture's memory ----
        ldy #0
        jsr colours             ; six bits of it on the TO7
        ldx #VIDEO
.fill:  bsr mix
        sta ,x+
        cmpx #VIDEO+$2000
        bne .fill
        jsr dots
        ldx #VIDEO+$2000
        stx LIMIT
        ldx #VIDEO
        jsr ramtest
        jsr colours
        ldx #VIDEO
.check: bsr mix
        cmpa ,x
        beq .same
        leay 1,y
.same:  lda #INK
        sta ,x+
        cmpx #VIDEO+$2000
        bne .check
        jsr dots
        pshs y
        bra words
mix:    tfr x,d
        mul
        eorb #$5A
        orb #$C0
        tfr b,a
        rts

; ---- words ----
words:  ldx #SCREEN
        lda #' '
.clear: sta ,x+
        cmpx #SCREEN+1000
        bne .clear
        jsr palette
        clra
        ldx #t_title
        jsr line
        ldb KIND
        ldx #names
        aslb
        abx
        ldx ,x
        jsr print
        lda #2
        ldx #t_ram
        jsr line
        ldy 2,s
        jsr verdict
        ldx #t_video
        jsr print
        puls y
        puls x
        jsr verdict

; ---- the banks ----
banks:  lda #3
        ldx #t_banks
        jsr line
        lda #31                 ; each gets its number
.mark:  sta THIS
        jsr select
        bcs .absent
        lda THIS
        sta WINDOW
.absent: lda THIS
        deca
        bpl .mark
        clr BANKS
        ldy #0
        lda #31
.look:  sta THIS
        jsr select
        bcs .next
        lda THIS
        cmpa WINDOW
        bne .next
        inc BANKS
        ldx #WINDOW+$4000
        lda KIND                ; the TO7 has 8K there
        bita #8
        beq .whole
        ldx #WINDOW+$2000
.whole: stx LIMIT
        ldx #WINDOW
        jsr ramtest
.next:  lda THIS
        deca
        bpl .look
        lda BANKS
        jsr hex
        ldx #t_of16k
        lda KIND
        bita #8
        beq .size
        ldx #t_of8k
.size:  jsr print
        jsr verdict

; ---- time ----
        lda #4
        ldx #t_loops
        jsr line
        jsr count
        tfr x,d
        jsr hexword
        ldx #t_irq
        jsr print
        jsr interrupts
        lda FRAMES
        jsr hex

; ---- the ROMs and what is on the ports ----
outside: lda #5
        ldx #t_software
        jsr line
        jsr software
        lda #6
        ldx #t_disk
        jsr line
        lda #$5A
        sta DISK+1
        mul
        lda DISK+1
        jsr hex
        lda #' '
        jsr put
        lda DISKROM
        jsr hex

; ---- sound: the extension's DAC, then the machine's own ----
        lda #7
        ldx #t_sound
        jsr line
        clr GAME+2
        clr GAME+3
        clr GAME
        lda #$3F
        sta GAME+1
        lda #4
        sta GAME+2
        sta GAME+3
        lda #60
.tone:  ldx #300
.wave:  ldb #$3F
        bsr .half
        clrb
        bsr .half
        leax -1,x
        bne .wave
        suba #20
        bne .tone
        bra .buzzer
.half:  stb GAME+1
        pshs a
.wait:  deca
        bne .wait
        puls a,pc
.buzzer: jsr buzzer
        ldx #t_done
        jsr print
        lda #25
        jsr hold

; ---- the gate array's pictures ----
        lda KIND
        lsra
        bcc .ready
        jsr colours
        bsr pattern
        jsr dots
        ldx #VIDEO+14*320
.dots:  tfr x,d
        mul
        eorb #$36
        stb ,x+
        cmpx #VIDEO+22*320
        bne .dots
        ldx #modes
.mode:  lda ,x+
        beq .modes
        sta MODE
        tfr x,d
        andb #15
        stb BORDER
        lda #6
        jsr hold
        bra .mode
.modes: clr MODE
        lda #4
        sta BORDER
.ready: lda #11
        ldx #t_ready
        jsr line
        jmp keys

pattern: ldx #VIDEO+14*320
.byte:  tfr x,d
        lsrb
        stb ,x+
        cmpx #VIDEO+22*320
        bne .byte
        rts

; the joysticks, on the row before the keys'
sticks: lda #12
        ldx #t_sticks
        jsr line
        lda GAME
        jsr hex
        lda #' '
        jsr put
        lda GAME+1
        jmp hex

; the sixteen colours of the machines without a palette
palette: clr PALETTE+1
        clrb
.entry: pshs b
        clr BASE                ; the later eight are paler
        bitb #8
        beq .full
        lda #$77
        sta BASE
.full:  bsr .blend
        puls b
        incb
        cmpb #16
        bne .entry
        clr MODE
        lda #4
        sta BORDER
        rts
; B's bits are red, green and blue
.blend: lda BASE
        bitb #1
        beq .red
        ora #$0F
.red:   bitb #2
        beq .green
        ora #$F0
.green: sta PALETTE
        lda BASE
        bitb #4
        beq .blue
        lda #$0F
.blue:  sta PALETTE
        rts

; A pictures
hold:   jsr frame
        deca
        bne hold
        rts

; the character A, in the dots and in the copy
put:    pshs a,b,x,y
        ldx CURSOR
        sta ,x+
        stx CURSOR
        leax -SCREEN-1,x        ; row * 40 + column
        ldy #VIDEO
.row:   cmpx #40
        bcs .column
        leax -40,x
        leay 320,y
        bra .row
.column: tfr x,d
        leay d,y
        lda ,s
        suba #' '
        ldb #8
        mul
        addd #letters
        tfr d,x
        lda #8
.line:  ldb ,x+
        stb ,y
        leay 40,y
        deca
        bne .line
        puls a,b,x,y,pc
        include "../common/text6809.asm"

modes:  db $20,$21,$41,$59,$2A,$7B,$5B,$24,$25,$26,$3E,$3F,0
; by the bits of KIND
names:  dwbe t_first,t_first,t_first,t_paged,t_first,t_to9,t_first,t_to9plus,t_to7
t_to7:  db "TO7",0
t_to9:  db "TO9",0
t_to9plus: db "TO9+",0
t_title: db "VITRINE TESTS THE THOMSON ",0
t_ram:  db "RAM ",0
t_video: db " VIDEO ",0
t_banks: db "BANKS ",0
t_of16k: db " OF 16K ",0
t_of8k: db " OF 8K ",0
t_loops: db "LOOPS ",0
t_irq:  db " IRQ ",0
t_software: db "SOFTWARE ",0
t_disk: db "DISK ",0
t_sound: db "SOUND ",0
t_done: db "DONE",0
t_ready: db "READY",0
t_keys: db "KEYS ",0
t_sticks: db "STICKS ",0
letters: font 8
