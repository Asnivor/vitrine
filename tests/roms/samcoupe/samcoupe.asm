; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the SAM Coupé, 4K eight times over in its 32K. It tests two pages of RAM and looks for the others,
; the external memory's too; tries RAM in the ROM's place, its write protection and the ROM's second half; shows all four
; modes in one picture, changed by line interrupts; reads the raster's line; sends a byte to MIDI and waits for its
; interrupt; asks both disk controllers, or an Atom in the second one's place, and the clocks; plays the SAA 1099, the beeper,
; a Quazar SID and a VoiceBox; and shows the keyboard, joysticks and mouse buttons.
        cpu z80
STATUS  equ $F9                 ; written: the line that interrupts
LMPR    equ $FA                 ; 7 page 0-3FFF can't be written, 6 the second ROM at C000, 5 RAM at 0
HMPR    equ $FB                 ; 7 external memory from 8000, by the next two
LEPR    equ $80
HEPR    equ $81
VMPR    equ $FC                 ; 6-5 the mode, 4-0 its page
BORDER  equ $FE
SOUND   equ $FF
VARS    equ $4000               ; page 1
ZONE    equ VARS+8              ; the picture's next part
MIDIS   equ VARS+10
KIND    equ VARS+11
MOUSE   equ VARS+12
HELD    equ VARS+32
REPORT  equ $4100
RUN     equ $4400
STACK   equ $5000
COLUMNS equ 64
ROWS    equ 13
LINES   equ 11

        org 0
        di
        xor a
        out (LMPR),a
        out (BORDER),a
        jp start
        ds $38-$,0
        push af
        push hl
        in a,(STATUS)
        bit 3,a
        jr nz,.line
        ld hl,TICKS             ; the frame's
        inc (hl)
        ld hl,zones
        jr .zone
.line:  rrca
        jr c,.midi
        ld hl,(ZONE)
.zone:  ld a,(hl)
        out (VMPR),a
        inc hl
        ld a,(hl)
        out (STATUS),a
        inc hl
        ld (ZONE),hl
        jr .done
        ds $66-$,0
        retn
.midi:  ld hl,MIDIS
        inc (hl)
.done:  ex (sp),hl              ; it is held for 128 T-states
        ex (sp),hl
        ex (sp),hl
        ex (sp),hl
        pop hl
        pop af
        ei
        ret

start:  ld a,1
        out (HMPR),a
        ld d,$80
        ld c,$80
        ld ix,.tested
        jp ram_test
.tested:
        ld sp,STACK
        ld hl,REPORT
        ld (RPTR),hl
        push de
        xor a                   ; the other pages
        call pages
        push af
        ld a,1
        call pages
        push af
        call pictures
        ld hl,zones
        ld (ZONE),hl
        in a,(STATUS)           ; (any old interrupt has gone by then)
        im 1
        ei
        ld hl,t_title
        call print
        pop bc
        pop af
        pop de
        push bc
        push af
        ld a,e
        call verdict
        ld hl,t_pages
        call print
        pop af
        call hex
        ld hl,t_external
        call print
        pop af
        call hex
        ld hl,t_paging
        call print
        call paging
        call verdict
        ld hl,t_rom
        call print
        call second_rom
        call verdict
        ld hl,t_loops
        call print
        call count_loops
        ld hl,t_raster
        call print
        call raster
        call verdict
        ld hl,t_midi
        call print
        call midi
        call verdict
        ld hl,t_disk
        call print
        ld c,$E0
        call wd_test
        ld hl,t_disk2
        call print
        in a,($F0)
        inc a
        jr z,.atom
        ld c,$F0
        call wd_test
        jr .clocks
.atom:  call atom
.clocks:
        call clocks
        call mouse
        ld hl,t_sound
        call print
        ld hl,saa
        call play
        call beeps
        ld hl,sid
        call play
        call speak
        ld hl,shows             ; the border, and no picture
.show:  ld a,(hl)
        out (BORDER),a
        inc hl
        ld b,8
        call wait
        or a
        jr nz,.show
        ld hl,t_done
        call print
        jp matrix

