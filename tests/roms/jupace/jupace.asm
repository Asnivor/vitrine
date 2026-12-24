; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Jupiter Ace: 8K in the place of both of its ROMs. It draws what it finds:
;   line 0      the title
;   line 2      user RAM (1K at $3C00) and its mirrors
;   line 3      the video RAM behind the text, tested before anything is drawn
;   line 4      how many K of RAM there are from $4000
;   line 5      loops counted between two frame interrupts: the processor's speed and the display's waits
;   line 6      the loudspeaker: a low, a middle and a high tone
;   lines 8-15  the keyboard's eight half-rows, bit 0 to 4, 1 = pressed, each key kept once it has been seen
;   lines 17-22 all 128 characters, plain and inverse, then DONE
        cpu z80
VIDEO   equ $2400               ; the processor's side; $2000 gives the display priority
VIDEOP  equ $2000
CHARS   equ $2C00
USER    equ $3C00
USEREND equ $4000

; variables, at the top of user RAM, above the stack
FRAMES  equ $3FE0               ; frame interrupts so far
SEEN    equ $3FE8               ; eight bytes: keys seen, a half-row each

        org $0000
        di
        im 1
        jp start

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

; ---- memory, before there is a stack: results wait in D and E ----
start:
        ld e,0                  ; bit 0: a fault in user RAM, bit 1: in the video RAM, bit 2: in the mirrors
        ld a,$55
        ld hl,USER
.fill:  ld b,a                  ; each cell gets its address's bytes mixed, so that a stuck address line shows
        xor l
        xor h
        ld (hl),a
        ld a,b
        inc hl
        bit 6,h                 ; until $4000
        jr z,.fill
        ld hl,USER
.check: ld a,$55
        xor l
        xor h
        cp (hl)
        jr z,.good
        set 0,e
.good:  cpl
        ld (hl),a               ; then every bit the other way
        cp (hl)
        jr z,.good2
        set 0,e
.good2: inc hl
        bit 6,h
        jr z,.check
        ; the 1K stands four times between $3000 and $3FFF
        ld a,$A6
        ld ($3C12),a
        ld hl,$3012
        ld c,3
.mirror: ld a,(hl)
        cp $A6
        jr z,.same
        set 2,e
.same:  ld a,h
        add a,4
        ld h,a
        dec c
        jr nz,.mirror
        ld ($3412),a            ; and is written through them
        ld hl,$3C12
        cp (hl)
        jr z,.through
        set 2,e
.through:
        ld hl,VIDEO
.vfill: ld a,l
        xor h
        ld (hl),a
        cp (hl)
        jr z,.vgood
        set 1,e
.vgood: ld (hl),32              ; and leaves spaces
        ld a,(hl)
        cp 32
        jr z,.vblank
        set 1,e
.vblank: inc hl
        bit 3,h                 ; until $2800
        jr z,.vfill

        ld sp,FRAMES
        push de
        ld hl,FRAMES
        ld b,$20
.zero:  ld (hl),0
        inc hl
        djnz .zero

; ---- the characters: our letters at 32-95, a pattern of their own for the others ----
        ld hl,CHARS
        ld b,0                  ; character
.char:  ld a,b
        sub font_first
        jr c,.pattern
        cp font_count
        jr nc,.pattern
        push hl
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,font
        add hl,de
        pop de
        push bc
        ld bc,8
        ldir
        pop bc
        ex de,hl
        jr .next
.pattern:
        ld c,8
.row:   ld a,b
        rlca
        xor c
        ld (hl),a
        inc hl
        dec c
        jr nz,.row
.next:  inc b
        bit 7,b
        jr z,.char

        ld de,VIDEO
        ld hl,t_title
        call print

; ---- what the memory test found ----
        ld de,VIDEO+2*32
        ld hl,t_user
        call print
        pop bc                  ; C = the faults
        push bc
        bit 0,c
        call verdict
        ld hl,t_mirrors
        call print
        bit 2,c
        call verdict
        ld de,VIDEO+3*32
        ld hl,t_video
        call print
        pop bc
        bit 1,c
        call verdict

; ---- the RAM pack, a K at a time from $4000: each K keeps its own number if it is really there ----
        ld hl,$4000
.mark:  ld a,h
        ld (hl),a
        inc h
        inc h
        inc h
        inc h
        jr nz,.mark
        ld hl,$4000
        ld c,0
