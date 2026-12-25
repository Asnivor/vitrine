; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Apricot Portable's test ROM: 32K at the top of the memory, in two ROMs.
        cpu 8086
column equ $400
row equ $401
top_row equ $402
ticks equ $406
log_next equ $408
nibble equ $40A
stack equ $600
log equ $600
dots_segment equ $E800          ; every other byte
dots_start equ 0
row_bytes equ 1280
line_bytes equ 160
column_step equ 2
tick_vector equ $20             ; the 8253 is on the 8259's first input
floppy_port equ $00
floppy_step equ 2
sound_port equ $26
keyboard_data equ $1C
keyboard_control equ $1E

        org $8000
start:
        cli
        cld
        mov dx,$C000
        mov bp,sized
        jmp size8086
sized:
        xor bx,bx
        mov bp,tested
        jmp ram8086
tested:
        mov ax,0
        mov ds,ax
        mov ss,ax
        mov sp,stack
        pushf
        push dx
        mov word [log_next],log
        mov al,$13              ; the 8259: edges, vectors from 20, only the timer
        out $68,al
        mov al,$20
        out $6A,al
        mov al,$01
        out $6A,al
        mov al,$FE
        out $6A,al
        mov al,$36              ; 2 MHz / 40000
        out $0E,al
        mov ax,40000
        out $08,al
        mov al,ah
        out $08,al
        call start_ticks

        mov ax,$0008            ; the panel is on
        out $2E,ax
        call test_panel
        pushf
        mov ax,20
        call wait_ticks
        mov ax,dots_segment
        mov es,ax
        xor di,di
        mov cx,16384
        xor ax,ax
        rep stosw

        mov si,title
        call print
        mov si,ram_text
        call print
        pop bx                  ; the panel's verdict
        pop ax
        mov cl,6
        shr ax,cl
        call print_number
        popf
        call print_verdict
        mov si,panel_text
        call print
        push bx
        popf
        call print_verdict
        call show_loops
        mov si,floppy_text
        call print
        call test_floppy
        call print_verdict
        mov si,dma_text
        call print
        call test_dma
        call print_verdict
        call play_tones
        mov si,done_text
        call print
        mov al,[row]
        mov [top_row],al
        mov byte [nibble],0
        mov al,$18
        out keyboard_control,al
        mov al,3                ; the receiver
        out keyboard_control,al
        mov al,$C1
        out keyboard_control,al
.keys:
        in al,keyboard_control
        and al,1
        jz .keys
        in al,keyboard_data
        call show_infrared
        jmp short .keys

; Z is set if the display's memory is good. It is left with a pattern.
test_panel:
        mov ax,dots_segment
        mov es,ax
        mov bl,$A5
.pattern:
        xor di,di
.fill:
        call .value
        mov [es:di],al
        add di,2
        cmp di,$8000
        jne .fill
        xor di,di
.check:
        call .value
        cmp al,[es:di]
        jne .end
        add di,2
        cmp di,$8000
        jne .check
        not bl
        cmp bl,$A5
        jne .pattern
.end:
        ret
.value:
        mov ax,di
        mov cl,3
        shr ax,cl
        xor al,ah
        xor al,bl
        ret

; Z is set if the 8237A's registers, on the upper half of the bus, keep what they are given.
test_dma:
        out $5B,al              ; master clear
        mov al,$34
        out $47,al
        mov al,$12
        out $47,al
        in al,$47
        cmp al,$34
        jne .end
        in al,$47
        cmp al,$12
.end:
        ret

end_tick:
        mov al,$20
        out $68,al
        ret

title:
        db "VITRINE APRICOT PORTABLE TEST",10,0
ram_text:
        db "RAM ",0
panel_text:
        db "PANEL MEMORY",0
floppy_text:
        db "FLOPPY CONTROLLER",0
dma_text:
        db "DMA CONTROLLER",0
done_text:
        db "DONE",10,0

        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/dots8086.asm"
        include "../common/ticks8086.asm"
        include "../common/wd8086.asm"
        include "../common/sn76489_8086.asm"
        include "infrared.asm"
        include "../common/font.asm"

        org $FFF0
        jmp far $F000:start