; How many pages of RAM there are: A = 0 for the machine's, 1 for the external. The first round writes them, the
; second looks. Page 1 is ours, and counted without a look.
pages:  ld (KIND),a
        call .all
.all:   ld b,64
        ld c,0
.page:  dec b
        ld a,(KIND)
        or a
        jr nz,.external
        ld a,b
        cp 32
        jr nc,.next
        dec a
        jr z,.good
        ld a,b
        out (HMPR),a
        jr .look
.external:
        ld a,b
        out (LEPR),a
        inc a
        out (HEPR),a
        ld a,$80
        out (HMPR),a
.look:  ld hl,$8000
        ld e,0
.byte:  ld a,b
        rlca
        rlca
        rlca
        xor h
        ld d,a
        ld a,(hl)
        cp d
        jr z,.same
        ld e,1
.same:  ld (hl),d
        inc h
        bit 6,h
        jr z,.byte
        dec e
        jr z,.next
.good:  inc c
.next:  ld a,b
        or a
        jr nz,.page
        ld a,c
        ret

; RAM where this ROM is, from a copy in page 1. A = 0: good
paging: ld hl,.code
        ld de,RUN
        ld bc,.end-.code
        ldir
        xor a
        out (HMPR),a
        ld hl,$8123
        ld (hl),$5A
        ld l,$24
        ld (hl),$A5
        di
        call RUN
        ei
        ld hl,$8123
        cp (hl)
        jr nz,.bad
        inc l
        ld a,(hl)
        sub $A5
        ret
.bad:   ld a,1
        ret
.code:  ld a,$20
        out (LMPR),a
        ld hl,$0123
        ld a,(hl)               ; 5A, which goes back the other way round
        cpl
        ld (hl),a
        ld a,$A0
        out (LMPR),a
        inc l
        ld (hl),0               ; protected
        xor a
        out (LMPR),a
        ld a,$A5
        ret
.end:

; The second half of the ROM, which is the same as this
second_rom:
        ld a,$40
        out (LMPR),a
        ld hl,0
        ld de,$C000
.byte:  ld a,(de)
        cp (hl)
        jr nz,.end
        inc e
        inc l
        jr nz,.byte
.end:   push af
        xor a
        out (LMPR),a
        pop af
        ret z
        ld a,1
        ret

; HPEN: 192 in the border, then the first line. A = 0: good
raster: ld bc,$01F8
.shown: in a,(c)
        cp 192
        jr nz,.shown
.border: in a,(c)
        cp 192
        jr z,.border
        or a
        ret

; A byte to MIDI: it says that it is busy, interrupts, and is ready again
midi:   xor a
        ld (MIDIS),a
        ld bc,$00F8
        ld a,$55
        out ($FD),a
        in a,(c)
        and 2
        xor 2
        ret nz
        halt
        halt
        in a,(c)
        and 2
        ret nz
        ld a,(MIDIS)
        dec a
        ret

; An Atom, or an Atom Lite, which has a clock of its own at 1D
atom:   ld hl,t_atom
        call print
        ld a,$1D
        out ($F5),a
        ld bc,$F7F6
        call dallas
        jr nz,.status
        ld hl,t_lite
        call print
.status:
        ld a,$37
        out ($F5),a
        in a,($F6)
        call hex
        in a,($F7)
        jp hex

; A Dallas clock whose register is chosen at port C and read at port B. Z: it is there
dallas: ld a,$0A                ; its second bank
        out (c),a
        ld a,c
        ld c,b
        ld b,a
        ld a,$30
        out (c),a
        ld a,c
        ld c,b
        ld b,a
        ld a,$40
        out (c),a
        ld c,b
        in a,(c)
        cp $78
        ret

clocks: ld bc,$FEEF             ; a Dallas clock
        ld a,$0A
        out (c),a
        inc b
        ld a,$30
        out (c),a
        dec b
        ld a,$40
        out (c),a
        inc b
        in a,(c)
        cp $78
        ld hl,t_dallas
        call z,print
        ld bc,$F0EF             ; the SAMBUS's clock
        in a,(c)
        inc a
        ret z
        ld hl,t_clock
        call print
        ld bc,$B0EF             ; the date's digits
