; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What the test ROMs of the CPC and the machines like it have in common. It tests all of the first 64K, counts the banks
; beyond it and tries their arrangements, looks for the ROMs in their places, says what the CRTC lets be read, tries the PSG
; through the PPI, the disk controller, the speech unit and the printer, plays, and then shows every key and joystick.
; The interrupts change the picture on the way down: seventeen rows of 80 letters, bars in four colours, bars in sixteen,
; and the border with each.
; The machine's own file gives start_interrupts, machine_test and key_wanted.
GATE    equ $7F00
CRTREG  equ $BC00
CRTDATA equ $BD00
CRTSTAT equ $BE00
CRTREAD equ $BF00
UPPER   equ $DF00
PRINTER equ $EF00
PPIA    equ $F400
PPIB    equ $F500
PPIC    equ $F600
PPISET  equ $F700
MOTOR   equ $FA7E
FDC     equ $FB7E
FDCDATA equ $FB7F
SPEECH  equ $FBEE               ; the SSA-1
SPEECH2 equ $FBFE               ; Dk'tronics'
AYPORTS equ $00
FIELD   equ 1

VARS    equ $8000
PHASE   equ VARS+8
INTERRUPTS equ VARS+9
REPORT  equ $8040
MOVED   equ $8800
TUNE    equ $8C00
STACK   equ $8F00
SCREEN  equ $C000
TAG     equ $3FF0               ; in every page, where the screen shows nothing
KEYLINES equ 11

        org $0000
        di
        im 1
        ld bc,GATE+$8A          ; the lower ROM, not the upper, and 640 dots
        out (c),c
        ld bc,GATE+$C0
        out (c),c
        ld d,$40
        ld c,$C0
        ld ix,start
        jp ram_test

        org $0038               ; 300 times a second, first as the picture ends, and then every 52 lines
        push af
        push bc
        push hl
        ld hl,INTERRUPTS
        inc (hl)
        dec hl                  ; PHASE
        ld b,PPIB>>8
        in a,(c)
        rra
        jr nc,.later
        ld (hl),$FF
        ld a,(TICKS)
        inc a
        ld (TICKS),a
.later: inc (hl)
        ld a,(hl)
        add a,a
        and 14
        ld c,a
        ld b,0
        ld hl,phases
        add hl,bc
        ld bc,GATE+$10          ; the border's turn
        out (c),c
        ld c,(hl)
        out (c),c
        inc hl
        ld c,(hl)
        out (c),c
        pop hl
        pop bc
        pop af
        ei
        ret
phases: db $44,$8A, $44,$8A, $55,$8A, $57,$8A, $5C,$89, $58,$88, $44,$8A, $44,$8A

start:  ld sp,STACK
        ld a,e
        ld (FAULTS),a
        ld hl,low_off           ; the first 16K, from the RAM, for its ROM has to go
        ld de,MOVED
        ld bc,low_end-low_off
        ldir
        ld ix,MOVED+low_on-low_off
        jp MOVED
low_done:
        ld a,(FAULTS)
        or e
        ld (FAULTS),a
        ld hl,REPORT
        ld (RPTR),hl

        ld hl,crtc              ; 312 lines of 64, 25 rows of 40
        ld bc,CRTREG
.crtc:  out (c),c
        inc b
        ld a,(hl)
        inc hl
        out (c),a
        dec b
        inc c
        ld a,c
        cp 16
        jr nz,.crtc
        ld hl,inks
        ld bc,GATE
