; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A test ROM for the PC-FX, in the place of its BIOS: the memories, the interrupts, both HuC6270s, the HuC6272's four
; layers and its bus, packed pictures, all of it over each other, the drive, every kind of sound, both sockets. Without a
; disc it does what can be done without, in the narrower dots and with 262 lines.
; python tests/roms/pcfx/build.py

        cpu v810
        org $FFFFC000

SPARE equ $10000
TEXT equ $2000                           ; the text again, 32 bytes a line
VARS equ $1000
STACK equ $1FFFFC
; in VARS
PAD1 equ 0
PAD2 equ 4
SEEN1 equ 8
SEEN2 equ 12
RASTER1 equ 16
RASTER2 equ 20
MOVED equ 24
SAMPLES equ 28
THROUGH equ 32
SECTOR equ $4000
; the disc, as build.py makes it
FIRST_SECTOR equ 150

; the ports
ENCODER equ $300
TILES equ $400
SPRITES equ $500
KING equ $600

; r9 counts faults. The interrupts have r20 and r24, r19 (symbols of the subcode), r21 (frames) and r23 (the timer).
start:
        mov #STACK, sp
        mov #$1000, r1
        ldsr r1, psw                     ; no interrupts yet
        mov 2, r1
        ldsr r1, chcw                    ; the cache on
        mov 0, r9
        mov 0, r19
        mov 0, r21
        mov 0, r23
        mov #VARS, r6
        movea 16, r0, r7
.vars:  st.w r0, 0[r6]
        add 4, r6
        add -1, r7
        bne .vars

; ---- the letters, and an empty screen ----
        movea TILES, r0, r6
        mov #tiles_table, r5
        call registers
        movea SPRITES, r0, r6
        mov #sprites_table, r5
        call registers
        mov 0, r1
        out.h r1, TILES[r0]
        out.w r0, TILES+4[r0]            ; from address 0 (the upper half goes to the same register)
        mov 2, r1
        out.h r1, TILES[r0]
        movea $120, r0, r1
        movea $800, r0, r7
.map:   out.h r1, TILES+4[r0]
        add -1, r7
        bne .map
        mov 0, r1
        out.h r1, TILES[r0]
        movea $1200, r0, r1
        out.h r1, TILES+4[r0]
        mov 2, r1
        out.h r1, TILES[r0]
        mov #letters, r6
        movea 64, r0, r7
.letter: movea 8, r0, r8
.row:   ld.b 0[r6], r1
        andi $FF, r1, r1
        out.h r1, TILES+4[r0]
        add 1, r6
        add -1, r8
        bne .row
        movea 8, r0, r8
.blank: out.h r0, TILES+4[r0]
        add -1, r8
        bne .blank
        add -1, r7
        bne .letter

        mov #title, r10
        mov 1, r11
        call print

; ---- the memories ----
        mov #SPARE, r6
        mov #$8000, r7
.fill:  st.h r7, 0[r6]
        add 2, r6
        add -1, r7
        bne .fill
        mov #SPARE, r6
        mov #$8000, r7
.look:  ld.h 0[r6], r1
        andi $FFFF, r1, r1
        cmp r7, r1
        be .same
        add 1, r9
.same:  add 2, r6
        add -1, r7
        bne .look
        mov #$1FFFF0, r6
        mov #$89ABCDEF, r2
        st.w r2, 0[r6]
        ld.w 0[r6], r1
        call check
        mov #ram_good, r10
        mov #ram_bad, r12
        mov 2, r11
        call verdict

        mov #$61, r1                     ; the kind of its memory
        mov 1, r2
        call king
        mov 13, r1                       ; to the second bank, each word three further on
        mov #$800C1000, r2
        call king
        mov 14, r1
        out.h r1, KING[r0]
        movea 100, r0, r7
.words: out.h r7, KING+4[r0]
        add -1, r7
        bne .words
        mov 12, r1
        mov #$800C1000, r2
        call king
        mov 14, r1
        out.h r1, KING[r0]
        movea 100, r0, r7
