; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the ZX Spectrums: 32K. The first 16K is a 48K's ROM, a 128's page 0 and the Elwro 800
; Junior's BASIC; the next 8K has a mark at its start and is a 128's page 1 and the Elwro's boot ROM. It writes what it
; finds on the screen and, as characters, in RAM at LOG:
;   the RAM, tested before anything is drawn; the machine that it is; the 128's banks, or the Elwro's lowest RAM, its ROM
;   paging and its answer to a fetch at $0066; loops counted between two interrupts, in RAM that the ULA delays and in RAM
;   that it doesn't; three tones on the beeper, and three on a 128's AY; every colour; then the keys, each kept once it
;   has been seen.
        cpu z80
LOG     equ $B800               ; everything printed
VARS    equ $BE00
FRAMES  equ VARS                ; frame interrupts so far
CURX    equ VARS+2
CURY    equ VARS+3
LOGP    equ VARS+4
KIND    equ VARS+6              ; 0: 48K, 1: 128, 2: Elwro
SEEN    equ VARS+8              ; twelve bytes: keys seen
STACK   equ VARS
HIGH    equ $B000               ; code that runs in RAM
FAST    equ $B400               ; the counting loop, where nothing delays it
LOW     equ $7000               ; and where the ULA does
MARK    equ $A9                 ; at address 2 of the second page
PAGING  equ $7FFD               ; the 128's
MEMORY  equ $F7                 ; the Elwro's
ROWS    equ 12

        org $0000
        di
        jr start
        org $0004
start:  jp begin

        org $0038
        push af
        push hl
        ld hl,(FRAMES)
        inc hl
        ld (FRAMES),hl
        pop hl
        pop af
        ei
        ret

        org $0080
begin:  ld a,7
        out ($FE),a
; ---- memory, before there is a stack ----
        ld hl,$4000
        ld de,$4000
        exx
        ld hl,$4000
        ld de,$4000
        exx
        ld ix,.upper
        jp ramtest
.upper: ex af,af'
        ld hl,$8000
        ld de,$8000
        exx
        ld hl,$8000
        ld de,$8000
        exx
        ld ix,.tested
        jp ramtest
.tested:
        ld sp,STACK
        push af                 ; from $8000
        ex af,af'
        push af                 ; from $4000

; ---- a clear screen ----
        ld hl,$4000
        ld de,$4001
        ld bc,$17FF
        ld (hl),0
        ldir
        inc hl
        inc de
        ld (hl),$38             ; black on white
        ld bc,$02FF
        ldir
        ld hl,VARS
        ld b,$40
.zero:  ld (hl),0
        inc hl
        djnz .zero
        ld hl,LOG
        ld (LOGP),hl
        ld hl,LOG
        ld de,LOG+1
        ld bc,$03FF
        ld (hl),0
        ldir
        im 1

        ld hl,t_title
        call print
        ld hl,t_ram1
        call print
        pop af
        call verdict
        ld hl,t_ram2
        call print
        pop af
        call verdict

; ---- which machine: the routines that page are in RAM ----
        ld hl,ramcode
        ld de,HIGH
        ld bc,ramcode_end-ramcode
        ldir
        ld hl,t_kind
        call print
        call page128
        cp MARK
        ld a,1
        jr z,.known
        call pageelwro
        cp MARK
        ld a,2
        jr z,.known
        xor a
.known: ld (KIND),a
        ld hl,t_48
        or a
        jr z,.name
        ld hl,t_128
        dec a
        jr z,.name
        ld hl,t_elwro
.name:  call print
        ld a,(KIND)
        cp 1
        call z,banks
        ld a,(KIND)
        cp 2
        call z,elwro

; ---- the frame interrupt, and how many times a loop goes round between two ----
        ld hl,count_code
        ld de,LOW
        ld bc,count_end-count_code
        ldir
        ld hl,count_code
        ld de,FAST
        ld bc,count_end-count_code
        ldir
        ei
        ld hl,t_loops
        call print
        call FAST
        call hexword
        ld hl,t_delayed
        call print
        call LOW
        call hexword
        di