.ink:   out (c),c
        ld a,(hl)
        inc hl
        out (c),a
        inc c
        ld a,c
        cp 16
        jr nz,.ink
        ld bc,PPISET+$82
        out (c),c
        call bars
        call start_interrupts
        ei

        ld hl,t_title
        call print
        ld a,(FAULTS)
        or a
        call verdict
        call banks
        call roms
        ld hl,t_crtc            ; the status, and the first and the last that can be read
        call print
        ld c,0
        call crtc_read
        ld b,CRTSTAT>>8
        in a,(c)
        and $9F                 ; not where the beam is
        call hex
        ld a,' '
        call putc
        ld c,12
        call crtc_read
        call hex
        ld c,31
        call crtc_read
        call hex
        ld hl,t_ay
        call print
        call ay_check
        call verdict
        ld hl,t_loops
        call print
        call count_loops
        call fdc_check
        call machine_test
        call speech
        call printer
        ld hl,t_sound
        call print
        ld hl,ay_song
        call ay_play
        ld bc,PPIC+$10          ; the tape's motor, and a tone to it
.tape:  ld a,$30
        out (c),a
        ld l,60
.high:  dec l
        jr nz,.high
        ld a,$10
        out (c),a
        ld l,60
.low:   dec l
        jr nz,.low
        dec e
        jr nz,.tape
        xor a
        out (c),a
        ld hl,t_done
        call print
.look:  call keys_look
        ld b,1
        call wait
        jr .look

; Run from the RAM: the lower ROM goes, and comes back.
low_off: ld bc,GATE+$8E
        out (c),c
        ld d,0
        ld c,$40
        include "../common/z80_ram_test.asm"
low_on: ld bc,GATE+$8A
        out (c),c
        jp low_done
low_end:

; Rows 17 to 22 in four colours, then sixteen bars of the sixteen.
bars:   ld de,SCREEN+17*80
        ld b,8                  ; the lines
.line:  push bc
        push de
        ld b,8
.row:   push bc
        ld a,b
        cp 3
        ld hl,four
        jr nc,.kind
        ld hl,sixteen
.kind:  ld b,16
.bar:   ld a,(hl)
        inc hl
        ld (de),a
        inc de
        ld (de),a
        inc de
        ld (de),a
        inc de
        ld (de),a
        inc de
        ld (de),a
        inc de
        djnz .bar
        pop bc
        djnz .row
        pop de
        ld hl,$800
        add hl,de
        ex de,hl
        pop bc
        djnz .line
        ret

; Every page of the banks gets its number in the second quarter, and the ones that keep it are counted. Then the other
; arrangements of the first bank.
banks:  ld hl,t_banks
        call print
        di
        ld e,31
.mark:  call .select
        ld a,e
        ld (TAG+$4000),a
        dec e
        bit 7,e
        jr z,.mark
        ld bc,GATE+$C0
        out (c),c
        ld a,$EE
        ld (TAG+$4000),a
        ld a,$DD
        ld (TAG+$C000),a
        ld de,$0000             ; D how many
.count: call .select
        ld a,(TAG+$4000)
        cp e
        jr nz,.none
        inc d
.none:  inc e
        ld a,e
        cp 32
        jr nz,.count
        ld bc,GATE+$C0
        out (c),c
        ld e,0
        ld a,d
        or a
        jr z,.said
        ld bc,GATE+$C1          ; the last quarter from the bank
        out (c),c
        ld a,(TAG+$C000)
        cp 3
        jr z,.two
        inc e
.two:   ld bc,GATE+$C2          ; all four, and so no stack
        out (c),c
        ld a,(TAG+$4000)
        ld h,a
        ld a,(TAG+$8000)
        ld l,a
        ld a,(TAG+$C000)
        inc bc                  ; and the last where the second was
        out (c),c
        cp 3
        jr z,.three
        inc e
.three: ld a,(TAG+$4000)
        ld bc,GATE+$C0
        out (c),c
        cp $DD
        jr z,.four
        inc e
.four:  ld bc,$0102
        or a
        sbc hl,bc
        jr z,.said
        inc e
.said:  ei
        ld a,d
        push de
        call hex
        ld a,' '
        call putc
        pop de
        ld a,e
        or a
        jp verdict
