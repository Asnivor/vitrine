; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Wren: 8K in the place of U105 (bank 8) and 8K in that of U120 (bank 4). It draws what
; it finds:
;   the RAM of bank 0, 60K and the 4K that all banks share, and of banks 1 to 3 where they are fitted; the colours', the
;   screen's and the characters'; the second ROM
;   80 and 64 columns with every colour, flashing, hidden and tall characters, and a picture made of dots
;   the clock's date and its interrupt, the serial chip hearing itself, the paddles' converter, the disk controller's
;   registers and its interrupt, and the AY-3-8912
;   the keyboard's codes: a line of keys each, 1 = seen; the ninth is Shift and Control
        cpu z80
VARS    equ $F800
REPORT  equ $F900
STACK   equ $FEF0
STUB    equ $F000               ; what runs while other banks are in
VECTORS equ $FDF0
KEYS    equ VARS+$40            ; what the 8279 has sent, a byte a line
DISKED  equ VARS+$50            ; the disk controller's interrupts
KEYLINES equ 9
FIELD   equ 1
AYPORTS equ 0

BANK    equ $00
MODE    equ $01
DRIVES  equ $05
ADC     equ $18
KEYDATA equ $1A
KEYCTRL equ $1B
RTCDATA equ $1C
RTCREG  equ $1D
CRTCREG equ $1E
CRTCDATA equ $1F
AYDATA  equ $20
AYREG   equ $21
WD      equ $28
DUART   equ $30

COLOURS equ $4000
SCREEN  equ $8000
CHARS   equ $C000
PITCH   equ 80
COLUMNS equ 80
ROWS    equ 24
ON      equ $20                 ; of MODE: the picture; without $10, tall characters

        org $0000
        di
        ld a,$40                ; no picture, the lamp on
        out (MODE),a
        ld d,$F0                ; the 4K that every bank has
        ld c,$10
        ld ix,.shared
        jp ram_test
.shared: ld a,e
        ld sp,STACK
        push af
        ld d,COLOURS/256        ; the picture's three memories, one after another
        ld c,$90
        ld ix,.video
        jp ram_test
.video: ld a,e
        push af
        ld hl,banks
        ld de,STUB
        ld bc,banks_end-banks
        ldir
        call STUB               ; L: a bit for each bank that is there, H: for each that is right
        push hl

        ld hl,VECTORS
        ld b,8
.vector: ld (hl),other&255
        inc hl
        ld (hl),other/256
        inc hl
        djnz .vector
        ld hl,keyed
        ld (VECTORS+2),hl
        ld hl,disked
        ld (VECTORS+6),hl
        ld hl,tick
        ld (VECTORS+8),hl
        ld a,VECTORS/256
        ld i,a
        im 2
        ld a,10
        ld b,$0B                ; a tick every 31.25 ms
        call rtc_write
        ld a,11
        ld b,$42                ; and its interrupt; decimal, 24 hours
        call rtc_write
        ei
        ld a,$28                ; the 8279: its clock, 750 kHz, by eight
        out (KEYCTRL),a
        ld a,$02                ; eight rows, every key by itself
        out (KEYCTRL),a

; ---- pictures: 80 columns in every colour, flashing, hidden and tall ----
        ld hl,font
        ld de,CHARS+32*16
.letter: ld bc,8
        ldir
        ld b,8
        xor a
.blank: ld (de),a
        inc de
        djnz .blank
        ld a,d
        cp (CHARS+96*16)/256
        jr nz,.letter
        ld hl,CHARS             ; the first 32: dots that tell their place
.dots:  ld a,l
        rlca
        xor h
        xor l
        ld (hl),a
        inc hl
        ld a,h
        cp (CHARS+32*16)/256
        jr nz,.dots
        ld hl,SCREEN
.fill:  ld a,l
        and $5F
        ld (hl),a
        res 7,h
        set 6,h
        ld a,h
        rlca
        rlca
        rlca
        rlca
        xor l
        cp $FF                  ; FFh isn't a colour
        jr nz,.colour
        ld a,$70
.colour: ld (hl),a
        set 7,h
        res 6,h
        inc hl
        ld a,h
        cp SCREEN/256+8
        jr nz,.fill
        ld hl,SCREEN+4*PITCH    ; two lines whose rest is tall: the upper halves and the lower
        ld a,$10
        call tall
        ld hl,SCREEN+5*PITCH
        ld a,$35                ; and blank under the code itself
        call tall
        ld hl,crtc_80
        call crtc
        ld a,ON|$10
        call show
        ld a,ON
        call show
        ld a,ON|$13             ; flashing ones off, hidden ones too
        call show
        ld a,ON|$14             ; 40 columns
        call show
        ld hl,crtc_64
        call crtc
        ld a,ON|$18
        call show

; ---- the results ----
        ld hl,SCREEN
.clear: ld (hl),' '
        res 7,h
        set 6,h
        ld (hl),$70
        set 7,h
        res 6,h
        inc hl
        ld a,h
        cp SCREEN/256+8
        jr nz,.clear
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,0
        ld (CURSOR),hl
        ld hl,crtc_80
        call crtc
        ld a,ON|$10
        out (MODE),a
        ld hl,t_title
        call print
        pop hl                  ; the banks
        pop bc
        pop de
        push bc
        ld a,l
        xor h
        or d
        push hl
        ld hl,t_ram
        call print
        pop hl
        push af
        ld a,l
        cp 1
        ld hl,t_64
        jr z,.size
        ld hl,t_256
.size:  call print
        pop af
        or a
        call verdict
        ld hl,t_video
        call print
        pop af
        or a
        call verdict
        ld hl,t_rom
        call print
        call second_rom
        call verdict
        ld hl,t_clock
        call print
        call clock
        call verdict
        ld hl,t_serial
        call print
        call serial
        call verdict
        ld hl,t_paddles
        call print
        call paddles
        call verdict
        ld hl,t_disk
        call print
        call disk
        call verdict
        ld hl,t_sound
        call print
        call ay_check
        call verdict
        ld hl,t_loops
        call print
        call count_loops
        ld hl,ay_song
        call ay_play
        ld hl,t_keys
        call print
keys:   halt
        call keys_look
        jr keys

read_line:
        push hl
        push bc
        ld b,0
        ld hl,KEYS
        add hl,bc
        ld a,(hl)
        pop bc
        pop hl
        ret
at_line: ld a,c
        add a,12
        ld (CURSOR+1),a
        ld a,2
        ld (CURSOR),a
        ret

cell:   ld (hl),a
        ret

; ---- parts ----
tall:   ld (hl),a
        push hl
        res 7,h
        set 6,h
        ld (hl),$FF
        pop hl
        ld b,40
.next:  inc hl
        ld (hl),'A'
        push hl
        res 7,h
        set 6,h
        ld (hl),$70
        pop hl
        djnz .next
        ld (hl),0               ; and the rest as it was
        res 7,h
        set 6,h
        ld (hl),$FF
        ret

crtc:   ld bc,$0D00
.next:  ld a,c
        out (CRTCREG),a
        ld a,(hl)
        out (CRTCDATA),a
        inc hl
        inc c
        djnz .next
        ld a,13
        out (CRTCREG),a
        xor a
        out (CRTCDATA),a
        ld a,14                 ; the cursor, below the text
        out (CRTCREG),a
        ld a,20*PITCH/256
        out (CRTCDATA),a
        ld a,15
        out (CRTCREG),a
        ld a,20*PITCH&255
        out (CRTCDATA),a
        ret
crtc_80: db 95,80,81,6,27,4,24,25,0,10,0,10,0
crtc_64: db 95,64,74,6,18,8,16,17,0,15,0,15,0

show:   out (MODE),a
        ld b,3
        jp wait

rtc_write:                      ; B to register A
        out (RTCREG),a
        ld a,b
        out (RTCDATA),a
        ret
rtc_read:                       ; register A
        out (RTCREG),a
        in a,(RTCDATA)
        ret

second_rom:                     ; bank 4 has its mark; read from the RAM's stub
        ld hl,(STUB+marks-banks)
        ld de,$A55A
        or a
        sbc hl,de
        ret

clock:  ld hl,t_date            ; the year, the month and the day, and a second goes by
.part:  ld a,(hl)
        inc hl
        or a
        jr z,.second
        push hl
        di
        call rtc_read
        ei
        call hex
        ld a,' '
        call putc
        pop hl
        jr .part
.second: di
        xor a
        call rtc_read
        ei
        ld e,a
        ld b,34
        call wait
        di
        xor a
        call rtc_read
        ei
        cp e
        jr z,.stopped
        xor a
        ret
.stopped: or 1
        ret
t_date: db 9,8,7,0

serial: ld c,DUART+2            ; channel A, then B
        call .channel
        ret nz
        ld c,DUART+10
.channel:
        ld hl,.setup            ; the orders, then both mode bytes, the speed and "send"
        ld b,3
.orders: ld a,(hl)
        out (c),a
        inc hl
        djnz .orders
        dec c
        dec c
        ld a,$13
        out (c),a
        ld a,$87                ; it hears itself
        out (c),a
        inc c
        ld a,$CC
        out (c),a
        inc c
        ld a,$46
        out (c),a
        inc c                   ; the data
        ld e,$5A
.byte:  out (c),e
        dec c
        dec c
        ld hl,0
.wait:  dec hl
        ld a,h
        or l
        jr z,.never
        in a,(c)
        rrca
        jr nc,.wait
        inc c
        inc c
        in a,(c)
        cp e
        ret nz
        ld a,e
        rlca
        xor $11
        ld e,a
        cp $5A
        jr nz,.byte
        xor a
        ret
.never: or 1
        ret
.setup: db $20,$30,$10