; ---- the beeper ----
        ld hl,t_sound
        call print
        ld hl,300               ; periods
        ld c,120                ; half a period's delay
        call tone
        ld hl,400
        ld c,60
        call tone
        ld hl,600
        ld c,30
        call tone
        ei
        ld a,(KIND)
        cp 1
        call z,ay

; ---- every colour, plain and bright: two lines of 32 papers and inks ----
        ld hl,$5A80
        ld b,0
.colours:
        ld a,b
        rlca
        rlca
        rlca
        and $38
        ld c,a
        ld a,b
        rrca
        rrca
        and 7
        or c
        bit 5,b
        jr z,.plain
        or $40
.plain: ld (hl),a
        inc hl
        inc b
        bit 6,b
        jr z,.colours
        ld hl,$5000+$80         ; with something to show the ink
        ld b,64
.half:  ld (hl),$0F
        inc hl
        djnz .half
        ld hl,t_done
        call print

; ---- the keys, for ever ----
keys:   halt
        ld a,(FRAMES)
        and 7
        out ($FE),a             ; the border
        ld hl,SEEN
        ld bc,$FEFE
.row:   in a,(c)
        cpl
        and $BF                 ; (bit 6 is the tape)
        or (hl)
        ld (hl),a
        inc hl
        rlc b
        jr c,.row
        ld a,(KIND)
        cp 2
        jr nz,.show
        ld a,$FF
        in a,($7F)              ; the Elwro's last two rows, with none of the others chosen
        cpl
        and $BF
        or (hl)
        ld (hl),a
        inc hl
        ld a,$FF
        in a,($FB)
        cpl
        and $BF
        or (hl)
        ld (hl),a
        inc hl
        in a,($1F)              ; and the joystick
        or (hl)
        ld (hl),a
.show:  ld hl,(LOGP)
        push hl
        ld a,22
        ld (CURY),a
        xor a
        ld (CURX),a
        ld hl,SEEN
        ld b,ROWS-1
.digits: ld a,(hl)
        inc hl
        call hex
        djnz .digits
        pop hl
        ld (LOGP),hl
        jr keys

; ---- a 128's RAM: each bank keeps its own number at $C000, and 5 and 2 are at $4000 and $8000 too ----
banks:  ld hl,t_banks
        call print
        ld bc,PAGING
        ld a,7
.mark:  out (c),a
        ld ($C000),a
        dec a
        jp p,.mark
        ld e,0
        ld a,7
.check: out (c),a
        ld hl,$C000
        cp (hl)
        jr z,.good
        inc e
.good:  dec a
        jp p,.check
        ld a,2
        out (c),a
        ld hl,$C001
        ld (hl),$5A
        ld a,($8001)
        cp $5A
        jr z,.two
        inc e
.two:   xor a
        out (c),a
        ld a,e
        jp verdict

; ---- the Elwro's memory: RAM in the ROMs' place, and what a fetch from $0066 gets there ----
elwro:  ld hl,t_low
        call print
        call lowram
        call verdict
        ld hl,t_half
        call print
        call half
        call verdict
        ld hl,t_nmi
        call print
        call vector
        jp verdict

; ---- a 128's AY: three tones on its three channels ----
ay:     ld hl,t_ay
        call print
        ld hl,ay_registers
        ld d,0
.next:  ld e,(hl)
        inc hl
        ld bc,$FFFD
        out (c),d
        ld b,$BF
        out (c),e
        inc d
        ld a,d
        cp 14
        jr nz,.next
        ld b,25
.wait:  halt
        djnz .wait
        ld bc,$FFFD
        ld a,7
        out (c),a
        ld b,$BF
        ld a,$3F
        out (c),a
        ret
ay_registers: db 0,1,128,0,64,0,8,$30,15,12,16,0,4,14

; HL periods, each half as long as C says
tone:   ld a,$17
        out ($FE),a
        ld b,c
.high:  djnz .high
        ld a,$07
        out ($FE),a
        ld b,c
.low:   djnz .low
        dec hl
        ld a,h
        or l
        jr nz,tone
        ret

; ---- what runs from RAM, wherever it is put ----
; The loops from one interrupt to the next, in HL.
count_code:
        ld a,(FRAMES)
        ld l,a
.sync:  ld a,(FRAMES)
        cp l
        jr z,.sync
        ld l,a
        ld de,0
