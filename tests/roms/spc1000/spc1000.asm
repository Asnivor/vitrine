; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Samsung SPC-1000. It draws what it finds:
;   the RAM, all 64K, tested without using any of it; the switch between ROM and RAM; the video RAM; the VDP unit
;   every mode of the MC6847, a sixth of a second in all, and four of the TMS9918's if it is there
;   the AY-3-8910's registers, and its tones, noise and envelope
;   how often a loop goes round between two field interrupts: the processor's speed
;   the keyboard's ten lines and the joystick, bit 0 to 7, 1 = pressed, each kept once it has been seen
        cpu z80
VARS    equ $F000
REPORT  equ $F100
STACK   equ $EFF0
KEYLINES equ 11                 ; the joystick is the last
AYPORTS equ $80                 ; port A in, B out
FIELD   equ 1                   ; ticks

ROMRAM  equ $A000               ; any access turns the switch over
MODE    equ $2000
VCHARS  equ $0000
VATTRS  equ $0800
VOWN    equ $1000
VDPDATA equ $C800
VDPCTRL equ $C801
LOWTEST equ $3000               ; where the RAM test runs while it tests the rest

        org $0000
        di
        im 1
        jp start

        org $0038
        include "../common/z80_tick.asm"

; ---- memory, before there is a stack. The ROM is read, twice over, or the RAM is; writes always go to the RAM. ----
start:
        ld hl,0                 ; this half of the ROM under itself, so that it goes on once the ROM is out
        ld de,0
        ld bc,$4000
        ldir
        ld hl,ram_test
        ld de,LOWTEST
        ld bc,ram_test_end-ram_test
        ldir
        ld bc,ROMRAM
        in a,(c)                ; the RAM
        ld d,$40
        ld c,$C0
        ld ix,.upper
        jp LOWTEST
.upper: ld a,e
        ex af,af'
        ld bc,ROMRAM
        in a,(c)                ; the ROM
        ld hl,high
        ld de,high+$8000
        ld bc,high_end-high
        ldir
        jp high+$8000
lower:  ld a,e                  ; the ROM again
        rlca
        ld e,a
        ex af,af'
        or e                    ; bit 0: a fault above $4000, bit 1: below
        ex af,af'
        ld hl,0
        ld de,0
        ld bc,$4000
        ldir
        ld bc,ROMRAM
        in a,(c)                ; and the RAM from now on
        ld sp,STACK
        ex af,af'
        ld (FAULTS),a
        ld hl,REPORT
        ld (RPTR),hl

; ---- the video RAM, behind ports ----
        ld d,$00
        ld e,$18
        call port_test
        ld a,2
        jr z,.video
        ld a,3
.video: push af                 ; bit 0: a fault
        ei

; ---- the MC6847's modes ----
        ld bc,VCHARS            ; characters, and all sixteen attributes, a row each
.text:  ld a,c
        out (c),a
        inc c
        jr nz,.text
        inc b
        bit 1,b
        jr z,.text
        ld bc,VATTRS
.attr:  ld a,c
        rlca
        rlca
        rlca
        and 7
        bit 0,b
        jr z,.low
        or 8
.low:   out (c),a
        inc c
        jr nz,.attr
        inc b
        bit 1,b
        jr z,.attr
        call own_letters
        xor a
        call show
        ld a,$80                ; the other colours
        call show
        ld bc,$0000             ; a picture out of the addresses
.fill:  ld a,b
        rlca
        rlca
        rlca
        xor c
        out (c),a
        inc c
        jr nz,.fill
        inc b
        ld a,b
        cp $18
        jr nz,.fill
        ld e,$08                ; GM1 is bit 1, GM0 bit 2, the colours bit 7
.modes: ld a,e
        call show
        ld a,e
        xor $80
        ld e,a
        jp m,.same              ; the flags are the XOR's
        inc e
        inc e
.same:  bit 4,e
        jr z,.modes

; ---- the screen for the results ----
        call clear
        xor a
        ld bc,MODE
        out (c),a
        call own_letters
        ld hl,VCHARS
        ld (CURSOR),hl
        ld hl,t_title
        call print
        ld hl,t_ram
        call print
        ld a,(FAULTS)
        or a
        call verdict
        ld hl,t_switch
        call print
        call rom_switch
        call verdict
        ld hl,t_video
        call print
        pop af
        bit 0,a
        call verdict
        ld hl,t_vdp
        call print
        call vdp
        ld hl,t_ay
        call print
        call ay_check
        call verdict
        ld hl,t_loops
        call print
        call count_loops
        ld hl,t_own             ; and a line in our own letters
        call print
        ld bc,VATTRS+6*32
        ld a,8
.own:   out (c),a
        inc c
        jr nz,.own
        ld hl,ay_song
        call ay_play
keys:   halt
        call keys_look
        jr keys

; A's mode for three fields
show:   ld bc,MODE
        out (c),a
        ld b,3
        jp wait

clear:  ld bc,$0000
.next:  xor a
        bit 3,b
        jr nz,.put
        ld a,32
.put:   out (c),a
        inc c
        jr nz,.next
        inc b
        bit 4,b
        jr z,.next
        ret

; our letters as patterns of the program's own, for the characters 32 to 95
own_letters:
        ld hl,font
        ld bc,VOWN+32*16
.glyph: ld a,c
        and $0F
        cp 8
        ld a,0
        jr nc,.put              ; sixteen bytes each, of which twelve show
        ld a,(hl)
        inc hl