.digit: in a,(c)
        and $0F
        or '0'
        call putc
        ld a,b
        sub $10
        ld b,a
        cp $50
        jr nz,.digit
        ret

; The mouse answers the fourth of some quick reads with its movement, which is 0
mouse:  call mouse_reads
        in a,(c)
        and $0F
        ld (MOUSE),a
        ret nz
        ld hl,t_mouse
        jp print
mouse_reads:                    ; A = the buttons
        ld b,40
.wait:  djnz .wait
        ld bc,$FFFE
        in a,(c)
        in a,(c)
        in a,(c)
        ret

; HL's list: a port's high byte, its low byte and what goes there; 0,n waits; 0,0 ends
play:   ld b,(hl)
        inc hl
        ld c,(hl)
        inc hl
        ld a,c
        cp SOUND
        jr z,.saa
        cp $D4
        jr z,.write
        ld b,c
        or a
        ret z
        call wait
        jr play
.write: ld a,(hl)
        inc hl
        out (c),a
        jr play
.saa:   ld a,b                  ; the SAA 1099's register goes to 01FF, then its value to 00FF
        ld b,1
        out (c),a
        dec b
        jr .write

beeps:  ld e,100
.beep:  ld a,$12
        out (BORDER),a
        ld b,0
.on:    djnz .on
        ld a,2
        out (BORDER),a
.off:   djnz .off
        dec e
        jr nz,.beep
        ret

; Blue Alpha's VoiceBox
speak:  ld bc,$FF7F
        in a,(c)
        and $FE
        cp $18
        ret nz
        ld hl,t_voice
        call print
        ld e,6
.sound: in a,(c)
        rrca
        jr c,.sound
        ld a,e
        and 3
        out (c),a
        dec e
        jr nz,.sound
        ret

readline:
        ld a,c
        cp 8
        jr z,.ninth
        jr nc,.others
        push bc
        ld b,a
        ld a,$7F
        inc b
.select: rlca
        djnz .select
        ld b,a
        ld c,STATUS
        in a,(c)
        and $E0
        push af
        ld c,BORDER
        in a,(c)
        and $1F
        ld c,a
        pop af
        or c
        pop bc
        ret
.ninth: ld a,$FF
        in a,(BORDER)
        or $E0
        push bc
        ld b,a
        ld a,(MOUSE)            ; whose port it is too
        or a
        ld a,b
        pop bc
        ret nz
        ld a,$FF
        ret
.others:
        cp 9
        jr nz,.stick
        ld a,(MOUSE)
        or a
        ld a,$FF
        ret nz
        push bc
        call mouse_reads
        pop bc
        or $F8
        ret
.stick: in a,($1F)              ; Kempston's
        cp $FF
        ret z
        cpl
        ret

; The parts of the picture that aren't text, and the colours
pictures:
        ld a,2
        out (HMPR),a
        call .clear
        ld a,4                  ; mode 4, lines 112 to 143: bars, then every pair
        out (HMPR),a
        ld hl,$B800
.bars:  ld a,l
        and $78
        rlca
        ld c,a
        ld a,l
        and $78
        rrca
        rrca
        rrca
        or c
        bit 6,h
        jr z,.bar
        ld a,l
        add a,a
.bar:   ld (hl),a
        inc hl
        ld a,h
        cp $C8
        jr nz,.bars
        ld a,6                  ; mode 2, from line 144, and mode 1 in the next page
        out (HMPR),a
        ld hl,$8000
.dots:  ld (hl),$F0
        ld a,l
        cpl
        set 6,h
        ld (hl),a
        res 6,h
        inc hl
        ld a,h
        cp $98
        jr nz,.dots
        ld hl,$A000
.colours:
        ld a,l
        rrca
        ld (hl),a
        inc hl
        ld a,h
        cp $B8
        jr nz,.colours
        ld hl,$D800
