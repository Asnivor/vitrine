; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the DAI: 8K at &C000, and the four 4K banks at &E000, which are banks.asm. It tests the RAM there
; is and the stack's own, the four banks and the port for the outside world; catches the interrupt of a push below the stack;
; counts loops between two fields and in a timer; plays the three voices and the noise from side to side; draws a picture
; whose list has letters, the four widths in four colours and in sixteen; and then shows every key, and both sticks.
; Only instructions of the 8080, in the Z80's names.
        cpu z80
RAM_FIRST equ $00
RAM_END equ $C0
BANKED  equ $E000
STACKS  equ $F8
BELOW   equ $F700
COUNTERS equ $FC00              ; 0, 2, 4, and the control at 6
SWITCHES equ $FD00              ; bit 2 the field, 4 and 5 the sticks' buttons, 6 the noise
PADDLES equ $FD01               ; starts them
VOLUMES equ $FD04               ; two registers of two halves
CONTROL equ $FD06               ; bits 0 to 2 a paddle, 3 its count, 6 and 7 the ROM's bank
OUTSIDE equ $FE00
KEYS    equ $FF01
SERIAL  equ $FF03
COMMAND equ $FF04
LINES   equ $FF07
MASK    equ $FF08
TIMER1  equ $FF09
TICKS   equ $0040
TIMED   equ $0041
SENSED  equ $0042
CURSOR  equ $0044
RPTR    equ $0046
ROWSTART equ $0048              ; where the line started
TOP     equ $004A               ; the picture's first line of letters
ALLSEEN equ $004C
SEEN    equ $0050               ; a byte for each of the keyboard's lines, the sticks and their buttons
NOW     equ $0060
REPORT  equ $0200
COLUMNS equ 66
ROW     equ COLUMNS*2+2
KEYLINES equ 10

        org $C000
        jp start
start:  di
        include ../common/ram8080.asm
        ld sp,STACKS*256+$100
        push bc                 ; pages, faults
        ld hl,vectors           ; a jump for each interrupt
        ld de,0
        ld c,64
.vector: ld a,(hl)
        ld (de),a
        inc hl
        inc de
        dec c
        jp nz,.vector
        ld hl,TICKS
        ld c,$40
.clear: ld (hl),0
        inc hl
        dec c
        jp nz,.clear
        ld hl,REPORT
        ld (RPTR),hl
        call picture
        ld a,$0C                ; interrupts, input 7's (the field) with them
        ld (COMMAND),a
        ld a,$85                ; the field, a push below the stack, the first timer
        ld (MASK),a
        ei

        ld hl,t_title
        call print
        pop bc
        ld a,b
        call hex
        ld hl,t_pages
        call print
        ld a,c
        or a
        call verdict
        ld hl,t_stack
        call print
        di
        call stack_test
        ei
        call verdict
        ld hl,t_banks
        call print
        call banks_test
        call verdict
        ld hl,t_outside
        call print
        ld hl,OUTSIDE+3         ; all out, and both ways round
        ld (hl),$80
        ld hl,OUTSIDE
        ld a,$A5
        ld (hl),a
        inc hl
        cpl
        ld (hl),a
        cp (hl)
        jp nz,.port
        dec hl
        cpl
        cp (hl)
.port:  call verdict

        ld hl,t_push
        call print
        ld (BELOW),a
        nop
        nop
        ld a,(SENSED)
        dec a
        call verdict
        ld hl,t_loops
        call print
        call count
        ld hl,t_timer
        call print
        ld hl,TIMED
        ld (hl),0
        ld a,250                ; of 64 us: 16 ms
        ld (TIMER1),a
        ld de,0
.timed: inc de
        ld a,(hl)
        or a
        jp z,.timed
        ex de,hl
        call hex4
        ld hl,t_serial
        call print
        ld a,(SERIAL)
        call hex

        ld hl,t_noise           ; how many of 256 reads found it high
        call print
        ld bc,0
.noise: ld a,(SWITCHES)
        and $40
        jp z,.low
        inc c
.low:   dec b
        jp nz,.noise
        ld a,c
        call hex

        ld hl,t_sound
        call print
        ld hl,song
        ld b,6
.note:  ld a,(hl)               ; control, divider, volumes, how many at once
        ld (COUNTERS+6),a
        inc hl
        rlca
        rlca
        and 3
        rlca
        ld e,a
        ld d,COUNTERS>>8
        ld a,(hl)
        ld (de),a
        inc hl
        ld a,(hl)
        ld (de),a
        inc hl
        ld a,(hl)
        ld (VOLUMES),a
        inc hl
        ld a,(hl)
        ld (VOLUMES+1),a
        inc hl
        ld c,10
        call wait
        dec b
        jp nz,.note
        ld hl,(COUNTERS)        ; (its two bytes are at 0 and 0: whatever they say)
        xor a
        ld (VOLUMES),a
        ld (VOLUMES+1),a
        ld hl,t_paddles
        call print
        ld b,0