paddles: ld e,0                 ; six in the middle, by the serial chip's output pins 5 to 7
.next:  ld a,$E0
        out (DUART+14),a
        ld a,e
        rrca
        rrca
        rrca
        out (DUART+15),a
        out (ADC),a
        ld b,60
.wait:  djnz .wait
        in a,(ADC)
        cp $80
        ret nz
        inc e
        ld a,e
        cp 6
        jr nz,.next
        ret

disk:   ld a,$A5                ; the track register, and a restore's interrupt. The bus is upside down.
        out (WD+1),a
        in a,(WD+1)
        cp $A5
        ret nz
        ld a,$FF-$08
        out (WD),a
        ld b,60
.wait:  halt
        ld a,(DISKED)
        or a
        jr nz,.came
        djnz .wait
        or 1
        ret
.came:  xor a
        ret

ay_write:
        push af
        ld a,e
        out (AYREG),a
        pop af
        out (AYDATA),a
        ret
ay_read: ld a,e
        out (AYREG),a
        in a,(AYDATA)
        ret

; ---- interrupts ----
tick:   push af
        push hl
        ld a,12                 ; read, and the clock lets go
        out (RTCREG),a
        in a,(RTCDATA)
        ld hl,TICKS
        inc (hl)
        pop hl
        pop af
        ei
        ret
keyed:  push af                 ; what the 8279 has in its queue
        push hl
        push de
        push bc
.next:  in a,(KEYCTRL)
        and $0F
        jr z,.done
        ld a,$40                ; from the 8279's queue
        out (KEYCTRL),a
        in a,(KEYDATA)
        ld c,a
        cpl                     ; both pins are high until their key is down
        rlca
        rlca
        and 3
        ld hl,KEYS+8
        or (hl)
        ld (hl),a
        ld a,c
        and 7
        ld b,a
        inc b
        ld a,$80
.bit:   rlca
        djnz .bit
        ld b,a
        ld a,c
        rrca
        rrca
        rrca
        and 7
        ld hl,KEYS
        ld e,a
        ld d,0
        add hl,de
        ld a,(hl)
        or b
        ld (hl),a
        jr .next
.done:  pop bc
        pop de
        pop hl
        pop af
        ei
        ret
disked: push af
        in a,(WD)
        ld a,1
        ld (DISKED),a
        pop af
other:  ei
        ret

; ---- in the RAM that all banks share: tests banks 0 to 3, and reads the second ROM's mark ----
banks:  ld bc,0                 ; C: the bank; D and E the answers, kept in the other registers
        exx
        ld hl,0
        exx
.next:  ld a,c
        out (BANK),a
        ld hl,$1234
        ld (hl),c
        ld a,(hl)
        cp c
        jr nz,.absent
        cpl
        ld (hl),a
        cp (hl)
        jr nz,.absent
        push bc
        ld ix,STUB+.tested-banks
        ld d,0
        ld c,$F0
        jp STUB+far_test-banks
.tested: pop bc
        ld b,c
        inc b
        ld a,$80
.bit:   rlca
        djnz .bit
        bit 0,e
        exx
        ld b,a
        ld a,l
        or b
        ld l,a
        jr nz,.wrong
        ld a,h
        or b
        ld h,a
.wrong: exx
.absent: inc c
        ld a,c
        cp 4
        jr nz,.next
        out (BANK),a            ; bank 4
        ld hl,(0)
        ld (STUB+marks-banks),hl
        ld a,8
        out (BANK),a
        exx
        push hl
        exx
        pop hl
        ret
marks:  dw 0
far_test:
        ld h,d
        ld l,0
        ld b,c
.fill:  ld a,h
        rlca
        rlca
        rlca
        xor l
        ld (hl),a
        inc l
        jr nz,.fill
        inc h
        djnz .fill
        ld h,d
        ld b,c
        ld e,0
.check: ld a,h
        rlca
        rlca
        rlca
        xor l
        cp (hl)
        jr z,.good
        ld e,1
.good:  cpl
        ld (hl),a
        cp (hl)
        jr z,.good2
        ld e,1
.good2: ld (hl),0
        inc l
        jr nz,.check
        inc h
        djnz .check
        jp (ix)
banks_end:

key_wanted:
        db $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,3
t_title: db "VITRINE WREN TEST",13,13,0
t_ram:  db "RAM ",0
t_64:   db "64K ",0
t_256:  db "256K ",0
t_video: db 13,"PICTURE'S RAM ",0
t_rom:  db 13,"SECOND ROM ",0
t_clock: db 13,"CLOCK ",0
t_serial: db 13,"SERIAL CHIP ",0
t_paddles: db 13,"PADDLES ",0
t_disk: db 13,"DISK CONTROLLER ",0
t_sound: db 13,"SOUND CHIP ",0
t_loops: db 13,"LOOPS A TICK ",0
t_keys: db 13,"KEYS",0

        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_text.asm"
        include "../common/z80_ay.asm"
        include "../common/z80_wait.asm"
        include "../common/font.asm"

        org $2000
        dw $A55A
