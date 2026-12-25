; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Elektronika MS 1502's test ROM: 16K at the top of the memory, which stand in twice for the BASIC cartridge too.
        cpu 8086
column equ $400
row equ $401
top_row equ $402
attribute equ $403
ticks equ $406
log_next equ $408
lines equ $40C
now_line equ $40D
contact equ $40E
keys_before equ $420
stack equ $800
log equ $800
blanking equ 8
frame_time equ 113*8*278/12
key_lines equ 11
floppy_port equ $48
floppy_step equ 1
display equ $3D4
kilobytes equ $410
serial equ $28

        org $C000
start:
        cli
        cld
        mov al,$89              ; the 8255s
        out $63,al
        mov al,$98
        out $6B,al
        mov dx,$A000
        mov bp,sized
        jmp size8086
sized:
        mov ax,dx               ; 96K and 608K end with half a block, which is tested on its own
        sub ax,$800
        mov es,ax
        mov word [es:0],$A55A
        mov word [es:2],0
        cmp word [es:0],$A55A
        je .whole
        sub dx,$1000
.whole:
        xor bx,bx
        mov bp,tested
        jmp ram8086
tested:
        mov ax,0
        mov ds,ax
        mov ss,ax
        mov sp,stack
        pushf
        mov cl,6
        shr dx,cl
        mov [kilobytes],dx
        call test_half
        pushf
        mov word [log_next],log
        mov byte [attribute],7
        call test_video
        pushf
        call start_interrupts
        call show_modes
        mov si,text_mode
        call set_display
        mov si,title
        call print
        mov si,show_video
        call print
        popf
        call print_verdict
        mov si,show_ram
        call print
        mov ax,[kilobytes]
        call print_number
        popf
        mov al,0
        jnz .half_wrong
        inc al
.half_wrong:
        popf
        jnz .ram_wrong
        cmp al,1
.ram_wrong:
        call print_verdict
        mov si,cartridge_text
        call print
        call test_cartridge
        call print_verdict
        mov si,show_frame
        call print
        call test_frame
        call print_verdict
        mov si,show_timer
        call print
        mov ax,400
        call start_tone
        mov al,1                ; the timer turns, and the tape's input doesn't
        out lines_out,al
        mov bl,$20
        call count_turns
        mov si,di
        mov bl,$40
        call count_turns
        or di,di
        mov al,0
        jnz .turns
        cmp si,100
        jb .turns
        inc al
.turns:
        cmp al,1
        call print_verdict
        mov si,loop_text        ; the tape's output is heard on its input
        call print
        mov al,$81
        out lines_out,al
        mov bl,$40
        call count_turns
        mov al,1
        cmp di,100
        ja .looped
        xor al,al
.looped:
        cmp al,1
        call print_verdict
        mov byte [lines],0
        call show_loops
        mov si,show_floppy
        call print
        mov al,1                ; its reset is over
        out $4C,al
        call test_floppy
        call print_verdict
        mov si,serial_text      ; the 8251: ready to send, and nothing on its way
        call print
        mov al,$4E
        out serial+1,al
        mov al,$27
        out serial+1,al
        in al,serial+1
        and al,$07
        cmp al,$05
        call print_verdict
        call show_colours
        call play_notes
        mov si,show_done
        call print
        mov al,[row]
        mov [top_row],al
        jmp show_keys

; The 32K that may follow the whole blocks. Z is set if they are good or not there; the size goes up by them.
test_half:
        mov ax,[kilobytes]
        mov cl,6
        shl ax,cl
        mov es,ax
        mov word [es:0],$A55A
        mov word [es:2],0
        cmp word [es:0],$A55A
        jne .none
        mov bx,$A55A
.pattern:
        xor di,di
        mov cx,$4000
.fill:
        mov ax,di
        xor ax,bx
        stosw
        loop .fill
        xor di,di
        mov cx,$4000
.check:
        mov ax,di
        xor ax,bx
        scasw
        loope .check
        jne .end
        not bx
        cmp bx,$A55A
        jne .pattern
        add word [kilobytes],32
        cmp word [es:$8000],$FFFF ; and nothing after them
.end:
        ret
.none:
        cmp ax,ax
        ret

test_cartridge:
        mov ax,$E800
        call .half
        jne .end
        mov ax,$EC00
.half:
        mov es,ax
        xor di,di
        mov si,start
        mov cx,$2000
.word:
        mov ax,[cs:si]
        add si,2
        scasw
        loope .word
.end:
        ret

; The 6845's first 14 registers, the mode and the colours, from CS:SI.
set_display:
        xor ah,ah
.next:
        mov dx,display
        mov al,ah
        out dx,al
        inc dx
        mov al,[cs:si]
        inc si
        out dx,al
        inc ah
        cmp ah,14
        jne .next
        mov dx,display+4
        mov al,[cs:si]
        out dx,al
        inc dx
        mov al,[cs:si+1]
        out dx,al
        ret
text_mode:
        db 112,80,90,7,33,6,25,28,2,7,32,0,0,0,$29,0
wide_mode:                      ; 40 letters a line
        db 56,40,45,7,33,6,25,29,2,7,32,0,0,0,$28,1
dots_mode:                      ; 320 dots a line, bright colours
        db 56,40,45,10,127,6,100,112,2,1,32,0,0,0,$0A,$34
fine_mode:                      ; 640, from the second 16K
        db 56,40,45,10,127,6,100,112,2,1,32,0,32,0,$1A,$0E

show_modes:
        mov ax,$B800
        mov es,ax
        xor di,di
        mov cx,$4000
.fill:
        mov ax,di
        mov al,ah
        xor ax,di
        stosw
        loop .fill
        mov si,wide_mode
        call .show
        mov si,dots_mode
        call .show
        mov si,fine_mode
        call .show
        xor di,di
        mov ax,$0720
        mov cx,$4000
        rep stosw
        ret
.show:
        call set_display
        mov ax,20
        jmp wait_ticks

show_colours:
        mov cx,16
        mov byte [attribute],$10
.next:
        mov al,'A'
        call put_char
        add byte [attribute],$11
        loop .next
        mov byte [attribute],7
        mov al,10
        jmp put_char

read_line:
        mov cl,al
        mov ax,1
        shl ax,cl
        not ax
        out $69,al
        mov al,ah
        out $6A,al
        in al,$68
        not al
        xor ah,ah
        mov bx,ax
        ret

put_char:
        call log_char
        push ax
        push bx
        push cx
        push es
        cmp al,10
        je .newline
        mov cl,al
        mov ax,$B800
        mov es,ax
        mov al,[row]
        mov bl,80
        mul bl
        add al,[column]
        adc ah,0
        shl ax,1
        mov bx,ax
        mov al,cl
        mov ah,[attribute]
        mov [es:bx],ax
        inc byte [column]
        cmp byte [column],78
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
        pop cx
        pop bx
        pop ax
        ret

title:
        db "VITRINE MS 1502 TEST",10,0
cartridge_text:
        db "CARTRIDGE",0
loop_text:
        db "TAPE LOOP",0
serial_text:
        db "SERIAL PORT",0

        include "shared.asm"
        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/ticks8086.asm"
        include "../common/wd8086.asm"

        org $FFF0
        jmp far $F000:start