.put:   out (c),a
        inc bc
        ld a,b
        cp (VOWN+96*16)/256
        jr nz,.glyph
        ret

; The ROM stands at $0000 and $8000, and where it was the RAM comes back.
rom_switch:                     ; Z: good
        di
        ld a,$5A
        ld ($C000),a
        ld bc,ROMRAM
        in a,(c)
        ld a,($C000)
        ld d,a
        ld a,($4000)
        ld e,a
        out (c),a               ; writing turns it over too
        ld a,($C000)
        ei
        cp $5A
        ret nz
        ld a,d
        cp e
        ret nz
        cp $01                  ; the first byte of `high`
        ret

; ---- the VDP unit ----
vdp:    ld de,$4000             ; for writing, address 0
        call vdp_address
        ld bc,VDPDATA
        ld a,$A6
        out (c),a
        ld de,$0000
        call vdp_address
        ld bc,VDPDATA
        ex (sp),hl
        ex (sp),hl
        in a,(c)
        cp $A6
        ld hl,t_none
        jp nz,print
        ld hl,vdp_off
        call vdp_registers
        ld de,$4000             ; 16K, tested as the rest is
        call vdp_address
        ld hl,$0000
.fill:  call .mixed
        ld bc,VDPDATA
        out (c),a
        inc hl
        bit 6,h
        jr z,.fill
        ld de,$0000
        call vdp_address
        ld hl,$0000
        ld d,0
.check: call .mixed
        ld bc,VDPDATA
        in e,(c)
        cp e
        jr z,.good
        ld d,1
.good:  inc hl
        bit 6,h
        jr z,.check
        ld a,d
        or a
        call verdict
        ld de,$4100             ; our letters over the first patterns
        call vdp_address
        ld hl,font
        ld de,512
        ld bc,VDPDATA
.font:  ld a,(hl)
        out (c),a
        inc hl
        dec de
        ld a,d
        or e
        jr nz,.font
        ld hl,vdp_graphics1
        call .show
        ld hl,vdp_text
        call .show
        ld hl,vdp_graphics2
        call .show
        ld hl,vdp_multicolour
        call .show
        ld hl,vdp_off
        jr vdp_registers
.show:  call vdp_registers
        ld b,4
        jp wait
.mixed: ld a,h
        rlca
        rlca
        rlca
        xor l
        ret

vdp_address:                    ; DE, with bit 14 set to write there
        ld bc,VDPCTRL
        out (c),e
        out (c),d
        ret
vdp_registers:                  ; eight from HL
        ld d,$80
        ld bc,VDPCTRL
.next:  ld a,(hl)
        inc hl
        out (c),a
        out (c),d
        inc d
        bit 3,d
        jr z,.next
        ret
vdp_off:        db $00,$80,$06,$80,$00,$36,$07,$F1
vdp_graphics1:  db $00,$C2,$06,$80,$00,$36,$07,$F4
vdp_text:       db $00,$D0,$06,$80,$00,$36,$07,$1B
vdp_graphics2:  db $02,$C2,$0E,$FF,$03,$76,$03,$0E
vdp_multicolour: db $00,$C9,$06,$80,$00,$36,$07,$05

; ---- what the common parts want ----
putscr: push bc
        ld bc,(CURSOR)
        cp 13
        jr z,.line
        out (c),a
        inc bc
.done:  ld (CURSOR),bc
        pop bc
        ret
.line:  ld a,c
        and $E0
        add a,32
        ld c,a
        jr nc,.done
        inc b
        jr .done

at_line:                        ; line 8 for the first two, and so on: a pair every line, the text after them
        push bc
        ld a,c
        and $FE
        rlca
        rlca
        rlca
        rlca
        ld l,a
        ld h,1
        bit 0,c
        jr z,.left
        ld a,l
        or 12
        ld l,a
.left:  ld (CURSOR),hl
        pop bc
        ret

read_line:
        push bc
        ld a,c
        cp 10
        jr z,.stick
        ld b,$80
        in a,(c)
        jr .down
.stick: push de
        ld e,14
        call ay_read
        pop de
        or $E0
.down:  cpl
        pop bc
        ret

ay_write:
        push bc
        ld bc,$4000
        out (c),e
        inc c
        out (c),a
        pop bc
        ret
ay_read:
        push bc
        ld bc,$4000
        out (c),e
        inc c
        in a,(c)
        pop bc
        ret

        include "../common/z80_port_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_wait.asm"
        include "../common/z80_ay.asm"

key_wanted: db $56,$FF,$FD,$FD,$FC,$F6,$FE,$FE,$FE,$FF,$1F

t_title: db "VITRINE TEST ROM - SPC-1000",13,0
t_ram:  db "RAM 64K ",0
t_switch: db "  ROM SWITCH ",0
t_video: db 13,"VIDEO RAM ",0
t_vdp:  db 13,"VDP UNIT ",0
t_none: db "NOT THERE",0
t_ay:   db 13,"AY REGISTERS ",0
t_loops: db 13,"LOOPS A FIELD ",0
t_own:  db 13,"OUR OWN LETTERS 0123456789",0

        include "../common/font.asm"

; ---- from here on the ROM is also at $C000: what tests the RAM below ----
        org $4000
high:   ld bc,ROMRAM            ; its first byte is $01
        in a,(c)                ; the RAM, where this has been copied
        ld d,$00
        ld c,$40
        ld ix,high_back+$8000
        include "../common/z80_ram_test.asm"
high_back:
        ld bc,ROMRAM
        in a,(c)                ; the ROM
        jp lower
high_end:
