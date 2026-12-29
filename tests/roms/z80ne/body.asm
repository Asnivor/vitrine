; Shared by monitor.asm (EP382) and basic.asm (EP548): the tests and what they report.
VPTR    equ $7F80
KEYLAST equ $7F82
NMIS    equ $7F83
EBCOUNT equ $7F84
FAULT   equ $7F86
PGL     equ $7F88
REPORT  equ $7C00

        jp start

; A to the video RAM at EC00 (32 x 16) and to the report, at the same place in each.
putc:   push af
        push bc
        push hl
        ld hl,(VPTR)
        ld bc,$EC00
        add hl,bc
        ld (hl),a
        ld hl,(VPTR)
        ld bc,REPORT
        add hl,bc
        ld (hl),a
        ld hl,(VPTR)
        inc hl
        ld (VPTR),hl
        pop hl
        pop bc
        pop af
        ret

puthex: push af
        rrca
        rrca
        rrca
        rrca
        call .digit
        pop af
.digit: and 15
        add a,$30
        cp $3A
        jr c,putc
        add a,7
        jp putc

putstr: ld a,(hl)
        or a
        ret z
        inc hl
        call putc
        jr putstr

nmi:    push af
        ld a,(NMIS)
        inc a
        ld (NMIS),a
        pop af
        retn

start:  di
        ld sp,$7F7E
        ld hl,0
        ld (VPTR),hl
        ld (FAULT),a
        xor a
        ld (FAULT),a
        ; a page from each block of RAM through the shared test
        ld hl,pages
ramloop:
        ld (PGL),hl
        ld a,(hl)
        cp $FF
        jr z,ramdone
        ld d,a
        ld c,1
        ld ix,ramstep
        jp ram_test
ramstep:
        ld a,e
        ld hl,FAULT
        or (hl)
        ld (hl),a
        ld hl,(PGL)
        inc hl
        jr ramloop
ramdone:
        ; blank the screen and the report
        ld hl,$EC00
        ld de,$EC01
        ld bc,511
        ld (hl),$20
        ldir
        ld hl,REPORT
        ld de,REPORT+1
        ld bc,63
        ld (hl),$20
        ldir
        ld hl,0
        ld (VPTR),hl
        ; the RAM test's verdict, then the title
        ld a,(FAULT)
        add a,'0'
        call putc
        ld a,' '
        call putc
        ld hl,t_title
        call putstr
        ; the eight digits: 0 1 2 3 4 5 6 7 from right to left (F0..F7)
        ld hl,digits
        ld c,$F0
digitw: ld a,(hl)
        out (c),a
        inc hl
        inc c
        ld a,c
        cp $F8
        jr nz,digitw
        ; row 1: inverse characters
        ld hl,$EC20
        ld b,32
        ld a,$C1
invrow: ld (hl),a
        inc hl
        inc a
        djnz invrow
        ; row 2: semigraphics 6
        ld hl,$EC40
        ld b,32
        ld c,1
semirow:
        ld a,c
        or $80
        ld (hl),a
        inc hl
        ld a,c
        add a,5
        and $3F
        ld c,a
        djnz semirow
        ; row 3: characters 20-3F
        ld hl,$EC60
        ld b,32
        ld c,$20
patrow: ld (hl),c
        inc hl
        inc c
        djnz patrow
        ; the UART reads four bytes from the tape: motor on and reset first
        ld a,$10
        out ($EF),a
        ld b,4
rdloop: ld de,$6000
waitdav:
        in a,($EF)
        bit 4,a
        jr nz,gotbyte
        dec de
        ld a,d
        or e
        jr nz,waitdav
        ld a,'-'
        call putc
        jr rdnext
gotbyte:
        ld a,$11
        out ($EF),a
        in a,($EE)
        call putc
rdnext: dec b
        jr nz,rdloop
        ; the keyboard at EA and retrace at EB for a while
        ld a,$FF
        ld (KEYLAST),a
        ld de,$4000
keyloop:
        in a,($EA)
        bit 7,a
        jr z,nostrobe
        and $7F
        ld hl,KEYLAST
        cp (hl)
        jr z,nostrobe
        ld (hl),a
        call puthex
nostrobe:
        in a,($EB)
        and $80
        jr z,noretr
        ld a,(EBCOUNT)
        inc a
        ld (EBCOUNT),a
noretr: dec de
        ld a,d
        or e
        jr nz,keyloop
        ; the NMI one-shot: handler at 0066h, then a write to port F8. A machine whose ROM is at 0000 has no RAM
        ; there to put the handler in (HAS_RAM_VECTOR = 0) and skips it.
        ld a,HAS_RAM_VECTOR
        or a
        jr z,nmi_skip
        ld a,$C3
        ld ($0066),a
        ld hl,nmi
        ld ($0067),hl
        xor a
        out ($F8),a
        ld b,64
delay:  djnz delay
        ld a,'N'
        call putc
        ld a,(NMIS)
        call puthex
nmi_skip:
        ld a,'K'
        call putc
        ld a,(KEYLAST)
        call puthex
done:   jr done

digits: db $C0,$F9,$A4,$B0,$99,$92,$82,$F8
t_title: db "Z80NE TEST ",0

        include "../common/z80_ram_test.asm"
