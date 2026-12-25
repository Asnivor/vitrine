; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the TI-99/8, in the place of its ROM 0. It tests the static RAM, all 64K through the mapper, the mapper's
; flags and the video chip's memory, reads the GROMs of all four ports (grom.asm) and the other ROMs (rom1.asm), runs a while with the
; chips at their other addresses, counts the loops of a frame in each kind of memory, tries the TMS9901, the sound, the
; recorder's lines and the picture's modes, has a word with the disk drive over the Hexbus (drive.asm), and then shows the keyboard.
        cpu tms9900
VREAD   equ $8800
VSTATUS equ $8802
VDATA   equ $8C00
VCTRL   equ $8C02
SOUND   equ $8400
GROMREAD equ $9800
GROMADDRESS equ $9C02
MAPPER  equ $8810
LIBRARIES equ $F840             ; three more ports with GROMs, 16 apart
MAP     equ $8000               ; the first of the mapper's files: four bytes for each 4K
PAGE    equ MAP+40              ; the entry for A000h
NEXTPAGE equ MAP+44             ; and for B000h
CELLS   equ $1800
WS      equ $8300
WSINT   equ $8320
TICKS   equ $8340
LOOP    equ $8350
STACK   equ $83FE
NATIVE  equ $F300               ; the workspace when the static RAM is at F000h
COMPATIBLE equ 20               ; the TMS9901's ports 4 and 5
NOLIBRARIES equ 21
KEYROWS equ 12                  ; its bits 6 to 10, twice their number
COLUMN  equ 32                  ; 16 to 19
TAPEMOTOR equ 22
TAPEOUT equ 25
HEXBUS  equ $1700               ; what a 1 here puts at FF4000h
INTERNAL equ $2700
BUSDATA equ $AFF8               ; the Hexbus chip, with FF5000h at A000h
BUSSTATE equ $AFFA

        org 0
        dwbe WS, start
        dwbe WSINT, level1
level1: movb @VSTATUS,r0
        clr r12
        sbo 3                   ; the timer's is answered by this
        inc @TICKS
        rtwp

start:  limi 0
        clr r12
        sbo COMPATIBLE
        sbo NOLIBRARIES
        clr r5                  ; the static RAM, but for this workspace
        li r1,MAP
        li r4,WS
        bl @ramtest
        li r1,WSINT
        li r4,SOUND             ; whose sixteen addresses aren't the memory's to write
        bl @ramtest
        li r1,SOUND+16
        li r4,$8800
        bl @ramtest
        li r10,STACK
        mov r5,@LOOP
        li r1,MAP               ; every 4K at its own address
        clr r0
.entry: clr *r1+
        mov r0,*r1+
        ai r0,$1000
        jne .entry
        clr r5                  ; the 64K, a page at a time at A000h
        clr r7
.page:  clr r0
        mov r7,r1
        bl @mapa
        li r1,$A000
        li r4,$B000
        bl @ramtest
        mov r7,*r1              ; B000h is the page of that number still
        ai r7,$1000
        jne .page
        clr r1                  ; the program, into the memory under itself
.copy:  mov *r1,*r1+
        ci r1,$2000
        jne .copy
        mov r5,r8
        bl @videotest
        mov r5,r7
        bl @videostart

        li r1,t_title
        bl @lineat
        li r1,t_static
        bl @lineat
        mov @LOOP,r5
        bl @verdict
        li r1,t_main
        bl @lineat
        mov r8,r5
        bl @verdict
        li r1,t_video
        bl @lineat
        mov r7,r5
        bl @verdict

; ---- the mapper's flags: what a forbidden write and a forbidden read say, and that neither the memory nor the pins are fooled ----
        li r1,t_mapper
        bl @lineat
        li r0,$A000             ; neither to be written nor read
        li r1,$3000
        bl @mapb
        clr @$B000
        clr r12
        clr r7
        tb 1                    ; its interrupt's line is low until the flags are read
        jne .asked
        inc r7
.asked: movb @MAPPER,r0
        bl @hexspacebyte
        mov @$B000,r0
        movb @MAPPER,r0
        bl @hexspacebyte
        movb @MAPPER,r0
        clr r12
        tb 1
        jeq .quiet
        inc r7
.quiet: mov r7,r0
        swpb r0
        bl @hexbyte

; ---- the GROMs: for each port, twice the sum so far and a chip's first two bytes, eight times ----
        li r1,t_groms
        bl @lineat
        li r6,GROMREAD
        li r7,GROMADDRESS
        bl @library
        clr r12
        sbz NOLIBRARIES
        li r6,LIBRARIES
