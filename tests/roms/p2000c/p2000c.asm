; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the P2000C's main board, 4K in the place of its IPL ROM. All that it finds goes to the
; terminal, which has a ROM of ours too (terminal.asm): its RAM, also behind the ROM; the system timer against a loop; what
; the disk controller knows of an empty drive; text by the serial chip and by the DMA controller; the hard disk's bus with
; nothing on it; a line for the printer; and then the place of each key, which the terminal sends.
        cpu z80
DMA     equ $00                 ; its channel 3 feeds the terminal, and 8 is its command
PRINTER equ $14                 ; and its commands
SASI    equ $18
FDC     equ $1A
FDCDATA equ $1B
MEMORY  equ $1E
DISKS   equ $1F
PORTS   equ $20                 ; the timers of the terminal, the line, the printer; and the DMA's end
SYSTEM  equ $24                 ; the system timer, what divides for it, and the disks' interrupt
LINE    equ $2A                 ; the terminal, and its commands
TICKS   equ $F000
COPY    equ $E000               ; of the ROM, while the RAM behind it is tested
VECTORS equ $F100
STACK   equ $F800

        org $0000
        di
        xor a
        out (MEMORY),a
        ld d,$10
        ld c,$F0
        ld ix,.high
        jp ram_test
.high:  ld sp,STACK
        push de
        ld hl,0
        ld de,COPY
        ld bc,$1000
        ldir
        jp COPY+.away
.away:  ld a,2                  ; RAM everywhere, and the clock at its full speed
        out (MEMORY),a
        ld d,0
        ld c,$10
        ld ix,COPY+.low
        jp COPY+ram_test
.low:   ld a,e
        ld hl,COPY
        ld de,0
        ld bc,$1000
        ldir
        jp .back
.back:  pop de
        or e
        push af

; ---- the terminal's line ----
        ld hl,setup
        ld d,setups
.set:   ld b,(hl)
        inc hl
        ld c,(hl)
        inc hl
        otir
        dec d
        jr nz,.set
        ld hl,t_ram
        call print
        pop af
        call verdict

; ---- the system timer: 615.4 kHz by 256 and by 20, against loops of 29 cycles ----
        ld hl,tick
        ld (VECTORS),hl
        ld a,VECTORS/256
        ld i,a
        im 2
        ld hl,t_loops
        call print
        ei
        halt                    ; one that was waiting
        ld a,(TICKS)
        ld b,a
.edge:  ld a,(TICKS)
        cp b
        jr z,.edge
        ld b,a
        ld de,0
        ld hl,TICKS
.count: inc de
        ld a,(hl)
        cp b
        jr z,.count
        ex de,hl
        call hexword

; ---- the disk controller, the hard disk's bus ----
        ld hl,t_disk
        call print
        ld a,$30                ; it runs, and the motors turn
        out (DISKS),a
        ld b,20
.spin:  halt
        djnz .spin
        call fdc_test
        xor a
        out (DISKS),a
        ld hl,t_sasi
        call print
        in a,(SASI)
        call hex

; ---- a text by DMA: the serial chip asks for each byte ----
        call sent
        ld a,$01
        out (LINE+1),a
        ld a,$C0                ; its ready line is for sending
        out (LINE+1),a
        out (DMA+8),a
        ld hl,t_dma
        ld a,l
        out (DMA+6),a
        ld a,h
        out (DMA+6),a
        ld hl,$8000+t_dma_end-t_dma-1
        ld a,l
        out (DMA+7),a
        ld a,h
        out (DMA+7),a
        ld a,$48                ; the last channel, until its end
        out (DMA+8),a
.dma:   in a,(DMA+8)
        and $08
        jr z,.dma
        xor a
        out (DMA+8),a
        ld a,$01
        out (LINE+1),a
        xor a
        out (LINE+1),a

; ---- the printer ----
        ld hl,t_printer
        call print
        in a,(PRINTER+1)
        and $80                 ; it is there
        xor $80
        call verdict
        ld hl,t_line
.line:  ld a,(hl)
        or a
        jr z,.lined
        out (PRINTER),a
.busy:  in a,(PRINTER+1)
        rra
        jr nc,.busy
        inc hl
        jr .line
.lined: ld hl,t_keys
        call print

; ---- each key's place ----
.key:   in a,(LINE+1)
        rra
        jr nc,.key
        in a,(LINE)
        call hex
        ld a,' '
        call putc
        jr .key

putc:   push af
        call sent
        pop af
        out (LINE),a
        ret
sent:   in a,(LINE+1)
        and 4
        jr z,sent
        ret

tick:   push af
        ld a,(TICKS)
        inc a
        ld (TICKS),a
        pop af
        ei
        reti

setup:  db 10,LINE+1, $18,4,$44,3,$E1,5,$EA,1,$00,$10
        db 2,PORTS, $45,1       ; 19200 baud, by the 16 of the chips
        db 2,PORTS+2, $45,16    ; 1200
        db 3,SYSTEM, $00,$D5,40 ; the vectors' low half; it counts what the next divides
        db 2,SYSTEM+1, $45,0
        db 6,PRINTER+1, 0,0,0,$40,$4E,$27
setups  equ 6
t_ram:  db 10,"MAIN BOARD RAM ",0
t_loops: db 10,"LOOPS ",0
t_disk: db 10,"DISK ",0
t_sasi: db 10,"HARD DISK ",0
t_dma:  db 10,"THIS LINE CAME BY DMA"
t_dma_end:
t_printer: db 10,"PRINTER ",0
t_line: db "A LINE FOR THE PRINTER",13,10,0
t_keys: db 10,"KEYS",10,0
        include "../common/z80_ram_test.asm"
        include "../common/z80_print.asm"
        include "../common/z80_upd765.asm"
        ds $1000-$,$FF
