; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Sharp X1 and X1 turbo: 4K, which stands in for the initial program loader (the turbo has it eight
; times over). It tests the RAM, with what is beneath the ROM, and the picture's memories, which are ports; writes characters of
; its own as the beam passes, and reads them back; shows the text's attributes and the colours in 80 and 40 columns, with
; other palettes and priorities; on the turbo also its second graphics bank, 24 kHz, and its kanji, DMA and SIO; counts loops
; between fields, and the CTC's interrupts; asks the calendar and the disk controller; plays the AY-3-8910; and shows the codes
; that the keyboard's processor sends, and the joysticks.
        cpu z80
SUB     equ $1900
PIO     equ $1A00
FIELDS  equ $1A01               ; bit 2 the vertical sync, bit 5 no answer, bit 6 the command isn't taken yet
AYDATA  equ $1B00
AYREG   equ $1C00
SCREENS equ $1FD0
SWITCHES equ $1FF0
FAR_PORT equ 0                  ; `out (n),a` has A as the port's high part, and that is all that counts
FAR_ROM equ $1D
FAR_RUN equ $9800
VARS    equ $9000
CLOCKS  equ VARS+8              ; the CTC's interrupts: channel 0's, and channel 3's
CHAINED equ VARS+9
KEYCODE equ VARS+10
KEYNEW  equ VARS+12
OLDKEYS equ VARS+13             ; what was shown last: the modifiers, three bytes of keys, two joysticks
TURBO   equ VARS+20
KEPT    equ VARS+21             ; the text is safe in the RAM
REPORT  equ $9100
BUFFER  equ $9B00
STACK   equ $A000
SCREEN  equ 0
PITCH   equ 80
COLUMNS equ 80
ROWS    equ 16
AYPORTS equ 0
FIELD   equ 1

        org 0
        di
        ld bc,$1D00
        out (c),a
        ld d,$90
        ld c,$70
        ld ix,.tested
        jp ram_test
.tested:
        ld sp,STACK
        push de
        ld hl,REPORT
        ld (RPTR),hl
        ld bc,SWITCHES
        in a,(c)
        inc a
        ld (TURBO),a            ; 0: an X1
        xor a
        ld (KEPT),a
        ld (CLOCKS),a
        ld (CHAINED),a
        ld (KEYNEW),a
        ld bc,PIO+3
        ld a,$82                ; B is read
        out (c),a
        dec c
        xor a                   ; 80 columns
        out (c),a
        call screens
        ld hl,crtc80
        call crtc
        call memories
        push af
        ld hl,colours
        call palette
        ld hl,2047
.clear: ld a,' '
        call cell
        dec hl
        bit 7,h
        jr z,.clear

        ld hl,t_title
        call print
        ld a,(TURBO)
        or a
        ld hl,t_turbo
        call nz,print
        ld hl,t_ram
        call print
        pop af
        pop de
        push af
        ld a,e
        or a
        call verdict
        ld hl,t_beneath
        call print
        ld a,$1E
        ld d,0
        ld c,$90
        call far_test
        call far_say
        ld hl,t_picture
        call print
        pop af
        or a
        call verdict

        ld hl,t_loops
        call print
        ld b,2
        call wait
        ld bc,FIELDS
        ld de,0
.in:    in a,(c)                ; the sync's end, then its beginning
        and 4
        jr nz,.in
.loop:  inc de
        in a,(c)
        and 4
        jr z,.loop
        ex de,hl
        call hex16
        ld hl,t_clock
        call print
        ld a,vectors/256
        ld i,a
        im 2
        ld bc,$1FA0
        ld a,vectors&$FF
        out (c),a
        ld de,$A7FA             ; 4 MHz / 256 / 250
        out (c),d
        out (c),e
        ld c,$A3
        ld de,$C70A             ; ten of those
        out (c),d
        out (c),e
        ei
        ld b,60
        call wait
        di
        ld a,3
        out (c),a
        ld c,$A0
        out (c),a
        ld a,(CLOCKS)
        call hex
        ld a,' '
        call putc
        ld a,(CHAINED)
        call hex
        ld hl,t_calendar
        call print
        ld hl,date
        ld e,8
