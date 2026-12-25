; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Otrona Attache: 4K in the place of the start-up ROM, and behind it the letters for the
; character ROM and the table for the PROM that chooses a character's line by its attributes. It tests the RAM and the
; display's memories behind their one port, sets up the CRT 5027, counts pictures by the timers' interrupt, sends by the
; serial chip, reads back the battery's memory, plays the sound chip, asks the disk controller for the state of an empty
; drive, shows the attributes and the graphics, and then writes each key's place in the keyboard's matrix.
        cpu z80
COMMAND equ $EE                 ; which memory of the display and which row, or which register of the CRT 5027
SIOA    equ $F0                 ; and its commands
SIOB    equ $F2
CTC     equ $F4
PIOA    equ $F8                 ; and its commands
PIOB    equ $FA
FDC     equ $FC
DISPLAY equ $FE                 ; the column is on the upper half of the address bus
HIGH    equ $C000
VARS    equ $FE00
ROW     equ VARS
COLUMN  equ VARS+1
FAULT   equ VARS+2
TICKS   equ VARS+3
LOOK    equ VARS+4
VECTORS equ $FD00
STACK   equ $FF00
; what the PIO's port B says port A is for; bit 5 low does it
SOUNDREG equ $A0
SOUND   equ $A4
BATWRITE equ $B0
BATREAD equ $B4
LATCH   equ $B8

        org $0000
        di
        ld hl,$C000
        ld de,$4000
        exx
        ld hl,$C000
        ld de,$4000
        ld ix,.high
        jp ramtest
.high:  ld sp,STACK
        ld (FAULT),a
        ld hl,piosetup
        ld bc,2*256+PIOA+1
        otir
        ld bc,2*256+PIOB+1
        otir
        ld hl,lowcode
        ld de,HIGH
        ld bc,lowend-lowcode
        ldir
        call HIGH
        ld hl,FAULT
        or (hl)
        ld (hl),a

; ---- the display's memories: five of graphics, the attributes and the characters ----
        ld e,0                  ; no fault yet
        ld c,DISPLAY
        ld d,0
.plane: ld a,d
        and $E0
        cp $A0                  ; the CRT 5027's registers
        jr z,.next
        ld a,d
        out (COMMAND),a
        ld b,127
.fill:  ld a,b
        xor d
        out (c),a
        djnz .fill
        out (c),d
.next:  inc d
        jr nz,.plane
.plane2:
        ld a,d
        and $E0
        cp $A0
        jr z,.next2
        ld a,d
        out (COMMAND),a
        ld b,127
.check: ld a,b
        xor d
        ld h,a
        in a,(c)
        cp h
        jr z,.good
        ld e,1
.good:  djnz .check
.next2: inc d
        jr nz,.plane2
        push de
        ld d,0
.wipe:  ld a,d
        out (COMMAND),a
        ld h,0
        cp $E0
        jr c,.blank
        ld h,' '
.blank: and $E0
        cp $A0
        jr z,.wiped
        ld b,128
.cell:  dec b
        out (c),h
        jr nz,.cell
.wiped: inc d
        jr nz,.wipe
        xor a
        ld (ROW),a
        ld (COLUMN),a
        ld (LOOK),a

; ---- the CRT 5027: 98 characters and 262 lines, of which 80 by 24 rows of 10 show ----
        ld hl,crt
        ld b,crtn
.crt:   ld a,(hl)
        inc hl
        out (COMMAND),a
        ld a,(hl)
        inc hl
        out (DISPLAY),a
        djnz .crt

        ld hl,t_title
        call print
        ld a,(FAULT)
        call verdict
        ld hl,t_picture
        call print
        pop de
        ld a,e
        call verdict

; ---- a picture's interrupt, through the timers ----
        ld hl,tick
        ld (VECTORS+4),hl
        ld a,VECTORS/256
        ld i,a
        im 2
        xor a
        ld (TICKS),a
        out (CTC),a
        ld a,$C7
        out (CTC+2),a
        ld a,1
        out (CTC+2),a
        ld hl,t_loops
        call print
        ei
        ld de,TICKS
        ld a,(de)
.edge:  ld b,a
        ld a,(de)
        cp b
        jr z,.edge
        ld b,a
        ld hl,0
.count: inc hl                  ; loops of 29 cycles in a picture
        ld a,(de)
        cp b
        jr z,.count
        call hexword

