; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Robotron KC 85: the 8K at &E000 of all four models. It tests the RAM and the IRM, on the
; KC 85/4 and /5 their banks too, finds the ROMs at &C000, asks every slot which module it has and tests those with RAM,
; counts loops between two pictures, reads the counter chip, plays both tones at each strength, shows the colours and, on
; the KC 85/4 and /5, the second screen with a colour for every dot; and then shows every key as the keyboard sends it: a
; row of pulses, whose distances are the bits.
        cpu z80
MODULE  equ $80                 ; the slot on the upper address lines
PAGES   equ $84                 ; bit 0 the screen shown, 1 and 2 the IRM's page, 3 a colour for eight dots, 4-7 RAM at &8000
MORE    equ $86                 ; bits 0 and 1 RAM at &4000, 5 and 6 the BASIC ROM's bank, 7 CAOS at &C000
PIOA    equ $88                 ; bit 0 this ROM, 1 the RAM at 0, 2 the IRM, 3 the RAM written, 7 the BASIC ROM
PIOB    equ $89                 ; the sound's strength, bits 5 and 6 RAM at &8000, 7 blinking
PIOAC   equ $8A
PIOBC   equ $8B
CTC     equ $8C                 ; two tones, the picture, and a clock for the keyboard's pulses
NORMAL  equ $0F
LOUD    equ $80                 ; the strength is upside down
QUIET   equ $9F
WINDOW  equ $4000
IRM     equ $8000
VARS    equ $3000
COLUMN  equ VARS+8
ROW     equ VARS+9
ADVANCED equ VARS+10            ; not 0: a KC 85/4 or /5
TOTAL   equ VARS+11
SELECT  equ VARS+12             ; a routine that brings bank A to the window
CONTROL equ VARS+14             ; what a module's banks are chosen with
SLOTNO  equ VARS+15
key_wanted equ VARS+32          ; nine lines
KEYBITS equ VARS+48
STILL   equ VARS+58             ; pictures since the last pulse
LASTAT  equ VARS+59
BITS    equ VARS+60
SOFAR   equ VARS+61
REPORT  equ VARS+64
STACK   equ $4000
KEYLINES equ 9

        org $E000
start:  di
        ld a,NORMAL             ; first what the ports give, as this ROM hangs on it, then that they are outputs
        out (PIOA),a
        ld a,QUIET
        out (PIOB),a
        ld a,$0F
        out (PIOAC),a
        out (PIOBC),a
        ld a,$08
        out (PAGES),a
        xor a
        out (MORE),a
        ld d,0
        ld c,$40
        ld ix,.main
        jp ram_test
.main:  ld sp,STACK
        push de
        in a,(PAGES)
        cp $08
        ld a,1
        jr z,.model
        xor a
.model: ld (ADVANCED),a
        call irm_test
        push de
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,wanted
        ld de,key_wanted
        ld bc,KEYLINES
        ldir
        call colours
        ld a,VECTORS>>8
        ld i,a
        im 2
        ld a,VECTORS&255
        out (CTC),a
        ld a,(VECTORS&255)+8
        out (PIOBC),a
        ld a,$83
        out (PIOBC),a
        ld a,$27                ; the pulses' clock: the processor's by 256, all the time
        out (CTC+3),a
        xor a
        out (CTC+3),a
        ld a,$C7                ; each picture
        out (CTC+2),a
        ld a,1
        out (CTC+2),a
        ei

        ld hl,t_title
        call print
        pop bc
        pop de
        ld a,e
        or a
        call verdict
        ld hl,t_irm
        call print
        ld a,c
        or a
        call verdict
        ld a,(ADVANCED)
        or a
        call nz,more_ram
        call roms
        call modules
        ld hl,t_loops
        call print
        call count_loops
        call counters
        call sound
        ld a,(ADVANCED)
        or a
        call nz,dots
        ld hl,t_done
        call print
        call newline
.look:  call keys_look
        jr .look

newline: ld a,13
        jp putc

test_ram:                       ; as ram_test, with a stack
        ld ix,.back
        jp ram_test
.back:  ret

; The IRM: 16K, or four pages of 10K and the 6K behind the first, which is always there. E: its faults.
irm_test:
        ld d,IRM>>8
        ld c,$40
        ld a,(ADVANCED)
        or a
        jr z,test_ram
        ld b,4
        ld e,0