.back:  in.h KING+4[r0], r1
        mov r7, r2
        call check
        add -1, r7
        bne .back
        mov 12, r1                       ; it comes round in half a bank, and goes backwards
        mov #$80041003, r2
        call king
        mov 12, r1
        out.h r1, KING[r0]
        in.w KING+4[r0], r1
        call check
        mov #kram_good, r10
        mov #kram_bad, r12
        mov 3, r11
        call verdict

        movea TILES, r0, r6              ; 128K each
        mov #$9000, r1
        mov #$1234, r2
        call put_word
        mov #$1800, r1
        mov #$5678, r2
        call put_word
        movea SPRITES, r0, r6
        mov #$9000, r1
        mov #$4321, r2
        call put_word
        movea TILES, r0, r6
        mov #$9000, r1
        call get_word
        mov #$1234, r2
        call check
        mov #$1800, r1
        call get_word
        mov #$5678, r2
        call check
        movea SPRITES, r0, r6
        mov #$9000, r1
        call get_word
        mov #$4321, r2
        call check
        mov #vram_good, r10
        mov #vram_bad, r12
        mov 4, r11
        call verdict

        mov 3, r1                        ; saved games' memory and the card's, a byte in every second
        out.h r1, $C80[r0]
        mov #$E0001000, r6
        mov #$C3A55A3C, r1
        st.w r1, 0[r6]
        ld.b 0[r6], r1
        andi $FF, r1, r1
        movea $3C, r0, r2
        call check
        ld.b 2[r6], r1
        andi $FF, r1, r1
        movea $A5, r0, r2
        call check
        ld.b 1[r6], r1
        mov -1, r2
        call check
        mov #backup_good, r10
        mov #backup_bad, r12
        mov 5, r11
        call verdict
        mov #$E8001000, r6
        mov #$00770055, r1
        st.w r1, 0[r6]
        ld.b 2[r6], r1
        mov #card_text, r10
        movea $77, r0, r2
        cmp r2, r1
        be .card
        mov #card_none, r10
.card:  mov 6, r11
        call print
        out.h r0, $C80[r0]

; ---- the drive: is a disc in, what is it, what is on it ----
        mov #ready, r10
        call command
        call finish
        mov #sense, r10
        call command
        mov #SECTOR, r6
        movea 18, r0, r7
        call receive
        call finish
        mov #SECTOR, r6
        ld.b 2[r6], r1
        mov r1, r18                      ; 6: a new one, 2: none
        mov #inquiry, r10
        call command
        mov #SECTOR, r6
        movea 36, r0, r7
        call receive
        call finish
        mov #SECTOR, r6
        st.b r0, 32[r6]
        addi 16, r6, r10
        movea 9, r0, r11
        call print

        mov #disc_none, r10
        cmp 6, r18
        bne .no_disc
        mov #directory, r10
        call command
        mov #SECTOR, r6
        mov 4, r7
        call receive
        call finish
        mov #second_track, r10
        call command
        mov #SECTOR+4, r6
        mov 4, r7
        call receive
        call finish
        mov #disc_text, r10
        movea 10, r0, r11
        call print
        mov #SECTOR, r6
        ld.w 0[r6], r10
        mov 7, r12
        movea 8, r0, r13
        call hex
        ld.w 4[r6], r10
        movea 16, r0, r12
        movea 8, r0, r13
        call hex

        mov #read_first, r10             ; a sector by the processor
        call command
        mov #SECTOR, r6
        movea 2048, r0, r7
        call receive
        call finish
        mov #SECTOR, r6
        mov 0, r1
        movea 511, r0, r7
.sum:   ld.w 0[r6], r2
        add r2, r1
        add 4, r6
        add -1, r7
        bne .sum
        ld.w 0[r6], r2
        call check
        mov #read_rest, r10              ; sixteen by the HuC6272
        call command
        mov #transfer_table, r5
        call king_table
        jr .rest
.no_disc:
        movea 10, r0, r11
        call print
        mov 13, r1                       ; a packed picture of runs, 16 lines, six times
        mov #$00044000, r2
        call king
        mov 14, r1
        out.h r1, KING[r0]
        mov 6, r8
.again: mov #runs, r6
        movea runs_end-runs, r0, r7
        shr 1, r7