; ---- the serial ports: 307.7 kHz by 2, and 16 clocks a bit ----
        ld a,$47
        out (CTC),a
        ld a,2
        out (CTC),a
        ld a,$47
        out (CTC+1),a
        ld a,2
        out (CTC+1),a
        ld hl,siosetup
        ld bc,(sioend-siosetup)*256+SIOA+1
        otir
        ld hl,siosetup
        ld bc,(sioend-siosetup)*256+SIOB+1
        otir
        ld hl,t_serial
        call print
        ld hl,t_line
.print: ld a,(hl)
        or a
        jr z,.printed
        out (SIOA),a
        out (SIOB),a
        ld de,0
.wait:  inc de
        in a,(SIOB+1)
        and 4
        jr z,.waitb
        in a,(SIOA+1)
        and 4
        jr nz,.sent
.waitb: ld a,d
        cp 4
        jr c,.wait
.sent:  inc hl
        jr .print
.printed:
        ex de,hl
        call hexword

; ---- the battery's memory: a nibble written, and read again ----
        ld hl,t_battery
        call print
        ld e,$3A                ; place 3 of the last 16
        ld d,BATWRITE+3
        call port
        ld e,$45
        ld d,BATWRITE+3
        call port
        ld e,$3F
        call battery
        ld e,$4F
        call battery

; ---- the disk controller: what does it know of a drive with nothing in it? ----
        ld hl,t_disk
        call print
        ld e,$03                ; the motors; the picture's graphics too
        ld d,LATCH
        call port
        ld a,4
        call fdcout
        xor a
        call fdcout
        call fdcin
        call hex

; ---- the sound chip: a tone from each voice ----
        ld hl,t_sound
        call print
        ld hl,tones
.tone:  ld a,(hl)
        cp $FF
        jr z,.toned
        ld e,a
        inc hl
        ld d,SOUNDREG
        call port
        ld e,(hl)
        inc hl
        ld d,SOUND
        call port
        ld a,(hl)
        inc hl
        or a
        jr z,.tone
        ld b,12
.hold:  halt
        djnz .hold
        jr .tone
.toned:

; ---- the attributes, and the graphics: a picture of diagonal lines in two rows ----
        ld hl,t_looks
.look:  ld a,(hl)
        inc hl
        cp $FF
        jr z,.looks
        cp $FE
        jr nz,.plain
        ld a,(hl)
        inc hl
        ld (LOOK),a
        jr .look
.plain: call putc
        jr .look
.looks: ld c,DISPLAY
        ld d,0
        ld e,$84
.planes:
        ld a,d                  ; five planes of rows 20 and 21
        rrca
        rrca
        rrca
        add a,20
        out (COMMAND),a
        ld b,79
.dots:  out (c),e
        djnz .dots
        inc a
        out (COMMAND),a
        ld b,79
.dots2: out (c),e
        djnz .dots2
        rrc e
        rrc e
        inc d
        ld a,d
        cp 5
        jr nz,.planes
        ld hl,t_keys
        call print

; ---- the keyboard: it holds its line until a clock, and then gives eight bits, low for a 1 ----
key:    in a,(PIOB)
        and $40
        jr z,key
        ld d,8
.bit:   ld a,$38                ; the clock low, and high
        out (PIOB),a
        in a,(PIOB)
        rla
        rla
        ccf
        rr e
        ld a,$B8
        out (PIOB),a
        dec d
        jr nz,.bit
        ld a,$38
        out (PIOB),a
        ld a,$B8
        out (PIOB),a
        ld a,e
        call hex
        jr key

; E to port A, and D says for what
port:   push af
        ld a,d
        out (PIOB),a
        ld a,e
        out (PIOA),a
        ld a,d
        and $DF
        out (PIOB),a
        ld a,d
        out (PIOB),a
        pop af
        ret
battery:
        ld a,BATREAD+3
        out (PIOB),a
        ld a,$CF                ; the lower four bits are inputs for once
        out (PIOA+1),a
        ld a,$0F
        out (PIOA+1),a
        ld a,e
        out (PIOA),a
        ld a,(BATREAD+3)&$DF
        out (PIOB),a
        in a,(PIOA)
        push af
        ld a,BATREAD+3
        out (PIOB),a
        ld a,$CF
        out (PIOA+1),a
        xor a
        out (PIOA+1),a
        pop af
        jp hex

tick:   push af
        ld a,(TICKS)
        inc a
        ld (TICKS),a
        pop af
        ei
        reti

fdcout: push af
.wait:  in a,(FDC)
        and $C0
        cp $80
        jr nz,.wait
        pop af
        out (FDC+1),a
        ret
fdcin:  in a,(FDC)
        and $C0
        cp $C0
        jr nz,fdcin
        in a,(FDC+1)
        ret