.page:  ld a,b
        dec a
        add a,a
        or 8
        out (PAGES),a
        push bc
        push de
        ld d,IRM>>8
        ld c,$28
        call test_ram
        ld a,e
        pop de
        or e
        ld e,a
        pop bc
        djnz .page
        push de
        ld d,$A8
        ld c,$18
        call test_ram
        ld a,e
        pop de
        or e
        ld e,a
        ret

; The KC 85/4's and /5's RAM beyond the first 16K: at &4000, and in banks at &8000, of which the /5's first two are the
; first 32K again.
more_ram:
        ld hl,t_middle
        call print
        ld a,3
        out (MORE),a
        ld d,WINDOW>>8
        ld c,$40
        call test_ram
        xor a
        out (MORE),a
        or e
        call verdict
        ld hl,t_upper
        call print
        ld hl,.select
        ld (SELECT),hl
        ld b,16
.mark:  dec b                   ; each bank its number, the last one first, but not into the variables' bank
        ld a,b
        call .select
        ld a,b
        ld (IRM+$10),a
        call .screen
        ld a,b
        or a
        jr nz,.mark
        ld e,0                  ; how many keep it
.look:  ld a,e
        call .select
        ld a,(IRM+$10)
        ld d,a
        call .screen
        ld a,d
        cp e
        jr nz,.counted
        inc e
        bit 4,e
        jr z,.look
.counted:
        ld a,e
        call hex
        ld a,e
        cp 16
        ld b,0                  ; the first of those to test, and four of them
        jr nz,.test
        ld b,2
.test:  ld c,4
        cp c
        jr nc,.most
        ld c,a
.most:  ld e,0
.bank:  ld a,b
        call .select
        push bc
        push de
        ld d,IRM>>8
        ld c,$40
        call test_ram
        ld a,e
        pop de
        or e
        ld e,a
        pop bc
        call .screen
        inc b
        dec c
        jr nz,.bank
        ld a,' '
        call putc
        ld a,e
        or a
        jp verdict
.select: add a,a
        add a,a
        add a,a
        add a,a
        or 8
        out (PAGES),a
        ld a,QUIET+$60
        out (PIOB),a
        ld a,NORMAL-4
        out (PIOA),a
        ret
.screen: ld a,NORMAL
        out (PIOA),a
        ld a,QUIET
        out (PIOB),a
        ld a,8
        out (PAGES),a
        ret

; The BASIC ROM's banks each begin with their number; CAOS's lower half begins with a C.
roms:   ld hl,t_basic
        call print
        ld a,NORMAL+$80
        out (PIOA),a
        ld b,4
        ld d,0
.bank:  ld a,d
        rrca
        rrca
        rrca
        out (MORE),a
        ld a,($C000)
        cp d
        jr nz,.done
        inc d
        djnz .bank
.done:  ld a,d
        call hex
        ld a,NORMAL
        out (PIOA),a
        ld hl,t_lower
        call print
        ld a,$80
        out (MORE),a
        ld a,($C000)
        ld e,a
        xor a
        out (MORE),a
        ld a,e
        cp 'C'
        jp presence

presence:
        ld hl,t_there
        jp z,print
        ld hl,t_none
        jp print

; Each slot: the two in the machine, the D002's four, the D004. A module answers with its number.
modules:
        ld hl,t_modules
        call print
        ld hl,slots
.slot:  ld a,(hl)
        or a
        jr z,.others
        ld (SLOTNO),a
        push hl
        ld b,a
        ld c,MODULE
        in e,(c)
        ld a,' '
        call putc
        ld a,e
        call hex
        ld hl,kinds
.kind:  ld a,(hl)
        or a
        jr z,.next
        cp e
        inc hl
        ld b,(hl)               ; its banks
        inc hl
        ld c,(hl)               ; how they are chosen
        inc hl
        jr nz,.kind
        call module_ram
.next:  pop hl
        inc hl
        jr .slot
.others:
        ld bc,$FC00+MODULE
        in a,(c)
        cp $A7
        ret nz
        ld hl,t_drives
        call print
        ld a,$01
        out (c),a
        ld a,($C000)
        ld e,a
        xor a
        out (c),a
        ld a,e
        cp 'D'
        call verdict

; The D004 is a computer of its own: it is given a program through the window at &FC00, which tests its memory and its
; counter chip and reads the first sector of a disk.
        ld hl,t_disk
        call print
        ld bc,$FC00+MODULE
        ld a,$04
        out (c),a
        ld bc,$F4
        ld a,2                  ; its memory cleared, and it stops
        out (c),a
        ld hl,unit
        ld de,$F0