.run:   ld.h 0[r6], r1
        out.h r1, KING+4[r0]
        add 2, r6
        add -1, r7
        bne .run
        add -1, r8
        bne .again

; ---- the pictures ----
.rest:  mov 13, r1                       ; 64 by 64 dots with a colour each, at 0
        mov #$00040000, r2
        call king
        mov 14, r1
        out.h r1, KING[r0]
        mov 0, r6
.down:  mov 0, r7
.along: mov r6, r1
        shl 1, r1
        addi $40, r1, r1
        shl 8, r1
        mov r7, r2
        shr 2, r2
        shl 4, r2
        or r2, r1
        mov r6, r2
        shr 2, r2
        or r2, r1
        out.h r1, KING+4[r0]
        add 1, r7
        movea 64, r0, r2
        cmp r2, r7
        bne .along
        add 1, r6
        cmp r2, r6
        bne .down

        mov 13, r1                       ; bars of 16 colours, 256 by 32, at 20000h
        mov #$00060000, r2
        call king
        mov 14, r1
        out.h r1, KING[r0]
        mov 0, r6
.bars:  mov 0, r7
.bar:   mov r6, r1
        shr 2, r1
        add r7, r1
        andi 3, r1, r1
        movea $1111, r0, r2
        mulu r2, r1
        out.h r1, KING+4[r0]
        out.h r1, KING+4[r0]
        add 1, r7
        movea 32, r0, r2
        cmp r2, r7
        bne .bar
        add 1, r6
        cmp r2, r6
        bne .bars
        mov 13, r1                       ; 64 by 64 of 256 colours, at 21000h
        mov #$00061000, r2
        call king
        mov 14, r1
        out.h r1, KING[r0]
        mov 0, r6
.lines: mov 0, r7
.dots:  mov r6, r1
        shl 2, r1
        xor r7, r1
        ori 1, r1, r1
        mov r1, r2
        shl 8, r2
        or r2, r1
        out.h r1, KING+4[r0]
        add 1, r7
        movea 32, r0, r2
        cmp r2, r7
        bne .dots
        add 1, r6
        shl 1, r2
        cmp r2, r6
        bne .lines
        mov 13, r1                       ; a map of letters at 22000h, the letters of 4 colours at 22400h
        mov #$00062000, r2
        call king
        mov 14, r1
        out.h r1, KING[r0]
        movea 1024, r0, r7
.cells: out.h r0, KING+4[r0]
        add -1, r7
        bne .cells
        mov #letters, r6
        movea 512, r0, r8
.shape: ld.b 0[r6], r1
        mov 0, r2
        movea 8, r0, r5
.pair:  shl 2, r2
        shl 1, r1
        andi $100, r1, r10
        be .paper
        add 3, r2
.paper: add -1, r5
        bne .pair
        out.h r2, KING+4[r0]
        add 1, r6
        add -1, r8
        bne .shape
        mov 13, r1
        mov #$00062000+32*2+18, r2
        call king
        mov 14, r1
        out.h r1, KING[r0]
        mov #king_text, r6
.name:  ld.h 0[r6], r1
        cmp 0, r1
        be .named
        out.h r1, KING+4[r0]
        add 2, r6
        br .name
.named: mov #king_registers, r5
        call king_table

        mov 1, r1                        ; the colours: 256 from the middle on, and some by hand
        out.h r1, ENCODER[r0]
        movea $100, r0, r1
        out.h r1, ENCODER+4[r0]
        mov 2, r1
        out.h r1, ENCODER[r0]
        mov 0, r6
.shade: mov r6, r1
        shl 8, r1
        mov r6, r2
        shr 4, r2
        or r2, r1
        shl 4, r2
        xori $F0, r2, r2
        or r2, r1
        out.h r1, ENCODER+4[r0]
        add 1, r6
        movea 256, r0, r2
        cmp r2, r6
        bne .shade
        mov #colours, r5
.colour: ld.h 0[r5], r6
        cmp 0, r6
        blt .coloured
        mov 1, r1
        out.h r1, ENCODER[r0]
        out.h r6, ENCODER+4[r0]
        mov 2, r1
        out.h r1, ENCODER[r0]
        ld.h 2[r5], r1
        out.h r1, ENCODER+4[r0]
        add 4, r5
        br .colour
