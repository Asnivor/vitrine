; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test program for the Aquarius+, which our boot ROM (boot.asm) loads from the ESP32's files (romfs.bin,
; which pack.py makes). It tests the pages of RAM and the memories of the picture; what a bank can be; the ESP32's
; clock; shows a tile map, sprites, both bitmaps and 80 columns; looks where the beam's interrupts come; counts loops
; at each of the processor's speeds; plays both AYs, the converter and the speaker; and shows every key, the typed
; characters, both controllers, a gamepad and the mouse's buttons.
        cpu z80
VCTRL   equ $E0
SCROLL  equ $E1
SPRITE  equ $E4
PALETTE equ $EA
COLOUR  equ $EB
DAC     equ $EC                 ; and the beam's line when read
LINE    equ $ED
MASK    equ $EE
STATUS  equ $EF
BANK0   equ $F0
BANK1   equ $F1
BANK2   equ $F2
ESPC    equ $F4
ESPD    equ $F5
AY1     equ $F6                 ; its data; its number is one up
AY2     equ $F8
TYPED   equ $FA
SPEED   equ $FB
SPEAKER equ $FC
INSIDE  equ $FD
KEYS    equ $FF

SCREEN  equ $3000
COLOURS equ $3400
WINDOW  equ $8000
REPORT  equ $7000               ; the same in the RAM's domain
VARS    equ $7500
AYNOW   equ VARS+8
CHARS   equ VARS+9              ; the typed characters seen
MODE    equ VARS+10
KEYLINES equ 12
STACK   equ $7F00
AYPORTS equ 0
FIELD   equ 1

        org $C000
        ld a,4                  ; as fast as an Aquarius+ of either kind goes
        out (SPEED),a
; ---- the RAM: each page has its own number, and four are tried in full ----
        ld a,32
.number:
        cp 51                   ; this program's
        jr z,.skip
        out (BANK2),a
        ld (WINDOW),a
.skip:  inc a
        cp 64
        jr nz,.number
        ld a,32
        ld c,0
.look:  cp 51
        jr z,.known
        out (BANK2),a
        ld hl,WINDOW
        cp (hl)
        jr z,.known
        ld c,1
.known: inc a
        cp 64
        jr nz,.look
        ld a,c
        ex af,af'
        ld a,32
        ld ix,.first
        jr .page
.first: ex af,af'
        or e
        ex af,af'
        ld a,33
        ld ix,.second
        jr .page
.second:
        ex af,af'
        or e
        ex af,af'
        ld a,63
        ld ix,.tested
        jr .page
.page:  out (BANK2),a
        ld d,hi(WINDOW)
        ld c,$40
        jp ram_test
.tested:
        ex af,af'
        or e
        ex af,af'
        ld a,33
        out (BANK1),a
        ld a,$40+32             ; with the screen in it
        out (BANK0),a
        ld sp,STACK
        ex af,af'
        push af
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,40                ; the first cell of all is the border's
        ld (CURSOR),hl

; ---- the picture's memories ----
        ld a,20
        call memory             ; 16K
        push af
        ld a,21
        call memory             ; 2K, eight times
        push af
        ld hl,SCREEN
        ld c,0
.text:  ld a,l
        xor h
        ld (hl),a
        inc hl
        ld a,h
        cp hi(SCREEN)+8
        jr nz,.text
        ld hl,SCREEN
.same:  ld a,l
        xor h
        xor (hl)
        or c
        ld c,a
        inc hl
        ld a,h
        cp hi(SCREEN)+8
        jr nz,.same
        ld a,c
        push af

        ld hl,font
        ld de,WINDOW+font_first*8
        ld bc,font_count*8
        ldir
        ld hl,SCREEN
        ld de,SCREEN+1
        ld bc,$03FF
        ld (hl),' '
        ldir
        ld hl,COLOURS
        ld de,COLOURS+1
        ld bc,$03FF
        ld (hl),$F0             ; the last colour, on what is behind
        ldir
        ld hl,colours           ; sixteen colours, then three rows of shades
        ld b,32
        xor a
.colour:
        out (PALETTE),a
        ld c,a
        ld a,(hl)
        out (COLOUR),a
        inc hl
        ld a,c
        inc a
        djnz .colour
        ld c,0
