; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the North Star Advantage, 4K in the place of its boot PROM. It draws what it finds:
;   the four pages of RAM and the picture's 20K, whose last 4K are seen four times over
;   the second processor: its two locks, the keyboard's two flags, the drives' motors and the ten sectors that pass
;   the drives' heads, which go in a track and out again, without a disk
;   the frames in a turn of the disk, the loops between two frames, the slots, which are empty, and the parity flag
;   each key's code, and "RESET" for Cmnd, both Shifts and Delete
        cpu z80
; The RAM test gives its faults in E; they are gathered in the other A.
VARS    equ $F800
REPORT  equ $F900
STACK   equ $F7F0
RESETS  equ VARS+$20
CONTROL equ VARS+$21            ; what is in the control register
KEYLINES equ 1
COLUMNS equ 64                  ; those in the page that the picture is seen in
ROWS    equ 24
DOTS    equ $4000

STATUS2 equ $D0
STATUS1 equ $E0
LINE    equ $90
PAGE    equ $A0
SHOWN   equ $B0
NMI     equ $C0
CTRL    equ $F0
IDLE    equ $98                 ; the control register: interrupt at each picture's end, disks idle, no reset

        org $0000
        di
        ld a,$84                ; everything reads as this ROM until the flag of the NMI is cleared
        out (PAGE),a
        ld a,$80                ; the picture
        out (PAGE+1),a
        ld a,1
        out (PAGE+3),a
        xor a
        out (PAGE+2),a
        out (LINE),a
        out (CTRL),a            ; the second processor stands still
        in a,(NMI)
        jp start

        org $0038
        push af
        in a,(SHOWN)            ; its flag
        push hl
        ld hl,TICKS
        inc (hl)
        pop hl
        pop af
        ei
        ret

        org $0066
        push af                 ; what is written goes to the RAM, what is read is this ROM's
        in a,(NMI)
        ld a,(RESETS)
        inc a
        ld (RESETS),a
        pop af
        retn

start:  xor a
        ex af,af'
        ld ix,.first
        jr .page
.first: ex af,af'
        or e
        ex af,af'
        ld a,2
        ld ix,.third
        jr .page
.third: ex af,af'
        or e
        ex af,af'
        ld a,3
        ld ix,.fourth
.page:  out (PAGE+2),a
        ld d,$80
        ld c,$40
        jp ram_test
.fourth: ex af,af'
        or e
        ex af,af'
        ld d,$C0
        ld c,$40
        ld ix,.video
        jp ram_test
.video: ex af,af'
        or e
        ld sp,STACK
        push af
        xor a
        ex af,af'
        ld d,DOTS/256
        ld c,$40
        ld ix,.more
        jp ram_test
.more:  ex af,af'
        or e
        ex af,af'
        ld a,$81
        out (PAGE+1),a
        ld d,DOTS/256
        ld c,$10
        ld ix,.tested
        jp ram_test
.tested: ex af,af'
        or e
        push af
        ld a,$A5                ; the 4K four times over
        ld (DOTS+$123),a
        ld hl,DOTS+$3123
        cp (hl)
        ld (hl),0
        ld a,0
        jr nz,.once
        inc a
.once:  push af
        ld a,$80
        out (PAGE+1),a
        ld b,4                  ; the pages are four different ones
        ld c,0
.mark:  ld a,b
        dec a
        cp 1
        jr z,.own
        out (PAGE+2),a
        ld ($8000),a
.own:   djnz .mark
        ld a,2
        out (PAGE+2),a
        ld a,($8000)
        cp 2
        jr nz,.same
        ld a,3
        out (PAGE+2),a
        ld a,($8000)
        cp 3
        jr nz,.same
        xor a
        out (PAGE+2),a
        ld a,($8000)
        or a
        jr nz,.same
        inc c