.coloured:
        mov 0, r1                        ; a shape for the sprites, sent as a string of bits
        out.h r1, SPRITES[r0]
        movea $5000, r0, r1
        out.h r1, SPRITES+4[r0]
        mov 2, r1
        out.h r1, SPRITES[r0]
        mov #shape, r30
        mov #$B8000000, r29
        mov 0, r27
        mov 0, r26
        movea 1024, r0, r28
        movbsu
        mov 0, r1
        out.h r1, SPRITES[r0]
        movea $7F00, r0, r1
        out.h r1, SPRITES+4[r0]
        mov 2, r1
        out.h r1, SPRITES[r0]
        mov #sprites, r6
        movea 256, r0, r7
.sprite: ld.h 0[r6], r1
        out.h r1, SPRITES+4[r0]
        add 2, r6
        add -1, r7
        bne .sprite

        mov #encoder_registers, r5
        cmp 6, r18
        be .wide
        mov #encoder_fast, r5
        movea TILES, r0, r6              ; 352 dots
        mov 10, r1
        mov #$0302, r2
        call put_register
        mov 11, r1
        mov #$062B, r2
        call put_register
        movea SPRITES, r0, r6
        mov 10, r1
        mov #$0302, r2
        call put_register
        mov 11, r1
        mov #$062B, r2
        call put_register
        mov #encoder_fast, r5
.wide:  ld.h 0[r5], r1
        cmp 0, r1
        blt .encoded
        out.h r1, ENCODER[r0]
        ld.h 2[r5], r1
        out.h r1, ENCODER+4[r0]
        add 4, r5
        br .wide
.encoded:
        mov 1, r1                        ; the HuC6271 on
        out.h r1, $204[r0]

; ---- the interrupts ----
        mov #$8C8, r1                    ; who comes when: the HuC6272 11, the HuC6270 12, the pads 10, the timer 13
        out.h r1, $E80[r0]
        movea $142, r0, r1
        out.h r1, $EC0[r0]
        movea $23, r0, r1
        out.h r1, $E40[r0]
        ldsr r0, psw
        call frame
        call frame
        movea 4787, r0, r1               ; the timer: five times a frame
        out.h r1, $F80[r0]
        mov 3, r1
        out.h r1, $F00[r0]
        mov 0, r23
        movea 10, r0, r4
.ten:   call frame
        add -1, r4
        bne .ten
        mov r23, r10
        out.h r0, $F00[r0]
        mov r10, r5
        mov #timer_text, r10
        mov 7, r11
        call print
        mov r5, r10
        mov 7, r12
        mov 2, r13
        call hex
        mov #lines_text, r10
        movea 8, r0, r11
        call print
        mov #VARS, r6
        ld.w RASTER1[r6], r10
        mov 7, r12
        mov 3, r13
        call hex
        ld.w RASTER2[r6], r10
        movea 11, r0, r12
        mov 3, r13
        call hex

; ---- sound ----
        mov #sounds, r5
.sound: ld.h 0[r5], r6
        cmp 0, r6
        be .plays
        ld.h 2[r5], r1
        out.h r1, $100[r6]
        add 4, r5
        br .sound
.plays: movea 32, r0, r7                 ; a wave
        mov 0, r1
.wave:  out.h r1, $10C[r0]
        add 1, r1
        add -1, r7
        bne .wave
        movea $9F, r0, r1
        out.h r1, $108[r0]
        cmp 6, r18
        bne .pads

        mov #VARS, r6                    ; the sixteen sectors are there
.loads: ld.w THROUGH[r6], r1
        cmp 0, r1
        be .loads
        mov 2, r1
        mov 0, r2
        call king
        call finish
        mov #data_good, r10              ; what the disc had
        mov #data_bad, r12
        movea 11, r0, r11
        call verdict
        mov #samples_table, r5           ; the samples
        call king_table
        movea 140, r0, r4
