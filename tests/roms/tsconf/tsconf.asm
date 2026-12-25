; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the ZX Evolution with the TS-Configuration: 64K, four pages with a mark in each. The
; machine starts in the first, where the program is. It writes what it finds on the screen and, as characters, in RAM
; at LOG:
;   the RAM; the registers that can be read; the 256 pages of RAM; the pages of the ROM, as they are and as BASIC's
;   mapping picks them; the pages that port $7FFD chooses with each use of its upper bits, and its lock; the loops from
;   one interrupt to the next at 3.5, 7 and 14 MHz, and that with the cache; what the DMA makes of four bytes by each of
;   its tasks; the interrupts of lines in a frame, and of the DMA; the clock's date and what it calls itself; and the disk
;   controller's track register, with its ports on and off.
; Then each press of keys, as the half-rows (in bits 0-7) and the lines (0-4) that go low and as the PC keyboard's own
; codes. The space bar goes on to three pictures: 16 colours with tiles and sprites, 256 colours, and text.
        cpu z80
LOG     equ $B800               ; everything printed
VARS    equ $BE00
FRAMES  equ VARS                ; frame interrupts so far
CURX    equ VARS+2
CURY    equ VARS+3
LOGP    equ VARS+4
SEEN    equ VARS+6              ; interrupts of lines
DONES   equ VARS+8              ; and of the DMA
LAST    equ VARS+10             ; the keys that were down, as printed
STACK   equ VARS
VECTORS equ $BC                 ; high byte
HIGH    equ $9000               ; code that runs in RAM
MARK    equ $3FF0               ; in each page of the ROM
MAPPED  equ $C000               ; where the palette, the sprites and the registers are for a while

; the registers' numbers
VCONF   equ $00
VPAGE   equ $01
GXL     equ $02
GYL     equ $04
TSCONF  equ $06
PALSEL  equ $07
BORDER  equ $0F
PAGE0   equ $10
PAGE3   equ $13
FMADDR  equ $15
TMPAGE  equ $16
T0PAGE  equ $17
T1PAGE  equ $18
SGPAGE  equ $19
SRCL    equ $1A
SYSCONF equ $20
MEMCONF equ $21
HSINT   equ $22
DMALEN  equ $26
DMACTL  equ $27
DMANUM  equ $28
FDDVIRT equ $29
INTMASK equ $2A
T0X     equ $40

        org $0000
        di
        jp begin

        org $0038
frame:  push hl
        ld hl,(FRAMES)
        inc hl
        ld (FRAMES),hl
        pop hl
        ei
        ret
line:   push hl
        ld hl,(SEEN)
        inc hl
        ld (SEEN),hl
        pop hl
        ei
        ret
done:   push hl
        ld hl,(DONES)
        inc hl
        ld (DONES),hl
        pop hl
        ei
        ret

        org $0080
        include "../common/zx48_start.asm"
        ld hl,ramcode
        ld de,HIGH
        ld bc,ramcode_end-ramcode
        ldir

        ld hl,t_regs
        call print
        ld b,VCONF
        call readreg
        ld b,PAGE3-1
        call readreg
        ld b,PAGE3
        call readreg
        ld b,DMACTL
        call readreg

        ld hl,t_4m
        call print
        call pages
        call verdict
        ld hl,t_roms
        call print
        ld a,0*16+4
        call rompage
        ld a,1*16+4
        call rompage
        ld a,2*16+4
        call rompage
        ld a,3*16+4
        call rompage
        ld a,0*16+0             ; 128 BASIC
        call rompage
        ld a,0*16+1             ; 48 BASIC
        call rompage

        ld hl,t_loops
        call print
        ei
        xor a
        call speed
        ld a,1
        call speed
        ld a,2
        call speed
        ld a,2+4                ; the cache
        call speed
        di
        ld hl,r_slow
        call regs

; ---- the DMA ----
        ld hl,t_dma
        call print
        ld a,$01                ; copies
        call task
        ld a,$04                ; fills
        call task
        ld a,$81                ; leaves out the 0s
        call task
        ld a,$06                ; adds
        call task
        ld a,$46                ; to the most that a pixel can be
        call task
        ld a,$4E                ; pixels of eight bits
        call task
        ld hl,r_busy
        call regs
        ld b,DMACTL
        call readreg
.busy:  in a,(c)
        rlca
        jr c,.busy
        ld hl,r_page0
        call regs

; ---- the interrupts ----
        ld hl,t_ints
        call print
        ld hl,frame
        ld (VECTORS*256+$FF),hl
        ld hl,line
        ld (VECTORS*256+$FD),hl
        ld hl,done
        ld (VECTORS*256+$FB),hl
        ld a,VECTORS
        ld i,a
        im 2
        ld hl,r_ints
        call regs
        ei
        call next
        ld de,(SEEN)
        call next
        ld hl,(SEEN)
        di
        or a
        sbc hl,de
        call hexword
        ld a,' '
        call putc
        ld hl,r_dmaint
        call regs
        ei
        ld b,0
.wait:  djnz .wait
        di
        ld a,(DONES)
        call hex
        ld hl,r_frames
        call regs
        im 1

; ---- the clock ----
        ld hl,t_clock
        call print
        ld a,$80
        ld bc,$EFF7
        out (c),a
        ld a,9
        call readclock
        ld a,8
        call readclock
        ld a,7
        call readclock
        ld a,$F0
        ld h,0                  ; the last sixteen registers are its version
        call writeclock
        ld l,$F0
.name:  ld a,l
        call getclock
        or a
        jr z,.named
        and $DF                 ; the font has capitals only
        call putc
        inc l
        jr .name
.named:

; ---- the disk controller ----
        ld hl,t_disk
        call print
        ld hl,r_diskon
        call regs
        ld a,$1C
        out ($FF),a             ; out of its reset
        ld a,$D0
        out ($1F),a
        ex (sp),hl
        ex (sp),hl
        ld a,$2D
        out ($3F),a
        ex (sp),hl
        ex (sp),hl
        in a,($3F)
        call hex
        ld hl,r_diskoff
        call regs
        in a,($3F)
        call hex

; ---- port $7FFD, whose lock stays ----
        ld hl,t_paging
        call print
        ld a,$04                ; every bit counts
        ld de,$7FC7
        call paging
        ld a,$44                ; as on a 128
        ld de,$7FC7
        call paging
        ld a,$84                ; by the address: long
        ld de,$7FC7
        call paging
        ld a,$84                ; and short
        ld de,$5FC7
        call paging
        ld a,$C4                ; a megabyte, without a lock
        ld de,$7FE7
        call paging
        ld a,$04
        ld de,$7F21             ; the lock
        call paging
        ld a,$04
        ld de,$7F02
        call paging
        ld hl,r_page0
        call regs

; ---- a sound: a tone, and the DAC in the loop below ----
        ld hl,s_tone
.tone:  ld a,(hl)
        inc hl
        inc a
        jr z,.keys
        dec a
        ld bc,$FFFD
        out (c),a
        ld a,(hl)
        inc hl
        ld b,$BF
        out (c),a
        jr .tone

; ---- the keys ----
.keys:  ld hl,t_keys
        call print
        ld a,$F0
        ld h,2                  ; and now the keyboard's codes
        call writeclock
        ei
keys:   halt
        ld a,(FRAMES)
        rlca
        rlca
        rlca
        out ($FB),a
        call codes
        call pressed
        ld hl,(LAST)
        or a
        sbc hl,de
        jr z,keys
        ld (LAST),de
        ld a,d
        or e
        jr z,keys               ; let go
        push de
        ld a,'='
        call putc
        ex de,hl
        call hexword
        ld a,' '
        call putc
        pop de
        ld a,d
        cp $80
        jr nz,keys
        dec e
        jr nz,keys
        jp pictures             ; the space bar

; What the PC's keyboard has sent
codes:  ld a,$F0
        call getclock
        or a
        ret z
        call hex
        jr codes

; D: the half-rows with a line low; E: those lines
pressed:
        ld de,0
        ld bc,$FEFE
.row:   in a,(c)
        cpl
        and $1F
        jr z,.next
        or e
        ld e,a
        ld a,b
        cpl
        or d
        ld d,a
.next:  rlc b
        jr c,.row
        ret

; ---- registers ----
; HL's pairs of a register and what goes in it, up to $FF
regs:   ld a,(hl)
        inc hl
        inc a
        ret z
        dec a
        ld b,a
        ld a,(hl)
        inc hl
        ld c,$AF
        out (c),a
        jr regs
readreg:
        ld c,$AF
        in a,(c)
        push bc
        call hex
        ld a,' '
        call putc
        pop bc
        ret

; Every page of RAM at $C000, downwards, so that one that is another's twin ends with the wrong number.
pages:  ld bc,PAGE3*256+$AF
        ld e,$FF
.write: out (c),e
        ld a,e
        ld ($FFF0),a
        dec e
        ld a,e
        inc a
        jr nz,.write
        ld d,0
.read:  out (c),e
        ld a,($FFF0)
        xor e
        or d
        ld d,a
        dec e
        ld a,e
        inc a
        jr nz,.read
        xor a
        out (c),a
        ld a,d
        ret

; The mark of the page at $0000 with page A/16 there and the low half of A in MemConfig
rompage:
        call HIGH+mark-ramcode
        call hex
        ld a,' '
        jp putc

speed:  ld bc,SYSCONF*256+$AF
        out (c),a
        call HIGH+count_code-ramcode
        xor a
        ld bc,SYSCONF*256+$AF
        out (c),a
        call hexword
        ld a,' '
        jp putc