.select:                        ; page E into the second quarter
        ld a,e
        add a,a
        and $38
        ld c,a
        ld a,e
        and 3
        or c
        or $C4
        ld bc,GATE
        out (c),a
        ret

; What the ROMs in places 0, 7 and 1 begin with; one that is there ends with the opposite.
roms:   ld hl,t_roms
        call print
        ld e,0
        ld a,0
        call .one
        ld a,7
        call .one
        ld a,1
        call .one
        ld a,e
        or a
        jp verdict
.one:   di
        ld bc,UPPER
        out (c),a
        ld bc,GATE+$82
        out (c),c
        ld hl,($C000)
        ld a,($FFFF)
        ld h,a
        ld bc,GATE+$8A
        out (c),c
        ei
        ld a,l
        push hl
        push de
        call hex
        ld a,' '
        call putc
        pop de
        pop hl
        ld a,l
        and h
        inc a
        ret z                   ; nothing there: all ones
        ld a,l
        cpl
        cp h
        ret z
        inc e
        ret

crtc_read:                      ; register C to A
        ld b,CRTREG>>8
        out (c),c
        ld b,CRTREAD>>8
        in a,(c)
        ret

fdc_check:                      ; status, drive 0's, the interrupt's two after a way to track 0, drive 0's again
        ld hl,t_disk
        call print
        ld bc,FDC
        in a,(c)
        cp $FF
        ld hl,t_none
        jp z,print
        call hex
        ld bc,MOTOR
        ld a,1
        out (c),a
        ld b,25
        call wait
        call .drive
        call hex
        ld a,7
        call .tell
        xor a
        call .tell
        ld b,100
.wait:  push bc
        ld b,1
        call wait
        ld a,8
        call .tell
        call .ask
        ld e,a
        cp $80
        call nz,.ask
        ld d,a
        pop bc
        ld a,e
        and $20
        jr nz,.there
        djnz .wait
.there: ld a,e
        push de
        call hex
        pop de
        ld a,d
        call hex
        call .drive
        ld bc,MOTOR
        ld e,0
        out (c),e
        jp hex
.drive: ld a,4
        call .tell
        xor a
        call .tell
.ask:   push hl
        push bc
        ld l,0
        ld bc,FDC
.full:  in a,(c)
        and $C0
        cp $C0
        jr z,.byte
        dec l
        jr nz,.full
        ld a,$EE
        jr .asked
.byte:  inc c
        in a,(c)
.asked: pop bc
        pop hl
        ret
.tell:  push hl
        push bc
        ld h,a
        ld l,0
        ld bc,FDC
.empty: in a,(c)
        and $C0
        cp $80
        jr z,.go
        dec l
        jr nz,.empty
.go:    inc c
        out (c),h
        pop bc
        pop hl
        ret

; Either speech unit says a few sounds. The SSA-1 has "ready" in bit 6, low, and Dk'tronics' in bit 7.
speech: ld hl,t_speech
        call print
        ld e,$40
        ld bc,SPEECH
        in a,(c)
        cp $BF
        jr z,.say
        ld e,$80
        ld bc,SPEECH2
        in a,(c)
        cp $7F
        ld hl,t_none
        jp nz,print
.say:   push de
        push bc
        ld a,e
        call hex
        pop bc
        pop de
        ld hl,words
.next:  ld a,(hl)
        inc hl
        cp $FF
        ret z
        out (c),a
.busy:  in a,(c)
        and e
        jr nz,.busy
        jr .next

; "BUSY" is high with no printer. Each letter has the strobe low, high and low.
printer: ld hl,t_printer
        call print
        ld b,PPIB>>8
        in a,(c)
        and $40
        ld hl,t_none
        jp nz,print
        ld hl,t_paper
        ld bc,PRINTER
.letter: ld a,(hl)
        inc hl
        or a
        jr z,.done
        out (c),a
        or $80
        out (c),a
        and $7F
        out (c),a
        jr .letter
.done:  ld hl,t_good
        jp print

