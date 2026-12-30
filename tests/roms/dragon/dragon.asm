; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Dragons and Tandy's Color Computers: 8K that run at $A000 and lie as often as needed in each
; machine's ROM. It finds out for itself what the machine has: 64K, the Dragon 64's serial port, the Professional's sound
; chip, the Color Computer 3's GIME with its memory, and the disk controller of either family. The words stand at $0400 in
; the 6847's codes and at $0600 in ASCII.

        cpu 6809
        include "../common/names6809.asm"
SCREEN  equ $0400
COLUMNS equ 32
ASCII   equ $0200               ; from the screen to the copy
MOVED   equ $0C00
DOTS    equ $0E00
RAMSTART equ 0
RAMEND  equ $8000
FRAMES  equ $90
COLUMN  equ $91
BLOCK   equ $92
GIME    equ $93
KEYS    equ $FF00               ; PIA 0
SOUND   equ $FF20               ; PIA 1

        org $A000
start:  orcc #$50
        sta $FFDD               ; the SAM's addresses for 64K
        include "../common/ram6809.asm"
        lds #$0380
        clra
        tfr a,dp
        pshs y

; ---- the PIAs ----
        clr KEYS+1
        clr KEYS+3
        clr SOUND+1
        clr SOUND+3
        clr KEYS                ; the rows in, the columns out
        lda #$FF
        sta KEYS+2
        lda #$FE                ; the DAC
        sta SOUND
        lda #$F8                ; the picture's mode
        sta SOUND+2
        lda #$34
        sta KEYS+1
        sta KEYS+3
        sta SOUND+1
        sta SOUND+3
        clr SOUND+2
        lda #$FF
        sta KEYS+2
        lda #$0F                ; the Color Computer 3 wants to be told the height of the letters' rows
        sta $FF9C

; ---- each mode ----
        ldx #DOTS
.dots:  tfr x,d
        mul
        eorb #$5A
        stb ,x+
        cmpx #DOTS+$1800
        bne .dots
        sta $FFC7               ; the picture at $0E00
        sta $FFC9
        sta $FFCB
        ldx #modes
.mode:  lda ,x+
        ldb ,x+
        bmi .done
        jsr mode
        lda #8
        jsr hold
        bra .mode
.done:  sta $FFC6               ; and at $0400
        sta $FFCA
        clra
        clrb
        jsr mode

; ---- words ----
        ldd #$6020
        ldx #SCREEN
.clear: sta ,x
        stb ASCII,x
        leax 1,x
        cmpx #SCREEN+512
        bne .clear
        clra
        ldx #t_title
        jsr line
        lda #2
        ldx #t_ram
        jsr line
        puls y
        jsr verdict

        ldx #rest               ; does 32K more answer over the ROM?
        ldu #MOVED
.copy:  lda ,x+
        sta ,u+
        cmpx #ramtestend
        bne .copy
        lda #3
        ldx #t_upper
        jsr line
        ldy #0
        jsr MOVED
        tstb
        bne .none
        jsr verdict
        bra .loops
.none:  ldx #t_none
        jsr print

; ---- loops in a picture, and its interrupt ----
.loops: ldx #t_loops
        lda #4
        jsr line
        ldb KEYS+2
.sync:  ldb KEYS+3
        bpl .sync
        ldb KEYS+2
        ldx #0
.count: leax 1,x
        ldb KEYS+3
        bpl .count
        tfr x,d
        jsr hexword
        ldx #t_irq
        jsr print
        clr FRAMES
        ldb KEYS+2
        lda #$35
        sta KEYS+3
        andcc #$EF
        ldx #0
.wait:  leax 1,x
        mul
        cmpx #$4000
        bne .wait
        orcc #$10
        lda #$34
        sta KEYS+3
        lda FRAMES
        jsr hex

; ---- tones: the DAC, then the single bit ----
        ldx #t_sound
        lda #5
        jsr line
        lda #$3C
        sta SOUND+3
        ldx #SOUND
        ldy #$FC00
        jsr tones
        lda #$30                ; the bit as an output
        sta SOUND+3
        lda #$FA
        sta SOUND+2
        lda #$34
        sta SOUND+3
        ldx #SOUND+2
        ldy #$0200
        jsr tones
        lda #$30
        sta SOUND+3
        lda #$F8
        sta SOUND+2
        lda #$34
        sta SOUND+3
        clr SOUND
        ldx #t_done
        jsr print

        jsr serial
        jsr chip
        jsr disk
        jsr gime
        lda #13
        ldx #t_ready
        jsr line

; ---- the keys' eight columns, and the joysticks ----
keys:   lda #14
        ldx #t_keys
        jsr line
        lda #$FE
        sta COLUMN