.give:  ld b,d
        ld c,e
        ld a,(hl)
        out (c),a
        inc hl
        inc d
        ld a,d
        cp unit_end-unit
        jr nz,.give
        ld bc,$F4
        ld a,1
        out (c),a
        ld hl,0
.wait:  ld bc,$FFF3             ; its last byte
        in a,(c)
        cp $AA
        jr z,.ready
        ex (sp),hl
        ex (sp),hl
        dec hl
        ld a,h
        or l
        jr nz,.wait
        inc a
        jp verdict
.ready: ld bc,$FEF3
        in a,(c)
        call hex                ; the counter's
        ld a,' '
        call putc
        ld d,0
.text:  ld b,d
        ld c,$F1
        in a,(c)
        push de
        call putc
        pop de
        inc d
        ld a,d
        cp 8
        jr nz,.text
        ld a,' '
        call putc
        ld bc,$FDF3
        in a,(c)
        cp $5A
        jp verdict

; what runs in the D004, at &FC00: under 256 bytes
HERE    equ $FC00-unit
unit:   ld sp,$8000
        ld hl,$1234
        ld (hl),$5A
        ld a,(hl)
        ld ($FFFD),a
        ld a,$07                ; a timer by 16, 256 of them
        out ($FC),a
        xor a
        out ($FC),a
        ld b,100
.short: djnz .short
        in a,($FC)
        ld ($FFFE),a
        ld a,1                  ; the first drive, turning
        out ($F6),a
        ld b,0                  ; and a second for it to get up to speed
.speed: ld c,0
.inner: ex (sp),hl
        ex (sp),hl
        dec c
        jr nz,.inner
        djnz .speed
        ld hl,commands+HERE
        call send+HERE
        call send+HERE
.home:  in a,($F4)
        and $40
        jr nz,.home
        call send+HERE
        in a,($F0)
        ld b,2
.sense: in a,($F0)
        and $C0
        cp $C0
        jr nz,.sense
        in a,($F1)
        djnz .sense
        call send+HERE
        ld de,$FD00
        ld hl,1024
.read:  in a,($F4)
        rla
        jr c,.read
        in a,($F2)
        ld c,a
        dec hl
        ld a,h
        cp 3                    ; the first 256 bytes are kept
        jr nz,.skip
        ld a,c
        ld (de),a
        inc e
.skip:
        ld a,h
        or l
        jr nz,.read
        ld a,$AA
        ld ($FFFF),a
.stay:  jr .stay
send:   ld b,(hl)
        inc hl
.byte:  in a,($F0)
        and $C0
        cp $80
        jr nz,.byte
        ld a,(hl)
        out ($F1),a
        inc hl
        djnz .byte
        ret
commands: db 3,$03,$DF,$02      ; its times, with DMA
        db 2,$07,0              ; to track 0
        db 1,$08                ; how that went
        db 9,$46,0,0,0,1,3,1,$1B,$FF ; reads sector 1, of 1K
unit_end:

; B: how many banks of 16K the module can have; C: 0 their first address changes, 1 there is one, 2 a number, 3 a number
; and always at &8000. Counts them, and tests up to four.
module_ram:
        ld a,b
        ld (TOTAL),a
        ld a,c
        ld (CONTROL),a
        ld hl,IRM
        cp 3
        jr z,.high
        ld hl,WINDOW
.high:  ld c,b
        push hl
        ld de,$10
        add hl,de
.mark:  dec c
        call .select
        ld (hl),c
        ld a,c
        or a
        jr nz,.mark
.look:  call .select
        ld a,(hl)
        cp c
        jr nz,.counted
        inc c
        ld a,(TOTAL)
        cp c
        jr nz,.look
.counted:
        call .off
        ld a,'x'-32
        call putc
        ld a,c
        call hex
        ld a,c
        cp 5
        jr c,.few
        ld a,4
.few:   pop hl
        ld d,h
        ld e,0
        or a
        jr z,.wrong
        ld b,a
.test:  ld c,b
        dec c
        call .select
        push bc
        push de
        ld c,$40
        call test_ram
        ld a,e
        pop de
        or e
        ld e,a
        pop bc
        djnz .test
        call .off
        ld a,e
        or a
.said:  push af
        ld a,' '
        call putc
        pop af
        jp verdict
.wrong: or 1
        jr .said
.off:   ld a,NORMAL
        out (PIOA),a
        push bc
        ld a,(SLOTNO)
        ld b,a
        ld c,MODULE
        xor a
        out (c),a
        pop bc
        ret
