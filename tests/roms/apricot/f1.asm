; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Apricot F1's and F2's test ROM: 32K at the top of the memory, in two ROMs.
        cpu 8086
column equ $400
row equ $401
top_row equ $402
ticks equ $406
log_next equ $408
nibble equ $40A
stack equ $600
log equ $600
lines equ $1E00                 ; where each line of the picture starts, in words
picture equ $4000
dots_segment equ 0              ; a letter's dots are the odd bytes: two bits of a colour, and the even ones two more
dots_start equ picture+1
row_bytes equ 1600
line_bytes equ 160
column_step equ 2
palette equ $E000
tick_vector equ $26             ; the Z80 CTC's last channel: the picture's rate
floppy_port equ $40
floppy_step equ 2
keyboard_data equ $20
keyboard_control equ $22
tall equ $07                    ; two of the lines, each a port
wide equ $09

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
        mov es,ax
        mov ss,ax
        mov sp,stack
        pushf
        push dx
        mov word [log_next],log

        mov di,lines
        mov ax,picture/2
        mov cx,256
.line:
        stosw
        add ax,80
        loop .line
        mov al,1
        out tall,al
        mov al,$20              ; the CTC: vectors from 20, and an interrupt for each picture
        out $10,al
        mov al,$D5              ; its last channel counts pulses
        out $16,al
        mov al,1
        out $16,al
        call start_ticks

        mov ax,palette          ; sixteen colours, four dots a word of 8
        mov es,ax
        xor di,di
        xor ax,ax
.colour:
        mov [es:di],ax
        add di,2
        inc ax
        cmp ax,16
        jne .colour
        xor ax,ax
        mov es,ax
        out wide,al
        mov di,picture
        mov dx,256
.line_of_bars:
        xor bx,bx
.bar:
        mov al,[cs:bx+low_dots]
        mov ah,[cs:bx+high_dots]
        mov cx,5
        rep stosw
        inc bx
        cmp bx,16
        jne .bar
        dec dx
        jnz .line_of_bars
        mov ax,20
        call wait_ticks

        mov di,picture          ; text: 640 dots of four colours
        mov cx,20480
        xor ax,ax
        rep stosw
        mov al,1
        out wide,al
        mov ax,palette
        mov es,ax
        xor di,di
        mov si,text_colours
        mov cx,16
.text_colour:
        mov al,[cs:si]
        inc si
        stosb
        inc di
        loop .text_colour

        mov si,title
        call print
        mov si,ram_text
        call print
        pop ax
        mov cl,6
        shr ax,cl
        call print_number
        popf
        call print_verdict
        call show_loops
        mov si,floppy_text
        call print
        call test_floppy
        call print_verdict
        call play_speaker
        mov si,done_text
        call print
        mov al,[row]
        mov [top_row],al
        mov byte [nibble],0
.keys:
        in al,keyboard_control
        and al,1
        jz .keys
        in al,keyboard_data
        call show_infrared
        jmp short .keys

; The loudspeaker is the SIO's synchronous output: with nothing to send it repeats a character, here at three speeds and
; four loudnesses.
play_speaker:
        mov si,speaker_setup
        mov cx,speaker_setup_end-speaker_setup
.setup:
        mov al,[cs:si]
        inc si
        out keyboard_control,al
        loop .setup
        mov bx,speaker_steps
.step:
        mov al,$55              ; the CTC's third channel gives its clock
        out $14,al
        mov al,[cs:bx]
        out $14,al
        mov al,5
        out keyboard_control,al
        mov al,[cs:bx+1]
        out keyboard_control,al
        mov ax,6
        call wait_ticks
        add bx,2
        cmp bx,speaker_steps_end
        jne .step
        mov al,5
        out keyboard_control,al
        mov al,$60
        out keyboard_control,al
        ret
speaker_setup:
        db $18,4,$10,6,$55,7,$55,3,$C1
speaker_setup_end:
speaker_steps:                  ; how many clocks, and the transmitter's control
        db 175,$EA,175,$E8,139,$6A,117,$68
speaker_steps_end:

; The chips look for a Z80's RETI, which goes to a port here.
end_tick:
        mov al,$ED
        out $30,al
        mov al,$4D
        out $30,al
        ret

low_dots:                       ; a colour's lower two bits in all four dots, and its upper two
        db $00,$55,$AA,$FF,$00,$55,$AA,$FF,$00,$55,$AA,$FF,$00,$55,$AA,$FF
high_dots:
        db $00,$00,$00,$00,$55,$55,$55,$55,$AA,$AA,$AA,$AA,$FF,$FF,$FF,$FF
text_colours:                   ; the colours that differ only by the next dot are the same
        db 0,0,3,3,0,0,3,3,15,15,13,13,15,15,13,13

title:
        db "VITRINE APRICOT F1 TEST",10,0
ram_text:
        db "RAM ",0
floppy_text:
        db "FLOPPY CONTROLLER",0
done_text:
        db "DONE",10,0

        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/dots8086.asm"
        include "../common/ticks8086.asm"
        include "../common/wd8086.asm"
        include "infrared.asm"
        include "../common/font.asm"

        org $FFF0
        jmp far $F000:start
