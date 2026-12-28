; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the MSX, MSX2, MSX2+ and MSX turbo R, in the place of their BIOS. It looks for the RAM in slot 3 and
; says what is in the others; tests the RAM, the memory mapper and the picture's memory; shows the sixteen colours, sprites and
; each of the picture's modes, with the V9938's commands and palette and the V9958's; counts loops in a frame, on the R800
; too, and the picture's interrupts; reads the clock and the kanji ROM; asks for the disk controller; plays each part of the
; sound; and shows every key and stick.
        cpu z80
VIDEO   equ $98
VIDEOC  equ $99
PALETTE equ $9A
INDIRECT equ $9B
AYPORTS equ $80                 ; the AY's port A in, its port B out
FIELD   equ 1
SLOTS   equ $A8                 ; the 8255: a slot for each quarter, the keys' rows, and which one
KEYS    equ $A9
ROWS    equ $AA
MAPPER  equ $FC
SUBSLOTS equ $FFFF              ; of the slot that the last quarter shows
VARS    equ $C000
RAMSUB  equ VARS+$30            ; the RAM's subslot, for each quarter
MSX2    equ VARS+$31
DISKSUB equ VARS+$32
TURBO   equ VARS+$33
NAMEAT  equ VARS+$40
TOOK    equ VARS+$34            ; what the V9938 and the R800 say
BANKS   equ VARS+$38
CHIP    equ VARS+$39
key_wanted equ VARS+$60
REPORT  equ $C100
LOOK    equ $E000
FAR_RUN equ $E100
FAR_PORT equ SLOTS
FAR_ROM equ $FC
STACK   equ $FE00
TAG     equ $BE00               ; a byte in each of the mapper's segments
KEYROW  equ 17
KEYLINES equ 14

        org 0
        di
        jp start
        org $002B
        db $91,$11              ; 50 Hz, the international keyboard
        org $0038
        jp vdp_tick
        org $0066
        retn

start:  ld a,6                  ; is this the turbo R's other processor?
        out ($E4),a
        in a,($E5)
        and $20
        jp z,fast
        ld a,$82                ; the 8255: A and C out, B in
        out ($AB),a
        ld a,$FC                ; slot 3 for all but this ROM
        out (SLOTS),a
        ld b,0
.sub:   ld a,b                  ; its subslot with RAM at the top
        ld (SUBSLOTS),a
        ld hl,$C000
        ld a,(hl)
        cpl
        ld (hl),a
        cp (hl)
        jr z,.found
        ld a,b
        add a,$55
        ld b,a
        jr nc,.sub
        ld b,0
.found: exx
        ld d,$C0
        ld c,$3F
        ld ix,.done
        jp ram_test
.done:  ld a,e
        exx
        ld sp,STACK
        ld l,a
        ld a,b
        ld (RAMSUB),a
        push hl
        ld hl,REPORT
        ld (RPTR),hl
        ld a,7                  ; the sticks' lines go out
        out ($A0),a
        ld a,AYPORTS|$3F
        out ($A1),a
        ld a,$50
        out (ROWS),a
        ld a,3
        call segments
        ld a,1
        out (MAPPER+2),a
        in a,(MAPPER+2)
        inc a                   ; &FF: none
        ld (MSX2),a
        ld hl,keys_all
        ld de,key_wanted
        ld bc,KEYLINES
        ldir
        call vdp_memory
        push af
        ld a,(MSX2)
        or a
        call nz,v9938
        call vdp_screen
        ld hl,t_title
        call print
        pop bc
        pop hl
        push bc
        ld a,l
        or a
        call verdict
        ld hl,t_4000
        call print
        ld d,$40
        call test_16k
        ld hl,t_8000
        call print
        ld d,$80
        call test_16k
        ld hl,t_0000
        call print
        ld a,$FF
        ld d,0
        ld c,$40
        call far_test
        call far_say
        ld a,(MSX2)
        or a
        call nz,mapper_test
        call slots
        ld hl,t_video
        call print
        pop af
        call verdict
        ld a,(MSX2)
        or a
        call nz,v9938_say
        call vdp_modes
        ld hl,t_loops
        call print
        call vdp_loops
        ld a,(TURBO)
        or a
        call nz,r800
        ld hl,t_interrupts
        call print
        call vdp_interrupts
        ld a,(MSX2)
        or a
        call nz,clock
        ld a,(DISKSUB)
        inc a
        call nz,disk
        ld hl,t_ay
        call print
        call ay_check
        call verdict
        ld hl,ay_song
        call ay_play
        ld hl,300               ; the key's click