.shades:
        ld a,c
        and 31
        rrca                    ; the entry
        ld d,a                  ; bit 7: the byte for red
        and 15
        srl a
        ld e,a
        ld a,c
        add a,32
        out (PALETTE),a
        ld a,c
        rlca
        rlca
        rlca
        and 3                   ; which row: red, green, blue
        jr z,.red
        bit 7,d
        ld b,0
        jr nz,.shade
        ld b,e
        dec a
        jr nz,.shade
        ld a,e
        rlca
        rlca
        rlca
        rlca
        ld b,a
        jr .shade
.red:   bit 7,d
        ld b,0
        jr z,.shade
        ld b,e
.shade: ld a,b
        out (COLOUR),a
        inc c
        ld a,c
        cp 96
        jr nz,.shades

        ld a,20                 ; the tile map: two tiles, turned each way, in each row of colours
        out (BANK2),a
        ld hl,WINDOW
        ld de,0                 ; the row, the column
.map:   ld a,e
        and 1
        ld (hl),a               ; tiles 256 and 257
        inc hl
        ld a,e
        and 6                   ; flips
        ld b,a
        ld a,d
        and 12
        rlca
        rlca                    ; which colours
        jr nz,.has
        ld a,$10
.has:   or b
        or 1
        ld (hl),a
        inc hl
        inc e
        ld a,e
        cp 64
        jr nz,.map
        ld e,0
        inc d
        ld a,d
        cp 32
        jr nz,.map
        ld hl,WINDOW+$2000
        ld c,0
.down:  ld b,4                  ; tile 256: a shade a line
.across:
        ld (hl),c
        inc hl
        djnz .across
        ld a,c
        add a,$11
        ld c,a
        cp $88
        jr nz,.down
        ld b,8                  ; 257: a shade a dot
.side:  ld (hl),$01
        inc hl
        ld (hl),$23
        inc hl
        ld (hl),$45
        inc hl
        ld (hl),$67
        inc hl
        djnz .side
        ex de,hl                ; 258 and 259: a ship
        ld hl,ship
        ld bc,ship_end-ship
        ldir
        ld a,3
        out (SCROLL),a
        xor a
        out (SCROLL+1),a
        ld a,5
        out (SCROLL+2),a
        ld hl,sprites
        ld b,0
.sprite:
        ld a,b
        out (SPRITE),a
        ld c,SPRITE+1
        push bc
        ld b,5
.field: ld a,(hl)
        out (c),a
        inc hl
        inc c
        djnz .field
        pop bc
        inc b
        ld a,b
        cp 7
        jr nz,.sprite
        ld a,$1B                ; text in front, tiles, sprites
        ld (MODE),a
        out (VCTRL),a

        ld a,$C3
        ld ($0038),a
        ld hl,tick
        ld ($0039),hl
        ld a,$FF
        out (STATUS),a
        ld a,1
        out (MASK),a
        im 1

; ---- what it found ----
        ld hl,t_title
        call print
        pop bc                  ; the screen, the characters, the video RAM, the pages
        pop de
        pop hl
        ex (sp),hl
        push bc
        push de
        ld a,h
        or a
        call verdict
        ld hl,t_characters
        call print
        pop af
        or a
        call verdict
        ld hl,t_screen
        call print
        pop af
        or a
        call verdict
        ld hl,t_video
        call print
        pop af
        or a
        call verdict

        ld hl,t_only
        call print
        ld a,40
        out (BANK2),a
        ld a,$5A
        ld (WINDOW),a
        ld (WINDOW+$3800),a
        ld a,$80+40
        out (BANK2),a
        ld a,$A5
        ld (WINDOW),a
        ld (WINDOW+$3800),a
        ld a,(WINDOW)
        ld b,a
        ld a,(WINDOW+$3800)
        cp b
        jr nz,.wrong
        cp $5A
.wrong: call verdict
        ld a,$C0+40             ; with the screen its last 2K can be written
        out (BANK2),a
        ld a,$A5
        ld (WINDOW),a
        ld (WINDOW+$3800),a
        ld a,(WINDOW)
        cp $5A
        jr nz,.bad
        ld a,(WINDOW+$3800)
        cp $A5
        jr nz,.bad
        ld a,(WINDOW+$3028)     ; the title's first letter
        cp 'A'
