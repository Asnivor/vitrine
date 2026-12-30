; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; For the test ROMs of Z80 machines with a TMS9918A or one of its family: its memory, a picture with the sixteen colours
; and sprites, each of its modes, and `putscr` and `at_line` for z80_report.asm. The status is read here and nowhere else
; but in the interrupt's routine, vdp_tick, which is for vdp_interrupts alone.
; The ROM has: vdp_write, vdp_read, vdp_command and vdp_status (z80_vdp_ports.asm, unless the chip isn't at ports,)
; which change only A; VARS, whose bytes 8 to 15 are used here; KEYROW, the first of the rows that
; show the keyboard, three of its lines in each; KEYLINES; z80_report.asm and font.asm.
NAMES   equ $1800               ; in the picture's memory
SPRITES equ $1B00
COLOURS equ $2000
VDP_SEEN equ VARS+8             ; every bit the status has had
VDP_MODE equ VARS+9

; writes and reads all 16K; Z if it is good
vdp_memory:
        call vdp_status
        ld hl,vdp_registers     ; the picture off meanwhile
        ld b,16
.register:
        ld a,(hl)
        call vdp_command
        inc hl
        djnz .register
        ld hl,$4000
        call vdp_address
        ld hl,0
.fill:  ld a,l
        xor h
        call vdp_write
        inc hl
        ld a,h
        cp $40
        jr nz,.fill
        ld hl,0
        call vdp_address
        ld c,0
.check: call vdp_read
        xor l
        xor h
        jr z,.same
        ld c,1
.same:  inc hl
        ld a,h
        cp $40
        jr nz,.check
        ld a,c
        or a
        ret

; an empty picture with the colours on its last row, and the sprites
vdp_screen:
        ld hl,$4000
        call vdp_address
        ld bc,$4000
.clear: xor a
        call vdp_write
        dec bc
        ld a,b
        or c
        jr nz,.clear
        ld (VDP_SEEN),a
        ld hl,0
        ld (CURSOR),hl
        ld hl,$4000+NAMES       ; spaces
        call vdp_address
        ld bc,$0300
.space: ld a,32
        call vdp_write
        dec bc
        ld a,b
        or c
        jr nz,.space
        ld hl,$4000+font_first*8
        call vdp_address
        ld hl,font
        ld bc,font_count*8
        call vdp_copy
        ld c,0                  ; a block for each colour: $80, $88 to $F8
.block: ld l,c                  ; its pattern is at $0400 + colour * 64
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        ld a,h
        add a,$44
        ld h,a
        call vdp_address
        ld b,8
.line:  ld a,$F0
        call vdp_write
        djnz .line
        inc c
        ld a,c
        cp 16
        jr nz,.block
        ld hl,$4000+COLOURS
        call vdp_address
        ld b,16
.white: ld a,$F4
        call vdp_write
        djnz .white
        ld b,16
        ld c,$0F
.pair:  ld a,c                  ; colour n on the left, 15 - n on the right
        call vdp_write
        add a,$0F
        ld c,a
        ex (sp),hl
        ex (sp),hl
        djnz .pair
        ld hl,$4000+NAMES+23*32+8
        call vdp_address
        ld a,$80
.colour:
        call vdp_write
        add a,8
        jr nz,.colour
        ld hl,$4000+SPRITES
        call vdp_address
        ld hl,vdp_sprites
        ld bc,vdp_sprites_end-vdp_sprites
        call vdp_copy
        ld a,$C0                ; the picture on, without its interrupt

; A to register 1
vdp_control:
        call vdp_command
        ld a,$81
        call vdp_command
        ret

; the other modes for a moment: text, blocks of colour, and the one with two colours a line, with bigger sprites
vdp_modes:
        ld hl,.table
        ld c,4
.next:  ld a,(hl)
        inc hl
        call vdp_command
        ld a,$80
        call vdp_command
        ld a,(hl)
        inc hl
        call vdp_control
        ld b,8
        call vdp_wait
        dec c
        jr nz,.next
        ret
.table: db 0,$D0, 0,$C8, 2,$C3, 0,$C0

; B frames, by the status
vdp_wait:
        call vdp_frame
        djnz vdp_wait
        ret
vdp_frame:
        push hl
        ld hl,VDP_SEEN
.next:  call vdp_status
        ld l,a
        ld a,(VDP_SEEN)
        or l
        ld (VDP_SEEN),a
        bit 7,l
        jr z,.next
        pop hl
        ret

; Counts, between two frames, a loop of 60 T-states and any waits; prints it with the status's bits
vdp_loops:
        call vdp_frame
        call vdp_frame
        ld de,0
.loop:  inc de
        call vdp_status
        rlca
        jr nc,.loop
        ex de,hl
        call hex16
        ld a,' '
        call putc
        ld a,(VDP_SEEN)
        jp hex

; The ROM's interrupt has vdp_tick for its routine: how many come in 32 frames of the picture's own, and all they saw
vdp_interrupts:
        call vdp_frame
        xor a
        ld (TICKS),a
        ld a,$E0
        call vdp_control
        ei
        ld hl,TICKS
        ld de,0
.wait:  ld a,(hl)
        cp 32
        jr nc,.done
        inc de
        ld a,d
        cp $E0
        jr c,.wait
.done:  di
        ld a,$C0
        call vdp_control
        ld a,(hl)
        jp hex

vdp_tick:
        push af
        push hl
        call vdp_status
        ld hl,VDP_SEEN
        or (hl)
        ld (hl),a
        ld hl,TICKS
        inc (hl)
        pop hl
        pop af
        ei
        ret

; HL to the chip, with $4000 to write there
vdp_address:
        ld a,l
        call vdp_command
        ld a,h
        call vdp_command
        ret

vdp_copy:
        ld a,(hl)
        call vdp_write
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,vdp_copy
        ret

; A at the cursor; 13 goes to the next line
putscr: push hl
        ld hl,(CURSOR)
        cp 13
        jr z,.new
        push af
        push hl
        ld a,h
        add a,$40+hi(NAMES)
        ld h,a
        call vdp_address
        pop hl
        pop af
        call vdp_write
        inc hl
        ld (CURSOR),hl
        pop hl
        ret
.new:   ld a,l
        and $E0
        add a,32
        ld l,a
        jr nc,.same
        inc h
.same:  ld (CURSOR),hl
        pop hl
        ret

at_line:
        ld a,c
        ld hl,KEYROW*32
        ld de,32
        cp KEYLINES
        jr z,.last
.row:   sub 3
        jr c,.column
        add hl,de
        jr .row
.column:
        add a,3
        ld e,a                  ; nine places each
        add a,a
        add a,a
        add a,a
        add a,e
        ld e,a
        add hl,de
.put:   ld (CURSOR),hl
        ret
.last:  ld hl,(KEYROW+(KEYLINES+2)/3)*32
        jr .put

vdp_registers:
        db $00,$80, $80,$81, hi(NAMES)/4,$82, $80,$83
        db $00,$84, $36,$85, $00,$86, $F4,$87

; five on one line, of which the first two touch, and the end
vdp_sprites: db 175,40,'A',8, 175,43,'B',10, 175,80,'C',11, 175,120,'D',2, 175,160,'E',13, 208
vdp_sprites_end:
