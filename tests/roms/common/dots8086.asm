; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; For any 8086: text in dots of our font, one byte across for a letter, on a display that is memory. text8086.asm's
; put_char. DS is 0. Before it the including file sets
;   column, row, top_row   bytes of RAM: where the next letter goes, and the row that follows the last
;   dots_segment, dots_start, row_bytes, line_bytes, column_step
put_char:
        call log_char
        push ax
        push bx
        push cx
        push dx
        push di
        push es
        cmp al,10
        je .newline
        xor ah,ah
        sub al,font_first
        mov cl,3
        shl ax,cl
        add ax,font
        mov bx,ax
        mov al,[row]
        xor ah,ah
        mov cx,row_bytes
        mul cx
        mov di,ax
        mov al,[column]
        mov ah,column_step
        mul ah
        add di,ax
        add di,dots_start
        mov ax,dots_segment
        mov es,ax
        mov cx,8
.line:
        mov al,[cs:bx]
        inc bx
        mov [es:di],al
        add di,line_bytes
        loop .line
        inc byte [column]
        cmp byte [column],80
        jb .end
.newline:
        mov byte [column],0
        inc byte [row]
        cmp byte [row],25
        jb .end
        mov al,[top_row]
        mov [row],al
.end:
        pop es
        pop di
        pop dx
        pop cx
        pop bx
        pop ax
        ret