.play:  call frame
        add -1, r4
        bne .play
        mov #samples_text, r10
        movea 12, r0, r11
        call print
        mov #VARS, r6
        ld.w SAMPLES[r6], r10
        movea 9, r0, r12
        mov 1, r13
        call hex
        mov 8, r1                        ; the first track, with its subcode
        mov 3, r2
        call king
        mov #play_track, r10
        call command
        call finish
        mov 0, r19
        movea 30, r0, r4
.listen: call frame
        add -1, r4
        bne .listen
        mov r19, r5
        mov 8, r1
        mov 0, r2
        call king
        mov #place, r10
        call command
        mov #SECTOR, r6
        movea 10, r0, r7
        call receive
        call finish
        mov #track_text, r10
        movea 13, r0, r11
        call print
        mov r5, r10
        mov 7, r12
        mov 4, r13
        call hex
        mov #SECTOR, r6
        ld.w 0[r6], r10
        movea 12, r0, r12
        movea 8, r0, r13
        call hex

; ---- the sockets ----
.pads:  mov #pads_text, r10
        movea 14, r0, r11
        call print
.keys:  mov 5, r1
        out.h r1, $000[r0]
        out.h r1, $080[r0]
        call frame
        mov #VARS, r6
        ld.w SEEN1[r6], r5
        andi $5FFF, r5, r5
        movea $5FFF, r0, r2
        cmp r2, r5
        bne .show
        ld.w PAD2[r6], r1
        shr 28, r1
        ld.w SEEN2[r6], r5
        movea 13, r0, r2
        cmp r2, r1
        be .mouse
        andi $5FFF, r5, r5
        movea $5FFF, r0, r2
        cmp r2, r5
        be .seen
        br .show
.mouse: shr 16, r5
        andi 3, r5, r5
        cmp 3, r5
        be .seen
.show:  ld.w PAD1[r6], r10
        mov 6, r12
        movea 8, r0, r13
        movea 14, r0, r11
        call hex
        mov #VARS, r6
        ld.w PAD2[r6], r10
        movea 15, r0, r12
        movea 8, r0, r13
        call hex
        jr .keys
.seen:  mov #seen_text, r10
        movea 15, r0, r11
        call print
        ld.w MOVED[r6], r10
        movea 11, r0, r12
        mov 4, r13
        call hex
.end:   halt
        br .end

; ---- what the parts above use ----
; Waits for the end of the picture.
frame:
        mov r21, r2
.wait:  halt
        cmp r2, r21
        be .wait
        ret

; r1 against r2.
check:
        cmp r2, r1
        be .good
        add 1, r9
.good:  ret

; Into the HuC6272's register r1: r2.
king:
        out.h r1, KING[r0]
        out.w r2, KING+4[r0]
        ret
; Numbers of registers and what goes there, from r5 until one is negative.
king_table:
        ld.w 0[r5], r1
        cmp 0, r1
        blt .done
        ld.w 4[r5], r2
        out.h r1, KING[r0]
        out.w r2, KING+4[r0]
        add 8, r5
        br king_table
.done:  ret

; The same for a HuC6270, whose ports are at r6.
registers:
        ld.h 0[r5], r1
        cmp 0, r1
        blt .done
        ld.h 2[r5], r2
        out.h r1, 0[r6]
        out.h r2, 4[r6]
        add 4, r5
        br registers
.done:  ret
put_register:
        out.h r1, 0[r6]
        out.h r2, 4[r6]
        ret
; r2 to the address r1 of its memory, and from there to r1.
put_word:
        out.h r0, 0[r6]
        out.h r1, 4[r6]
        mov 2, r1
        out.h r1, 0[r6]
        out.h r2, 4[r6]
        ret
get_word:
        mov 1, r2
        out.h r2, 0[r6]
        out.h r1, 4[r6]
        mov 2, r1
        out.h r1, 0[r6]
        in.h 4[r6], r1
        ret

; ---- the SCSI bus ----
; Waits for a request; r1: the lines that say what for.
request:
        in.h KING+2[r0], r1
        andi $60, r1, r2
        movea $60, r0, r8
        cmp r8, r2
        bne request
        andi $1C, r1, r1
        ret
