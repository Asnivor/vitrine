; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Sord M5's memory modules that have ROMs in them, 32K: a stand-in for BASIC-F in the 64KBF,
; for each ROM of the 64KRX, and for the Brno board's. m5.asm runs it where it finds its mark at 2000.
;
; It finds out which module it is in by the port that puts memory at 2000. For each arrangement of the module it then writes
; a byte at five places and reads each back, which shows the ROM or the memory there: a ROM's 4K has E0 to E7 near its end,
; and what was written is the arrangement's number and the place's. The Brno board also has all of its 256 pages written and
; read, and its disk controller asked for its registers.
        cpu z80
KBF     equ $30
KRX     equ $7F
PAGES   equ $64
CHOOSE  equ $68
MEMORY  equ $6C
DISK    equ $78
DRIVE   equ $7C
WINDOW  equ $8000
RUN     equ $7800
PLACES  equ 5

        org $2000
        db "VM"
        ld hl,program
        ld de,RUN
        ld bc,program_end-program
        ldir
        ld (PRINT+1),ix         ; what m5.asm has for writing on the screen
        ld (HEX+1),iy
        jp RUN

program:
        phase RUN
        ld a,1                  ; the 64KBF's arrangement of nothing but memory
        out (KBF),a
        call memory_there
        ld a,0
        out (KBF),a
        ld hl,t_kbf
        ld ix,kbf
        ld de,kbf_modes
        jr z,.known
        ld a,0
        out (KRX),a
        call memory_there
        ld a,$FF
        out (KRX),a
        ld hl,t_krx
        ld ix,krx
        ld de,krx_modes
        jr z,.known
        ld bc,$7000+PAGES       ; the Brno board covers this memory as well: a copy of it goes there first
        ld a,~7 & $FF
        out (c),a
        ld b,WINDOW>>8
        out (c),a
        ld hl,$7000
        ld de,WINDOW
        ld bc,$1000
        ldir
        ld hl,$2FF0
        ld a,1
        out (MEMORY),a          ; (the stack is another until it is off again)
        ld (hl),$5A
        ld b,(hl)
        ld a,0
        out (MEMORY),a
        ld a,b
        cp $5A
        ld hl,t_brno
        ld ix,brno
        ld de,brno_modes
        jr z,.known
        ld hl,t_unknown
        call PRINT
.stop:  jr .stop
.known: call PRINT
        ld a,(ix)               ; what restores the usual arrangement
        ld (REST+1),a
        ld a,(ix+1)
        ld (PORT+2),a
        ld (REST+3),a
.mode:  ld a,(de)
        ld (MODE),a
        ld b,a
        push de
        call PORT
        ld hl,places
        ld c,0
.write: push bc                 ; the arrangement and the place
        ld a,b
        add a,a
        add a,b
        add a,c
        and $7F
        ld d,(hl)
        ld e,$F0
        ld (de),a
        pop bc
        inc hl
        inc c
        ld a,c
        cp PLACES
        jr nz,.write
        ld hl,places
        ld ix,FOUND
        ld b,PLACES
.read:  ld d,(hl)
        ld e,$F0
        ld a,(de)
        ld (ix),a
        inc ix
        inc hl
        djnz .read
        call REST
        ld a,(MODE)
        call HEX
        ld hl,t_colon
        call PRINT
        ld ix,FOUND
        ld b,PLACES
.show:  push bc
        ld a,(ix)
        push ix
        call HEX
        pop ix
        pop bc
        inc ix
        djnz .show
        ld hl,t_line
        call PRINT
        pop de
        inc de
        ld a,(de)
        cp $AA                  ; the end of the arrangements
        jr nz,.mode
        ld a,(PORT+2)
        cp MEMORY
        call z,board
        ld hl,t_done
        call PRINT
.end:   jr .end

PORT:   ld a,b                  ; (its port is put in)
        db $D3,0
        ret
REST:   ld a,0
        db $D3,0
        ret

; Z if there is memory at 2000
memory_there:
        ld hl,$2000
        ld a,(hl)
        cpl
        ld (hl),a
        cp (hl)
        ret

; Each of the board's 256 pages comes to 8000 in turn; then the ROM's other half, and the controller's registers.
board:  ld hl,t_pages
        call PRINT
        ld e,0
.fill:  call page
        ld a,e
        ld (WINDOW),a
        cpl
        ld (WINDOW+$FFF),a
        inc e
        jr nz,.fill
        ld d,0                  ; the good ones
.check: call page
        ld a,(WINDOW)
        cp e
        jr nz,.bad
        cpl
        ld hl,WINDOW+$FFF
        cp (hl)
        jr nz,.bad
        inc d
.bad:   inc e
        jr nz,.check
        ld a,d                  ; 00: all 256
        call HEX
        ld hl,t_rom
        call PRINT
        ld a,$80                ; the half with BASIC-I
        out (CHOOSE),a
        ld a,($2FF0)
        push af
        ld a,1                  ; and no memory beside it
        out (CHOOSE),a
        ld a,(WINDOW)
        push af
        ld a,0
        out (CHOOSE),a
        pop af
        pop hl
        push af
        ld a,h
        call HEX
        pop af
        call HEX
        ld hl,t_disk
        call PRINT
        ld a,1
        out (DRIVE),a
        ld a,$55
        out (DISK+1),a
        cpl
        out (DISK+2),a
        ld b,0
.settle: djnz .settle
        in a,(DISK+1)
        call HEX
        in a,(DISK+2)
        call HEX
        ld a,0
        out (DRIVE),a
        ret
page:   ld bc,WINDOW+PAGES
        ld a,e
        cpl
        out (c),a
        ret

kbf:    db 0,KBF
krx:    db $FF,KRX
brno:   db 0,MEMORY
kbf_modes: db 0,1,2,3,4,5,7,$AA
krx_modes: db $FF,0,1,2,4,$10,$20,$40,$80,$AA
brno_modes: db 0,$AA
places: db $1F,$2F,$4F,$8F,$CF
t_kbf:  db "64KBF",13,0
t_krx:  db "64KRX",13,0
t_brno: db "BRNO",13,0
t_unknown: db "NO MODULE",13,0
t_colon: db ": ",0
t_line: db 13,0
t_pages: db "PAGES ",0
t_rom:  db 13,"ROM ",0
t_disk: db 13,"DISK ",0
t_done: db 13,"DONE",13,0
PRINT:  jp 0
HEX:    jp 0
MODE:   db 0
FOUND:  ds PLACES
        dephase
program_end:

        org $2FF0
        db $E0
        org $3FF0
        db $E1
        org $4FF0
        db $E2
        org $5FF0
        db $E3
        org $6FF0
        db $E4
        org $7FF0
        db $E5
        org $8FF0
        db $E6
        org $9FF0
        db $E7
