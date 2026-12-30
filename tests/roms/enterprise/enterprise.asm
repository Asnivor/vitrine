; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Enterprise 64 and 128: the 32K that EXOS has, of which the second half is only there to
; be found. It tests the RAM and counts its pages, looks for the ROMs in theirs, reads the page registers back, times Dave's
; interrupts against Nick's, tries the disk interface, plays tones, noise and the converters, and then shows every key and
; both joysticks. The picture's list has sixteen rows of letters, and then a strip for each of Nick's modes and colour depths.
        cpu z80
BIAS    equ $80
BORDER  equ $81
LISTLOW equ $82
LISTTOP equ $83                 ; bit 6 runs the list, 7 low starts it again
TONES   equ $A0
NOISE   equ $A6
SYNC    equ $A7                 ; bits 0 to 2 stop a tone, 3 and 4 the converters, 5 and 6 what interrupts
LEFT    equ $A8
RIGHT   equ $AC
PAGE0   equ $B0
PAGE1   equ $B1
PAGE2   equ $B2
PAGE3   equ $B3
EVENTS  equ $B4                 ; bits 0, 2, 4 and 6 let one interrupt, 1, 3, 5 and 7 say it came
ROWS    equ $B5
STICKS  equ $B6
SPEED   equ $BF
FDC     equ $10
CARD    equ $18

VARS    equ $C000               ; Nick's last page
COLUMN  equ VARS+8
key_wanted equ VARS+32
REPORT  equ $C040
LIST    equ $C400
SCREEN  equ $C800
STACK   equ $CF00
SHAPES64 equ $D000              ; the letters three times: 64, 128 and 256 to a line
SHAPES128 equ $D400
SHAPES256 equ $D800
RAMP    equ $E000               ; 0 to 255, twice
TAG     equ $A700               ; in every page, as seen in the third quarter: not used in the last one
TAG2    equ $BFFE
KEYLINES equ 12                 ; ten of the keyboard's, then the sticks' ten switches

        org $0000
        di
        im 1
        ld a,$0C                ; no waiting but for Nick
        out (SPEED),a
        ld a,$FF
        out (PAGE3),a
        ld d,$C0
        ld c,$40
        ld ix,.main
        jp ram_test
.main:  ld sp,STACK
        ld a,e
        ld (FAULTS),a
        jr start

        org $0038
        push af
        push hl
        ld hl,TICKS
        inc (hl)
        ld a,$30                ; Nick's, seen
        out (EVENTS),a
        pop hl
        pop af
        ei
        ret

start:  ld hl,REPORT
        ld (RPTR),hl
        ld hl,wanted
        ld de,key_wanted
        ld bc,KEYLINES
        ldir
        call shapes
        ld hl,RAMP
.ramp:  ld (hl),l
        inc h
        ld (hl),l
        dec h
        inc l
        jr nz,.ramp
        ld hl,SCREEN
        ld (CURSOR),hl
        ld de,SCREEN+1
        ld bc,16*40-1
        ld (hl),' '
        ldir
        call list
        ld a,$0F
        out (BIAS),a
        ld a,$20
        out (BORDER),a
        ld a,LIST>>4&255
        out (LISTLOW),a
        ld a,LIST>>12
        out (LISTTOP),a
        or $40
        out (LISTTOP),a
        or $80
        out (LISTTOP),a
        xor a
        out (SYNC),a
        ld a,$FF
        out (EVENTS),a
        ld a,$30
        out (EVENTS),a
        ei

        ld hl,t_title
        call print
        call ram_pages
        call rom_pages
        call registers
        call events_test
        call card_test
        ld hl,t_loops           ; with a word in Nick's memory each time round, and without
        call print
        call count_loops
        ld a,' '
        call putc
        call rom_loops

        ld hl,t_sound
        call print
        ld hl,sounds
        ld d,(sounds_end-sounds)/16
.sound: ld bc,$1000+TONES
.reg:   ld a,(hl)
        inc hl
        out (c),a
        inc c
        djnz .reg
        ld b,6
        call wait
        dec d
        jr nz,.sound
        ld a,$3F                ; the left side a staircase, straight from the converter
.step:  out (LEFT),a
        ld b,0
