; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The infra-red keyboard's messages, for f1.asm and portable.asm: three numbers of four bits, each a byte in a Hamming
; code. DS is 0; `nibble` is a byte of RAM, 0 at the start.
; Shows the number in the byte AL, and a space after every third.
show_infrared:
        push ax
        push bx
        mov bx,15
.find:
        cmp al,[cs:bx+infrared_codes]
        je .found
        dec bx
        jns .find
        mov al,'?'
        jmp short .show
.found:
        mov al,[cs:bx+digits]
.show:
        call put_char
        inc byte [nibble]
        cmp byte [nibble],3
        jne .end
        mov byte [nibble],0
        mov al,' '
        call put_char
.end:
        pop bx
        pop ax
        ret
infrared_codes:
        db $80,$07,$19,$9E,$2A,$AD,$B3,$34,$CB,$4C,$52,$D5,$61,$E6,$F8,$7F
digits:
        db "0123456789ABCDEF"