.library: mov r6,r7
        inct r7
        bl @library
        ai r6,16
        ci r6,LIBRARIES+48
        jne .library
        clr r12
        sbo NOLIBRARIES

; ---- the other ROMs: the first word of ROM 1's four parts, and the Pascal ROM's ----
        li r1,t_roms
        bl @lineat
        li r1,$A000
        bl @romword
        li r1,$C000
        bl @romword
        li r12,INTERNAL
        sbo 0
        li r1,$4000
        bl @romword
        sbz 0
        li r12,HEXBUS
        sbo 0
        li r1,$4000
        bl @romword
        sbz 0
        li r0,$00F0
        clr r1
        bl @mapa
        mov @$A000,r0
        bl @hexword

; ---- the chips at their other addresses: this part runs from the copy ----
        li r1,t_native
        bl @lineat
        clr r12
        sbz COMPATIBLE
        lwpi NATIVE
        clr r5
        li r1,65*8              ; the letter A of the video chip's
        swpb r1
        movb r1,@$F812
        swpb r1
        movb r1,@$F812
        li r1,letters+(33*8)
        li r2,8
.letter: movb @$F810,r0
        cb r0,*r1+
        jeq .same
        inc r5
.same:  dec r2
        jne .letter
        li r0,$8800             ; memory now, where the ports were
        mov r0,*r0
        c *r0,r0
        jeq .free
        inc r5
.free:  movb @$F870,r0          ; the mapper's flags
        jeq .noflag
        inc r5
.noflag: sbo COMPATIBLE
        lwpi WS
        li r1,CELLS+(8*32)+13
        bl @seek
        bl @verdict

        li r1,t_loops           ; from the ROM, the static RAM and the 64K
        bl @lineat
        bl @count
        mov r3,r0
        bl @hexspace
        li r2,LOOP
        bl @countat
        li r2,$4000
        bl @countat

; ---- the TMS9901: how far its timer counts in a frame, how often it interrupts in one, and the video chip ----
.timer: li r1,t_timer
        bl @lineat
        bl @nextframe
        clr r12
        sbo 0
        li r12,2
        li r1,$3FFF
        ldcr r1,14
        clr r12
        sbz 0
        bl @nextframe
        clr r12
        sbo 0
        li r12,2
        clr r2
        stcr r2,14
        clr r12
        sbz 0
        li r0,$3FFF
        s r2,r0
        bl @hexspace
        sbo 0
        li r12,2
        li r1,47                ; a thousand times a second
        ldcr r1,14
        clr r12
        sbz 0
        sbo 3
        bl @nextframe
        clr @TICKS
        limi 1
        li r3,3000              ; about a frame
.turn:  dec r3
        jne .turn
        limi 0
        sbo 0                   ; and none from now on
        li r12,2
        clr r1
        ldcr r1,14
        clr r12
        sbz 0
        sbz 3
        mov @TICKS,r0
        bl @hexspace
        li r1,$E081             ; the video chip's register 1, now with its interrupt
        bl @register
        sbo 2
        clr @TICKS
        limi 1
        li r2,6
.turns: li r3,30000
.turn2: dec r3
        jne .turn2
        dec r2
        jne .turns
        limi 0
        sbz 2
        li r1,$C081
        bl @register
        li r1,t_video1
        bl @lineat
        mov @TICKS,r0
        bl @hexspace

        li r1,t_sound
        bl @lineat
        bl @tones
        clr r12                 ; the recorder's motor and the sound to it
        sbo TAPEMOTOR
        li r3,100
.wave:  sbo TAPEOUT
        li r2,60
.high:  dec r2
        jne .high
        sbz TAPEOUT
        li r2,60
.low:   dec r2
        jne .low
        dec r3
        jne .wave
        sbz TAPEMOTOR
        li r1,t_good
        bl @print


; ---- the Hexbus: two bytes to device 65h, and its answer ----
        li r1,t_hexbus
        bl @lineat
        li r0,$00FF
        li r1,$5000
        bl @mapa
        li r12,HEXBUS
        sbo 0
        li r0,$0800             ; a message
        movb r0,@BUSSTATE
        li r0,$0C00
        movb r0,@BUSSTATE
        li r1,$6500
        bl @send
        jeq .nobody
        li r1,$3C00
        bl @send
        li r0,$0A00             ; now to listen
        movb r0,@BUSSTATE
        li r4,$4000
        bl @expect
        jeq .nobody
        movb @BUSDATA,r0
        bl @hexbyte
        jmp .ended
