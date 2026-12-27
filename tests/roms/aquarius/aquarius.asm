; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Aquarius, 8K, or 12K with the Aquarius II's second one. It tests the RAM, the picture's and
; that of a cartridge; looks at the memory map the other way up, as CP/M has it, and through the scrambler; shows its
; characters in every colour; counts loops in a picture; plays the speaker and the Mini Expander's sound chip; and shows
; every key and both hand controllers.
        cpu z80
DISK    equ $E6                 ; the Quick Disk's serial chip
AY      equ $F6                 ; its data; its number is one up
SPEAKER equ $FC
SYNC    equ $FD                 ; 0 while the picture's sync lasts; written: the map
KEYS    equ $FF                 ; written: the scrambler
SCREEN  equ $3000
COLOURS equ $3400
CART    equ $4000
VARS    equ $3800
REPORT  equ $3830
STACK   equ $4000
KEYLINES equ 10
key_wanted equ VARS+34          ; without the Mini Expander there are no hand controllers
AYPORTS equ 0
FIELD   equ 1

        org $0000
        di
        ld d,hi(SCREEN)         ; the picture's 2K and the 2K of RAM after it
        ld c,16
        ld ix,.tested
        jp ram_test
.tested:
        ld sp,STACK
        ld a,e
        push af
        ld hl,SCREEN
        ld de,SCREEN+1
        ld bc,$03FF
        ld (hl),' '
        ldir
        ld hl,COLOURS
        ld de,COLOURS+1
        ld bc,$03FF
        ld (hl),$06             ; black on cyan
        ldir
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,SCREEN+40         ; the first cell of all is the border's
        ld (CURSOR),hl
        ld hl,t_title
        call print
        pop af
        or a
        call verdict

; ---- the cartridge's RAM ----
        ld hl,t_cartridge
        call print
        ld h,hi(CART)
        ld l,0
.size:  ld a,h
        cp $C0
        jr z,.sized
        ld (hl),$5A
        ld a,(hl)
        cp $5A
        jr nz,.sized
        ld (hl),$A5
        ld a,(hl)
        cp $A5
        jr nz,.sized
        inc h
        jr .size
.sized: ld a,h
        sub hi(CART)
        push af
        call hex
        ld hl,t_pages
        call print
        pop af
        push af
        jr z,.no_cart
        ld c,a
        ld d,hi(CART)
        ld ix,.cart
        jp ram_test
.cart:  ld a,e
        or a
        call verdict

; ---- the other map, from the only memory that stays where it is, and the scrambler ----
        ld hl,t_map
        call print
        ld hl,turned
        ld de,CART+$100
        ld bc,turned_end-turned
        ldir
        call CART+$100
        or a
        call verdict
        ld a,$5A
        ld (CART),a
        ld a,$0F
        out (KEYS),a
        ld a,(CART)
        ld b,a
        ld a,$33
        ld (CART+1),a
        xor a
        out (KEYS),a
        ld a,(CART+1)
        cp $3C
        jr nz,.wrong
        ld a,b
        cp $55
.wrong: call verdict
.no_cart:
        pop af

; ---- the second ROM, a cartridge's, the Quick Disk ----
        ld hl,t_rom
        call print
        ld a,($2000)
        cp 'V'
        ld hl,t_there
        jr z,.second
        ld hl,t_none
.second:
        call print
        ld hl,t_at_top
        call print
        ld a,($C000)
        call hex
        ld hl,t_disk
        call print
        in a,(DISK)
        inc a
        ld hl,t_none
        jr z,.no_disk
        dec a
        and $04                 ; ready to send
        ld hl,t_there
        jr nz,.no_disk
        ld hl,t_fault
.no_disk:
        call print

        ld hl,t_loops
        call print
        call count_loops

; ---- the characters, in every colour ----
        ld hl,SCREEN+8*40+4
        ld de,COLOURS+8*40+4
        ld c,0                  ; the row is what is behind
.row:   ld b,32
.cell:  ld a,b
        neg
        and 31
        push bc
        bit 0,c
        jr z,.low
        or 32
.low:   add a,32
        ld (hl),a
        pop bc
        ld a,b
        neg
        and 31
        rlca
        rlca
        rlca
        and $F0                 ; two columns to a colour
        or c
        ld (de),a
        inc hl
        inc de
        djnz .cell
        push bc
        ld bc,8
        add hl,bc
        ex de,hl
        add hl,bc
        ex de,hl
        pop bc
        inc c
        ld a,c
        cp 8
        jr nz,.row