; Page 8 has two pairs of words; the task A works on them, and what comes of it is printed.
task:   push af
        ld hl,r_task
        call regs
        ld hl,d_words
        ld de,$C000
        ld bc,8
        ldir
        pop af
        ld bc,DMACTL*256+$AF
        out (c),a
.busy:  in a,(c)
        rlca
        jr c,.busy
        ld hl,$C004
        ld b,4
.show:  ld a,(hl)
        inc hl
        call hex
        djnz .show
        ld a,' '
        jp putc

; Until the next frame interrupt
next:   ld a,(FRAMES)
        ld b,a
.same:  ld a,(FRAMES)
        cp b
        jr z,.same
        ret

; Port $D, $FD gets E with A in MemConfig: the page that this gives. Bit 4 of E is clear, so BASIC's ROM isn't chosen.
paging: ld bc,MEMCONF*256+$AF
        out (c),a
        ld b,d
        ld c,$FD
        out (c),e
        ld b,PAGE3
        jp readreg

; ---- the clock ----
getclock:
        ld bc,$DFF7
        out (c),a
        ld b,$BF
        in a,(c)
        ret
readclock:
        call getclock
        call hex
        ld a,' '
        jp putc
writeclock:
        ld bc,$DFF7
        out (c),a
        ld b,$BF
        out (c),h
        ret

; ---- the pictures ----
pictures:
        ld hl,r_fast
        call regs
; 16 colours: the plane's pages $10 to $13, the map in $14, the patterns in $18
        ld e,$10
.page:  call putpage
        ld hl,$C000
.bytes: ld a,h
        rlca
        rlca
        rlca
        rlca
        and $F0
        ld d,a
        ld a,l
        rrca
        rrca
        rrca
        rrca
        and $0F
        or d
        ld (hl),a
        inc hl
        ld a,h
        or a
        jr nz,.bytes
        inc e
        ld a,e
        cp $14
        jr nz,.page
; the map: tile 1 here and there in plane 0, turned and coloured by its column, and tile 2 along plane 1's diagonal
        call putpage
        ld hl,$C000
        ld de,$C001
        ld bc,$3FFF
        ld (hl),0
        ldir
        ld hl,$C000
.map:   ld a,l
        rrca
        xor h
        and 3
        jr nz,.none
        ld (hl),1
        inc l
        ld a,l
        rlca
        rlca
        rlca
        and $F0
        ld (hl),a
        dec l
.none:  inc l
        inc l
        bit 7,l
        jr z,.map
        ld a,h                  ; plane 1's, in the line's second half
        and $3F
        add a,a
        or $80
        ld l,a
        ld (hl),2
        ld l,0
        inc h
        ld a,h
        cp $E0
        jr nz,.map
; the patterns: 32 dots by 16 of a sprite from tile 1 on
        ld e,$18
        call putpage
        ld hl,$C000
        ld de,$C001
        ld bc,$3FFF
        ld (hl),0
        ldir
        ld hl,$C004
.rows:  ld b,16
        ld a,h
        and $0F
        ld c,a
.dots:  ld a,b
        dec a
        cp c
        jr c,.empty             ; a triangle
        and $0F
        ld d,a
        rlca
        rlca
        rlca
        rlca
        or d
        ld (hl),a
.empty: inc l
        djnz .dots
        inc h
        ld l,4
        ld a,h
        cp $D0
        jr nz,.rows
; the palette and the sprites, as if they were memory
        ld hl,r_maps
        call regs
        ld hl,MAPPED+$1E0       ; the last sixteen colours: greys
        ld de,0
        ld b,16
.grey:  ld (hl),e
        inc hl
        ld (hl),d
        inc hl
        push hl
        ld hl,$0842
        add hl,de
        ex de,hl
        pop hl
        djnz .grey
        ld hl,d_sprites
        ld de,MAPPED+$200
        ld bc,d_sprites_end-d_sprites
        ldir
        ld a,$02                ; and a register: the border
        ld (MAPPED+$400+BORDER),a
        ld hl,r_colours16
        call regs
        call wait
; 256 colours: each dot is its column and row by exclusive or
        ld e,$20
.many:  call putpage
        ld hl,$C000
.eight: ld a,h
        rrca
        and $1F
        ld d,a
        ld a,e
        rrca
        rrca
        rrca
        and $E0
        or d
        xor l
        ld (hl),a
        inc hl
        ld a,h
        or a
        jr nz,.eight
        inc e
        ld a,e
        cp $2A
        jr nz,.many
        ld hl,r_colours256
        call regs
        call wait
; text: the letters are in page $31, the characters and their colours in $30
        ld e,$31
        call putpage
        ld hl,font
        ld de,$C000+font_first*8
        ld bc,96*8
        ldir
        ld e,$30
        call putpage
        ld hl,$C000
