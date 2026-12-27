; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Memotech MTX, in the place of its 8K of operating system; the bytes behind it stand for the
; ROMs that share the 8K above it. It tests the RAM, block by block, and the map without ROMs; the picture's memory; shows
; the sixteen colours, sprites and each of the picture's modes; counts loops in a frame and the CTC's interrupts; asks the
; RS128's serial chip, the disk system's controller and the Silicon Disc whether they are there; sends a line to a printer;
; plays the sound chip; and shows every key and stick. Where there is an 80-column board, that has the last word.
        cpu z80
PAGE    equ $00                 ; the memory map; read: the printer's strobe
VIDEO   equ $01
VIDEOC  equ $02
STROBE  equ $03                 ; read: the sound chip takes its byte
PRINTER equ $04
KEYS    equ $05
SOUND   equ $06
CTC     equ $08
CTC_PICTURE equ CTC             ; the channel that the picture's interrupt triggers
CTC_TIMER equ CTC+1
CTC_SLOW equ CTC+1
CTC_COUNTER equ CTC+2
DART    equ $0C
SDX     equ $10
FDX     equ $40
SILICON equ $50
BOARD80 equ $30
VARS    equ $C000
TIMES   equ VARS+12
REPORT  equ $C100
VECTORS equ $F000
LOW_CODE equ $F100
STACK   equ $FF00
KEYROW  equ 16
KEYLINES equ 16

        org 0
        di
        xor a
        out (PAGE),a
        ld d,$C0
        ld c,$40
        ld ix,.done
        jp ram_test
.done:  ld sp,STACK
        ld a,e
        push af
        ld hl,REPORT
        ld (RPTR),hl
        call sn_quiet
        call vdp_memory
        push af
        call vdp_screen
        ld hl,t_title
        call print
        pop bc
        pop af
        push bc
        or a
        call verdict
        call blocks
        ld hl,t_roms            ; what the eight ROMs begin with
        call print
        ld b,0
.rom:   ld a,b
        rlca
        rlca
        rlca
        rlca
        out (PAGE),a
        ld a,($2000)
        call hex
        inc b
        ld a,b
        cp 8
        jr nz,.rom
        xor a
        out (PAGE),a
        ld hl,t_video
        call print
        pop af
        call verdict
        call vdp_modes
        ld hl,t_loops
        call print
        call vdp_loops
        ld hl,t_interrupts
        call print
        call ctc_interrupts
        ld hl,t_counters
        call print
        call ctc_counters

        ld hl,t_serial
        call print
        call serial
        ld hl,t_disk
        call print
        call disk
        ld hl,t_silicon
        call print
        call silicon

        ld hl,t_paper
.paper: ld a,(hl)
        inc hl
        or a
        jr z,.printed
        out (PRINTER),a
        in a,(PAGE)
        in a,(PRINTER)
        jr .paper
.printed:
        ld hl,t_printer
        call print
        in a,(PRINTER)
        call hex
        ld hl,t_country
        call print
        in a,(KEYS+1)
        call hex
        ld hl,t_sound
        call print
        call sn_play
        call board80
        ld hl,t_done
        call print
.keys:  call keys_look
        jr .keys

; ---- the memory ----
; Two blocks of 16K at a time come to $8000 and $4000, block 1 first. Each keeps its own number if it is really there.
blocks: ld hl,t_blocks
        call print
        ld b,31
.mark:  call block
        ld (hl),b
        djnz .mark
        ld b,1
.count: call block
        ld a,(hl)
        cp b
        jr nz,.counted
        inc b
        ld a,b
        cp 32
        jr nz,.count
.counted:
        ld a,b                  ; with block 0, which is always at $C000
        call hex
        ld a,' '
        call putc
        ld c,b
        ld b,1
.test:  push bc
        call block
        ld d,h
        ld c,$40
        ld ix,.tested
        jp ram_test
.tested:
        pop bc
        ld a,e
        or a
        jr nz,.bad
        inc b
        ld a,b
        cp c
        jr nz,.test
        xor a
.bad:   push af
        push bc
        xor a
        out (PAGE),a
        pop bc
        pop af
        call verdict
        ld a,b
        cp 4
        ret c
        ld hl,t_cpm             ; with bit 7, block 3 is at 0
        call print
        ld b,3
        call block
        ld (hl),$A5
        ld hl,.code
        ld de,LOW_CODE
        ld bc,.end-.code
        ldir
        call LOW_CODE
        cp $A5
        jp verdict
.code:  ld a,$80
        out (PAGE),a
        ld a,(0)
        ld b,a
        xor a
        out (PAGE),a
        ld a,b
        ret
.end:

; block B's address to HL
block:  ld a,b
        dec a
        srl a
        out (PAGE),a
        ld hl,$8000
        ret nc
        ld h,$40
        ret

; ---- what may be there ----
; the RS128's Z80 DART: both channels' first status, and the vector, which is written in one and read in the other
serial: in a,(DART+1)
        inc a
        jr z,.none
        dec a
        call hex
        ld a,2
        out (DART+3),a
        ld a,$A8
        out (DART+3),a
        ld a,2
        out (DART+3),a
        in a,(DART+3)
        jp hex