.hold:  djnz .hold
        dec a
        jr nz,.step
        out (LEFT),a
        out (SYNC),a
        ld hl,t_done
        call print
.look:  call keys_look
        jr .look

; The letters as Nick reads them: a line of all of them, then the next.
shapes: ld c,32
.char:  ld a,c
        sub 32
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,font
        add hl,de
        ex de,hl
        ld b,0                  ; the line
.line:  ld a,b                  ; 64 to a line
        rrca
        rrca
        and $C0
        ld l,a
        ld a,b
        rrca
        rrca
        and 1
        or SHAPES64>>8
        ld h,a
        ld a,c
        and 63
        or l
        ld l,a
        ld a,(de)
        ld (hl),a
        ld a,b                  ; 128
        rrca
        ld l,c
        jr nc,.even
        set 7,l
.even:  and 3
        or SHAPES128>>8
        ld h,a
        ld a,(de)
        ld (hl),a
        ld l,c                  ; 256
        ld a,b
        or SHAPES256>>8
        ld h,a
        ld a,(de)
        ld (hl),a
        inc de
        inc b
        ld a,b
        cp 8
        jr nz,.line
        inc c
        ld a,c
        cp 96
        jr nz,.char
        ret

; The picture's list of sixteen bytes an entry: from `strips`, the first with the rows of letters after it.
list:   ld de,LIST
        ld hl,strips
        call .entry
        ld bc,SCREEN
        ld a,16
.row:   push af
        ld hl,letters
        call .entry
        push de
        ex de,hl
        ld de,-12
        add hl,de
        ld (hl),c
        inc hl
        ld (hl),b
        ld hl,40
        add hl,bc
        ld b,h
        ld c,l
        pop de
        pop af
        dec a
        jr nz,.row
        ld hl,strips+8
        ld a,(strips_end-strips)/8-1
.strip: push af
        call .entry
        pop af
        dec a
        jr nz,.strip
        ret
.entry: push bc                 ; the eight bytes at HL and the colours
        ld bc,8
        ldir
        push hl
        ld hl,colours
        ld bc,8
        ldir
        pop hl
        pop bc
        ret

; Every page gets its number, and then those that still have it are RAM. The top eight are then tested in full.
ram_pages:
        ld hl,t_ram
        call print
        ld c,2
.tag:   call .rom
        jr z,.next
        ld a,c
        out (PAGE2),a
        ld (TAG),a
        cpl
        ld (TAG2),a
.next:  inc c
        jr nz,.tag
        ld c,2
        ld b,0
.count: call .rom
        jr z,.next2
        ld a,c
        out (PAGE2),a
        ld a,(TAG)
        cp c
        jr nz,.none
        inc b
        ld a,(TAG2)
        cpl
        cp c
        jr z,.next2
        ld hl,FAULTS
        inc (hl)
        jr .next2
.none:  ld a,(TAG2)
        cpl
        cp c
        jr nz,.next2
        ld hl,FAULTS
        inc (hl)
.next2: inc c
        jr nz,.count
        ld a,b
        push af
        call hex
        pop af
        ld l,$FC                ; three more, or seven
        cp 8
        jr c,.full
        ld l,$F8
.full:  ld a,l
        out (PAGE2),a
        push hl
        ld d,$80
        ld c,$40
        ld ix,.back
        jp ram_test
.back:  pop hl
        ld a,(FAULTS)
        or e
        ld (FAULTS),a
        inc l
        ld a,l
        inc a
        jr nz,.full
        ld a,' '
        call putc
        ld a,(FAULTS)
        or a
        jp verdict
.rom:   ld a,c                  ; Z: a ROM may be in page C
        cp $04
        ret z
        cp $20
        ret z
        cp $21
        ret

; What the ROMs' pages begin with, and whether they end with the opposite and can't be written to.
rom_pages:
        ld hl,t_roms
        call print
        ld hl,.pages
        ld e,0
.page:  ld a,(hl)
        or a
        jr z,.end
        out (PAGE2),a
        ld a,($8000)
        call hex
        ld a,' '
        call putc
        ld a,($8000)
        cp $FF
        jr z,.none
        ld c,a
        ld a,($BFFF)
        cpl
        cp c
        jr z,.whole
        inc e
