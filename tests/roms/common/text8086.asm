; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Printing for any 8086 or 80186. The machine's part gives
;   put_char    shows the character in AL, 10 for a new line, and keeps every register
;   log_next    a word of RAM in the segment that DS always has
; and calls log_char, which keeps what was printed as plain text, one byte after another from where log_next was set to
; point: test.json's words are looked for there.
; Every routine keeps the registers it isn't said to change.
log_char:
        push bx
        mov bx,[log_next]
        mov [bx],al
        inc word [log_next]
        pop bx
        ret

; The text at CS:SI up to a 0. SI is left after it.
print:
        push ax
.next:
        mov al,[cs:si]
        inc si
        or al,al
        jz .end
        call put_char
        jmp short .next
.end:
        pop ax
        ret

; AX as four hexadecimal digits, AL as two.
print_word:
        xchg al,ah
        call print_byte
        xchg al,ah
print_byte:
        push ax
        push cx
        mov cl,4
        mov ah,al
        shr al,cl
        call .digit
        mov al,ah
        and al,$0F
        call .digit
        pop cx
        pop ax
        ret
.digit:
        add al,$90              ; the well-known way from a digit to its letter
        daa
        adc al,$40
        daa
        jmp put_char

; AX as five decimal digits.
print_number:
        push ax
        push bx
        push cx
        push dx
        mov cx,5
        mov bx,10
.divide:
        xor dx,dx
        div bx
        push dx
        loop .divide
        mov cx,5
.show:
        pop ax
        add al,'0'
        call put_char
        loop .show
        pop dx
        pop cx
        pop bx
        pop ax
        ret

; GOOD if Z is set, else FAULT, and a new line.
print_verdict:
        push si
        mov si,good_text
        jz .show
        mov si,fault_text
.show:
        call print
        pop si
        ret
good_text:
        db " GOOD",10,0
fault_text:
        db " FAULT",10,0