.count: ld a,h
        cp (hl)
        jr nz,.counted
        cpl                     ; an open bus doesn't change
        ld (hl),a
        cp (hl)
        jr nz,.counted
        inc c
        ld a,h
        add a,4
        ld h,a
        jr nz,.count
.counted:
        ld de,VIDEO+4*32
        ld hl,t_pack
        call print
        ld a,c
        call hex

; ---- the frame interrupt ----
; It lasts eight lines, 1664 cycles, and this handler is shorter, so FRAMES goes up by sixteen or so each time and the
; count is of what is left of the frame: 35 cycles a loop, about 1806.
        ei
        ld hl,(FRAMES)
.sync:  ld a,(FRAMES)
        cp l
        jr z,.sync
        ld l,a
        ld de,0
.loops: inc de
        ld a,(FRAMES)
        cp l
        jr z,.loops
        push de
        ld de,VIDEO+5*32
        ld hl,t_loops
        call print
        pop hl
        ld a,h
        call hex
        ld a,l
        call hex
        ld hl,t_plain
        call print
        push de                 ; the same loop, reading the display's memory where the display comes first
        ld a,(FRAMES)
        ld l,a
.sync2: ld a,(FRAMES)
        cp l
        jr z,.sync2
        ld l,a
        ld de,0
.loops2: inc de
        ld a,(VIDEOP)
        ld a,(FRAMES)
        cp l
        jr z,.loops2
        ld h,d
        ld a,e
        pop de
        push af
        ld a,h
        call hex
        pop af
        call hex
        ld hl,t_shared
        call print

; ---- the loudspeaker: IN pulls its cone in, OUT pushes it out ----
        ld de,VIDEO+6*32
        ld hl,t_sound
        call print
        di
        ld hl,200               ; periods
        ld c,120                ; the delay of half a period
        call tone
        ld hl,300
        ld c,60
        call tone
        ld hl,400
        ld c,30
        call tone
        ei

; ---- every character ----
        ld hl,VIDEO+17*32
        ld c,0
.all:   ld (hl),c
        inc hl
        inc c
        ld a,c
        cp 192                  ; 128 plain, then 64 inverse
        jr nz,.all

        ld de,VIDEO+23*32
        ld hl,t_done
        call print

; ---- the keyboard, for ever: a look a frame ----
keys:   halt
        ld ix,SEEN
        ld de,VIDEO+8*32
        ld bc,$FEFE
.half:  in a,(c)
        cpl
        and $1F
        or (ix+0)
        ld (ix+0),a
        push bc
        ld c,a
        ld b,5
.bit:   ld a,'0'
        srl c
        jr nc,.up
        inc a
.up:    ld (de),a
        inc de
        djnz .bit
        ld a,e                  ; the next line
        add a,32-5
        ld e,a
        jr nc,.line
        inc d
.line:  pop bc
        inc ix
        rlc b
        jr c,.half
        jr keys

; ---- the parts used above ----
; prints HL's text, up to a 0, at DE
print:  ld a,(hl)
        inc hl
        or a
        ret z
        ld (de),a
        inc de
        jr print

; Z clear, so a bit that was set: FAULT
verdict:
        push hl
        ld hl,t_good
        jr z,.good
        ld hl,t_fault
.good:  call print
        pop hl
        ret

; A in hexadecimal at DE
hex:    push af
        rrca
        rrca
        rrca
        rrca
        call .digit
        pop af
.digit: and 15
        add a,'0'
        cp '9'+1
        jr c,.put
        add a,'A'-'9'-1
.put:   ld (de),a
        inc de
        ret

; HL periods, each half as long as C says
tone:   in a,($FE)
        ld b,c
.in:    djnz .in
        out ($FE),a
        ld b,c
.out:   djnz .out
        dec hl
        ld a,h
        or l
        jr nz,tone
        ret

t_title: db "VITRINE TEST ROM - JUPITER ACE",0
t_user: db "USER RAM ",0
t_mirrors: db "  MIRRORS ",0
t_video: db "VIDEO RAM ",0
t_pack: db "RAM PACK, HEX K: ",0
t_loops: db "LOOPS A FRAME ",0
t_plain: db "  ",0
t_shared: db " SHARED",0
t_sound: db "SOUND: THREE TONES",0
t_good: db "GOOD",0
t_fault: db "FAULT",0
t_done: db "DONE",0

        include "../common/font.asm"