.attributes:
        ld (hl),l
        inc hl
        ld a,h
        cp $DB
        jr nz,.attributes
        ld hl,palette+15
        ld bc,$10F8
.colour: ld a,(hl)
        dec hl
        dec b
        out (c),a
        jr nz,.colour
        ret
.clear: ld hl,$8000
        ld de,$8001
        ld bc,$5FFF
        ld (hl),0
        ldir
        ret

; The character A at the cursor: in mode 3 each dot has two bits
putscr: push bc
        push de
        push hl
        cp 13
        jr z,.newline
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,letters-32*8
        add hl,de
        ld a,2
        out (HMPR),a
        ld a,(CURSOR+1)
        add a,a
        add a,a
        or $80
        ld d,a
        ld a,(CURSOR)
        add a,a
        ld e,a
        ld b,8
.line:  push bc
        ld c,(hl)
        inc hl
        call .half
        inc e
        call .half
        ld a,e
        add a,127
        ld e,a
        jr nc,.same
        inc d
.same:  pop bc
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
        ret
.half:  ld b,4
.dot:   rlc c
        rla
        rrc c
        rla
        rlc c
        djnz .dot
        ld (de),a
        ret

zones:  db $42,112, $64,144, $26,168, $07,$FF
palette: db $00,$11,$22,$7F,$44,$55,$66,$33, $08,$01,$02,$70,$04,$05,$06,$07
shows:  db $01,$04,$25,$87,0
saa:    db $1C,SOUND,2, $1C,SOUND,1, $14,SOUND,1, $10,SOUND,$33, $08,SOUND,$20, $00,SOUND,$0C, 0,8, $00,SOUND,0
        db $14,SOUND,2, $09,SOUND,$60, $01,SOUND,$C0, 0,8, $01,SOUND,0
        db $14,SOUND,4, $11,SOUND,$33, $0A,SOUND,$80, $02,SOUND,$CC, $18,SOUND,$8C, 0,12, $18,SOUND,0, $02,SOUND,0
        db $14,SOUND,0, $15,SOUND,8, $16,SOUND,$10, $03,SOUND,$88, 0,6, $03,SOUND,0
        db $14,SOUND,$38, $15,SOUND,0, $12,SOUND,$34, $0B,SOUND,$20, $0C,SOUND,$60, $0D,SOUND,$A0
        db $03,SOUND,$66, $04,SOUND,$66, $05,SOUND,$66, 0,10, $1C,SOUND,0, 0,0
sid:    db $18,$D4,15, $05,$D4,$09, $06,$D4,$F0, $00,$D4,0, $01,$D4,$1C, $04,$D4,$11, 0,8, $04,$D4,$10
        db $0C,$D4,$09, $0D,$D4,$F0, $08,$D4,$2A, $0A,$D4,8, $0B,$D4,$41, 0,8, $0B,$D4,$40, $18,$D4,0, 0,0
t_title: db "VITRINE TESTS THE SAM COUPE",13,"RAM ",0
t_pages: db "  PAGES ",0
t_external: db "  EXTERNAL ",0
t_paging: db 13,"RAM AT 0 ",0
t_rom:  db "  ROM 1 ",0
t_loops: db 13,"LOOPS ",0
t_raster: db "  RASTER ",0
t_midi: db 13,"MIDI ",0
t_disk: db 13,"DISK 1 ",0
t_disk2: db "  2 ",0
t_atom: db "ATOM ",0
t_lite: db "LITE ",0
t_dallas: db 13,"DALLAS CLOCK",0
t_clock: db 13,"CLOCK ",0
t_mouse: db 13,"MOUSE",0
t_sound: db 13,"SOUND",0
t_voice: db "  VOICEBOX",0
t_done: db " DONE",13,0
        include "../common/z80_ram_test.asm"
        include "../common/z80_wait.asm"
        include "../common/z80_wd.asm"
        include "../common/z80_matrix.asm"
        include "../common/z80_report.asm"
read_line:                      ; keys_look isn't used
at_line:
key_wanted equ 0
KEYLINES equ 1
letters:
        font 8
