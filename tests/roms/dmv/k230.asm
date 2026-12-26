; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The 8088's half of Vitrine's own test ROM for the Decision Mate V, 4K in the place of the K230 module's ROM: dmv.asm's Z80
; program hands the machine over when its own tests are done. It leaves a mark in the main board's memory, tests 4K of the
; third bank, which only it can reach without the bank ports, and hands the machine back.
        cpu 8086
mark    equ $F110               ; MARK in dmv.asm
        org $F000
start:  cli
        cld
        mov ax,$2000
        mov ds,ax
        mov bx,0
        mov cx,$1000
.fill:  mov [bx],bl
        inc bx
        loop .fill
        mov bx,0
        mov cx,$1000
        mov dl,0
.check: mov al,[bx]
        cmp al,bl
        je .same
        mov dl,1
.same:  inc bx
        loop .check
        xor ax,ax
        mov ds,ax
        mov word [mark],$8088
        mov [mark+2],dl
        out $D0,al              ; the Z80 has the machine again
        jmp start
        ds $FFF0-$,$FF
        jmp far $F000:start
        ds $FFFF-$,$FF
        db $FF
