; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the VG5000, 16K. It tests the RAM and, through the EF9345's commands, the picture's memory;
; shows its four sets of characters, the accents, the colours, the attributes, double sizes and characters of its own in two
; and in four colours; then a page of 16-bit characters and one of 80 columns; counts loops between two interrupts; plays the
; sound's one bit; and shows every key, the NMI's too, and both joysticks.
        cpu z80
JOY1    equ $07
JOY2    equ $08
KEYS    equ $80
EFNO    equ $8F                 ; a register of the EF9345: 8 more carries out the command in R0
EFDATA  equ $CF
SOUND   equ $AF
VARS    equ $4000
REPORT  equ $4040
NMIS    equ VARS+8
STACK   equ $4800
KEYLINES equ 11
TGS     equ $81                 ; the commands that write its own registers
MAT     equ $82
PAT     equ $83
DOR     equ $84
ROR     equ $87

        org $0000
        di
        im 1
        ld d,$40
        ld c,$40
        ld ix,tested
        jp ram_test

        org $0038
        jp tick

        org $0066
        push af
        ld a,1
        ld (NMIS),a
        pop af
        retn

tested: ld a,e
        exx
        ld e,a
        exx
        ld h,$80                ; how far does the module's RAM go?
        ld l,0
.size:  ld (hl),$5A
        ld a,(hl)
        cp $5A
        jr nz,.sized
        ld (hl),$A5
        ld a,(hl)
        cp $A5
        jr nz,.sized
        inc h
        jr nz,.size
.sized: ld a,h
        sub $80
        exx
        ld d,a
        exx
        jr z,.none
        ld c,a
        ld d,$80
        ld ix,.module
        jp ram_test
.module:
        ld a,e
        exx
        or e
        ld e,a
        exx
.none:  ld sp,STACK
        exx
        push de                 ; pages, faults
        ld hl,REPORT
        ld (RPTR),hl
        call memory
        push af
        call page

        ld hl,t_title
        call print
        pop hl
        pop de
        push hl
        ld a,d
        add a,$40
        call hex
        ld hl,t_pages
        call print
        ld a,e
        or a
        call verdict
        ld hl,t_memory
        call print
        pop af
        or a
        call verdict
        ld hl,t_loops
        call print
        ei
        call count_loops
        ld hl,t_sound
        call print
        ld c,20
.pitch: ld d,120
.click: ld a,d
        and 1
        rlca
        rlca
        rlca
        out (SOUND),a
        ld b,c
.hold:  djnz .hold
        dec d
        jr nz,.click
        ld a,c
        add a,30
        ld c,a
        cp 110
        jr nz,.pitch

        call shown
        ld b,20
        call wait
        call sixteen
        ld b,20
        call wait
        call eighty
        ld b,20
        call wait
        ld a,0
        ld e,TGS
        call internal
        ld a,$77
        ld e,PAT
        call internal
        ld a,$03
        ld e,DOR
        call internal
        call page
        call shown
        ld hl,(21+8)<<8
        ld (CURSOR),hl
        ld hl,t_done
        call print
.keys:  call keys_look
        jr .keys

; ---- the EF9345 ----
ready:  push af                 ; until it has done the last command
        ld a,$20
        out (EFNO),a
.wait:  in a,(EFDATA)
        rlca
        jr c,.wait
        pop af
        ret

ef:     push af                 ; A to register E
        ld a,e
        or $20
        out (EFNO),a
        pop af
        out (EFDATA),a
        ret

command:                        ; A
        push de
        ld e,8
        call ef
        pop de
        ret

internal:                       ; A to its own register, by E's command
        call ready
        push de
        ld e,1
        call ef
        pop de
        ld a,e
        jr command

; HL as an address in its memory, to R6 and R7. Of each 2K the lines 2 to 7 of 64 can't be reached.
address:
        push hl
        push de
        ld a,l
        and $3F
        ld d,a
        add hl,hl               ; the line
        add hl,hl
        ld a,h
        and $1F
        bit 7,h                 ; (bit 13)
        jr z,.low
        or $20
.low:   ld e,6
        call ef
        ld a,h
        rrca                    ; bit 11 to 4, bit 12 to 5
        ld h,a
        ld a,d
        bit 4,h
        jr z,.no11
        or $80
.no11:  bit 5,h
        jr z,.no12
        or $40
.no12:  ld e,7
        call ef
        pop de
        pop hl
        ret

poke:   call ready              ; A to HL
        push de
        ld e,1
        call ef
        pop de
        call address
        ld a,$30
        jr command
