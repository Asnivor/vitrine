; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The display of the Apricot PC and the Victor 9000 (src/cores/shared/cell_video.h): a word for each cell says where in the
; first 64K its 16 rows of dots are, the first dot in the lowest bit. text8086.asm's put_char, and a test and a picture of
; the cells. DS is 0. Before it the including file sets column, row, top_row, and
;   attribute   a word of RAM, added to each letter's cell
cells_segment equ $F000
letters equ $2000               ; where the letters' dots go, and the cell of a space
letters_cell equ $100
picture_dots equ $4000          ; 1250 cells of 16 by 16 dots
picture_cell equ $200

; Our letters, each row twice. The top bits of a row say where a line through or under the letter may be.
make_letters:
        xor ax,ax
        mov es,ax
        mov di,letters
        mov si,font
        mov cx,font_count
.letter:
        push cx
        mov cx,8
.row:
        mov al,[cs:si]
        inc si
        mov bl,8
.turn:
        shl al,1                ; the leftmost dot goes to the lowest bit
        rcr ah,1
        dec bl
        jnz .turn
        mov al,ah
        xor ah,ah
        shl ax,1
        stosw
        stosw
        loop .row
        or word [es:di-16],$4000 ; row 8
        or word [es:di-2],$8000 ; row 15
        pop cx
        loop .letter
        ret

; Z is set if the display's own memory is good. It is left full of spaces.
test_cells:
        mov ax,cells_segment
        mov es,ax
        mov bx,$A55A
.pattern:
        xor di,di
        mov cx,2048
.fill:
        mov ax,di
        xor ax,bx
        stosw
        loop .fill
        xor di,di
        mov cx,2048
.check:
        mov ax,di
        xor ax,bx
        scasw
        loope .check
        jne .end
        not bx
        cmp bx,$A55A
        jne .pattern
.end:
        pushf
        xor di,di
        mov cx,2048
        mov ax,letters_cell
        rep stosw
        popf
        ret

; 1250 cells, each with dots of its own: a pattern of 800 by 400.
make_picture:
        mov ax,cells_segment
        mov es,ax
        xor di,di
        mov ax,picture_cell
        mov cx,1250
.cell:
        stosw
        inc ax
        loop .cell
        xor ax,ax
        mov es,ax
        mov di,picture_dots
        mov cx,20000
.dots:
        mov ax,di
        mov bx,di
        shr bx,1
        shr bx,1
        shr bx,1
        xor ax,bx
        stosw
        loop .dots
        ret

; The same letters with each of the four attribute bits.
show_attributes:
        mov ax,$1000
.next:
        mov [attribute],ax
        mov si,attribute_text
        call print
        shl ax,1
        jnc .next
        mov word [attribute],0
        mov al,10
        jmp put_char
attribute_text:
        db "ATTRIBUTE ",0

put_char:
        call log_char
        push ax
        push bx
        push es
        cmp al,10
        je .newline
        xor ah,ah
        add ax,letters_cell-font_first
        or ax,[attribute]
        push ax
        mov al,[row]
        mov bl,80
        mul bl
        add al,[column]
        adc ah,0
        shl ax,1
        mov bx,ax
        mov ax,cells_segment
        mov es,ax
        pop ax
        mov [es:bx],ax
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
        pop bx
        pop ax
        ret