.date:  ld a,(hl)
        inc hl
        call command
        dec e
        jr nz,.date
        ld a,$ED
        call ask
        ld a,$EF
        call ask
        ld hl,t_disk
        call print
        ld bc,$0FFC
        xor a
        out (c),a
        ld c,$F8
        call wd_test
        ld a,(TURBO)
        or a
        call nz,chips
        ld hl,t_pcg
        call print
        call characters
        call verdict

        ld hl,80*16             ; the attributes, on letters and on characters of our own
        ld de,0
.attribute:
        push hl
        ld a,e
        and 31
        add a,'A'
        call cell
        ld a,h
        or $20
        ld b,a
        ld c,l
        out (c),e
        ld a,e
        and $20
        jr z,.letter
        ld a,b
        xor $10
        ld b,a
        ld a,e
        and 7
        or '@'
        out (c),a
.letter:
        pop hl
        inc hl
        inc e
        jr nz,.attribute
        call bars
        ld b,20
        call wait
        ld bc,$1300             ; the graphics' even colours before the text
        ld a,$55
        out (c),a
        ld b,10
        call wait
        ld bc,$1300
        xor a
        out (c),a
        ld hl,others
        call palette
        ld b,10
        call wait
        ld hl,colours
        call palette
        ld hl,crtc40
        call crtc
        ld bc,PIO+3             ; its bit 6 alone
        ld a,$0D
        out (c),a
        ld b,10
        call wait
        ld bc,$1800             ; the other half
        ld a,12
        out (c),a
        inc c
        ld a,4
        out (c),a
        ld b,10
        call wait
        ld bc,PIO+3
        ld a,$0C
        out (c),a
        ld hl,crtc80
        call crtc
        ld a,(TURBO)
        or a
        call nz,modes

        ld hl,t_sound
        call print
        call ay_check
        call verdict
        ld hl,ay_song
        call ay_play
        ld hl,t_done
        call print
        ld a,$E4                ; the keyboard may interrupt
        call command
        ld a,vectors+8&$FF
        call command
        ld hl,OLDKEYS
        ld (hl),$FF
        inc hl
        ld b,3
.none:  ld (hl),0
        inc hl
        djnz .none
        ld (hl),$FF
        inc hl
        ld (hl),$FF
        ei

look:   ld b,1
        call wait
        ld bc,FIELDS            ; until the picture: the keyboard's processor sends codes before it
.sync:  in a,(c)
        and $84
        cp $80
        jr nz,.sync
        ld hl,OLDKEYS
        ld a,(KEYNEW)
        or a
        jr z,.game
        xor a
        ld (KEYNEW),a
        ld a,(KEYCODE)
        ld d,a
        or $C0                  ; bits 6 and 7 say that there is a key
        cp (hl)
        jr z,.code
        ld (hl),a
        ld a,'/'
        call show
.code:  bit 6,d
        jr nz,.game
        ld a,(KEYCODE+1)
        call hex
.game:  di
        ld a,$E3
        call command
        ld e,3
.three: inc hl
        call answer
        or (hl)                 ; all that were seen
        cp (hl)
        ld (hl),a
        ld a,','
        call nz,show
        dec e
        jr nz,.three
        ei
        ld e,14
.stick: inc hl
        call ay_read
        cp (hl)
        ld (hl),a
        ld a,'!'
        call nz,show
        inc e
        bit 4,e
        jr z,.stick
        jr look
show:   call putc
        ld a,(hl)
        jp hex

; B fields
wait:   push bc
        ld bc,FIELDS
.sync:  in a,(c)
        and 4
        jr nz,.sync
.field: in a,(c)
        and 4
        jr z,.field
        pop bc
        djnz wait
        ret