.whole: xor a
        ld ($8000),a
        ld a,($8000)
        cp c
        jr z,.none
        inc e
.none:  inc hl
        jr .page
.end:   ld a,e
        or a
        jp verdict
.pages: db $01,$04,$20,$21,0

registers:
        ld hl,t_registers
        call print
        ld e,0
        ld c,PAGE1
        ld a,$A5
        out (c),a
        cpl
        inc c
        out (c),a
        in a,(PAGE1)
        cp $A5
        jr z,.first
        inc e
.first: in a,(PAGE2)
        cp $5A
        jr z,.second
        inc e
.second: in a,(PAGE0)
        or a
        jr z,.third
        inc e
.third: in a,(PAGE3)
        inc a
        jr z,.fourth
        inc e
.fourth: ld a,1
        out (PAGE1),a
        ld a,$FE
        out (PAGE2),a
        ld a,e
        or a
        jp verdict

; How often each of Dave's interrupts comes in ten pictures, and how many pictures there are in a second of his.
events_test:
        ld hl,t_events
        call print
        ld a,249                ; the first two tones a thousandth of a second, and a five hundredth
        out (TONES),a
        ld a,499&255
        out (TONES+2),a
        ld a,499>>8
        out (TONES+3),a
        ld a,$00                ; a thousand a second
.which: push af
        out (SYNC),a
        call .ten
        call hex16
        ld a,' '
        call putc
        pop af
        add a,$20               ; fifty, the first tone, the second
        cp $80
        jr nz,.which
        xor a
        out (SYNC),a
        call .second
        call .second
        ld a,l
        jp hex
.ten:   ld hl,0
        ld b,10
        call .edge
        ld a,$32
        out (EVENTS),a
.more:  in a,(EVENTS)
        and 2
        jr z,.time
        ld a,$12                ; seen
        out (EVENTS),a
        inc hl
.time:  ld a,(TICKS)
        cp c
        jr z,.more
        ld c,a
        djnz .more
        ret
.edge:  ld a,(TICKS)
        ld c,a
.same:  ld a,(TICKS)
        cp c
        jr z,.same
        ld c,a
        ret
.second: ld a,$18               ; from now to the next second's; L how many pictures
        out (EVENTS),a
        ld hl,TICKS
        ld c,(hl)
.until: in a,(EVENTS)
        and 8
        jr z,.until
        ld a,(hl)
        sub c
        ld l,a
        ret

; The same as count_loops, with nothing in Nick's memory
rom_loops:
        di
        ld a,$30
        out (EVENTS),a
.sync:  in a,(EVENTS)
        and $20
        jr z,.sync
        ld a,$30
        out (EVENTS),a
        ld de,0
.loop:  inc de
        in a,(EVENTS)
        and $20
        jr z,.loop
        ei
        ex de,hl
        jp hex16

card_test:
        ld hl,t_card
        call print
        in a,(CARD)
        inc a
        ld hl,t_none
        jp z,print
        dec a
        call hex
        ld a,' '
        call putc
        ld a,$01                ; the first drive
        out (CARD),a
        ld c,FDC
        call wd_test
        in a,(CARD)
        push af
        ld a,' '
        call putc
        pop af
        call hex
        xor a
        out (CARD),a
        ret

putscr: push af
        push hl
        push de
        ld hl,(CURSOR)
        cp 13
        jr z,.new
        ld (hl),a
        inc hl
        ld a,(COLUMN)
        inc a
        ld (COLUMN),a
        cp 40
        jr nz,.done
        xor a
        ld (COLUMN),a
        jr .done
.new:   ld a,(COLUMN)
        ld e,a
        ld a,40
        sub e
        ld e,a
        ld d,0
        add hl,de
        xor a
        ld (COLUMN),a
.done:  ld (CURSOR),hl
        pop de
        pop hl
        pop af
        ret

read_line:
        ld a,c
        cp 10
        jr nc,.sticks
        out (ROWS),a
        in a,(ROWS)
        cpl
        ret
.sticks: sub 10
        rlca
        rlca
        rlca
        ld h,a                  ; the first of eight switches
        ld l,0
        push bc
        ld b,8
