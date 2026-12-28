; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test cartridge for the Mark III and the Master System, 64K. It tests the RAM and the picture's memory;
; shows the picture's old modes; counts loops in a frame and the interrupts; tests the cartridge's banks and its RAM;
; tells where the console comes from and whether it has FM sound; and shows every button. With the first button held it
; goes on to Sega's own mode instead: tiles turned both ways, both halves of the colours, sprites, the line interrupt
; that moves the picture, both sounds, and where a light gun in the first port sees the light.
        cpu z80
VIDEO   equ $BE
VIDEOC  equ $BF
LINES   equ $7E                 ; read: the beam's counters
DOTS    equ $7F
TONES   equ $7F                 ; written
PINS    equ $3F
PADS    equ $DC
PADS2   equ $DD
FMREG   equ $F0
FMDATA  equ $F1
FMON    equ $F2
VARS    equ $C100
PAUSED  equ VARS+32
MODE4   equ VARS+33
SHIFT   equ VARS+34
HASFM   equ VARS+35
REPORT  equ $C200
STACK   equ $DFF0
KEYROW  equ 16
KEYLINES equ 3
MAPRAM  equ $FFFC
MAP1    equ $FFFE
MAP2    equ $FFFF

        org 0
        di
        jp start

        org $0038
        push af
        ld a,(MODE4)
        or a
        jp nz,line_tick
        pop af
        jp vdp_tick

        org $0066
        push af
        ld a,1
        ld (PAUSED),a
        pop af
        retn

start:  im 1
        ld d,$C0
        ld c,32
        ld ix,.done
        jp ram_test
.done:  ld sp,STACK
        ld a,e
        push af
        ld hl,REPORT
        ld (RPTR),hl
        ld a,$FF
        out (PINS),a
        call vdp_memory
        push af
        call vdp_screen
        ld hl,t_title
        call print
        pop bc
        pop af
        push bc
        or a
        call verdict
        ld hl,t_video
        call print
        pop af
        call verdict
        in a,(PADS)
        bit 4,a
        jp z,sega_mode
        call vdp_modes
        ld hl,t_loops
        call print
        call vdp_loops
        ld hl,t_interrupts
        call print
        call vdp_interrupts
        ld hl,t_lines           ; which line the picture's end is seen on
        call print
        call vdp_frame
        in a,(LINES)
        call hex
        ld hl,t_banks
        call print
        call banks
        call verdict
        ld hl,t_ram
        call print
        call cartridge_ram
        call verdict
        ld hl,t_from
        call print
        call foreign
        ld hl,t_japan
        jr nz,.told
        ld hl,t_abroad
.told:  call print
        ld hl,t_fm
        call print
        call find_fm
        ld hl,t_no
        or a
        jr z,.fm
        ld hl,t_yes
.fm:    call print
        ld hl,t_done
        call print
.keys:  call keys_look
        jr .keys

wait:   jp vdp_wait

; Banks 1 and 3 change places, and come back. Each has its number at its start. Z if they did
banks:  ld e,0
        ld bc,$0301
        call .look
        ld bc,$0203
        call .look
        ld bc,$0102
        call .look
        ld a,e
        or a
        ret
.look:  ld a,b                  ; B to be seen at $4000, C at $8000
        ld (MAP1),a
        ld a,c
        ld (MAP2),a
        ld a,($4000)
        xor b
        or e
        ld e,a
        ld a,($8000)
        xor c
        or e
        ld e,a
        ret

; Two banks of 16K where the third one of the ROM is. Z if both keep what is written
cartridge_ram:
        ld a,$08
        call .fill
        ld a,$0C
        call .fill
        ld e,0
        ld a,$08
        call .check
        ld a,$0C
        call .check
        xor a
        ld (MAPRAM),a
        ld a,($8000)            ; and the ROM again
        xor 2
        or e
        ret
.fill:  ld (MAPRAM),a
        ld d,a
        ld hl,$8000
.next:  ld a,h
        xor l
        xor d
        ld (hl),a
        inc hl
        ld a,h
        cp $C0
        jr nz,.next
        ret
.check: ld (MAPRAM),a
        ld d,a
        ld hl,$8000
.same:  ld a,h
        xor l
        xor d
        xor (hl)
        or e
        ld e,a
        inc hl
        ld a,h
        cp $C0
        jr nz,.same
        ret

; Consoles from outside Japan can put a level on the controllers' last pins, and read it. Z if this one does
foreign:
        ld a,$F5
        out (PINS),a
        in a,(PADS2)
        and $C0
        ld b,a
        ld a,$55
        out (PINS),a
        in a,(PADS2)
        and $C0
        ld c,a
        ld a,$FF
        out (PINS),a
        ld a,b
        cp $C0
        ret nz
        ld a,c
        or a
        ret

; A: 1 with FM sound
find_fm:
        ld a,1
        out (FMON),a
        in a,(FMON)
        and 3
        ld b,a
        xor a
        out (FMON),a
        in a,(FMON)
        and 3
        ld c,a
        ld a,b
        cp 1
        ld a,0
        jr nz,.told
        cp c
        jr nz,.told
        inc a
.told:  ld (HASFM),a
        ret

; ---- Sega's mode ----
sega_mode:
        ld a,$80
        call vdp_control        ; the picture off
        ld hl,$C000             ; the colours: 0 to 14 and white, 63 to 49 and white
        call vdp_address
        ld b,0
.colour:
        ld a,b
        bit 4,b
        jr z,.lower
        cpl
        add a,16
.lower: and $3F
        ld c,a
        ld a,b
        and 15
        cp 15
        ld a,c
        jr nz,.put
        ld a,$3F
