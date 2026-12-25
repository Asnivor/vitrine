; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What the Z80 machines' test ROMs write. All of it goes to the screen, and to REPORT in the RAM as plain text, which
; test.json's "text" looks at: not every machine's screen has its characters in ASCII.
; The ROM has: VARS, REPORT, KEYLINES and key_wanted (a byte a line, the keys that there are); putscr, which puts A on
; the screen (13: a new line) and leaves BC, DE and HL alone; read_line, which gives line C's keys in A, 1 = pressed,
; and at_line, which puts the cursor where line C is shown, both leaving BC alone.
TICKS   equ VARS                ; interrupts so far
RPTR    equ VARS+2
CURSOR  equ VARS+4
FAULTS  equ VARS+6
ALLSEEN equ VARS+7
SEEN    equ VARS+16             ; the keys seen, a byte a line

print:  ld a,(hl)               ; the text at HL, up to a nought
        inc hl
        or a
        ret z
        call putc
        jr print

putc:   push af
        push hl
        ld hl,(RPTR)
        cp 13
        jr nz,.keep
        ld a,32
.keep:  ld (hl),a
        inc hl
        ld (RPTR),hl
        pop hl
        pop af
        jp putscr

verdict:                        ; Z: good
        push hl
        ld hl,t_good
        jr z,.good
        ld hl,t_fault
.good:  call print
        pop hl
        ret

hex16:  ld a,h
        call hex
        ld a,l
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
        jr c,putc
        add a,'A'-'9'-1
        jr putc

; Looks at every key, shows the ones seen so far, and says so once all have been.
keys_look:
        ld c,0
        ld d,0                  ; the keys still to come
.line:  call read_line
        ld hl,SEEN
        call .index
        or (hl)
        ld (hl),a
        ld e,a
        ld hl,key_wanted
        call .index
        ld a,e
        cpl
        and (hl)
        or d
        ld d,a
        push de
        call at_line
        pop de
        ld b,8
.bit:   ld a,'0'
        srl e
        jr nc,.up
        inc a
.up:    push de
        call putscr
        pop de
        djnz .bit
        inc c
        ld a,c
        cp KEYLINES
        jr nz,.line
        ld a,d
        or a
        ret nz
        ld a,(ALLSEEN)
        or a
        ret nz
        inc a
        ld (ALLSEEN),a
        ld c,KEYLINES
        call at_line
        ld hl,t_all
        jp print
.index: ld b,0
        add hl,bc
        ret

t_good: db "GOOD",0
t_fault: db "FAULT",0
t_all:  db "ALL KEYS SEEN",0