.same:  ld a,c
        push af

        ld hl,REPORT
        ld (RPTR),hl
        ld a,IDLE
        ld (CONTROL),a
        out (CTRL),a
        im 1
        ei

        ld hl,t_title
        call print
        ld hl,t_pages
        call print
        pop af
        dec a
        call verdict
        ld hl,t_ram
        call print
        pop bc                  ; the 4K
        pop de                  ; the picture's
        pop af
        or a
        call verdict
        ld hl,t_video
        call print
        ld a,d
        or a
        call verdict
        ld hl,t_four
        call print
        ld a,b
        dec a
        call verdict

; ---- the second processor ----
        ld hl,t_lock
        call print
        ld a,4                  ; on and off again
        call twice
        ld hl,t_caps
        call print
        ld a,7
        call twice
        ld hl,t_flag
        call print
        ld a,3
        call twice
        ld hl,t_reset
        call print
        ld a,6
        call command
        ld a,7
        call command
        ld l,a
        xor a
        call command
        ld a,6
        call command
        ld a,7
        call command
        ld h,a
        ld de,$0100             ; off, then on
        or a
        sbc hl,de
        call verdict
        ld hl,t_motors
        call print
        xor a
        call command
        cp $0E
        jr nz,.motors
        ld a,5
        call command
        ld b,200                ; until a sector is there
.wait:  in a,(STATUS2)
        and 15
        cp $0E
        jr c,.turns
        halt
        djnz .wait
.motors: or 1
        call verdict
        jr drives
.turns: ld c,22                 ; two turns: each sector after the one before
        ld e,a
.next:  in a,(STATUS2)
        and 15
        cp e
        jr z,.next
        ld d,a
        ld a,e                  ; 9 is followed by 15, the index hole, and that by 0
        inc a
        cp 10
        jr nz,.no_turn
        ld a,15
.no_turn: and 15
        cp d
        jr nz,.motors
        ld e,d
        dec c
        jr nz,.next
        xor a
        call verdict
        ld hl,t_frames          ; in ten turns
        call print
        ld a,(TICKS)
        ld l,a
        ld b,10
.turn:  in a,(STATUS2)
        and 15
        jr z,.turn
.zero:  in a,(STATUS2)
        and 15
        jr nz,.zero
        djnz .turn
        ld a,(TICKS)
        sub l
        call hex

; ---- the drives, without a disk ----
drives: ld hl,t_heads
        call print
        ld a,$01                ; the first
        call head
        ld hl,t_head2
        call print
        ld a,$02                ; and the second
        call head
        ld hl,t_mark
        call print
        ld a,1
        out ($81),a
        in a,(STATUS1)          ; no disk, no marks and no data
        and $C0
        cp $40
        call verdict
        ld hl,t_slots
        call print
        ld bc,$0675
        ld d,$FF
.slot:  in a,(c)
        and d
        ld d,a
        dec c
        djnz .slot
        ld a,d
        inc a
        call verdict
        ld hl,t_parity
        call print
        ld a,2                  ; not checked
        out ($60),a
        in a,($60)
        ld b,a
        ld a,3                  ; checked, and no error
        out ($60),a
        in a,($60)
        cpl
        or b
        and 1
        call verdict
        ld hl,t_loops
        call print
        call count_loops

; ---- the picture's first line, and the sounds ----
        ld b,0                  ; up by a whole picture's memory
.roll:  ld a,b
        out (LINE),a
        halt
        inc b
        inc b
        inc b
        inc b
        jr nz,.roll
        xor a
        out (LINE),a
        in a,($83)              ; the beep, and then a note of our own
        ld b,60
.beep:  halt
        djnz .beep
        ld b,200
.note:  ld a,(CONTROL)
        xor $40
        ld (CONTROL),a
        out (CTRL),a
        ld c,0
.pause: dec c
        jr nz,.pause
        djnz .note

; ---- the keys ----
        ld hl,t_keys
        call print
keys:   xor a
        call command
        ld a,(RESETS)
        or a
        jr z,.look
        dec a
        ld (RESETS),a
        ld hl,t_pressed
        call print