ay_write:                       ; A to register E
        push bc
        push af
        call ay_select
        pop af
        push af
        ld b,PPIA>>8
        out (c),a
        ld bc,PPIC+$80
        out (c),c
        ld bc,PPIC
        out (c),c
        pop af
        pop bc
        ret
ay_select:
        ld b,PPIA>>8
        out (c),e
        ld bc,PPIC+$C0
        out (c),c
        ld bc,PPIC
        out (c),c
        ret
ay_read:                        ; register E to A
        push bc
        call ay_select
        ld bc,PPISET+$92
        out (c),c
        ld bc,PPIC+$40
ay_take: out (c),c
        ld b,PPIA>>8
        in a,(c)
        ld bc,PPIC
        out (c),c
        ld bc,PPISET+$82
        out (c),c
        pop bc
        ret

read_line:                      ; line C of the keys: the PSG's port, as port C chooses
        push bc
        push de
        ld a,c
        or $40
        ld d,a
        ld e,14
        call ay_select
        ld bc,PPISET+$92
        out (c),c
        ld b,PPIC>>8
        ld c,d
        pop de
        call .take
        cpl
        pop bc
        ret
.take:  push bc
        jr ay_take

at_line:                        ; eight to a row
        ld a,c
        and 7
        ld e,a
        add a,a
        add a,a
        add a,a
        add a,e
        ld (CURSOR),a
        ld a,c
        rrca
        rrca
        rrca
        and 31
        add a,14
        ld (CURSOR+1),a
        ret

putscr: push hl
        push de
        push bc
        cp 13
        jr z,.line
        sub 32
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,font
        add hl,de
        push hl
        ld hl,(CURSOR)
        ld a,l
        ld l,h                  ; the row times 80
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        ld d,h
        ld e,l
        add hl,hl
        add hl,hl
        add hl,de
        ld e,a
        ld d,SCREEN>>8
        add hl,de
        pop de
        ld b,8
.dots:  ld a,(de)
        ld (hl),a
        inc de
        ld a,h
        add a,8
        ld h,a
        djnz .dots
        ld hl,CURSOR
        inc (hl)
        jr .out
.line:  ld hl,(CURSOR)
        ld l,0
        inc h
        ld (CURSOR),hl
.out:   pop bc
        pop de
        pop hl
        ret

wait:   ld a,(TICKS)            ; B pictures
        push hl
        ld hl,TICKS
.same:  cp (hl)
        jr z,.same
        pop hl
        djnz wait
        ret

        include "../common/z80_report.asm"
        include "../common/z80_loops.asm"
        include "../common/z80_ay.asm"
        include "../common/font.asm"

crtc:   db 63,40,46,$8E, 38,0,25,30, 0,7,0,0, $30,0,0,0
inks:   db $54,$4B,$4C,$52, $4A,$4D,$53,$55, $5C,$56,$5F,$4E, $4F,$5B,$40,$5E
four:   db $00,$F0,$0F,$FF,$00,$F0,$0F,$FF,$00,$F0,$0F,$FF,$00,$F0,$0F,$FF
sixteen: db $00,$C0,$0C,$CC,$30,$F0,$3C,$FC,$03,$C3,$0F,$CF,$33,$F3,$3F,$FF
words:  db 1,2,3,0,3,2,1,0,$FF

t_title: db "VITRINE'S TEST ROM FOR THE CPC",13,"RAM ",0
t_banks: db ", BANKS ",0
t_roms: db 13,"ROMS ",0
t_crtc: db 13,"CRTC ",0
t_ay:   db 13,"PSG ",0
t_loops: db 13,"LOOPS ",0
t_disk: db 13,"DISK ",0
t_speech: db 13,"SPEECH ",0
t_printer: db 13,"PRINTER ",0
t_paper: db "VITRINE",13,10,0
t_sound: db 13,"SOUND ",0
t_done: db "DONE",0
t_none: db "NONE",0