.loop:  inc de
        ld a,(FRAMES)
        cp l
        jr z,.loop
        ex de,hl
        ret
count_end:

ramcode:
; the byte at 2 with the second ROM page in
page128 equ $-ramcode+HIGH
        ld bc,PAGING
        ld a,$10
        out (c),a
        ld a,(2)
        ld e,a
        xor a
        out (c),a
        ld a,e
        ret
pageelwro equ $-ramcode+HIGH
        ld a,$40
        out (MEMORY),a
        ld a,(2)
        ld e,a
        xor a
        out (MEMORY),a
        ld a,e
        ret
; 16K of RAM from 0: A isn't 0 for a fault
lowram  equ $-ramcode+HIGH
        ld a,$A0                ; no ROM, and the screen is elsewhere meanwhile
        out (MEMORY),a
        ld hl,0
        ld e,0
.fill:  ld a,l
        xor h
        ld (hl),a
        inc hl
        bit 6,h
        jr z,.fill
        ld hl,0
.check: ld a,l
        xor h
        cp (hl)
        jr z,.good
        ld e,1
.good:  inc hl
        bit 6,h
        jr z,.check
        xor a
        out (MEMORY),a
        ld a,e
        ret
; the boot ROM at 0 with RAM from $2000, which has what the test above left
half    equ $-ramcode+HIGH
        ld a,$40
        out (MEMORY),a
        ld a,(2)
        sub MARK
        ld e,a
        ld a,($2034)
        sub $14
        or e
        ld e,a
        ld a,$80                ; BASIC's first half with it
        out (MEMORY),a
        ld a,(4)
        sub $C3
        or e
        ld e,a
        ld a,($2034)
        sub $14
        or e
        ld e,a
        xor a
        out (MEMORY),a
        ld a,e
        ret
; a fetch from $0066 with RAM there: RST $18, not the byte
vector  equ $-ramcode+HIGH
        ld a,$A0
        out (MEMORY),a
        ld hl,$0066
        ld (hl),$C9             ; RET, if the RAM answers
        ld hl,$0018
        ld (hl),$0C             ; INC C : POP HL : RET
        inc hl
        ld (hl),$E1
        inc hl
        ld (hl),$C9
        ld c,0
        call $0066
        xor a
        out (MEMORY),a
        ld a,c
        dec a
        ret
ramcode_end:

putc:   push hl
        push de
        push bc
        push af
        ld hl,(LOGP)
        ld (hl),a
        inc hl
        ld (LOGP),hl
        cp 10
        jr z,.newline
        sub font_first
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,font
        add hl,de
        ld a,(CURY)
        and $18
        or $40
        ld d,a
        ld a,(CURY)
        rrca
        rrca
        rrca
        and $E0
        ld e,a
        ld a,(CURX)
        or e
        ld e,a
        ld b,8
.row:   ld a,(hl)
        ld (de),a
        inc hl
        inc d
        djnz .row
        ld hl,CURX
        inc (hl)
        bit 5,(hl)
        jr z,.done
.newline:
        ld hl,CURX
        ld (hl),0
        inc hl
        inc (hl)
.done:  pop af
        pop bc
        pop de
        pop hl
        ret

t_title: db "VITRINE TEST ROM - ZX SPECTRUM",10,10,0
t_ram1: db "RAM FROM 4000 ",0
t_ram2: db 10,"RAM FROM 8000 ",0
t_kind: db 10,"MACHINE: ",0
t_48:   db "48K",0
t_128:  db "128",0
t_elwro: db "ELWRO 800 JUNIOR",0
t_banks: db 10,"BANKS ",0
t_low:  db 10,"RAM FROM 0000 ",0
t_half: db 10,"RAM FROM 2000 WITH A ROM ",0
t_nmi:  db 10,"FETCH FROM 0066 ",0
t_loops: db 10,"LOOPS A FRAME ",0
t_delayed: db "  DELAYED ",0
t_sound: db 10,"SOUND: BEEPER",0
t_ay:   db 10,"SOUND: AY, A CHORD",0
t_done: db 10,"DONE",10,0

        include "../common/z80_print.asm"
        include "../common/z80_ram.asm"
        include "../common/font.asm"

        org $4000
        db "VT",MARK