; ---- the sound ----
        ld hl,t_sound
        call print
        ld c,30
.pitch: ld d,100
.click: ld a,d
        and 1
        out (SPEAKER),a
        ld b,c
.hold:  djnz .hold
        dec d
        jr nz,.click
        ld a,c
        add a,30
        ld c,a
        cp 120
        jr nz,.pitch
        ld hl,wanted_all
        ld de,key_wanted
        ld bc,10
        ldir
        call ay_check
        jr z,.chip
        ld hl,0
        ld (key_wanted+8),hl
        ld hl,t_no_chip
        call print
        jr .done
.chip:  ld hl,t_good
        call print
        ld hl,ay_song
        call ay_play
.done:  ld hl,t_done
        call print
.keys:  call keys_look
        jr .keys

; ---- what it calls ----
; With the map the other way up: the ROM, the picture and the RAM are at the top. A = 0 if so
turned: ld a,'Q'
        ld (SCREEN),a
        ld a,$A7
        ld (REPORT-2),a
        ld a,1
        out (SYNC),a
        ld a,($F000)            ; SCREEN
        xor 'Q'
        ld c,a
        ld a,($F800+REPORT-2-VARS)
        xor $A7
        or c
        ld c,a
        ld a,($C000)            ; this ROM's first
        xor $F3
        or c
        ld c,a
        ld a,' '
        ld ($F000),a
        xor a
        out (SYNC),a
        ld a,(SCREEN)
        xor ' '
        or c
        ret
turned_end:

count_loops:                    ; of 37 cycles, from one sync to the next
        call field
        ld hl,0
.in:    inc hl
        in a,(SYNC)
        rrca
        nop
        jr nc,.in
.out:   inc hl
        in a,(SYNC)
        rrca
        nop
        jr c,.out
        jp hex16

field:  in a,(SYNC)             ; until a sync begins
        rrca
        jr nc,field
.out:   in a,(SYNC)
        rrca
        jr c,.out
        ret
wait:   call field
        djnz wait
        ret

ay_write:                       ; A to register E
        push af
        ld a,e
        out (AY+1),a
        pop af
        out (AY),a
        ret
ay_read:
        ld a,e
        out (AY+1),a
        in a,(AY)
        ret

; C's line: 0 to 7 the keyboard, then the hand controllers, which are on the sound chip
read_line:
        ld a,c
        cp 8
        jr nc,.hand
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
.hand:  ld a,(key_wanted+8)
        or a
        ret z
        ld a,c
        add a,14-8
        ld e,a
        call ay_read
        cpl
        ret

at_line:                        ; two columns of five
        push de
        push hl
        ld a,c
        ld hl,SCREEN+23*40
        cp KEYLINES
        jr z,.there
        ld hl,SCREEN+17*40
        cp 5
        jr c,.column
        sub 5
        ld hl,SCREEN+17*40+20
.column:
        ld de,40
        or a
        jr z,.there
        ld b,a
.row:   add hl,de
        djnz .row
.there: ld (CURSOR),hl
        pop hl
        pop de
        ret

; A at the cursor; 13 goes to the next line
putscr: push hl
        push de
        ld hl,(CURSOR)
        cp 13
        jr z,.new
        ld (hl),a
        inc hl
        ld (CURSOR),hl
        pop de
        pop hl
        ret
.new:   push bc
        ex de,hl
        ld hl,SCREEN
        ld bc,40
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

t_title: db "TEST ROM - AQUARIUS. RAM ",0
t_cartridge: db 13,"CARTRIDGE ",0
t_pages: db " PAGES ",0
t_map:   db 13,"TURNED MAP, SCRAMBLER ",0
t_rom:   db 13,"SECOND ROM ",0
t_at_top: db ", AT C000 ",0
t_disk:  db ", DISK ",0
t_there: db "THERE",0
t_none:  db "NONE",0
t_loops: db 13,"LOOPS ",0
t_sound: db ", SOUND ",0
t_no_chip: db "OF THE SPEAKER",0
t_done:  db 13,"DONE",0

wanted_all: db $3F,$3F,$3F,$3F,$3F,$3F,$3F,$3F,$EF,$EF        ; (no key of theirs is bit 4)

        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_ay.asm"

        org $2000
        db "VITRINE'S OWN SECOND ROM"
        org $3000
        ds 256,0
        include "../common/font.asm"