; The command at r10: its length, then its bytes.
command:
        mov r31, r16
        mov 0, r1
        mov 4, r2
        call king                        ; the drive is number 2
        mov 1, r1
        mov 5, r2
        call king
.busy:  in.h KING+2[r0], r1
        andi $40, r1, r1
        be .busy
        mov 1, r1
        mov 1, r2
        call king
        ld.b 0[r10], r3
        add 1, r10
.next:  call request
        ld.b 0[r10], r2
        mov 0, r1
        call king
        mov 1, r1
        movea $11, r0, r2
        call king
        mov 1, r1
        mov 1, r2
        call king
        add 1, r10
        add -1, r3
        bne .next
        mov 1, r1
        mov 0, r2
        call king
        jmp [r16]
; A byte from the drive, to r3.
take:
        mov r31, r17
        call request
        mov 0, r1
        out.h r1, KING[r0]
        in.h KING+4[r0], r3
        andi $FF, r3, r3
        mov 1, r1
        movea $10, r0, r2
        call king
        mov 1, r1
        mov 0, r2
        call king
        jmp [r17]
; r7 bytes to r6.
receive:
        mov r31, r16
.next:  call take
        st.b r3, 0[r6]
        add 1, r6
        add -1, r7
        bne .next
        jmp [r16]
; The status and the message, and the bus is free.
finish:
        mov r31, r16
        call take
        call take
.busy:  in.h KING+2[r0], r1
        andi $40, r1, r1
        bne .busy
        jmp [r16]

; ---- text ----
; The text at r10, or at r12 if there was a fault, on the line r11.
verdict:
        cmp 0, r9
        be print
        mov r12, r10
        mov 0, r9
print:
        mov r11, r14
        shl 5, r14
        mov #TEXT, r13
        add r13, r14
        mov r11, r15
        shl 6, r15
        add 1, r15
        out.h r0, TILES[r0]
        out.h r15, TILES+4[r0]
        mov 2, r13
        out.h r13, TILES[r0]
.next:  ld.b 0[r10], r13
        cmp 0, r13
        be .done
        st.b r13, 0[r14]
        addi $100, r13, r13
        out.h r13, TILES+4[r0]
        add 1, r10
        add 1, r14
        br .next
.done:  ret
; r10 as r13 digits, on the line r11 from the character r12 on.
hex:
        mov r11, r14
        shl 5, r14
        add r12, r14
        mov #TEXT, r15
        add r15, r14
        mov r11, r15
        shl 6, r15
        add 1, r15
        add r12, r15
        out.h r0, TILES[r0]
        out.h r15, TILES+4[r0]
        mov 2, r15
        out.h r15, TILES[r0]
        shl 2, r13
.next:  add -4, r13
        mov r10, r15
        shr r13, r15
        andi 15, r15, r15
        cmp 10, r15
        blt .digit
        add 7, r15
.digit: addi '0', r15, r15
        st.b r15, 0[r14]
        addi $100, r15, r15
        out.h r15, TILES+4[r0]
        add 1, r14
        cmp 0, r13
        bne .next
        ret

; ---- interrupts ----
; A picture's end, or a line of it.
of_tiles:
        in.h TILES[r0], r20
        andi $20, r20, r24
        be .line
        add 1, r21
.line:  andi 4, r20, r24
        be .done
        in.h ENCODER[r0], r20
        shr 5, r20
        andi $1FF, r20, r20
        mov #VARS, r24
        st.w r20, RASTER1[r24]
.done:  reti

; The HuC6272's: reading what it is takes a line's back.
of_king:
        in.h KING[r0], r20
        andi $800, r20, r24
        be .samples
        in.h ENCODER[r0], r20
        shr 5, r20
        andi $1FF, r20, r20
        mov #VARS, r24
        st.w r20, RASTER2[r24]
        reti                             ; the others ask again
.samples:
        andi $400, r20, r24
        be .symbol
        movea $53, r0, r24
        out.h r24, KING[r0]
        in.h KING+4[r0], r24
        st.w r5, -4[sp]
        st.w r6, -8[sp]
        mov #VARS, r6
        ld.w SAMPLES[r6], r5
        or r24, r5
        st.w r5, SAMPLES[r6]
        ld.w -8[sp], r6
        ld.w -4[sp], r5
        br .chosen