.click: ld a,l
        rrca
        and $80
        or $50
        out (ROWS),a
        ld b,120
.half:  djnz .half
        dec hl
        ld a,h
        or l
        jr nz,.click
        ld a,(TURBO)
        or a
        call nz,turbo_sound
        ld hl,t_done
        call print
.keys:  call keys_look
        jr .keys

; A to the last quarter's segment, and one less to each before it
segments:
        cpl
        and 3
        out (MAPPER+3),a
        inc a
        out (MAPPER+2),a
        inc a
        out (MAPPER+1),a
        inc a
        out (MAPPER),a
        ret

; 16K at D, or that there are none
test_16k:
        ld h,d
        ld l,0
        ld a,(hl)
        cpl
        ld (hl),a
        cp (hl)
        ld a,2
        jp nz,far_say
        ld c,$40
        ld ix,.done
        jp ram_test
.done:  ld a,e
        jp far_say

; how many segments the mapper has, and the second four of them
mapper_test:
        ld hl,t_mapper
        call print
        ld hl,TAG
        ld b,0
.write: dec b
        ld a,b
        out (MAPPER+2),a
        ld (hl),a
        or a
        jr nz,.write
.count: ld a,b
        out (MAPPER+2),a
        ld a,(hl)
        cp b
        jr nz,.end
        inc b
        jr nz,.count
.end:   ld a,b                  ; 0: all 256
        dec a
        call hex                ; the last one's number
        ld a,b
        dec a
        cp 7
        ld b,0                  ; and are they good?
        ld c,2
        jr c,.say
        ld c,0
        ld a,4
.next:  push af
        out (MAPPER+2),a
        push bc
        ld d,$80
        ld c,$40
        ld ix,.tested
        jp ram_test
.tested: pop bc
        ld a,c
        or e
        ld c,a
        pop af
        inc a
        cp 8
        jr nz,.next
.say:   ld a,1
        out (MAPPER+2),a
        ld a,' '
        call putc
        ld a,c
        jp far_say

; what is in the subslots of slot 3, and of slot 0 if it has any
slots:  ld a,$FF
        ld (DISKSUB),a
        ld hl,t_slots
        call print
        ld a,$3C                ; the last quarter shows slot 0
        out (SLOTS),a
        ld hl,SUBSLOTS
        ld (hl),$0C             ; only its second quarter: this runs in the first
        ld a,(hl)
        ld (hl),0
        ld b,a
        ld a,$FC
        out (SLOTS),a
        ld a,b
        sub $F3
        ld (TURBO),a
        jr nz,.not
        out ($E6),a             ; an MSX turbo R has a timer here, which this starts again; the FS-A1WX has none
        in a,($E7)
        inc a
        jr z,.zeros
        ld a,1
.zeros: ld (TURBO),a
        ld c,$08                ; its second quarter shows subslot 2, then 3
.zero:  ld hl,SUBSLOTS
        ld a,$3C
        out (SLOTS),a
        ld (hl),c
        ld a,$F0
        out (SLOTS),a
        ld a,'0'
        call putc
        ld a,c
        rrca
        rrca
        call .digit
        ld hl,$4000
        call name
        ld a,$3C
        out (SLOTS),a
        ld hl,SUBSLOTS
        ld (hl),0
        ld a,$FC
        out (SLOTS),a
        ld a,c
        add a,4
        ld c,a
        cp $10
        jr nz,.zero
        jr .three
.not:   xor a
        ld (TURBO),a
.three: ld a,(RAMSUB)           ; is slot 3 expanded? then what it is given comes back the other way
        ld hl,SUBSLOTS
        ld (hl),a
        cpl
        cp (hl)
        ret nz
        ld hl,look
        ld de,LOOK
        ld bc,look_end-look
        ldir
        ld c,0
.sub:   ld a,'3'
        call putc
        ld a,c
        call .digit
        ld a,(RAMSUB)
        and 3
        cp c
        ld hl,t_ram
        jr nz,.other
        call print
        jr .next
.other: call LOOK
        ld hl,NAMEAT
        call name
        ld hl,NAMEAT+16
        call name
        ld a,(NAMEAT+16)        ; the disk's?
        cp 'D'
        jr nz,.next
        ld a,c
        ld (DISKSUB),a
.next:  inc c
        ld a,c
        cp 4
        jr nz,.sub
        ret
.digit: and 3
        add a,'0'
        jp putc

; the name at HL, if there is one, and a space
name:   ld a,(hl)
        cp 'A'
        jr c,.end
        cp 'Z'+1
        call c,print