.cells: ld a,l
        add a,h
        and $3F
        add a,font_first
        set 7,l
        ld (hl),l
        res 7,l
        ld (hl),a
        inc l
        bit 7,l
        jr z,.cells
        ld l,0
        inc h
        ld a,h
        cp $E4
        jr nz,.cells
        ld hl,r_text
        call regs
.stop:  halt
        jr .stop

putpage:
        ld bc,PAGE3*256+$AF
        out (c),e
        ret

; Until the keys are up and one is down
wait:   halt
        call pressed
        ld a,d
        or a
        jr nz,wait
.up:    halt
        call pressed
        ld a,d
        or a
        jr z,.up
        ret

; ---- what runs from RAM ----
ramcode:
        include "../common/zx48_count.asm"
mark:   ld e,a
        rrca
        rrca
        rrca
        rrca
        and $0F
        ld bc,PAGE0*256+$AF
        out (c),a
        ld a,e
        and $0F
        ld b,MEMCONF
        out (c),a
        ld a,(MARK)
        ld e,a
        ld a,4
        out (c),a
        xor a
        ld b,PAGE0
        out (c),a
        ld a,e
        ret
ramcode_end:

        include "../common/zx48_screen.asm"
        include "../common/z80_ram.asm"

; ---- registers and what goes in them ----
r_slow: db SYSCONF,0,$FF
r_page0: db PAGE3,0,$FF
r_task: db PAGE3,8              ; two words, from page 8's start to its fifth byte
        db SRCL,0,SRCL+1,0,SRCL+2,8,SRCL+3,4,SRCL+4,0,SRCL+5,8,DMALEN,1,DMANUM,0,$FF
r_busy: db SRCL,0,SRCL+1,0,SRCL+2,8,SRCL+3,0,SRCL+4,0,SRCL+5,9,DMALEN,255,DMANUM,3,DMACTL,1,$FF
r_ints: db HSINT,100,INTMASK,3,$FF
r_dmaint:
        db INTMASK,4,DMALEN,3,DMANUM,0,DMACTL,1,$FF
r_frames:
        db HSINT,1,INTMASK,1,$FF
r_diskon: db FDDVIRT,$80,$FF
r_diskoff: db FDDVIRT,0,$FF
r_fast: db SYSCONF,6,$FF
r_maps: db PAGE3,$38,FMADDR,$1C,$FF
r_colours16:
        db FMADDR,0,TMPAGE,$14,T0PAGE,$18,T1PAGE,$18,SGPAGE,$18
        db T0X,3,T0X+1,0,T0X+2,5,T0X+3,0,T0X+4,0,T0X+5,0,T0X+6,0,T0X+7,0
        db GXL,7,GXL+1,0,GYL,9,GYL+1,0
        db PALSEL,$4F,TSCONF,$E0,VPAGE,$10,VCONF,$81,$FF
r_colours256:
        db GXL,16,GYL,4,TSCONF,$80,PALSEL,$0F,VPAGE,$20,VCONF,$CA,$FF ; the plane over the sprites
r_text: db GXL,0,GYL,0,TSCONF,0,PALSEL,$01,VPAGE,$30,VCONF,$C3,$FF

; Y, its ninth bit with the height, "on", "last" and "turned over"; the same for X; the tile, its high bits and colours
d_sprites:
        db 20,$22,40,$06,1,$20          ; 16 lines of 32, behind the tiles
        db 40,$62,60,$86,1,$30          ; turned, and the layer's last
        db 60,$A2,80,$06,1,$60          ; between them
        db 80,$62,100,$02,1,$50
        db 100,$22,120,$06,1,$D0        ; in front
        db 230,$62,$20,$07,1,$B0        ; over the edge
d_sprites_end:

d_words: db $10,$20,$0F,$F0, $08,$F0,$33,$22

s_tone: db 0,$80,1,1,2,$C0,3,0,8,10,9,9,7,$3C,$FF

t_title: db "VITRINE TEST ROM - TS-CONF",10,10,0
t_ram:  db "RAM ",0
t_regs: db 10,"REGISTERS ",0
t_4m:   db 10,"256 PAGES ",0
t_roms: db 10,"ROM ",0
t_loops: db 10,"LOOPS A FRAME",10,0
t_dma:  db 10,"DMA",10,0
t_ints: db 10,"INTERRUPTS ",0
t_clock: db 10,"CLOCK ",0
t_disk: db 10,"DISK CONTROLLER ",0
t_paging: db 10,"PAGING ",0
t_keys: db 10,"KEYS",10,0

        org MARK
        db $E0
        org $4000+MARK
        db $E1
        org $8000+MARK
        db $E2
        org $C000+MARK
        db $E3