.paddle: ld a,b
        call paddle
        call hex
        ld a,' '
        call putc
        inc b
        ld a,b
        cp 6
        jp nz,.paddle
        ld hl,t_done
        call print

; ---- the keys ----
look:   ld b,0                  ; the keyboard's eight lines
        ld c,1
        ld hl,NOW
.line:  ld a,c
        ld (LINES),a
        rlca
        ld c,a
        ld a,(KEYS)
        and $7F
        ld (hl),a
        inc hl
        inc b
        ld a,b
        cp 8
        jp nz,.line
        ld (hl),0               ; the sticks: left, right, up and down
        ld b,$01
        ld a,0
        call .stick
        ld a,1
        call .stick
        ld a,3
        call .stick
        ld a,4
        call .stick
        inc hl
        ld a,(SWITCHES)
        rrca
        rrca
        rrca
        rrca
        and 3
        ld (hl),a
        ld hl,SEEN
        ld de,NOW
        ld bc,KEYLINES*256
.merge: ld a,(de)
        or (hl)
        ld (hl),a
        inc hl
        inc de
        push hl                 ; what is still missing
        push af
        ld hl,wanted_end
        ld a,l
        sub b
        ld l,a
        ld a,h
        sbc a,0
        ld h,a
        pop af
        cpl
        and (hl)
        or c
        ld c,a
        pop hl
        dec b
        jp nz,.merge
        push bc
        ld a,14
        call to_row
        ld b,KEYLINES
        ld hl,SEEN
.show:  ld a,(hl)
        inc hl
        ld c,8
.bit:   rrca
        push af
        ld a,'0'
        jp nc,.nought
        inc a
.nought: call putscr
        pop af
        dec c
        jp nz,.bit
        ld a,' '
        call putscr
        ld a,b
        cp 6
        ld a,13
        call z,putscr
        dec b
        jp nz,.show
        pop bc
        ld a,c
        or a
        jp nz,look
        ld a,(ALLSEEN)
        or a
        jp nz,look
        inc a
        ld (ALLSEEN),a
        ld a,16
        call to_row
        ld hl,t_all
        call print
        jp look
.stick: call paddle             ; B's bit for a low one, and the next for a high one
        cp 100
        jp nc,.notlow
        ld a,(hl)
        or b
        ld (hl),a
        jp .next
.notlow: cp 250
        jp c,.next
        ld a,b
        rlca
        or (hl)
        ld (hl),a
.next:  ld a,b
        rlca
        rlca
        ld b,a
        ret

; A paddle's time: the first counter counts while its timer runs. 255 is the most.
paddle: push hl
        push bc
        or $08
        ld (CONTROL),a
        ld a,$30
        ld (COUNTERS+6),a
        ld a,$FF
        ld (COUNTERS),a
        ld (COUNTERS),a
        ld (PADDLES),a
        ld b,60
.wait:  dec b
        jp nz,.wait
        ld a,(COUNTERS)
        ld c,a
        ld a,(COUNTERS)
        ld b,a
        xor a
        ld (CONTROL),a
        ld a,c
        cpl
        ld c,a
        ld a,b
        cpl
        or a
        ld a,c
        jp z,.fits
        ld a,$FF
.fits:  pop bc
        pop hl
        ret

; Whether the stack's 256 bytes keep what they are given. Nothing else may use them, so no interrupts: DE is the way back.
stack_test:
        pop de
        ld hl,STACKS*256
.fill:  ld a,l
        rlca
        cpl
        ld (hl),a
        inc l
        jp nz,.fill
        ld b,0
.check: ld a,l
        rlca
        cpl
        cp (hl)
        jp z,.good
        ld b,1
.good:  cpl
        ld (hl),a
        cp (hl)
        jp z,.good2
        ld b,1
.good2: inc l
        jp nz,.check
        push de
        ld a,b
        or a
        ret

; Each bank says its number at both ends.
banks_test:
        ld c,0
        ld de,$4000             ; D the control's value, E faults
        ld d,0
.bank:  ld a,d
        ld (CONTROL),a
        ld a,(BANKED)
        cp c
        jp z,.first
        inc e
.first: ld a,(BANKED+$FFF)
        cp c
        jp z,.last
        inc e
.last:  ld a,d
        add a,$40
        ld d,a
        inc c
        ld a,c
        cp 4
        jp nz,.bank
        xor a
        ld (CONTROL),a
        ld a,e
        or a
        ret

; How often a loop goes round between two fields
count:  ld hl,TICKS
        ld a,(hl)
.sync:  cp (hl)
        jp z,.sync
        ld a,(hl)
        ld de,0
.loop:  inc de
        cp (hl)
        jp z,.loop
        ex de,hl
        jp hex4

wait:   push hl                 ; C fields
        ld hl,TICKS
.one:   ld a,(hl)
.same:  cp (hl)
        jp z,.same
        dec c
        jp nz,.one
        pop hl
        ret

field:  push af
        push hl
        ld hl,TICKS
        inc (hl)
        pop hl
        pop af
        ei
        ret