peek:   call ready
        call address
        ld a,$38
        call command
        call ready
        ld a,$21
        out (EFNO),a
        in a,(EFDATA)
        ret

; All 16K, each byte once: A = 0 if good
memory: ld bc,write_one
        call .all
        ld bc,read_one
.all:   ld hl,0
        ld e,0
.next:  ld a,l                  ; line 2 to 7?
        and $C0
        ld d,a
        ld a,h
        and $07
        jr nz,.use
        bit 7,d
        jr nz,.skip
        jr .use2
.use:   dec a                   ; $0100 to $01FF: lines 4 to 7
        jr z,.skip
.use2:  ld a,l
        add a,h
        rlca
        xor h
        ld d,a
        push bc
        push hl
        ld hl,.back
        ex (sp),hl
        push bc
        ret
.back:  pop bc
.skip:  inc hl
        bit 6,h
        jr z,.next
        ld a,e
        ret
write_one:
        ld a,d
        jp poke
read_one:
        call peek
        cp d
        ret z
        ld e,1
        ret

; An empty page of 24-bit characters
page:   ld a,0
        ld e,TGS
        call internal
        ld a,$04                ; the border's colour
        ld e,MAT
        call internal
        ld a,$77                ; all of the page, flashing
        ld e,PAT
        call internal
        ld a,$08
        ld e,ROR
        call internal
        ld a,$03                ; our own characters at $1800
        ld e,DOR
        call internal
        ld hl,$2000             ; character, attributes, colours
        ld b,$74
        ld a,$05
clear:  push af
        call ready
        ld a,h
        ld e,1
        call ef
        ld a,l
        ld e,2
        call ef
        ld a,b
        ld e,3
        call ef
        xor a
        ld e,6
        call ef
        ld a,0
        ld e,7
        call ef
        pop af
        call command
        ld b,0                  ; it goes on until it is stopped
        ld c,24
.wait:  djnz .wait
        dec c
        jr nz,.wait
        ld a,$91
        call command
        ld hl,8<<8
        ld (CURSOR),hl
        ret

; Character C, attributes B, colours D at the cursor
put:    call ready
        push hl
        ld a,c
        ld e,1
        call ef
        ld a,b
        ld e,2
        call ef
        ld a,d
        ld e,3
        call ef
        ld hl,(CURSOR)
        ld a,h
        ld e,6
        call ef
        ld a,l
        ld e,7
        call ef
        inc l
        ld (CURSOR),hl
        ld a,$00
        call command
        pop hl
        ret

putscr: push hl
        push de
        push bc
        cp 13
        jr z,.new
        ld c,a
        ld b,0
        ld d,$74                ; white on blue
        call put
        jr .done
.new:   ld hl,(CURSOR)
        ld l,0
        inc h
        ld (CURSOR),hl
.done:  pop bc
        pop de
        pop hl
        ret

; ---- a page of everything ----
shown:  ld hl,(4+8)<<8
        ld (CURSOR),hl
        ld de,sets              ; a row each: the attributes, the first character
.set:   ld a,(de)
        cp $FF
        jr z,.colours
        ld b,a
        inc de
        ld a,(de)
        ld c,a
        inc de
.char:  push de
        ld d,$74
        call put
        pop de
        inc c
        ld a,c
        and 31
        jr nz,.char
        ld a,13
        call putscr
        jr .set
.colours:                       ; the eight on the eight
        ld d,0
.colour: ld c,'A'
        ld b,0
        push de
        call put
        pop de
        ld a,d
        and 7
        cp 7
        jr nz,.on
        ld hl,(CURSOR)
        ld a,l
        cp 32
        jr nz,.on
        ld a,13
        call putscr
.on:    inc d
        bit 7,d
        jr z,.colour_next
        jr .attributes
.colour_next:
        bit 3,d
        jr z,.colour
        ld a,d                  ; past bit 3, which is flashing
        add a,8
        ld d,a
        bit 7,d
        jr z,.colour
.attributes:
        ld a,13
        call putscr
        ld hl,samples
.sample:
        ld a,(hl)
        cp $FF
        jr z,.ours
        ld c,a
        inc hl
        ld b,(hl)
        inc hl
        ld d,(hl)
        inc hl
        call put
        jr .sample
.ours:  ld hl,$1800+8*64        ; characters 32 and 33: a ring, and bands of four colours
        ld b,10
        ld de,ring