.nobody: li r1,t_none
        bl @print
.ended: clr r0
        movb r0,@BUSSTATE
        li r12,HEXBUS
        sbz 0

        bl @spritetest
        mov r0,r8
        li r1,t_sprites
        bl @lineat
        mov r8,r0
        bl @hexbyte
        li r3,20
        bl @wait
        bl @modes

; ---- what is pressed, for ever: fourteen columns of keys and the two joysticks ----
        li r1,t_keys
        bl @lineat
.again: li r1,t_matrix
        bl @lineat
        clr r7
.column: li r12,COLUMN
        ldcr r7,4
        li r12,KEYROWS
        li r0,$FF00
        stcr r0,5
        inv r0
        andi r0,$1F00
        bl @hexbyte
        ai r7,$0100
        ci r7,$1000
        jne .column
        bl @nextframe
        jmp .again

; the entries for A000h and B000h: R0 has the flags and the address's upper byte, R1 the rest
mapa:   mov r0,@PAGE
        mov r1,@PAGE+2
        jmp load
mapb:   mov r0,@NEXTPAGE
        mov r1,@NEXTPAGE+2
load:   li r0,$0100
        movb r0,@MAPPER
        rt
; the word at R1 above FF0000h
romword: dect r10
        mov r11,*r10
        li r0,$00FF
        bl @mapa
        mov @$A000,r0
        mov *r10+,r11
        jmp hexspace
hexspacebyte: dect r10
        mov r11,*r10
        bl @hexbyte
        mov *r10+,r11
        jmp space
; R6: a port to read GROMs from, R7: the one for their address
library: dect r10
        mov r11,*r10
        clr r4
        clr r3
.chip:  movb r3,*r7
        swpb r3
        movb r3,*r7
        swpb r3
        movb *r6,r0
        swpb r0
        movb *r6,r0
        swpb r0
        sla r4,1
        a r0,r4
        ai r3,$2000
        jne .chip
        mov r4,r0
        mov *r10+,r11
        jmp hexspace
; R1's upper byte to the Hexbus. Equal if it never went.
send:   movb r1,@BUSDATA
        li r4,$8000
; waits for the bit in R4 of the Hexbus chip's state
expect: li r3,20000
.look:  movb @BUSSTATE,r0
        coc r4,r0
        jeq .came
        dec r3
        jne .look
        rt
.came:  c r3,@zero              ; not equal
        rt
zero:   dwbe 0

; R1's bytes to the video chip: a value and a register
register: movb r1,@VCTRL
        swpb r1
        movb r1,@VCTRL
        rt
; the RAM from R1 to R4, with the faults added to R5
ramtest: mov r1,r6
        li r0,$A5C3
.fill:  mov r0,*r1+
        ai r0,$1D35
        c r1,r4
        jne .fill
        mov r6,r1
        li r0,$A5C3
.check: c *r1,r0
        jeq .right
        inc r5
.right: inv r0
        mov r0,*r1
        c *r1,r0
        jeq .right2
        inc r5
.right2: clr *r1+
        inv r0
        ai r0,$1D35
        c r1,r4
        jne .check
        rt
        include "../common/text9900.asm"
        include "../common/tms9918_9900.asm"
        include "../common/sn76489_9900.asm"

t_title: dwbe 0
        db "VITRINE TEST ROM - TI-99/8",0
        align 2
t_static: dwbe 32
        db "STATIC RAM   ",0
        align 2
t_main: dwbe 64
        db "MAIN MEMORY  ",0
        align 2
t_video: dwbe 96
        db "VIDEO MEMORY ",0
        align 2
t_mapper: dwbe 128
        db "MAPPER       ",0
        align 2
t_groms: dwbe 192
        db "GROMS        ",0
        align 2
t_roms: dwbe 224
        db "ROMS   ",0
        align 2
t_native: dwbe 256
        db "OTHER PLACES ",0
        align 2
t_loops: dwbe 288
        db "LOOPS        ",0
        align 2
t_timer: dwbe 320
        db "TIMER        ",0
        align 2
t_video1: dwbe 352
        db "INTERRUPTS   ",0
        align 2
t_sound: dwbe 384
        db "SOUND, TAPE  ",0
        align 2
t_hexbus: dwbe 416
        db "HEXBUS       ",0
        align 2
t_sprites: dwbe 448
        db "SPRITES      ",0
        align 2
t_keys: dwbe 480
        db "KEYS",0
        align 2
t_matrix: dwbe 512
        db 0
t_none: db "NONE",0
        align 2
letters: font 8
        ds $2000-$,$FF