.column: lda COLUMN
        sta KEYS+2
        lda KEYS
        anda #$7F
        jsr hex
        lda #' '
        jsr put
        orcc #1
        rol COLUMN
        bcs .column
        lda #$FF
        sta KEYS+2
        lda #15
        ldx #t_sticks
        jsr line
        clrb                    ; bit 0 the axis, bit 1 the stick
.stick: lda #$34
        bitb #1
        beq .axis
        lda #$3C
.axis:  sta KEYS+1
        lda #$34
        bitb #2
        beq .side
        lda #$3C
.side:  sta KEYS+3
        lda #$F0
.level: sta SOUND
        tst KEYS
        bmi .found
        suba #$10
        bcc .level
        clra
.found: jsr hex
        lda #' '
        jsr put
        incb
        cmpb #4
        bne .stick
        lda #$34
        sta KEYS+1
        sta KEYS+3
        bra keys

; ---- A is the 6847's mode and B the SAM's ----
mode:   pshs x
        sta SOUND+2
        ldx #$FFC0
.bit:   lsrb
        bcc .low
        sta 1,x
        bra .next
.low:   sta ,x
.next:  leax 2,x
        cmpx #$FFC6
        bne .bit
        puls x,pc

; A pictures
hold:   tst KEYS+2
.wait:  tst KEYS+3
        bpl .wait
        deca
        bne hold
        rts

; three tones: Y's upper half goes to the byte at X every other time
tones:  lda #$50
.tone:  sta COLUMN
        ldb #150
        tfr y,u
.wave:  exg y,d
        sta ,x
        exg a,b
        exg y,d
        lda COLUMN
.wait:  deca
        bne .wait
        decb
        bne .wave
        tfr u,y
        lda COLUMN
        lsra
        cmpa #$14
        bcc .tone
        rts

; ---- the Dragon 64's serial port, which elsewhere is the first PIA again ----
serial: lda #6
        ldx #t_serial
        jsr line
        lda #$1E
        sta KEYS+7
        ldb KEYS+3
        andb #$3F
        cmpb #$1E
        beq .none
        lda #$0A
        sta KEYS+6
        ldd KEYS+6
        cmpd #$0A1E
        bne .none
        ldx #t_good
        jmp print
.none:  lda #$34
        sta KEYS+3
        ldx #t_none
        jmp print

; ---- the Professional's sound chip, behind a third PIA ----
chip:   lda #7
        ldx #t_chip
        jsr line
        clr SOUND+5
        lda #$30
        sta SOUND+5
        nop
        lda SOUND+5
        cmpa #$30
        bne .none
        lda SOUND+1
        anda #$3F
        cmpa #$30
        beq .none
        clr SOUND+5             ; bits 0 and 1 go to the chip
        clr SOUND+7
        lda #3
        sta SOUND+4
        lda #$FF
        sta SOUND+6
        lda #$34
        sta SOUND+5
        sta SOUND+7
        lda #$3C                ; heard through the multiplexer's fourth input
        sta KEYS+1
        sta KEYS+3
        sta SOUND+3
        ldx #registers
.write: ldd ,x++
        bmi .written
        bsr write
        bra .write
.written: lda #20
        jsr hold
        ldd #$0800
        bsr write
        ldd #$005A              ; and is a register kept?
        bsr write
        clr SOUND+7
        clr SOUND+6
        lda #$34
        sta SOUND+7
        lda #2
        sta SOUND+4
        lda SOUND+6
        clr SOUND+4
        pshs a
        lda #$34
        sta KEYS+1
        sta KEYS+3
        sta SOUND+3
        puls a
        jmp hex
.none:  lda #$34
        sta SOUND+1
        ldx #t_none
        jmp print
write:  sta SOUND+6             ; register A gets B
        lda #3
        sta SOUND+4
        clr SOUND+4
        stb SOUND+6
        lda #1
        sta SOUND+4
        clr SOUND+4
        rts

; ---- the disk controller's track register, wherever it is ----
disk:   lda #8
        ldx #t_disk
        jsr line
        lda #$CC                ; with the Color Computer 3's select for cartridges
        sta $FF90
        lda $C000
        jsr hex
        ldx #t_track
        jsr print
        ldy #places
.place: ldx ,y++
        beq .none
        lda #$5A
        sta ,x
        nop
        lda ,x
        cmpa #$5A
        bne .place
        tfr x,d
        jsr hexword
        clr $FF48               ; the motors off
        clr $FF40
        ldx #t_answers
        jmp print
.none:  ldx #t_none
        jmp print

