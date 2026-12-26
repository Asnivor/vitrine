; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A test ROM for the Pyldin-601 and 601A, in place of the BIOS (F000-FFFF). It sets the 6845 for 40 columns, writes
; what it finds on the screen (the text is RAM beneath the ROM), tries the RAM, the ROM disk's paging, the RAM disk,
; the floppy controller's status and the 50 Hz interrupt, sounds the speaker, and then counts the keys pressed.
; chars.asm and keys.asm stand in for the character and key ROMs.
;
;   python tools/testrom/asm.py pyldin.asm pyldin.bin --size 4096

        cpu 6800

CRTC    equ $E600
CRTCD   equ $E601
KEYCODE equ $E628
MODE    equ $E629
SCAN    equ $E62A
TICK    equ $E62B               ; read: bit 7, a field has gone by; write: bit 3 the speaker
RDPAGE  equ $E680
RDHIGH  equ $E681
RDLOW   equ $E682
RDDATA  equ $E683
DRIVES  equ $E6C0
FDCST   equ $E6D0
ROMPAGE equ $E6F0
SCREEN  equ $F000
COLUMNS equ 40

AT      equ $10
SRC     equ $12
IRQS    equ $14
TICKS   equ $15
LAST    equ $16
COUNT   equ $17
KEPT    equ $18
STACK   equ $00FF

        org $F000
start:  sei
        lds #STACK
        ldx #crtc_table
        clrb
.crtc:  stab CRTC
        ldaa 0,x
        staa CRTCD
        inx
        incb
        cmpb #16
        bne .crtc
        clr MODE
        clr ROMPAGE
        ldx #SCREEN
        ldaa #' '
.clear: staa 0,x
        inx
        cpx #SCREEN+COLUMNS*25
        bne .clear
        ldx #SCREEN
        stx AT
        ldx #t_name
        jsr print

        ldx #SCREEN+COLUMNS*2   ; the RAM from 0100 to BFFF
        stx AT
        ldx #t_ram
        jsr print
        ldx #$0100
.fill:  stx SRC
        ldaa SRC
        eora SRC+1
        staa 0,x
        inx
        cpx #$C000
        bne .fill
        ldx #$0100
.check: stx SRC
        ldaa SRC
        eora SRC+1
        cmpa 0,x
        bne .ram_bad
        inx
        cpx #$C000
        bne .check
        jsr good
        bra .page
.ram_bad:
        jsr bad

.page:  ldx #SCREEN+COLUMNS*3   ; a ROM disk's page hides the RAM at C000
        stx AT
        ldx #t_page
        jsr print
        ldaa #$55
        staa $C000
        ldaa #$08
        staa ROMPAGE
        ldab $C000
        clr ROMPAGE
        cmpb #$55
        beq .page_bad
        ldab $C000
        cmpb #$55
        bne .page_bad
        jsr good
        bra .disk
.page_bad:
        jsr bad

.disk:  ldx #SCREEN+COLUMNS*4   ; the RAM disk keeps two bytes at 12345
        stx AT
        ldx #t_disk
        jsr print
        bsr .there
        ldaa #$A5
        staa RDDATA
        ldaa #$5A
        staa RDDATA
        bsr .there
        ldaa RDDATA
        cmpa #$A5
        bne .disk_bad
        ldaa RDDATA
        cmpa #$5A
        bne .disk_bad
        jsr good
        bra .fdc
.there: ldaa #$01
        staa RDPAGE
        ldaa #$23
        staa RDHIGH
        ldaa #$45
        staa RDLOW
        rts
.disk_bad:
        jsr bad

.fdc:   ldx #SCREEN+COLUMNS*5   ; the controller, out of its reset, waits for a command
        stx AT
        ldx #t_fdc
        jsr print
        clr DRIVES
        ldaa #$01
        staa DRIVES
        ldaa FDCST
        jsr hex

        ldx #SCREEN+COLUMNS*6   ; five fields, and an interrupt with each
        stx AT
        ldx #t_tick
        jsr print
        clr IRQS
        clr TICKS
        ldaa TICK
        cli
.tick:  ldaa TICK
        bpl .tick
        inc TICKS
        ldaa TICKS
        cmpa #5
        bne .tick
        sei
        ldaa IRQS
        cmpa #4
        bcs .tick_bad
        jsr good
        bra .beep
.tick_bad:
        jsr bad

.beep:  ldab #200               ; a short note
.wave:  ldaa #$08
        staa TICK
        bsr .half
        clra
        staa TICK
        bsr .half
        decb
        bne .wave
        bra keys
.half:  ldaa #60
.wait:  deca
        bne .wait
        rts

keys:   ldx #SCREEN+COLUMNS*7
        stx AT
        ldx #t_keys
        jsr print
        clr COUNT
        ldaa #$FF
        staa LAST
.scan:  ldaa SCAN
        ldaa KEYCODE
        cmpa LAST
        beq .scan
        staa LAST
        cmpa #$FF
        beq .scan
        staa KEPT
        inc COUNT
        ldx #SCREEN+COLUMNS*7+5
        stx AT
        ldaa COUNT
        bsr hex
        ldaa #' '
        bsr put
        ldaa KEPT               ; the last key's code
        bsr hex
        bra .scan

good:   ldx #t_good
        bra print
bad:    ldx #t_bad
; Writes the text at X on the screen.
print:  ldaa 0,x
        beq .done
        inx
        stx SRC
        bsr put
        ldx SRC
        bra print
.done:  rts

; Writes A as two hexadecimal digits.
hex:    psha
        lsra
        lsra
        lsra
        lsra
        bsr .digit
        pula
        anda #$0F
.digit: adda #'0'
        cmpa #'9'+1
        bcs put
        adda #7
; Writes the character in A.
put:    ldx AT
        staa 0,x
        inx
        stx AT
        rts

irq:    inc IRQS
        rti

crtc_table:
        db 127,COLUMNS,52,8,38,0,25,31,0,7,$20,7,0,0,0,0
t_name: db "PYLDIN TEST ROM",0
t_ram:  db "RAM ",0
t_page: db "PAGE ",0
t_disk: db "RAM DISK ",0
t_fdc:  db "FDC ",0
t_tick: db "TICK ",0
t_keys: db "KEYS ",0
t_good: db "GOOD",0
t_bad:  db "FAIL",0

        ds $FFF8-$,$FF
        dwbe irq,start,start,start