; The character A in the cell HL, white
cell:   push bc
        push hl
        ld c,l
        push af
        ld a,h
        or $38                  ; the turbo's third byte first, which on the X1 is the character again
        ld b,a
        xor a
        out (c),a
        pop af
        res 3,b
        out (c),a
        res 4,b
        ld l,7
        out (c),l
        pop hl
        pop bc
        ret

; The CRTC's fourteen registers from HL
crtc:   ld bc,$1800
        ld d,c
.next:  out (c),d
        ld a,(hl)
        inc hl
        inc c
        out (c),a
        dec c
        inc d
        ld a,d
        cp 14
        jr nz,.next
        ret

; The three colours' bytes from HL
palette:
        ld b,$10
.next:  ld a,(hl)
        inc hl
        out (c),a
        inc b
        ld a,b
        cp $13
        jr nz,.next
        ret

; Every line of SCRN off
screens:
        xor a
screen: ld bc,SCREENS
        out (c),a
        ret

; Tests the text, its attributes and the graphics, the turbo's kanji byte and second bank too; A = 0 if all of them are good.
; At the end three writes at once clear the graphics.
memories:
        ld e,0
        call .bank
        ld a,(TURBO)
        or a
        ld a,e
        ret z
        ld a,$10
        call screen
        call .bank
        call screens
        ld a,e
        ret
.bank:  ld bc,$2000
.write: ld a,c                  ; first a byte that depends on the whole address
        rlca
        xor b
        out (c),a
        inc c
        jr nz,.write
        call .next
        jr nz,.write
        ld b,$20
.read:  in d,(c)
        ld a,c
        rlca
        xor b
        cp d
        jr z,.same
        ld e,1
.same:  cpl
        out (c),a
        in d,(c)
        cp d
        jr z,.other
        ld e,1
.other: inc c
        jr nz,.read
        call .next
        jr nz,.read
        ld bc,PIO+3             ; a fall of bit 5, and up to the next `in` each write is of all three colours
        ld a,$0B
        out (c),a
        dec a
        out (c),a
        ld bc,0
        xor a
.clear: out (c),a
        inc c
        jr nz,.clear
        inc b
        bit 6,b
        jr z,.clear
        ld b,$FF
        in a,(c)
        or e
        ld e,a
        ret
.next:  inc b                   ; from 27 to 30, 37 to 38 or 40, and from FF to the end
        ld a,b
        and $E8
        cp $28
        ld a,b
        jr nz,.go
        or a
        bit 4,b
        jr nz,.kanji
        ld b,$30
        jr .go
.kanji: ld a,(TURBO)
        or a
        jr nz,.go
        ld b,$40
.go:    ld a,b
        or a
        ret

; Behind the last eight rows bars in the eight colours, in the turbo's second bank half as wide
bars:   ld h,10
        call .bank
        ld a,(TURBO)
        or a
        ret z
        ld a,$10
        call screen
        ld h,5
        call .bank
        jp screens
.bank:  ld bc,$4000
.plane: ld de,80*17
.column:
        ld a,e                  ; the column, by the bars' width
        push de
        push hl
        ex de,hl
        ld de,-80
.row:   add hl,de
        jr c,.row
        ld a,l
        add a,80
        pop hl
        ld l,-1
.bar:   inc l
        sub h
        jr nc,.bar
        pop de
        ld a,b                  ; 40, 80 or C0: bit 0, 1 or 2 of its number
        rlca
        rlca
        and 3
        push bc
        ld b,a
        ld a,l
.bit:   rrca
        djnz .bit
        sbc a,a
        and $7E
        pop bc
        push bc
        push de
        ld l,a
        ld a,b
        or d
        ld b,a
        ld c,e