; ---- the Color Computer 3's memory in blocks of 8K, and two of its own pictures ----
gime:   lda #9
        ldx #t_gime
        jsr line
        ldx #$FFA0
        ldd #$3805
.map:   sta ,x+
        inca
        cmpa #$40
        bne .map
        lda $FFA2
        anda #$3F
        cmpa #$3A
        beq .there
        ldx #t_none
        jmp print
.there: sta $FFD9               ; the fast clock
        ldb #$3F                ; every block gets its number, so of two that are the same the lower one keeps it
.number: stb $FFA2
        stb $5F00
        decb
        bpl .number
        clr GIME
        ldy #0
        ldb #$3F
.look:  stb $FFA2
        cmpb $5F00
        bne .next
        inc GIME
        lda $FFA2               ; those that this program isn't in get tested
        anda #$0F
        cmpa #8
        bcs .test
        cmpb #$30
        bcc .next
        lda GIME
        cmpa #$11
        bcs .next
.test:  pshs b
        ldx #$6000
        stx LIMIT
        ldx #$4000
        jsr ramtest
        puls b
.next:  decb
        bpl .look
        ldb #$3A
        stb $FFA2
        sta $FFD8
        lda GIME
        jsr hex
        ldx #t_blocks
        jsr print
        jsr verdict

        ldx #$FFB0              ; colours
        lda #0
.colour: sta ,x+
        adda #11
        anda #$3F
        cmpx #$FFC0
        bne .colour
        ldx #$2000              ; and a picture of 320 by 192
.fill:  tfr x,d
        eora #$55
        stb ,x+
        cmpx #$7E00
        bne .fill
        lda #$4C
        sta $FF90
        clr $FF9C
        ldd #$801E
        std $FF98
        lda #9
        sta $FF9A
        ldd #$E400
        std $FF9D
        lda #16
        jsr hold
        ldd #$0315              ; 80 columns of letters with attributes
        std $FF98
        lda #16
        jsr hold
        ldd #0
        std $FF98
        lda #$0F                ; twelve lines a row
        sta $FF9C
        lda #$CC
        sta $FF90
        ldx #$FFB0              ; the colours of the 6847
        ldu #colours
.old:   lda ,u+
        sta ,x+
        cmpx #$FFC0
        bne .old
        rts

irq:    inc FRAMES
        tst KEYS+2
        rti
other:  rti

put:    pshs a,x
        ldx CURSOR
        sta ASCII,x
        tst $BFE0               ; the Dragon 200-E's characters are ASCII
        beq .store
        anda #$7F
        cmpa #$40
        bcc .store
        adda #$40
.store: sta ,x+
        stx CURSOR
        puls a,x,pc

; ---- runs at MOVED: RAM instead of the ROM; B says whether there is some ----
rest:   clr $1000
        sta $FFDF
        lda #$5A
        sta $9000
        ldb $1000
        bne .same
        ldx #$FF00
        stx LIMIT
        ldx #$8000
        bsr ramtest
        clrb
.same:  sta $FFDE
        rts
        include "../common/text6809.asm"

modes:  db 0,0, 0,2, 0,4, 0,6, $10,0, $18,0     ; words, blocks of 8, 12 and 24 to a character, and of 6
        db $80,1, $98,1, $A0,2, $B0,3, $C8,4, $D8,5, $E0,6, $E8,6, $F0,6, $F8,6, 0,$FF
registers: db 0,$80, 1,0, 2,$60, 3,0, 4,$40, 5,0, 7,$38, 8,12, 9,12, 10,12, $FF,$FF
places: dwbe $FF41,$FF49,$FF2E,0
colours: db $12,$36,$09,$24,$3F,$1B,$2D,$26,$00,$12,$00,$3F,$00,$12,$00,$26

t_title: db "VITRINE TESTS THE DRAGON OR COCO",0
t_ram:  db "RAM 0000 TO 8000 ",0
t_upper: db "RAM 8000 TO FF00 ",0
t_loops: db "LOOPS ",0
t_irq:  db " IRQ ",0
t_sound: db "SOUND ",0
t_done: db "DONE",0
t_serial: db "SERIAL ",0
t_chip: db "SOUND CHIP ",0
t_disk: db "CARTRIDGE ",0
t_track: db " DISK ",0
t_answers: db " GOOD",0
t_gime: db "GIME ",0
t_blocks: db " BLOCKS ",0
t_ready: db "READY",0
t_keys: db "KEYS ",0
t_sticks: db "STICKS ",0
t_none: db "NONE",0

        org $BFE0
        db 1
        org $BFF0
        dwbe other,other,other,other,irq,other,other,start