.bad:   call verdict
        ld a,16                 ; no cartridge
        out (BANK2),a
        ld hl,t_cartridge
        call print
        ld a,(WINDOW)
        call hex

        ld hl,t_clock
        call print
        ld hl,q_clock
        ld b,2
        call ask
        call answer
        ld b,14
.digit: call answer
        call putc
        djnz .digit
        call answer

; ---- the beam ----
        ld hl,t_beam
        call print
        di
        ld a,100
        out (LINE),a
        ld a,$FF
        out (STATUS),a
.await: in a,(STATUS)
        and 2
        jr z,.await
        in a,(DAC)
        call hex
        ld a,' '
        call putc
        ld a,1
        out (STATUS),a
.above: in a,(STATUS)
        and 1
        jr z,.above
        in a,(DAC)
        call hex
        ld hl,t_inside
        call print
.out:   in a,(INSIDE)
        rrca
        jr nc,.out
        in a,(DAC)
        push af
.in:    in a,(INSIDE)
        rrca
        jr c,.in
        in a,(DAC)
        ld b,a
        pop af
        push bc
        call hex
        ld a,' '
        call putc
        pop af
        call hex
        ld a,1
        out (STATUS),a
        ei

; ---- the processor's speeds ----
        ld hl,t_loops
        call print
        xor a
        call speed
        ld a,4
        call speed
        ld a,8
        call speed

; ---- the sound, and other pictures meanwhile ----
        ld a,AY1+1
        ld (AYNOW),a
        ld hl,t_sound
        call print
        call ay_check
        call verdict
        ld a,AY2+1
        ld (AYNOW),a
        call ay_check
        call verdict
        ld a,$1C+1              ; a bitmap of two colours a cell
        out (VCTRL),a
        ld hl,ay_song
        call ay_play
        ld a,$1F                ; one of sixteen colours
        out (VCTRL),a
        ld a,AY1+1
        ld (AYNOW),a
        ld hl,ay_song
        call ay_play
        ld a,$71                ; 80 columns, the border from the last cell
        out (VCTRL),a
        ld de,1200
        ld c,0
.wave:  ld a,c
        out (DAC),a
        add a,5
        ld c,a
        dec de
        ld a,d
        or e
        jr nz,.wave
        out (DAC),a
        ld de,400
.click: ld a,e
        and 1
        out (SPEAKER),a
        ld b,60
.hold:  djnz .hold
        dec de
        ld a,d
        or e
        jr nz,.click
        ld b,4
        call wait
        ld a,(MODE)
        out (VCTRL),a

        ld hl,t_done
        call print
        out (TYPED),a           ; none so far
.keys:  call keys_look
        jr .keys

; ---- what it calls ----
; The RAM in page A, 16K from WINDOW: A = 0 if good. It is left clear.
memory: out (BANK2),a
        ld d,hi(WINDOW)
        cp 21
        ld c,$40
        jr nz,.whole
        ld c,8
.whole: ld ix,.done
        jp ram_test
.done:  ld a,e
        ret

speed:  out (SPEED),a
        call count_loops
        ld a,' '
        call putc
        ld a,4
        out (SPEED),a
        ret

tick:   push af
        push hl
        ld a,1
        out (STATUS),a
        ld hl,TICKS
        inc (hl)
        pop hl
        pop af
        ei
        ret

ask:    ld a,$80
        out (ESPC),a
.next:  in a,(ESPC)
        and 2
        jr nz,.next
        ld a,(hl)
        out (ESPD),a
        inc hl
        djnz .next
        ret
answer: in a,(ESPC)
        rrca
        jr nc,answer
        in a,(ESPD)
        ret

ay_write:                       ; A to register E
        push bc
        push af
        ld a,(AYNOW)
        ld c,a
        out (c),e
        dec c
        pop af
        out (c),a
        pop bc
        ret
ay_read:
        push bc
        ld a,(AYNOW)
        ld c,a
        out (c),e
        dec c
        in a,(c)
        pop bc
        ret

; C's line of keys: 0 to 7 the matrix, then the controllers, the typed characters and the mouse with the gamepad
read_line:
        ld a,c
        cp 8
        jr nc,.other
        ld b,a
        inc b
        ld a,$7F