.symbol:
        andi $1000, r20, r24
        be .transfer
        in.h KING+2[r0], r24
        add 1, r19
        reti
.transfer:
        andi $2000, r20, r24
        be .bus
        mov 11, r24                      ; it is through
        out.h r24, KING[r0]
        in.h KING+4[r0], r24
        mov 1, r24
        st.w r24, VARS+THROUGH[r0]
        br .chosen
.bus:   mov 7, r24
        out.h r24, KING[r0]
        in.h KING+4[r0], r24
.chosen: andi $7F, r20, r20              ; the register that was chosen
        out.h r20, KING[r0]
        reti

of_timer:
        mov 3, r20
        out.h r20, $F00[r0]
        add 1, r23
        reti

of_pads:
        st.w r5, -4[sp]
        mov #VARS, r24
        in.h $000[r0], r20
        andi 8, r20, r20
        be .second
        in.w $040[r0], r20
        st.w r20, PAD1[r24]
        ld.w SEEN1[r24], r5
        or r20, r5
        st.w r5, SEEN1[r24]
.second:
        in.h $080[r0], r20
        andi 8, r20, r20
        be .done
        in.w $0C0[r0], r20
        st.w r20, PAD2[r24]
        ld.w SEEN2[r24], r5
        or r20, r5
        st.w r5, SEEN2[r24]
        andi $FFFF, r20, r20
        ld.w MOVED[r24], r5
        add r20, r5
        st.w r5, MOVED[r24]
.done:  ld.w -4[sp], r5
        reti

; ---- what is where ----
title:  db "VITRINE PC-FX TEST", 0
ram_good: db "RAM GOOD", 0
ram_bad: db "RAM FAULT", 0
kram_good: db "KRAM GOOD", 0
kram_bad: db "KRAM FAULT", 0
vram_good: db "VRAM GOOD", 0
vram_bad: db "VRAM FAULT", 0
backup_good: db "BACKUP GOOD", 0
backup_bad: db "BACKUP FAULT", 0
card_text: db "CARD GOOD", 0
card_none: db "NO CARD", 0
timer_text: db "TIMER ", 0
lines_text: db "LINES ", 0
disc_none: db "NO DISC", 0
disc_text: db "DISC ", 0
data_good: db "DATA GOOD", 0
data_bad: db "DATA FAULT", 0
samples_text: db "SAMPLES ", 0
track_text: db "TRACK ", 0
pads_text: db "PADS ", 0
seen_text: db "ALL SEEN", 0

; commands: the length, then the bytes
ready:  db 6, 0, 0, 0, 0, 0, 0
sense:  db 6, 3, 0, 0, 0, 18, 0
inquiry: db 6, $12, 0, 0, 0, 36, 0
directory: db 10, $DE, 0, 0, 0, 0, 0, 0, 0, 0, 0
second_track: db 10, $DE, 2, 2, 0, 0, 0, 0, 0, 0, 0
read_first: db 10, $28, 0, 0, 0, 0, FIRST_SECTOR, 0, 0, 1, 0
read_rest: db 10, $28, 0, 0, 0, 0, FIRST_SECTOR+1, 0, 0, 16, 0
play_track: db 10, $48, 0, 0, 0, 1, 0, 0, 2, 0, 0
place:  db 10, $DD, 10, 0, 0, 0, 0, 0, 0, 0, 0

        align 4
transfer_table:
        long $09, $4000, $0A, $8000, $0B, 3, $03, 1, $02, 2, $07, 0, -1
king_registers:
        long $10, $9324                  ; dots of 64K colours, bars of 16, 256 colours, letters of 4
        long $12, $18D1                  ; which is over which, and the first is turned
        long $13, 0
        long $14, $20, $14, $21, $14, $22, $14, $23, $14, $24, $14, $25, $14, $26, $14, $27
        long $14, $40, $14, $41, $14, $80, $14, $81, $14, $82, $14, $83, $14, $D0, $14, $C8
        long $15, 1
        long $20, 0, $21, 0, $24, $80, $25, $80, $28, $84, $29, $84, $2A, $88, $2B, $89
        long $2C, $66, $2D, $85, $2E, $66, $2F, $88
        long $30, 32-208, $31, 32-48, $32, 0, $33, -160, $34, -184, $35, -84, $36, 0, $37, 0
        long $38, 222, $39, 128, $3A, -128, $3B, 222, $3C, 32, $3D, 32
        long $41, $4000, $42, 150, $43, 6, $44, 100, $40, 3, -1