.select:                        ; bank C
        push bc
        ld a,(CONTROL)
        cp 1
        ld b,$43
        jr z,.chosen
        ld a,c
        jr c,.turned
        add a,a
        add a,a
        or 3
        ld b,a
        ld a,(CONTROL)
        cp 3
        jr nz,.chosen
        ld a,NORMAL-4
        out (PIOA),a
        jr .chosen
.turned: rrca
        rrca
        or 3
        ld b,a
.chosen: ld a,(SLOTNO)
        ld c,MODULE
        push de
        ld d,b
        ld b,a
        out (c),d
        pop de
        pop bc
        ret

; The counter chip: a timer by 16 after a short wait, and one that counts the picture's lines for a picture.
counters:
        ld hl,t_counters
        call print
        ld a,$07
        out (CTC+1),a
        xor a
        out (CTC+1),a
        ld b,20
.wait:  djnz .wait
        in a,(CTC+1)
        call hex
        ld a,' '
        call putc
        halt
        ld a,$47
        out (CTC+1),a
        xor a
        out (CTC+1),a
        ld b,40
.lines: djnz .lines
        ld b,40
.lines2: djnz .lines2
        in a,(CTC+1)
        call hex
        ld a,3
        out (CTC+1),a
        ret

; Two tones together and alone, at each strength.
sound:  ld hl,t_sound
        call print
        ld hl,tones
.chord: ld a,(hl)
        or a
        jr z,.off
        ld a,$07
        out (CTC),a
        ld a,(hl)
        inc hl
        out (CTC),a
        ld a,$07
        out (CTC+1),a
        ld a,(hl)
        inc hl
        out (CTC+1),a
        ld c,LOUD
.softer: ld a,c
        out (PIOB),a
        halt
        inc c
        inc c
        ld a,c
        cp LOUD+$20
        jr c,.softer
        jr .chord
.off:   ld a,3
        out (CTC),a
        out (CTC+1),a
        ld a,QUIET-1            ; both tones' halves start again
        out (PIOB),a
        ld a,QUIET
        out (PIOB),a
        ret

; The second screen, with a colour for every dot: for half a second.
dots:   ld a,8+4                ; its dots
        out (PAGES),a
        ld a,$33
        call .fill
        ld a,8+6                ; and their other bits
        out (PAGES),a
        ld a,$0F
        call .fill
        ld a,1
        out (PAGES),a
        ld b,25
        call wait
        ld a,8
        out (PAGES),a
        ret
.fill:  ld hl,IRM
        ld de,IRM+1
        ld bc,$27FF
.row:   ld (hl),a
        ld c,a
        ld a,l
        and 15
        cp 15
        ld a,c
        jr nz,.same
        cpl
.same:  inc hl
        ld c,a
        ld a,h
        cp $A8
        ld a,c
        jr nz,.row
        ret

; White on black, and on the right all the colours: a dot byte's halves in each of the 256.
colours:
        ld a,(ADVANCED)
        or a
        jr nz,.advanced
        ld hl,$A800
        ld bc,$0800
        ld e,$38
        call .fill
        ld hl,$A000
        ld b,8
        ld e,$F0
        call .fill
        ld hl,$B000
.count: ld (hl),l
        inc hl
        ld a,h
        cp $B2
        jr nz,.count
        ret
.advanced:
        ld a,8+2
        out (PAGES),a
        ld hl,IRM
        ld b,$20
        ld e,$38
        call .fill
        ld hl,$A000
.next:  ld a,l
        and $F8
        add a,h
        sub $A0
        ld (hl),a
        inc hl
        ld a,h
        cp $A8
        jr nz,.next
        ld a,8
        out (PAGES),a
        ld hl,$A000
        ld b,8
        ld e,$F0
.fill:  ld c,0                  ; B pages of E
.byte:  ld (hl),e
        inc hl
        dec c
        jr nz,.byte
        djnz .byte
        ret

; The interrupts: a picture, and a pulse from the keyboard.
tick:   push af
        push hl
        ld hl,TICKS
        inc (hl)
        ld hl,STILL
        inc (hl)
        pop hl
        pop af
        ei
        reti