.end:   ld a,' '
        jp putc

; subslot C of slot 3's first bytes in the first quarter, and in the second. Runs in the RAM.
look:   ld a,(RAMSUB)
        and $F0
        ld b,a
        ld a,c
        add a,a
        add a,a
        or c
        or b
        ld (SUBSLOTS),a
        ld a,$FF
        out (SLOTS),a
        push bc
        ld hl,0
        ld de,NAMEAT
        ld bc,16
        ldir
        ld h,$40
        ld l,0
        ld c,16
        ldir
        pop bc
        ld a,$FC
        out (SLOTS),a
        ld a,(RAMSUB)
        ld (SUBSLOTS),a
        ret
look_end:

; --- the V9938 and V9958 ---
; the pairs at HL, a value and a register, up to one without its top bit
registers:
        ld a,(hl)
        out (VIDEOC),a
        inc hl
        ld a,(hl)
        inc hl
        out (VIDEOC),a
        rlca
        jr c,registers
        ret

; status register A
status: out (VIDEOC),a
        ld a,$8F
        out (VIDEOC),a
        in a,(VIDEOC)
        push af
        xor a
        out (VIDEOC),a
        ld a,$8F
        out (VIDEOC),a
        pop af
        ret

; the fifteen bytes at HL to the command's registers; waits, counting in DE
command:
        ld a,32
        out (VIDEOC),a
        ld a,$91
        out (VIDEOC),a
        ld bc,15<<8|INDIRECT
        otir
        ld de,0
.wait:  inc de
        ld a,2
        call status
        rrca
        jr c,.wait
        ret

; a byte in each of its eight banks; then each of its own modes, drawn by its commands
v9938:  ld hl,.setup
        call registers
        ld b,8
.write: dec b
        ld a,b
        call .bank
        ld a,$40
        out (VIDEOC),a
        ld a,b
        xor $5A
        out (VIDEO),a
        ld a,b
        or a
        jr nz,.write
        ld c,0
.read:  ld a,b
        call .bank
        xor a
        out (VIDEOC),a
        ld a,b
        xor $5A
        ld d,a
        ex (sp),hl
        ex (sp),hl
        in a,(VIDEO)
        cp d
        jr z,.same
        ld c,1
.same:  inc b
        ld a,b
        cp 8
        jr nz,.read
        ld a,c
        ld (BANKS),a
        xor a
        out (VIDEOC),a
        ld a,$8E
        out (VIDEOC),a

        ld hl,.modes
        ld b,4
.mode:  push bc
        ld a,(hl)
        inc hl
        push hl
        out (VIDEOC),a
        ld a,$80
        out (VIDEOC),a
        ld hl,c_fill
        call command
        ld (TOOK),de          ; how long that took
        call command
        call command
        call command
        ld b,8
        call vdp_wait
        ld hl,colours_other
        call palette
        ld b,3
        call vdp_wait
        ld hl,colours_own
        call palette
        pop hl
        pop bc
        djnz .mode
        ld a,1
        call status
        and $3E
        ld (CHIP),a
        ld hl,.yjk
        call nz,registers       ; the V9958: its other colours, and its scrolling
        ld b,8
        call vdp_wait
        ld hl,.back
        call registers
        ld hl,vdp_registers
        ld bc,16<<8|VIDEOC
        otir
        ret
.bank:  out (VIDEOC),a          ; bank A, and the address's low half
        ld a,$8E
        out (VIDEOC),a
        xor a
        out (VIDEOC),a
        ret
.modes: db $06,$08,$0A,$0E
.setup: db $40,$81, $1F,$82, $0A,$88, $00,$90, $00,$00
.yjk:   db $08,$99, $05,$9A, $03,$9B, $00,$00
.back:  db $08,$88, $00,$99, $00,$9A, $00,$9B, $00,$00

palette:
        xor a
        out (VIDEOC),a
        ld a,$90
        out (VIDEOC),a
        ld bc,32<<8|PALETTE
        otir
        ret
colours_other:
        db $00,0,$10,0,$20,0,$30,0,$40,0,$50,0,$60,0,$70,0,$07,0,$07,1,$07,2,$07,3,$07,4,$07,5,$07,6,$07,7
colours_own:
        db $00,0,$00,0,$11,6,$33,7,$17,1,$27,3,$51,1,$27,6,$71,1,$73,3,$61,6,$64,6,$11,4,$65,2,$55,5,$77,7