.line:  out (c),l
        ld a,b
        add a,8
        ld b,a
        and $38
        cp 8
        jr nc,.line
        pop de
        pop bc
        inc de
        ld a,d
        cp 2000/256
        jr nz,.column
        ld a,e
        cp 2000&$FF
        jr nz,.column
        ld a,b
        add a,$40
        ld b,a
        jr nz,.plane
        ret

; Characters 64 to 71 of our own. They are written at the place that the beam shows: the whole text is one character, and each of
; its eight lines is written while the beam is on that line. Reads them again in the same way; Z: good.
characters:
        ld a,'@'
.next:  push af
        call fill
        call lines
        ld hl,shapes
.write: ld b,$16                ; `outi` counts B down before it writes
        outi
        ld b,$17
        outi
        ld b,$18
        outi
        ld b,12
.pass:  djnz .pass
        ld a,(hl)
        nop
        dec e
        jr nz,.write
        ld b,1
        call wait
        call lines
        ld hl,BUFFER
.read:  ld b,$15
        ini
        ld b,$16
        ini
        ld b,$17
        ini
        ld b,12
.pass2: djnz .pass2
        ld a,(hl)
        nop
        dec e
        jr nz,.read
        ld hl,shapes
        ld de,BUFFER
        ld b,24
.compare:
        ld a,(de)
        cp (hl)
        inc hl
        inc de
        jr nz,.bad
        djnz .compare
        pop af
        inc a
        cp 'H'
        jr nz,.next
        cp a
        jr .end
.bad:   pop af
        or 1
.end:   push af
        call restore
        pop af
        ret
; Waits for the vertical sync, which begins with a character's first line, and a little more; E = its lines
lines:  ld b,1
        call wait
        ld b,20
.edge:  djnz .edge
        ld e,8
        ret

; The text is all A; what was there goes up into the RAM at A000, and comes back
fill:   ld hl,$A000
        ld bc,$3000
        ld e,a
        ld a,(KEPT)
        ld d,a
.next:  in a,(c)
        bit 0,d
        jr nz,.kept
        ld (hl),a
.kept:  out (c),e
        inc hl
        inc c
        jr nz,.next
        inc b
        bit 3,b
        jr z,.next
        ld a,1
        ld (KEPT),a
        ret
restore:
        ld hl,$A000
        ld bc,$3000
.next:  ld a,(hl)
        out (c),a
        inc hl
        inc c
        jr nz,.next
        inc b
        bit 3,b
        jr z,.next
        ret

; The keyboard's processor: `command` gives it A, `answer` waits for a byte, `ask` prints the three that A brings
command:
        push bc
        push af
        ld bc,FIELDS
.wait:  in a,(c)
        and $40
        jr nz,.wait
        ld b,SUB/256
        pop af
        out (c),a
        pop bc
        ret
answer: push bc
        ld bc,FIELDS
.wait:  in a,(c)
        and $20
        jr nz,.wait
        ld b,SUB/256
        in a,(c)
        pop bc
        ret
ask:    call command
        call .two
        call .two
.two:   call answer
        jp hex

ay_write:
        push bc
        ld bc,AYREG
        out (c),e
        dec b
        out (c),a
        pop bc
        ret
ay_read:
        push bc
        ld bc,AYREG
        out (c),e
        dec b
        in a,(c)
        pop bc
        ret

; What only the turbo has: its bank's register, the kanji by their JIS code, a copy by the DMA, and the SIO's two channels
chips:  ld hl,t_bank
        call print
        ld bc,$0B00
        ld a,$1A
        out (c),a
        in a,(c)
        call hex
        ld a,$10
        out (c),a
        ld hl,t_kanji
        call print
        ld bc,$0E80
        ld de,$0E10             ; one of the first level
        out (c),e
        inc c
        out (c),d
        inc c
        xor a
        out (c),a
        inc a
        out (c),a
        ld c,$80
        in a,(c)
        call hex
        inc c
        in a,(c)
        call hex
        ld hl,t_dma
        call print
        ld hl,dma
        ld d,dma_end-dma
        ld bc,$1F80