.none:  ld hl,t_none
        jp print

disk:   in a,(SDX+4)
        ld c,SDX
        inc a
        jr nz,.there
        in a,(FDX+4)
        ld c,FDX
        inc a
        ld hl,t_none
        jp z,print
        ld a,$04
        out (FDX+4),a
        jr .test
.there: xor a
        out (SDX+4),a
.test:  push bc
        ld a,c
        call hex
        ld a,' '
        call putc
        pop bc
        jp wd_test

silicon:
        ld a,$34                ; a sector of 128 bytes
        out (SILICON),a
        xor a
        out (SILICON+1),a
        in a,(SILICON)
        cp $34
        ld hl,t_none
        jp nz,print
        ld b,128
.write: ld a,b
        xor $C3
        out (SILICON+3),a
        djnz .write
        ld a,$34
        out (SILICON),a
        ld bc,$8000
.read:  in a,(SILICON+3)
        xor $C3
        cp b
        jr z,.good
        ld c,1
.good:  djnz .read
        ld a,c
        or a
        jp verdict

; ---- the 80-column board: its two memories, then a text of ours with every colour ----
board80:
        ld a,14
        out (BOARD80+8),a
        ld a,$12
        out (BOARD80+9),a
        in a,(BOARD80+9)
        cp $12
        ret nz
        ld hl,t_board
        call print
        ld hl,.registers
        ld bc,16*256
.register:
        ld a,c
        out (BOARD80+8),a
        ld a,(hl)
        out (BOARD80+9),a
        inc hl
        inc c
        djnz .register
        ld de,0
.fill:  ld a,e
        xor d
        ld c,a
        cpl
        ld b,a
        call .put
        inc de
        bit 3,d
        jr z,.fill
        ld de,0
        ld l,0
.check: call .get
        ld a,e
        xor d
        cp c
        jr nz,.bad
        cpl
        cp b
        jr z,.good
.bad:   ld l,1
.good:  inc de
        bit 3,d
        jr z,.check
        ld a,l
        or a
        call verdict
        ld de,0                 ; a page of letters, whose colours change with the column
.page:  ld a,e
        and 63
        add a,32
        ld c,a
        ld a,e
        and $3F
        ld b,a
        call .put
        inc de
        bit 3,d
        jr z,.page
        ld hl,t_title           ; the title in white on black
        ld de,0
        ld b,7
.title: ld a,(hl)
        inc hl
        cp 32
        ret c
        ld c,a
        call .put
        inc de
        jr .title
; C and its attribute B at DE
.put:   ld a,c
        out (BOARD80+2),a
        ld a,b
        out (BOARD80+3),a
        ld a,d
        or $E0
        out (BOARD80+1),a
        ld a,e
        out (BOARD80),a
        ret
.get:   ld a,d
        out (BOARD80+1),a
        ld a,e
        out (BOARD80),a
        in a,(BOARD80+2)
        ld c,a
        in a,(BOARD80+3)
        ld b,a
        ret
.registers: db 119,80,92,8,30,2,24,27,0,9,$60,9,0,0,1,64

pause:  ld b,8
        jp vdp_wait

sn_write:
        out (SOUND),a
        push af
        in a,(STROBE)
        ld a,(hl)               ; the chip takes it within 32 clocks
        ld a,(hl)
        pop af
        ret

; each row has eight columns at one port and two at the next
read_line:
        ld a,c
        srl a
        push bc
        ld b,a
        inc b
        ld a,$7F
.row:   rlca
        djnz .row
        pop bc
        out (KEYS),a
        bit 0,c
        jr nz,.two
        in a,(KEYS)
        cpl
        ret
.two:   in a,(KEYS+1)
        cpl
        and 3
        ret

key_wanted: db $FF,$03,$FF,$03,$FF,$03,$FF,$03,$FF,$02,$FF,$02,$FF,$02,$FF,$03

t_title: db "VITRINE TEST ROM - MTX",13,13,"RAM ",0
t_blocks: db 13,"BLOCKS ",0
t_cpm:  db ", ROMS OUT ",0
t_roms: db 13,"ROMS ",0
t_video: db 13,"PICTURE MEMORY ",0
t_loops: db 13,"LOOPS IN A FRAME ",0
t_interrupts: db 13,"INTERRUPTS IN 32 FRAMES ",0
t_counters: db 13,"CTC COUNTERS ",0
t_serial: db 13,"SERIAL ",0
t_disk: db ", DISK ",0
t_silicon: db 13,"SILICON DISC ",0
t_printer: db 13,"PRINTER ",0
t_country: db ", COUNTRY ",0
t_board: db ", BOARD ",0
t_none: db "NONE",0
t_sound: db 13,"SOUND ",0
t_done: db ", DONE",13,0
t_paper: db "VITRINE",13,10,0

        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_vdp_ports.asm"
        include "../common/z80_vdp.asm"
        include "../common/z80_ctc_vdp.asm"
        include "../common/z80_sn76489.asm"
        include "../common/z80_wd.asm"
        include "../common/font.asm"

; the other ROMs, which are never run
        align $2000
        db $B0
        align $4000
        db $B1
        align $6000
        db $B4
        align $8000
        db $B5
        ds $1FFF