.switch: ld a,h
        out (ROWS),a
        in a,(STICKS)
        cpl
        rra
        rr l
        inc h
        djnz .switch
        pop bc
        ld a,l
        ret

at_line:
        ld a,c                  ; four to a row
        and 3
        ld l,a
        rlca
        rlca
        add a,l
        rlca
        ld (COLUMN),a
        ld e,a
        ld d,0
        ld hl,SCREEN+12*40
        add hl,de
        ld a,c
        and $0C
        rrca
        rrca
        jr z,.there
        ld de,40
.row:   add hl,de
        dec a
        jr nz,.row
.there: ld (CURSOR),hl
        ret

        include ../common/z80_ram_test.asm
        include ../common/z80_report.asm
        include ../common/z80_wait.asm
        include ../common/z80_wd.asm
        include ../common/font.asm

; lines (from 256 down), what (bit 7 the interrupt, 5 and 6 the colours, 4 each line its own, 1 to 3 the mode, 0 the list's
; end), the margins with four bits of other colours, and two addresses
letters: db $F8,$0A,11,51
        dw 0,SHAPES64>>6
strips: db 256-40,$02,$3F,$3F
        dw 0,0
        db 256-7,$08,11,51+$C0  ; 128 letters, some in other colours
        dw RAMP+32,SHAPES128>>7
        db 256-7,$26,11,51      ; 256, four colours
        dw RAMP+32,SHAPES256>>8
        db 256-7,$06,11+$C0,51  ; two, with a letter's own first and last dots choosing them
        dw RAMP+50,SHAPES256>>8
        db 256-7,$12,11,51      ; dots in 2, 4, 16 and 256 colours
        dw RAMP,0
        db 256-7,$22,11,51
        dw RAMP+60,0
        db 256-7,$42,11,51
        dw RAMP+120,0
        db 256-7,$62,11,51
        dw RAMP+170,0
        db 256-7,$0E,11+$40,51  ; twice as wide
        dw RAMP,0
        db 256-7,$2E,11,51
        dw RAMP+60,0
        db 256-7,$4E,15,47
        dw RAMP+120,0
        db 256-7,$6E,11,51
        dw RAMP+190,0
        db 256-7,$14,11,51      ; two colours of sixteen for every eight dots
        dw RAMP,RAMP+85
        db 256-56,$82,$3F,$3F   ; the interrupt
        dw 0,0
        db 256-4,$01,$3F,0      ; the picture's end
        dw 0,0
strips_end:
colours: db $00,$FF,$49,$92,$24,$DB,$B6,$6D
wanted: db $FF,$FF,$FF,$FF,$FF,$7D,$7D,$FF,$FF,$3D,$FF,$03

sounds: db $1B,$01,$37,$01,$67,$01,0,0, 32,24,16,0, 16,24,32,0          ; three tones
        db $1B,$11,$37,$21,$67,$31,0,0, 32,24,0,0, 0,24,32,0            ; from the counters of 4, 5 and 7
        db $1B,$41,$09,$02,$67,$80,$40,0, 32,0,16,8, 32,16,0,8          ; filtered and multiplied
        db $1B,$01,$37,$01,$0C,$00,$04,7, 0,0,0,40, 0,0,0,20            ; noise of 15 bits alone
        db $1B,$01,$37,$31,$0C,$00,$3E,0, 0,20,0,40, 0,0,20,40          ; of 7, by the second tone, softened
        db $1B,$01,$37,$C1,$0C,$00,$8D,0, 0,20,0,40, 0,20,0,40          ; of 9, multiplied
        db 0,0,0,0,0,0,0,$1F, 0,0,0,0, 32,0,0,0                         ; the converters
sounds_end:

t_title: db "VITRINE TEST ROM - ENTERPRISE",13,13,0
t_ram:  db "RAM ",0
t_roms: db 13,"ROMS ",0
t_registers: db 13,"PAGES ",0
t_events: db 13,"EVENTS ",0
t_card: db 13,"DISK ",0
t_none: db "NONE",0
t_loops: db 13,"LOOPS A PICTURE ",0
t_sound: db 13,"SOUND ",0
t_done: db "DONE",0

        org $4000               ; page 1
        db $01
        org $7FFF
        db $FE