; from x, y; to x, y; size; colour; direction; what
c_fill: dw 0,0, 0,0, 256,212
        db $24,0,$C0            ; bytes all the same
        dw 0,0, 20,30, 100,60
        db $07,0,$83            ; dots, turned round
        dw 0,0, 10,190, 200,150
        db $0F,$08,$70          ; a line
        dw 0,0, 128,100, 100,100
        db $00,0,$D0            ; a copy

v9938_say:
        ld hl,t_128
        call print
        ld a,(BANKS)
        or a
        call verdict
        ld a,' '
        call putc
        ld a,(CHIP)
        call hex
        ld a,' '
        call putc
        ld hl,(TOOK)
        jp hex16

; --- the MSX2's clock and its memory, the kanji ROM and the byte that says if it was on before ---
clock:  ld hl,t_clock
        call print
        ld d,$D8
        ld e,8                  ; it runs
        call .set
        ld d,12
.digit: ld a,d
        out ($B4),a
        in a,($B5)
        and 15
        add a,'0'
        call putc
        dec d
        jp p,.digit
        ld d,13
        ld e,10
        call .set
        ld d,0
        ld e,5
        call .set
        in a,($B5)
        cp $F5
        push af
        ld a,' '
        call putc
        pop af
        call verdict
        ld a,8                  ; the font's name is at the start of the kanji numbered 8
        out ($D8),a
        xor a
        out ($D9),a
        ld a,' '
        call putc
        ld b,4
.kanji: in a,($D9)
        cp $FF
        jr nz,.there
        ld a,'-'
.there: call putc
        djnz .kanji
        ld a,' '
        call putc
        in a,($F4)
        jp hex
.set:   ld a,d
        out ($B4),a
        ld a,e
        out ($B5),a
        ret

; --- the disk's controller, whichever it is, in subslot DISKSUB ---
disk:   ld hl,t_disk
        call print
        ld a,(DISKSUB)
        add a,a
        add a,a
        ld b,a
        ld a,(RAMSUB)
        and $F3
        or b
        ld (SUBSLOTS),a
        ld a,$D0                ; a WD2793 at &7FF8
        ld ($7FF8),a
        call .short
        ld hl,$7FF9
        ld (hl),$55
        inc hl
        ld (hl),$AA
        call .short
        ld a,(hl)
        cp $AA
        jr nz,.other
        dec hl
        ld a,(hl)
        cp $55
        call verdict
        ld a,' '
        call putc
        dec hl
        ld (hl),$08             ; to track 0
        ld de,0
.busy:  call .short
        bit 0,(hl)
        jr z,.there
        dec de
        ld a,d
        or e
        jr nz,.busy
.there: ld a,(hl)
        call hex
        inc hl
        ld a,(hl)
        call hex
        jr .end
.other: ld hl,$7FFA             ; or a TC8566: its status, its data after it, what switches it on
        ld de,$7FF8
        ld a,(TURBO)
        or a
        jr z,.at
        ld hl,$7FF4
        ld de,$7FF2
.at:    xor a
        ld (de),a
        call .short
        ld a,$14                ; the motor and the first drive
        ld (de),a
        call .short
        ld a,(hl)
        call hex
        ld a,8                  ; why it interrupted
        call .tell
        call .ask
        call hex
        ld a,(hl)               ; another byte?
        and $40
        call nz,.ask
        ld a,4                  ; the first drive
        call .tell
        xor a
        call .tell
        call .ask
        call hex
        xor a
        ld (de),a
.end:   ld a,(RAMSUB)
        ld (SUBSLOTS),a
        ret
.tell:  push af
        call .short
        pop af
        inc hl
        ld (hl),a
        dec hl
        ret
.ask:   call .short
        inc hl
        ld a,(hl)
        dec hl
        ret
.short: ld b,60
.wait:  djnz .wait
        ret

; --- the turbo R ---
r800:   ld hl,t_r800
        call print
        ld a,6
        out ($E4),a
        ld a,$40                ; the R800 goes on, from its reset, and the Z80 stops here until it is its turn again
        out ($E5),a
        nop
        ld hl,(TOOK)
        call hex16
        ld a,' '
        call putc
        ld hl,(TOOK+2)
        call hex16
        ld a,' '
        call putc
        out ($E6),a             ; its counter of 255.7 kHz
        ld b,0
.wait:  djnz .wait
        in a,($E7)
        call hex
        in a,($E6)
        jp hex

fast:   ld sp,STACK-$100
        ld hl,1234
        ld bc,567
        db $ED,$C3              ; muluw hl,bc
        ld (TOOK+2),hl
        call vdp_frame
        call vdp_frame
        ld de,0