.look:  in a,(STATUS2)
        and $40
        jr z,keys
        ld a,1
        call command
        ld e,a
        ld a,2
        call command
        rlca
        rlca
        rlca
        rlca
        or e
        call hex
        jr keys

; ---- the second processor ----
; Gives it the command A and waits until it has carried it out. A is its answer's low half; it keeps BC, DE and HL.
command:
        push bc
        push hl
        ld l,a
        in a,(STATUS2)
        ld h,a
        ld a,(CONTROL)
        and $F8
        or l
        ld (CONTROL),a
        out (CTRL),a
        ld bc,2000              ; it takes some 1 ms
.wait:  in a,(STATUS2)
        xor h
        jp m,.done
        dec bc
        ld a,b
        or c
        jr nz,.wait
        ld a,$FF                ; never
        jr .out
.done:  in a,(STATUS2)
        and 15
.out:   pop hl
        pop bc
        ret
; The command A turns something on, and then off.
twice:  push af
        xor a
        call command
        pop af
        push af
        call command
        ld l,a
        xor a
        call command
        pop af
        call command
        ld h,a
        ld de,$0001
        or a
        sbc hl,de
        jp verdict

; The drive A's head goes in a track and comes back to track 0.
head:   ld c,a
        ld b,40                 ; out first
.out:   ld a,c
        call step
        djnz .out
        in a,(STATUS1)
        and $20
        jr z,.fault
        ld a,c
        or $20
        call step
        in a,(STATUS1)
        and $20
        jr nz,.fault
        ld a,c
        call step
        in a,(STATUS1)
        cpl
        and $20
        jp verdict
.fault: or 1
        jp verdict
step:   out ($81),a
        or $10
        out ($81),a
        and $EF
        out ($81),a
        ret

; ---- the letters, a column of 256 lines in each 256 bytes ----
putscr: push af
        push bc
        push de
        push hl
        cp 13
        jr z,.newline
        sub font_first
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,font
        add hl,de
        ex de,hl
        ld a,(CURSOR)
        add a,DOTS/256
        ld h,a
        ld a,(CURSOR+1)         ; ten lines each
        add a,a
        ld l,a
        add a,a
        add a,a
        add a,l
        ld l,a
        ld b,8
.line:  ld a,(de)
        ld (hl),a
        inc de
        inc l
        djnz .line
        ld hl,CURSOR
        inc (hl)
        ld a,(hl)
        cp COLUMNS
        jr c,.done
.newline:
        ld hl,CURSOR
        ld (hl),0
        inc hl
        inc (hl)
        ld a,(hl)
        cp ROWS
        jr c,.done
        ld (hl),0
.done:  pop hl
        pop de
        pop bc
        pop af
        ret

read_line:                      ; what z80_report.asm wants for its key board, which isn't used
at_line: ret
key_wanted: db 0

        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_loops.asm"
        include "../common/font.asm"

t_title: db "VITRINE ADVANTAGE TEST",13,13,0
t_pages: db "PAGES ",0
t_ram:  db 13,"RAM ",0
t_video: db 13,"PICTURE RAM ",0
t_four: db 13,"ITS LAST 4K ",0
t_lock: db 13,"CURSOR LOCK ",0
t_caps: db 13,"ALL CAPS ",0
t_flag: db 13,"KEYBOARD INTERRUPT ",0
t_reset: db 13,"KEYBOARD RESET ",0
t_motors: db 13,"MOTORS AND SECTORS ",0
t_frames: db 13,"FRAMES IN TEN TURNS ",0
t_heads: db 13,"HEADS OF DRIVE 1 ",0
t_head2: db 13,"HEADS OF DRIVE 2 ",0
t_mark: db 13,"NO DISK ",0
t_slots: db 13,"SLOTS ",0
t_parity: db 13,"PARITY ",0
t_loops: db 13,"LOOPS A FRAME ",0
t_keys: db 13,"KEYS ",0
t_pressed: db " RESET ",0