putc:   push bc
        push hl
        ld hl,(ROW)             ; L the row, H the column
        cp 10
        jr z,.line
        push af
        ld a,l
        or $E0
        out (COMMAND),a
        pop af
        ld b,h
        ld c,DISPLAY
        out (c),a
        ld a,l
        or $C0
        out (COMMAND),a
        ld a,(LOOK)
        out (c),a
        inc h
        ld a,h
        cp 72
        jr nz,.done
.line:  ld h,0
        inc l
.done:  ld (ROW),hl
        pop hl
        pop bc
        ret

piosetup:
        db $CF,$00, $CF,$40     ; port A gives; port B gives, but for the keyboard's line
siosetup:
        db $18, 4,$44, 5,$68, 1,$00
sioend:
crt:    db $AA,0, $A0,97, $A1,$42, $A2,$4D, $A3,$97, $A4,3, $A5,$16, $A6,23, $AC,81, $AD,0, $AE,0
crtn    equ ($-crt)/2
tones:  db 7,$38,0, 8,12,0, 9,0,0, 10,0,0, 0,200,0, 1,0,1, 8,0,0, 9,12,0, 2,150,0, 3,0,1
        db 9,0,0, 10,12,0, 4,100,0, 5,0,1, 10,0,0, $FF

; Copied to HIGH: the 48K below it with the ROM away. A: the verdict.
lowcode:
        ld e,$04
        ld d,LATCH
        ld a,d
        out (PIOB),a
        ld a,e
        out (PIOA),a
        ld a,LATCH&$DF
        out (PIOB),a
        ld a,LATCH
        out (PIOB),a
        ld hl,0
        ld de,$C000
        exx
        ld hl,0
        ld de,$C000
        ld ix,HIGH+lowback-lowcode
        jr ramtest
lowback:
        ld b,a
        xor a
        out (PIOA),a
        ld a,LATCH&$DF
        out (PIOB),a
        ld a,LATCH
        out (PIOB),a
        ld a,b
        ret
        include "../common/z80_ram.asm"
lowend:
        include "../common/z80_print.asm"

t_title: db "TEST ROM - ATTACHE",10,"RAM ",0
t_picture: db 10,"PICTURE ",0
t_loops: db 10,"LOOPS ",0
t_serial: db 10,"SERIAL ",0
t_battery: db 10,"BATTERY ",0
t_disk: db 10,"DISK ",0
t_sound: db 10,"SOUND",10,0
t_line: db "A LINE FOR THE PRINTER",13,10,0
t_looks: db $FE,$08,"BRIGHT ",$FE,$04,"REVERSED ",$FE,$20,"UNDERLINED ",$FE,$40,"RAISED ",$FE,$80,"LOWERED ",$FE,$C0,"STRUCK THROUGH "
        db $FE,$10,"WWIIDDEE",$FE,0,10,10,$FF
t_keys: db "KEYS ",0
        ds $1000-$,$FF

; ---- the character ROM: 256 characters of 16 lines, the last of them full for the underline ----
        ds $200,0
        font 16, ruled
        ds $200,0
        ds $200,0
        font 16, ruled
        ds $200,0
; ---- the PROM: for each line of a row, and by the raised, lowered and underlined attributes, the character's line ----
        db 0,8,0,8,1,9,1,9,0,7,0,7,0,8,0,8,0,8,0,8,1,9,1,9,0,7,0,7,0,8,0,8
        db 1,9,1,15,2,10,2,15,0,8,0,15,1,9,1,15,1,9,1,15,2,10,2,15,0,8,0,15,1,9,1,15
        db 2,0,2,0,3,0,3,0,1,0,1,0,2,0,2,0,2,0,2,0,3,0,3,0,1,0,1,0,2,0,2,0
        db 3,0,3,0,4,0,4,0,2,0,2,0,3,0,3,0,3,0,3,0,4,0,4,0,2,0,2,0,3,0,3,0
        db 4,0,4,0,5,0,5,0,3,0,3,0,15,0,15,0,4,0,4,0,5,0,5,0,3,0,3,0,15,0,15,0
        db 5,0,5,0,6,0,6,0,4,0,4,0,5,0,5,0,5,0,5,0,6,0,6,0,4,0,4,0,5,0,5,0
        db 6,0,6,0,7,0,7,0,5,0,5,0,6,0,6,0,6,0,6,0,7,0,7,0,5,0,5,0,6,0,6,0
        db 7,0,7,0,8,0,8,0,6,0,6,0,7,0,7,0,7,0,7,0,8,0,8,0,6,0,6,0,7,0,7,0
