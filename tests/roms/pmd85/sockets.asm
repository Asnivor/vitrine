; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; For the test ROMs of the family but the MATO's: the sound of the motherboard, and what is behind the sockets.
;   line 6      the timer: how far it counts in a wait, and in two seconds and a half on its counter of seconds
;   line 7      the cassette's 8251: its port, and how long it takes for two characters
;   line 8      the ROM module, read a byte at a time: its text, and the sum of its bytes
;   line 9      the 256K board's banks, and its second picture
;   line 10     the two tones of the video's counters, and the speaker's own line
;   line 28     the sixteen columns of the keyboard and the two sticks
MODULE  equ $88
GENERAL equ $4C
TIMER   equ $5C
BANK    equ $6D
ROWS    equ 18

title:  db "VITRINE TEST ROM - PMD 85",0

extra:  call say
        db 0,6,"TIMER ",0
        ld a,$74                ; counter 1, mode 2
        out (TIMER+3),a
        xor a
        out (TIMER+1),a
        out (TIMER+1),a
        ld a,$B4                ; counter 2, mode 2
        out (TIMER+3),a
        xor a
        out (TIMER+2),a
        out (TIMER+2),a
        ld a,1
        call pause
        ld a,$40
        out (TIMER+3),a
        in a,(TIMER+1)
        ld l,a
        in a,(TIMER+1)
        ld h,a
        call hex4
        ld a,' '
        call putc
        ld a,125
        call pause
        ld a,$80
        out (TIMER+3),a
        in a,(TIMER+2)
        ld l,a
        in a,(TIMER+2)
        ld h,a
        call hex4

        call say
        db 0,7,"CASSETTE PORT ",0
        ld a,$76                ; counter 1 makes the 1200 baud, where the board hasn't its own
        out (TIMER+3),a
        ld a,lo(1707)
        out (TIMER+1),a
        ld a,hi(1707)
        out (TIMER+1),a
        ld hl,SMALL
        ld (hl),$DB
        inc hl
        ld (hl),$1D
        inc hl
        ld (hl),$C9
        inc hl
        ld (hl),$D3
        inc hl
        ld (hl),$1D
        inc hl
        ld (hl),$C9
        call serial
        jp z,.found
        ld a,$F1                ; the Alfas'
        ld (SMALL+1),a
        ld (SMALL+4),a
        call serial
.found: ld a,(SMALL+1)
        dec a
        call hex
        ld a,(SMALL+1)
        dec a
        ld (SMALL+4),a          ; now it sends
        ld a,'U'
        call SMALL+3
        call .ready
        ld a,'U'
        call SMALL+3
        call .ready
        ld hl,0
.sent:  inc hl
        ld a,h
        or a
        jp m,.stuck
        call SMALL
        and 4
        jp z,.sent
.stuck: ld a,' '
        call putc
        call hex4

        call say
        db 0,8,"MODULE: ",0
        ld a,$90                ; A in, B and C out
        out (MODULE+3),a
        ld hl,0
        call .module
        cp $FF
        ld de,t_none
        jp z,.empty
.text:  call .module
        or a
        jp z,.sum
        call putc
        inc hl
        jp .text
.empty: ex de,hl
        call print
        jp .banks
.sum:   ld de,0
        ld hl,0
.add:   call .module
        add a,e
        ld e,a
        ld a,d
        adc a,0
        ld d,a
        inc hl
        ld a,h
        cp $24
        jp nz,.add
        ld a,' '
        call putc
        ex de,hl
        call hex4

.banks: call say
        db 0,9,"BANKS: ",0
        ld b,16                 ; each keeps its own number, seen at $4000, if it is really there
.mark:  dec b
        ld a,b
        or $10
        out (BANK),a
        ld a,b
        ld ($4000),a
        or a
        jp nz,.mark
        ld c,0
.count: ld a,c
        or $10
        out (BANK),a
        ld a,($4000)
        cp c
        jp nz,.counted
        inc c
        ld a,c
        cp 16
        jp nz,.count
.counted:
        ld a,c
        call hex
        ld a,c
        cp 16
        jp nz,.no_board
        ld a,' '
        call putc
        ld c,4                  ; the first four are the memory that is always there
.bank:  ld a,c
        or $10
        out (BANK),a
        push bc
        ld h,$40
        ld b,$80
        call region
        pop bc
        jp nz,.bad
        inc c
        ld a,c
        cp 16
        jp nz,.bank
        in a,(BANK)
        cp $1F
.bad:   call verdict
        ld a,$17                ; the second picture, a pattern
        out (BANK),a
        ld hl,$4000
.fill:  ld a,h
        xor l
        ld (hl),a
        inc hl
        ld a,h
        cp $80
        jp nz,.fill
        ld a,$57
        out (BANK),a
        ld a,25
        call pause
.no_board:
        xor a
        out (BANK),a

        call say
        db 0,10,"TONES AND SPEAKER",0
        ld a,3                  ; port C's bit 1: 4 kHz
        call .tone
        ld a,1                  ; bit 0: 1 kHz
        call .tone
        ld b,0
.speak: ld a,5
        out (BOARD+3),a
        call .half
        ld a,4
        out (BOARD+3),a
        call .half
        dec b
        jp nz,.speak
        ld a,$92                ; the sticks: A and B in, C out, which holds both their common lines low
        out (GENERAL+3),a
        ret

.tone:  out (BOARD+3),a
        push af
        ld a,ROM_IN
        out (BOARD+3),a
        ld a,20
        call pause
        pop af
        dec a
        out (BOARD+3),a
        ret
.half:  ld a,b
.less:  dec a
        jp nz,.less
        ret
.ready: call SMALL
        and 1
        jp z,.ready
        ret
.module:
        ld a,l
        out (MODULE+1),a
        ld a,h
        out (MODULE+2),a
        in a,(MODULE)
        ret

; sets the 8251 up at the port in SMALL; Z if one answers
serial: xor a
        call SMALL+3
        xor a
        call SMALL+3
        xor a
        call SMALL+3
        ld a,$40                ; reset, 8 bits without parity at the clock itself, transmit and receive
        call SMALL+3
        ld a,$4D
        call SMALL+3
        ld a,$25
        call SMALL+3
        call SMALL
        and $7F                 ; without the tape's level
        cp 5
        ret

look:   ld c,0
.column: ld a,c
        out (BOARD),a
        in a,(BOARD+1)
        ld (hl),a
        inc hl
        inc c
        ld a,c
        cp 16
        jp nz,.column
        in a,(GENERAL)
        ld (hl),a
        inc hl
        in a,(GENERAL+1)
        ld (hl),a
        inc hl
        ret