.program:
        ld a,(hl)
        inc hl
        out (c),a
        dec d
        jr nz,.program
        ld hl,0
        ld de,BUFFER
.compare:
        ld a,(de)
        cp (hl)
        jr nz,.copied
        inc de
        inc l
        jr nz,.compare
.copied:
        call verdict
        ld a,' '
        call putc
        ld a,$BF
        out (c),a
        in a,(c)
        call hex
        ld hl,t_sio
        call print
        ld bc,$1F91
        in a,(c)
        call hex
        ld c,$93
        in a,(c)
        jp hex

; The turbo's modes: the second graphics bank, colours cut to black, the kanji by the text's third byte, then 24 kHz with the
; letters' lines doubled, with letters of 16 lines, and with 400 lines of graphics from both banks
modes:  ld a,8
        call .show
        ld bc,$1FE0
        ld a,$3F
        out (c),a
        xor a
        call .show
        ld bc,$1FE0
        xor a
        out (c),a
        ld bc,$3800+80*16
        ld a,$80
.kanji: out (c),a
        add a,$11
        or $80
        inc c
        jr nz,.kanji
        ld hl,crtc24
        call crtc
        ld a,$03
        call .show
        ld a,$05
        call .show
        ld a,$45
        call .show
        ld hl,crtc80
        call crtc
        xor a
.show:  call screen
        ld b,60                 ; the display takes a while to follow
        jp wait

        ds ($+7)/8*8-$,$FF
vectors:
        dw clock,0,0,chained,keyboard
clock:  push af
        push hl
        ld hl,CLOCKS
.count: inc (hl)
        pop hl
        pop af
        ei
        reti
chained:
        push af
        push hl
        ld hl,CHAINED
        jr clock.count
keyboard:
        push af
        call answer
        ld (KEYCODE),a
        call answer
        ld (KEYCODE+1),a
        ld a,1
        ld (KEYNEW),a
        pop af
        ei
        reti

colours: db $AA,$CC,$F0
others: db $0F,$33,$55
crtc80: db 111,80,89,$38,31,6,25,28,0,7,0,0,0,0
crtc40: db 55,40,45,$34,31,6,25,28,0,7,0,0,0,0
crtc24: db 107,80,89,$38,25,0,25,25,0,15,0,0,0,0
date:   db $EC,$29,$C2,$84,$EE,$12,$34,$56      ; Tuesday, 29 December
dma:    db $C3,$7D,0,0,255,0,$14,$10,$AD,BUFFER&$FF,BUFFER/256,$82,$CF,$B3,$87
dma_end:
shapes: db $FF,$00,$18, $81,$00,$3C, $81,$18,$7E, $81,$3C,$FF, $81,$3C,$FF, $81,$18,$7E, $81,$00,$3C, $FF,$00,$18
t_title: db "VITRINE TESTS THE X1",0
t_turbo: db " TURBO",0
t_ram:  db 13,"RAM ",0
t_beneath: db 13,"BENEATH THE ROM ",0
t_picture: db 13,"PICTURE RAM ",0
t_loops: db 13,"LOOPS A FIELD ",0
t_clock: db 13,"CLOCK ",0
t_calendar: db 13,"CALENDAR ",0
t_disk: db 13,"DISK ",0
t_pcg:  db 13,"CHARACTERS ",0
t_bank: db 13,"BANK ",0
t_kanji: db "  KANJI ",0
t_dma:  db "  DMA ",0
t_sio:  db "  SIO ",0
t_sound: db 13,"SOUND ",0
t_done: db " DONE",13,0
        include "../common/z80_ram_test.asm"
        include "../common/z80_far.asm"
        include "../common/z80_report.asm"
        include "../common/z80_text.asm"
        include "../common/z80_wd.asm"
        include "../common/z80_ay.asm"
read_line:                      ; keys_look isn't used
at_line:
key_wanted equ 0
KEYLINES equ 1