samples_table:
        long $58, $60, $59, $7FFF, $5A, $1C0, $51, 6, $50, 5, -1
; registers of the HuC6270s
tiles_table:
        dw 5, $8C, 6, $72, 7, 0, 8, 0, 9, $10, 10, $0202, 11, $041F, 12, $1102, 13, $EF, 14, 2, 15, 0, -1
sprites_table:
        dw 5, $40, 6, 0, 7, 0, 8, 0, 9, $10, 10, $0202, 11, $041F, 12, $1102, 13, $EF, 14, 2, 15, $10, 19, $7F00, -1
; and of the encoder: where the layers' colours are, which is over which, half of the bars and half of what is behind
encoder_registers:
        dw 4, $4000, 5, $6000, 6, $5080, 7, $70, 8, $0167, 9, $5432, 14, $0040, 16, $444, 17, $444, 0, $7F00, -1
encoder_fast:
        dw 4, $4000, 5, $6000, 6, $5080, 7, $70, 8, $0167, 9, $5432, 0, $7F09, -1
colours:
        dw 0, $20A7, 1, $FF88
        dw $81, $E209, $82, $4C5F, $83, $FF88
        dw $A5, $E209, $A6, $E209, $A7, $E209
        dw $C1, $4C5F, $C2, $9621, $C3, $1DF6
        dw $E1, $1088, $E2, $4C5F, $E3, $9621, $E4, $1DF6, $E5, $E209, $E6, $B3B0, $E7, $69DE, $E8, $FF88
        dw $E9, $3088, $EA, $5088, $EB, $7088, $EC, $9088, $ED, $B088, $EE, $D088, $EF, $E088, -1
king_text:
        dw $1000|('K'-32), $1000|('I'-32), $1000|('N'-32), $1000|('G'-32), 0
; an arrow that points up and to the left
shape:
        dw $FFC0, $FF80, $FF00, $FE00, $FE00, $FF00, $FF80, $EFC0, $C7E0, $83F0, $01F8, $00FC, $007E, $003F, $001E, $000C
        dw $0000, $7F00, $7E00, $7C00, $7C00, $7E00, $6700, $4380, $01C0, $00E0, $0070, $0038, $001C, $000C, $0000, $0000
        ds 64
; down, across, which shape, how: as it is, and turned over each way
sprites:
        dw 64+88, 32+24, $280, $0080
        dw 64+88, 32+48, $280, $0880
        dw 64+112, 32+24, $280, $8080
        dw 64+112, 32+48, $280, $8880
        ds 480
; lines of 256 dots in two runs, a colour for each
runs:   db $FF, $F0, 0, 66
        db $10, 127, $20, 127, $20, 127, $30, 127, $30, 127, $40, 127, $40, 127, $50, 127
        db $50, 127, $60, 127, $60, 127, $70, 127, $70, 127, $80, 127, $80, 127, $90, 127
        db $90, 127, $A0, 127, $A0, 127, $B0, 127, $B0, 127, $C0, 127, $C0, 127, $D0, 127
        db $D0, 127, $E0, 127, $E0, 127, $F0, 127, $F0, 127, $10, 127, $10, 127, $20, 127
runs_end:
; the HuC6230's registers, from its second port on
sounds:
        dw $02, $FF, $20, $30, $20, $04, $22, $3F, $24, $30, $2A, $3F, $2C, $3F
        dw $04, $80, $06, $02, $0A, $FF, $08, $00, 0
        align 4
letters:
        font 8

        org $FFFFFEA0
        jr of_pads
        org $FFFFFEB0
        jr of_king
        org $FFFFFEC0
        jr of_tiles
        org $FFFFFED0
        jr of_timer
        org $FFFFFFF0
        jr start