; The distance to the last pulse in 256 cycles: some 35 for a nought, 49 for a one, more before a new word. The first bit is
; 1 without SHIFT, and then the key's number comes, its lowest bit first.
pulse:  push af
        push hl
        push de
        ld a,(PULSED)
        inc a
        ld (PULSED),a
        in a,(CTC+3)
        ld e,a
        ld a,(LASTAT)
        sub e
        ld d,a
        ld a,e
        ld (LASTAT),a
        ld hl,STILL
        ld a,(hl)
        ld (hl),0
        cp 2
        jr nc,.start
        ld a,d
        cp 74
        jr nc,.start
        cp 42
        ccf
        ld hl,SOFAR
        rr (hl)
        ld hl,BITS
        inc (hl)
        ld a,(hl)
        cp 7
        jr nz,.done
        push bc
        ld a,(SOFAR)            ; the key above SHIFT's bit, all a place up
        srl a
        srl a
        ld c,a
        jr c,.plain
        ld a,1
        ld (KEYBITS+8),a
.plain: ld a,c
        rrca
        rrca
        rrca
        and 7
        ld l,a
        ld h,0
        ld de,KEYBITS
        add hl,de
        ld a,c
        and 7
        ld b,a
        inc b
        ld a,$80
.turn:  rlca
        djnz .turn
        or (hl)
        ld (hl),a
        pop bc
        jr .done
.start: xor a
        ld (BITS),a
.done:  pop de
        pop hl
        pop af
        ei
        reti
PULSED  equ VARS+62

read_line:
        ld a,c
        push hl
        ld hl,KEYBITS
        add a,l
        ld l,a
        ld a,(hl)
        pop hl
        ret

at_line:
        ld a,c
        ld b,26                 ; three to a row
.row:   sub 3
        jr c,.found
        inc b
        jr .row
.found: add a,3
        ld l,a
        add a,a
        add a,a
        add a,a
        add a,l
        ld (COLUMN),a
        ld a,b
        ld (ROW),a
        ret

putscr: push hl
        push de
        push bc
        cp 13
        jr z,.new
        sub 32
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,letters
        add hl,de
        ld a,(ADVANCED)
        or a
        ld a,(ROW)
        jr nz,.columns
        ld b,a                  ; the IRM of the older models: every fourth line 128 bytes on
        and $1E
        add a,IRM>>8
        ld d,a
        ld a,(COLUMN)
        bit 0,b
        jr z,.even
        add a,$40
.even:  ld e,a
        ld b,2
.four:  push bc
        ld b,4
        push de
.line:  ld a,(hl)
        ld (de),a
        inc hl
        ld a,e
        add a,$80
        ld e,a
        jr nc,.same
        inc d
.same:  djnz .line
        pop de
        ld a,e
        add a,$20
        ld e,a
        pop bc
        djnz .four
        jr .drawn
.columns:
        add a,a
        add a,a
        add a,a
        ld e,a
        ld a,(COLUMN)
        add a,IRM>>8
        ld d,a
        ld b,8
.copy:  ld a,(hl)
        ld (de),a
        inc hl
        inc e
        djnz .copy
.drawn: ld a,(COLUMN)
        inc a
        ld (COLUMN),a
        cp 32
        jr c,.done
.new:   xor a
        ld (COLUMN),a
        ld hl,ROW
        inc (hl)
.done:  pop bc
        pop de
        pop hl
        ret

        include ../common/z80_ram_test.asm
        include ../common/z80_report.asm
        include ../common/z80_wait.asm
        ds $F000-$,$FF

        jp start                ; where they all begin
        align 16
VECTORS: dw tick,tick,tick,tick,pulse
wanted: db $FF,$FF,$FF,$FF,$FF,$F7,$FF,$FF,$01
slots:  db $08,$0C,$10,$14,$18,$1C,0
kinds:  db $F6,4,0,$F4,1,1,$79,16,2,$7A,32,2,$7B,64,3,$78,8,2,0
tones:  db 200,150,100,240,60,90,0

t_title: db "TEST ROM - KC 85",13,"RAM ",0
t_irm:  db ", IRM ",0
t_middle: db 13,"RAM AT 4000 ",0
t_upper: db 13,"RAM AT 8000 ",0
t_basic: db 13,"BASIC ",0
t_lower: db ", CAOS AT C000 ",0
t_there: db "YES",0
t_none: db "NO",0
t_modules: db 13,"MODULES",0
t_drives: db 13,"D004 ROM ",0
t_disk: db 13,"D004 ",0
t_loops: db 13,"LOOPS A PICTURE ",0
t_counters: db 13,"COUNTERS ",0
t_sound: db 13,"SOUND ",0
t_done: db "DONE",0
letters: font 8