.turn:  rlca
        djnz .turn
        push bc
        ld b,a
        ld c,KEYS
        in a,(c)
        pop bc
        cpl
        ret
.other: cp 10
        jr nc,.further
        add a,14-8
        ld e,a
        ld a,AY1+1
        ld (AYNOW),a
        call ay_read
        cpl
        ret
.further:
        jr nz,.last
        in a,(TYPED)
        ld hl,typable
        ld b,8
        ld d,1
.which: cp (hl)
        jr z,.found
        inc hl
        rlc d
        djnz .which
        ld a,(CHARS)
        ret
.found: ld a,(CHARS)
        or d
        ld (CHARS),a
        ret
.last:  push bc
        ld hl,q_mouse
        ld b,1
        call ask
        ld d,0
        call answer
        or a
        jr nz,.none             ; no mouse has been seen
        call answer
        call answer
        call answer
        call answer
        ld d,a
        call answer             ; the wheel
.none:  ld hl,q_pad
        ld b,2
        call ask
        ld b,8
.rest:  call answer             ; the result, four sticks, two triggers, then the buttons
        ld e,a
        djnz .rest
        call answer
        ld a,e
        and 15
        rlca
        rlca
        rlca
        rlca
        or d
        pop bc
        ret

; the cursor to where line C goes: two columns of six
at_line:
        push de
        push bc
        ld a,c
        ld de,19*40
        cp KEYLINES
        jr z,.there
        ld de,12*40
        cp 6
        jr c,.column
        sub 6
        ld de,12*40+20
.column:
        ld hl,40
        ex de,hl
        or a
        jr z,.top
        ld b,a
.row:   add hl,de
        djnz .row
.top:   ex de,hl
.there: ld (CURSOR),de
        pop bc
        pop de
        ret

; A at the cursor; 13 goes to the next line
putscr: push hl
        push de
        ld hl,(CURSOR)
        cp 13
        jr z,.new
        ld de,SCREEN
        ex de,hl
        add hl,de
        ld (hl),a
        inc de
        ld (CURSOR),de
        pop de
        pop hl
        ret
.new:   push bc
        ld bc,40
        ex de,hl
        ld hl,0
.line:  add hl,bc
        or a
        sbc hl,de
        add hl,de
        jr z,.line
        jr c,.line
        ld (CURSOR),hl
        pop bc
        pop de
        pop hl
        ret

; ---- what it says ----
t_title: db "AQUARIUS+",13,"RAM ",0
t_characters: db 13,"CHARACTERS ",0
t_screen: db ", SCREEN ",0
t_video: db ", VIDEO ",0
t_only:  db 13,"READ ONLY ",0
t_cartridge: db ", CARTRIDGE ",0
t_clock: db 13,"CLOCK ",0
t_beam:  db 13,"BEAM ",0
t_inside: db ", PICTURE ",0
t_loops: db 13,"LOOPS ",0
t_sound: db 13,"SOUND ",0
t_done:  db 13,"DONE. KEYS:",13,0

q_clock: db $03,0
q_mouse: db $0C
q_pad:   db $0E,0

key_wanted: db $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$F7
typable: db $60,"[]",$5C,"aB1!"

colours: dw $000,$F00,$0F0,$FF0,$00F,$F0F,$0FF,$FFF,$888,$800,$080,$880,$008,$808,$088,$FFF

ship:   dw $0000,$0000, $0011,$1100, $0122,$2210, $1233,$3321, $1233,$3321, $0122,$2210, $1011,$1101, $1000,$0001
        dw $1111,$1111, $1000,$0001, $1022,$2201, $1020,$0201, $1020,$0201, $1022,$2201, $1000,$0001, $1111,$1111
ship_end:

; x, its ninth bit, y, tile 258, and: on, colours, priority, tall, flips
sprites:
        db 20,0,160,2,$81
        db 26,0,164,2,$91
        db 40,0,160,2,$8B
        db 60,0,160,2,$E1
        db 80,0,160,2,$87
        db $2C,1,190,2,$B1
        db 250,1,196,2,$81

        include "../common/font.asm"
        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_wait.asm"
        include "../common/z80_ay.asm"