timer:  push af
        ld a,1
        ld (TIMED),a
        pop af
        ei
        ret
sense:  push hl
        ld hl,SENSED
        inc (hl)
        pop hl
        ei
        ret
stray:  ei
        ret

; ---- the picture: a list from the top of the RAM down ----
picture:                        ; B is the page after the RAM
        ld h,b
        ld l,0
        dec hl
        ld de,colours           ; four plain strips, each with one of the colours
        ld c,4
.plain: ld (hl),$33
        dec hl
        ld a,(de)
        inc de
        ld (hl),a
        dec hl
        ld (hl),0
        dec hl
        ld (hl),0
        dec hl
        dec c
        jp nz,.plain
        push hl
        dec hl
        dec hl
        ld (TOP),hl
        ld (CURSOR),hl
        ld (ROWSTART),hl
        pop hl
        ld b,20                 ; the letters: ten lines each
.row:   ld (hl),$79
        dec hl
        ld (hl),$40
        dec hl
        ld c,COLUMNS
.place: ld (hl),' '
        dec hl
        ld (hl),0
        dec hl
        dec c
        jp nz,.place
        dec b
        jp nz,.row
        ld de,strips            ; eight strips of dots
.strip: ld a,(de)
        inc de
        or a
        jp z,.last
        ld (hl),a
        dec hl
        ld b,a
        ld (hl),$40
        dec hl
        ld a,(de)
        inc de
        ld c,a
.word:  ld a,b
        add a,a
        ld a,c
        jp c,.sixteen
        rrca
        xor c
        ld (hl),a
        dec hl
        rrca
        rrca
        add a,c
        jp .second
.sixteen: ld (hl),$F0
        dec hl
        rlca
        rlca
        rlca
        rlca
        add a,c
.second: ld (hl),a
        dec hl
        dec c
        jp nz,.word
        jp .strip
.last:  ld (hl),$FF             ; letters in sixteen colours
        dec hl
        ld (hl),$40
        dec hl
        ld c,COLUMNS
.letter: ld a,'A'+COLUMNS
        sub c
        ld (hl),a
        dec hl
        ld a,c
        rlca
        rlca
        rlca
        rlca
        xor c
        ld (hl),a
        dec hl
        dec c
        jp nz,.letter
        ld (hl),$3F             ; and plain to the end
        dec hl
        ld (hl),0
        dec hl
        ld (hl),$FF
        dec hl
        ld (hl),0
        ret

putc:   push af
        push hl
        ld hl,(RPTR)
        cp 13
        jp nz,.keep
        ld a,' '
.keep:  ld (hl),a
        inc hl
        ld (RPTR),hl
        pop hl
        pop af
putscr: push af
        push de
        push hl
        cp 13
        jp z,.new
        ld hl,(CURSOR)
        ld (hl),a
        dec hl
        dec hl
        jp .done
.new:   ld hl,(ROWSTART)
        ld de,-ROW
        add hl,de
        ld (ROWSTART),hl
.done:  ld (CURSOR),hl
        pop hl
        pop de
        pop af
        ret

to_row: ld hl,(TOP)
        ld de,-ROW
.next:  add hl,de
        dec a
        jp nz,.next
        ld (ROWSTART),hl
        ld (CURSOR),hl
        ret

        include ../common/text8080.asm

vectors: jp timer
        db 0,0,0,0,0
        jp stray
        db 0,0,0,0,0
        jp sense
        db 0,0,0,0,0
        jp stray
        db 0,0,0,0,0
        jp stray
        db 0,0,0,0,0
        jp stray
        db 0,0,0,0,0
        jp stray
        db 0,0,0,0,0
        jp field
        db 0,0,0,0,0
colours: db $81,$9F,$A3,$BE             ; blue, white, red and yellow
strips: db $07,11,$17,22,$27,44,$37,66,$87,11,$97,22,$A7,44,$B7,66,0
song:   db $36,$88,$13,$0F,$00          ; the left's, the middle's, the right's, all, and the noise in the middle
        db $76,$88,$0B,$F0,$00
        db $B6,$44,$0A,$00,$0F
        db $36,$88,$09,$88,$08
        db $76,$44,$05,$00,$F0
        db $B6,$88,$04,$24,$46
wanted: db $7F,$7F,$7F,$7F,$7F,$7F,$7F,$7F,$FF,$03
wanted_end:

t_title: db "VITRINE TEST ROM - DAI PERSONAL COMPUTER",13,13,"PAGES OF RAM ",0
t_pages: db " ",0
t_stack: db ", THE STACK ",0
t_banks: db 13,"BANKS ",0
t_outside: db ", PORT ",0
t_push: db 13,"INTERRUPT OF A PUSH ",0
t_loops: db 13,"LOOPS A FIELD ",0
t_timer: db ", A TIMER ",0
t_serial: db ", SERIAL ",0
t_noise: db 13,"NOISE ",0
t_sound: db 13,"SOUND, PADDLES",0
t_paddles: db " ",0
t_done: db "DONE",0
t_all:  db "ALL KEYS SEEN",0