.line:  ld a,(de)
        call poke
        inc l
        inc de
        ld a,(de)
        call poke
        inc de
        inc l
        inc l
        inc l
        djnz .line
        ld bc,$8020             ; in two colours
        ld d,$31
        call put
        ld bc,$E820             ; in four
        ld d,$1E
        call put
        ld bc,$E821
        ld d,$1E
        call put
        ld bc,$E821
        ld d,$E1
        jp put

; ---- 16-bit characters ----
sixteen:
        ld a,$80|$77
        ld e,PAT
        call internal
        ld hl,$0020             ; attributes, character
        ld b,0
        ld h,$07
        ld l,$20
        ld a,$07
        call clear
        ld hl,(3+8)<<8
        ld (CURSOR),hl
        ld hl,t_sixteen
.next:  ld a,(hl)
        inc hl
        or a
        ret z
        ld b,(hl)
        inc hl
        ld c,a                  ; (R1 the attributes, R2 the character)
        ld d,0
        push hl
        call put
        pop hl
        jr .next

; ---- 80 columns: two characters, and half a byte of attributes each ----
eighty: ld a,$C0
        ld e,TGS
        call internal
        ld a,$77
        ld e,PAT
        call internal
        ld a,$62                ; the two colours
        ld e,DOR
        call internal
        ld hl,$2020
        ld b,0
        ld a,$05
        call clear
        ld b,0                  ; the attributes
.row:   ld c,32
        ld hl,(CURSOR)
        ld l,0
        ld (CURSOR),hl
.pair:  push bc
        ld a,b
        rlca
        rlca
        rlca
        rlca
        xor b
        xor $01                 ; the second in the other colour
        ld d,a
        ld a,c
        inc a
        ld b,a
        bit 4,c
        jr z,.letters
        set 7,b                 ; dots
.letters:
        call put
        pop bc
        inc c
        inc c
        ld a,c
        cp 96
        jr nz,.pair
        ld hl,(CURSOR)
        inc h
        ld (CURSOR),hl
        inc b
        ld a,b
        cp 16
        jr nz,.row
        ret

; ---- keys ----
read_line:
        ld a,c
        cp 8
        jr nc,.stick
        push bc
        add a,KEYS
        ld c,a
        in a,(c)
        pop bc
        cpl
        ret
.stick: sub 9
        jr z,.second
        jr nc,.nmi
        in a,(JOY1)
        jr .bits
.second:
        in a,(JOY2)
.bits:  cpl
        and $1F
        ret
.nmi:   ld a,(NMIS)
        ret

at_line:                        ; three to a row
        push hl
        ld a,c
        ld h,17+8
        cp KEYLINES
        jr nz,.find
        ld h,22+8
        ld l,0
        jr .there
.find:  ld l,0
.row:   cp 4
        jr c,.column
        sub 4
        inc h
        jr .row
.column:
        or a
        jr z,.there
        push bc
        ld b,a
        xor a
.ten:   add a,10
        djnz .ten
        pop bc
        ld l,a
.there: ld (CURSOR),hl
        pop hl
        ret

t_title: db "TEST ROM - VG5000",13,"RAM ",0
t_pages: db " PAGES ",0
t_memory: db ", VIDEO ",0
t_loops: db 13,"LOOPS ",0
t_sound: db ", SOUND",13,0
t_done:  db "DONE",0

sets:   db $00,32, $00,64, $10,64, $20,0, $30,64, $40,96, $50,96, $60,96, $FF
; character, attributes, colours: flashing, negative, both, concealed, inserted, double width, height and both
samples: db 'F',0,$7C, 'N',0,$F4, 'B',0,$FC, 'C',4,$74, 'I',1,$74, 'W',2,$74, 'W',2,$74, 'H',8,$74, 'D',10,$74, 'D',10,$74, 32,0,$74, $FF
; colours, character: $80 and on delimiters; from $80 in the colours, blocks and what is behind
t_sixteen: db $07,'S',$07,'I',$07,'X',$07,'T',$03,'E',$03,'E',$03,'N',$07,$84,$06,'U',$06,'N',$06,'D',$06,'E',$06,'R',$47,'N',$47,'E',$47,'G'
        db $80|$11,$55,$80|$22,$2A,$80|$34,$33,$80|$47,$7F,$0F,'F',$0F,'L',$27,'W',$27,'W',0
ring:   db $3C,$00, $42,$55, $81,$AA, $81,$FF, $A5,$1B, $81,$1B, $A5,$E4, $99,$E4, $42,$FF, $3C,$00

key_wanted: db $FD,$EF,$FF,$FF,$FF,$FE,$FF,$FF,$1F,$1F,$01

        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_tick.asm"
        include "../common/z80_wait.asm"