.put:   call vdp_write
        inc b
        ld a,b
        cp 32
        jr nz,.colour

        ld hl,$4000             ; sixteen tiles, each of its own colour with a corner of the first
        call vdp_address
        ld c,0
.tile:  ld b,8
.row:   ld d,$FF
        ld a,b
        cp 6
        jr c,.whole
        ld d,$0F
.whole: ld e,c
        ld h,4
.plane: xor a
        srl e
        jr nc,.none
        ld a,d
.none:  call vdp_write
        dec h
        jr nz,.plane
        djnz .row
        inc c
        ld a,c
        cp 16
        jr nz,.tile

        ld hl,$7800             ; the names: turned by their row, the second colours on the right
        call vdp_address
        ld d,0
.names: ld e,0
.name:  ld a,d                  ; a white patch in the middle, for the gun
        sub 10
        cp 5
        jr nc,.plain
        ld a,e
        sub 13
        cp 7
        jr nc,.plain
        ld a,15
        call vdp_write
        xor a
        jr .second
.plain: ld a,e
        and 15
        call vdp_write
        ld a,d
        and 3
        add a,a
        bit 2,d
        jr z,.behind
        or 16                   ; over the sprites
.behind:
        bit 4,e
        jr z,.second
        or 8
.second:
        call vdp_write
        inc e
        ld a,e
        cp 32
        jr nz,.name
        inc d
        ld a,d
        cp 28
        jr nz,.names

        ld hl,$7F00             ; ten sprites on a line, of which eight show; three below, two of them touching
        call vdp_address
        ld b,10
        ld a,43
.down:  call vdp_write
        djnz .down
        ld a,139
        call vdp_write
        call vdp_write
        call vdp_write
        ld a,208
        call vdp_write
        ld hl,$7F80
        call vdp_address
        ld bc,$0A10
.across:
        ld a,c
        call vdp_write
        add a,20
        ld c,a
        ld a,b
        call vdp_write
        djnz .across
        ld hl,.below
        ld bc,6
        call vdp_copy

        ld hl,.registers
        ld b,22
.register:
        ld a,(hl)
        call vdp_command
        inc hl
        djnz .register
        ld hl,.tones
        ld b,8
.tone:  ld a,(hl)
        out (TONES),a
        inc hl
        djnz .tone
        call find_fm
        or a
        jr z,.quiet
        ld a,3                  ; both sounds
        out (FMON),a
        ld hl,.notes
        ld b,3
.note:  ld a,(hl)
        out (FMREG),a
        inc hl
        ld a,(hl)
        out (FMDATA),a
        inc hl
        ex (sp),hl              ; it wants time
        ex (sp),hl
        ex (sp),hl
        ex (sp),hl
        djnz .note
.quiet: ld a,1
        ld (MODE4),a
        ei
.gun:   in a,(PADS2)            ; the light pulls the last pin low, and the counter across stops
        bit 6,a
        jr nz,.gun
        in a,(DOTS)
        ld b,a
        in a,(LINES)
        ld c,a
        di
        push bc
        ld hl,t_gun
        call print
        pop hl
        call hex16
        ei
.stay:  jr .stay

.below: db 100,3, 104,5, 200,9
.registers:
        db $16,$80, $E0,$81, $FF,$82, $FF,$83, $FF,$84, $FF,$85, $FB,$86, $02,$87, $00,$88, $04,$89, $0F,$8A
.tones: db $8E,$0F,$94, $AB,$07,$B6, $E4,$FA
.notes: db $10,$AC, $30,$30, $20,$18

; every 16 lines the picture goes three dots to the right, and back at its end
line_tick:
        call vdp_status
        rlca
        ld a,0
        jr c,.first
        ld a,(SHIFT)
        add a,3
.first: ld (SHIFT),a
        call vdp_command
        ld a,$88
        call vdp_command
        pop af
        ei
        ret

; ---- for the common parts ----
read_line:
        ld a,c
        cp 1
        jr z,.second
        jr nc,.console
        in a,(PADS)
        cpl
        and $3F
        ret
.second:
        push de
        in a,(PADS)
        cpl
        rlca
        rlca
        and 3
        ld e,a
        in a,(PADS2)
        cpl
        and $0F
        add a,a
        add a,a
        or e
        pop de
        ret
.console:
        in a,(PADS2)            ; the reset button, and the one for a pause, which interrupts
        cpl
        and $10
        push hl
        ld hl,PAUSED
        or (hl)
        ld (hl),0
        pop hl
        ret

vdp_write:
        out (VIDEO),a
        ret
vdp_read:
        in a,(VIDEO)
        ret
vdp_command:
        out (VIDEOC),a
        ret
vdp_status:
        in a,(VIDEOC)
        ret

        include "../common/font.asm"
        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_vdp.asm"

key_wanted: db $3F,$3F,$01
t_title: db "MASTER SYSTEM TEST",13,"RAM ",0
t_video: db 13,"VIDEO RAM ",0
t_loops: db 13,"LOOPS ",0
t_interrupts: db 13,"INTERRUPTS ",0
t_lines: db 13,"LINE ",0
t_banks: db 13,"BANKS ",0
t_ram:  db 13,"CARTRIDGE RAM ",0
t_from: db 13,"FROM ",0
t_japan: db "ASIA",0
t_abroad: db "ABROAD",0
t_fm:   db 13,"FM ",0
t_yes:  db "YES",0
t_no:   db "NO",0
t_gun:  db 13,"GUN ",0
t_done: db 13,"PRESS EACH KEY",0

        org $4000
        db 1
        org $8000
        db 2
        org $C000
        db 3