.loop:  inc de
        call vdp_status
        rlca
        jr nc,.loop
        ld (TOOK),de
        ld a,6
        out ($E4),a
        ld a,$60
        out ($E5),a
        nop
        jr $

; three notes of the FM sound, then a wave from the converter, and a few bytes for the MIDI port
turbo_sound:
        ld a,2                  ; the machine is heard
        out ($A5),a
        ld hl,.fm
.next:  ld a,(hl)
        inc hl
        cp $FF
        jr z,.wave
        cp $FE
        jr z,.pause
        out ($7C),a
        ld b,8
.short: djnz .short
        ld a,(hl)
        inc hl
        out ($7D),a
        ld b,20
.long:  djnz .long
        jr .next
.pause: ld b,10
        call vdp_wait
        jr .next
.wave:  ld a,3
        out ($A5),a
        ld bc,2000
.sample: ld a,c
        add a,a
        add a,a
        out ($A4),a
.tick:  in a,($A4)              ; until its counter of 15.75 kHz moves on
        ld d,a
.same:  in a,($A4)
        cp d
        jr z,.same
        dec bc
        ld a,b
        or c
        jr nz,.sample
        ld a,2
        out ($A5),a
        ld hl,t_midi
        call print
        ld a,$16                ; the 8254: a clock of 500 kHz for the 8251
        out ($EF),a
        ld a,8
        out ($EC),a
        xor a
        out ($E9),a
        out ($E9),a
        out ($E9),a
        ld a,$40
        out ($E9),a
        ld a,$4E
        out ($E9),a
        ld a,$03
        out ($E9),a
        ld hl,.note
        ld c,3
.send:  ld b,0
.ready: in a,($E9)
        rrca
        jr c,.go
        djnz .ready
.go:    ld a,(hl)
        inc hl
        out ($E8),a
        ld b,200
.gap:   djnz .gap
        dec c
        jr nz,.send
        in a,($E9)
        jp hex
.note:  db $90,60,64
.fm:    db $0E,0, $30,$30, $10,$AC, $20,$18, $FE
        db $31,$40, $11,$20, $21,$19, $FE
        db $0E,$20, $16,$20, $17,$50, $18,$C0, $26,$05, $27,$05, $28,$01, $0E,$38, $FE
        db $20,$08, $21,$09, $0E,0, $FE, $FF

ay_write:
        push af
        ld a,e
        out ($A0),a
        pop af
        out ($A1),a
        ret
ay_read:
        ld a,e
        out ($A0),a
        in a,($A2)
        ret
wait:   jp vdp_wait

; eleven rows, the two sticks, and the turbo R's PAUSE, which stays down
read_line:
        ld a,c
        cp 11
        jr nc,.sticks
        or $50
        out (ROWS),a
        in a,(KEYS)
        cpl
        ret
.sticks: cp 13
        jr z,.pause
        ld a,15
        out ($A0),a
        ld a,c
        cp 11
        ld a,$0F
        jr z,.first
        ld a,$4F
.first: out ($A1),a
        ld a,14
        out ($A0),a
        in a,($A2)
        cpl
        and $3F
        ret
.pause: ld a,(TURBO)
        or a
        ret z
        in a,($A7)
        and 1
        ret

keys_all: ds 11,$FF
        db $3F,$3F,0

t_title: db "VITRINE TEST ROM - MSX",13,"RAM ",0
t_4000: db ", 4000 ",0
t_8000: db ", 8000 ",0
t_0000: db ", 0 ",0
t_mapper: db 13,"MAPPER ",0
t_slots: db 13,"SLOTS ",0
t_ram:  db "RAM ",0
t_video: db 13,"PICTURE MEMORY ",0
t_128:  db ", 128K ",0
t_loops: db 13,"LOOPS IN A FRAME ",0
t_r800: db ", R800 ",0
t_interrupts: db 13,"INTERRUPTS IN 32 FRAMES ",0
t_clock: db 13,"CLOCK ",0
t_disk: db 13,"DISK CONTROLLER ",0
t_ay:   db 13,"AY ",0
t_midi: db ", MIDI ",0
t_done: db ", DONE",13,0

        include "../common/z80_ram_test.asm"
        include "../common/z80_far.asm"
        include "../common/z80_report.asm"
        include "../common/z80_vdp.asm"
        include "../common/z80_vdp_ports.asm"
        include "../common/z80_ay.asm"
        include "../common/font.asm"
