; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Poisk's test ROM: 8K at the top of the memory. Its first 2K stand in for the disk card's ROM too.
        cpu 8086
column equ $400
row equ $401
top_row equ $402
ticks equ $406
log_next equ $408
caught equ $40A                 ; where the next access that the board caught is kept
lines equ $40C                  ; what the loudspeaker's port has
now_line equ $40D
contact equ $40E
keyboard_ticks equ $410
keys_before equ $420
caught_list equ $440
stack equ $800
log equ $800
blanking equ 8
frame_time equ 262*304/4
key_lines equ 8
floppy_port equ $C0
floppy_step equ 1
colours equ $68                 ; bit 3: nothing is caught
mode equ $6A                    ; bit 7: all eight dots of a byte are white

        org $E000
start:
        cli
        cld
        mov al,$89              ; the picture's 8255: colours and loudspeaker out, the beam and the tape in
        out $63,al
        mov al,$83              ; the keyboard's
        out $6B,al
        mov al,$88
        out colours,al
        mov al,$80
        out mode,al
        mov dx,$A000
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
        call test_video
        pushf
        call start_interrupts
        call show_modes
        mov si,title
        call print
        mov si,show_video
        call print
        popf
        call print_verdict
        mov si,show_ram
        call print
        pop ax
        mov cl,6
        shr ax,cl
        call print_number
        popf
        call print_verdict
        mov si,disk_text
        call print
        call test_disk_rom
        call print_verdict
        mov si,trap_text
        call print
        call show_trap
        mov si,show_frame
        call print
        call test_frame
        call print_verdict
        mov si,show_timer
        call print
        mov ax,400
        call start_tone
        mov byte [lines],0
        mov al,1
        out lines_out,al
        mov bl,$20
        call count_turns
        cmp di,100              ; it turns many times
        mov al,1
        ja .turns
        xor al,al
.turns:
        cmp al,1
        call print_verdict
        mov si,second_text
        call print
        call test_second
        call print_verdict
        call show_loops
        mov si,show_floppy
        call print
        mov al,$40              ; its reset is over
        out $C4,al
        call test_floppy
        call print_verdict
        call play_notes
        mov si,show_done
        call print
        mov al,[row]
        mov [top_row],al
        jmp show_keys

; Each way that the board can show the same bytes, a third of a second each.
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
        mov si,.modes
.next:
        mov al,[cs:si]
        or al,al
        jz .end
        out colours,al
        mov al,[cs:si+1]
        out mode,al
        add si,2
        mov ax,20
        call wait_ticks
        jmp short .next
.end:
        xor di,di
        xor ax,ax
        mov cx,$4000
        rep stosw
        mov al,$88
        out colours,al
        mov al,$80
        out mode,al
        ret
.modes:                         ; 320 dots with both sets of colours; 640 with marked bytes, and without; the second page
        db $09,$00,$3A,$00,$8C,$00,$AF,$00,$88,$80,$C8,$80,0

test_disk_rom:
        mov ax,$E000
        mov es,ax
        xor di,di
        mov si,start
        mov cx,$400
.word:
        mov ax,[cs:si]
        add si,2
        scasw
        loope .word
        ret

; What the board catches: a write to the display, and one to and a read from the ports of a CGA; and nothing with the
; bit up.
show_trap:
        mov word [2*4],trap
        mov [2*4+2],cs
        mov word [caught],caught_list
        mov ax,$B800
        mov es,ax
        mov al,$80
        out colours,al
        mov byte [es:$0123],$5A
        nop
        nop
        mov dx,$3D8
        mov al,$1A
        out dx,al
        nop
        nop
        mov dx,$3D9
        in al,dx
        nop
        nop
        mov byte [es:$4123],$A5 ; the second half isn't watched
        mov al,$88
        out colours,al
        mov byte [es:$0123],0
        mov byte [es:$4123],0
        nop
        nop
        mov bx,caught_list
.show:
        mov al,[bx]
        call print_byte
        mov al,[bx+1]
        call print_byte
        mov al,[bx+2]
        call print_byte
        mov al,' '
        call put_char
        add bx,3
        cmp bx,[caught]
        jne .show
        mov al,10
        jmp put_char
trap:
        push ax
        push bx
        mov bx,[caught]
        in al,$28
        mov [bx],al
        in al,$29
        mov [bx+1],al
        in al,$2A
        mov [bx+2],al
        add word [caught],3
        pop bx
        pop ax
        iret

; The second timer's own interrupt, twice as fast as the first's.
test_second:
        mov word [14*4],keyboard_tick
        mov [14*4+2],cs
        mov word [keyboard_ticks],0
        mov al,$76
        out timers+3,al
        mov ax,tick_count/2
        out timers+1,al
        mov al,ah
        out timers+1,al
        mov ax,1
        call wait_ticks
        mov al,$BE
        out interrupts+1,al
        mov word [keyboard_ticks],0
        mov ax,10
        call wait_ticks
        mov al,$FE
        out interrupts+1,al
        mov ax,[keyboard_ticks]
        sub ax,19
        cmp ax,2
        ja .end
        cmp ax,ax
.end:
        ret
keyboard_tick:
        push ax
        inc word [keyboard_ticks]
        mov al,$20
        out interrupts,al
        pop ax
        iret

read_line:
        mov cl,al
        mov al,1
        shl al,cl
        out $60,al
        in al,$6A
        mov ah,al
        in al,$69
        not ax
        and ax,$0FFF
        mov bx,ax
        ret

; Letters in dots: a letter's even lines are in the first 8K and its odd ones in the second.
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
        mov ax,$B800
        mov es,ax
        mov al,[row]
        xor ah,ah
        mov cx,320
        mul cx
        mov di,ax
        mov al,[column]
        xor ah,ah
        add di,ax
        mov cx,4
.line:
        mov ax,[cs:bx]
        add bx,2
        mov [es:di],al
        mov [es:di+$2000],ah
        add di,80
        loop .line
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
        pop di
        pop dx
        pop cx
        pop bx
        pop ax
        ret

title:
        db "VITRINE POISK TEST",10,0
disk_text:
        db "DISK ROM",0
trap_text:
        db "CAUGHT ",0
second_text:
        db "SECOND TIMER",0

        include "shared.asm"
        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/ticks8086.asm"
        include "../common/wd8086.asm"
        include "../common/font.asm"

        org $FFF0
        jmp far $F000:start
