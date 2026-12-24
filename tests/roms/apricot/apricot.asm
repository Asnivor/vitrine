; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Apricot PC's and Xi's test ROM: 16K at the top of the memory, in two ROMs.
        cpu 8086
column equ $400
row equ $401
top_row equ $402
attribute equ $404
ticks equ $406
log_next equ $408
stack equ $600
log equ $600
control_block equ $1800         ; the 8089's
tick_vector equ $26             ; the 8253 is on the 8259's input 6
floppy_port equ $40
floppy_step equ 2
sound_port equ $50
keyboard_data equ $64
keyboard_control equ $66

        org $C000
start:
        cli
        cld
        mov al,$81              ; the 8255: A, B and the upper half of C are outputs
        out $4E,al
        mov al,$38              ; the 6845 held, the display off, no drive, text
        out $4A,al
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
        mov al,$39              ; the 6845 goes
        out $4A,al
        mov si,text_mode
        call set_crtc
        call test_cells
        pushf
        call make_letters

        mov al,$13              ; the 8259: edges, vectors from 20, only the timer
        out $00,al
        mov al,$20
        out $02,al
        mov al,$01
        out $02,al
        mov al,$BF
        out $02,al
        mov al,$36              ; 250 kHz / 5000
        out $5E,al
        mov ax,5000
        out $58,al
        mov al,ah
        out $58,al
        call start_ticks

        call make_picture       ; 16 dots a cell
        mov si,picture_mode
        call set_crtc
        mov al,$21
        out $4A,al
        mov ax,20
        call wait_ticks
        call test_cells
        mov si,text_mode
        call set_crtc
        mov al,$31
        out $4A,al

        mov si,title
        call print
        popf
        pop ax                  ; the segment after the memory
        push ax
        pushf
        mov cl,6
        shr ax,cl
        mov si,ram_text
        call print
        call print_number
        pop bx                  ; the cells' verdict
        pop dx
        popf
        call print_verdict
        push bx
        mov si,cells_text
        call print
        popf
        call print_verdict
        call show_attributes
        call show_loops

        mov si,coprocessor_text
        call print
        call test_coprocessor
        call print_verdict
        mov si,floppy_text
        call print
        call test_floppy
        call print_verdict

        mov si,keyboard_text
        call print
        mov al,$18              ; resets the SIO's channel
        out keyboard_control,al
        mov si,serial_setup
.setup:
        mov al,[cs:si]
        inc si
        out keyboard_control,al
        cmp si,serial_setup_end
        jne .setup
        mov al,$E8              ; are you there?
        out keyboard_data,al
        call read_key
        cmp al,$FB
        call print_verdict
        mov si,clock_text
        call print
        mov al,$E1
        out keyboard_data,al
        call read_key
        cmp al,$ED
        jne .no_clock
        mov cx,13
.digit:
        call read_key
        and al,$0F
        add al,'0'
        call put_char
        loop .digit
.no_clock:
        mov al,10
        call put_char
        call play_tones
        mov si,done_text
        call print
        mov al,[row]
        mov [top_row],al
.keys:
        call read_key
        call print_byte
        mov al,' '
        call put_char
        jmp short .keys

; The next byte from the keyboard, in AL.
read_key:
        in al,keyboard_control
        and al,1
        jz read_key
        in al,keyboard_data
        ret

; Sixteen registers of the 6845 from CS:SI.
set_crtc:
        xor bl,bl
.next:
        mov al,bl
        out $68,al
        mov al,[cs:si]
        inc si
        out $6A,al
        inc bl
        cmp bl,16
        jne .next
        ret

; Has the 8089 write a byte: its first attention reads where the control block is, the second starts a task.
test_coprocessor:
        mov word [control_block],1
        mov word [control_block+2],control_block+$10
        mov word [control_block+4],0
        mov word [control_block+$10],$FF00 ; the first channel is busy
        out $70,al
        call .wait
        mov word [control_block+$10],$0003 ; a task in the memory
        mov word [control_block+$12],control_block+$20
        mov word [control_block+$14],0
        mov word [control_block+$20],task
        mov [control_block+$22],cs
        mov word [control_block+$28],0
        out $70,al
        call .wait
        cmp word [control_block+$28],$005A
        ret
.wait:
        mov cx,2000
.busy:
        nop
        cmp byte [control_block+$11],0
        loopne .busy
        ret
task:                           ; the 8089's own instructions
        db $0A,$4F,$08,$5A      ; movbi [pp].8, 5Ah
        db $20,$48              ; hlt

end_tick:
        mov al,$20
        out $00,al
        ret

; 95 cells of 10 dots or 59 of 16, and 213 lines a field.
text_mode:
        db 94,80,80,$2A,25,5,25,25,3,14,$20,0,0,0,0,0
picture_mode:
        db 58,50,50,$2A,25,5,25,25,3,14,$20,0,0,0,0,0
serial_setup:
        db 4,$44,3,$C1,5,$6A    ; 16 clocks a bit, 8 bits, both ways
serial_setup_end:

title:
        db "VITRINE APRICOT TEST",10,0
ram_text:
        db "RAM ",0
cells_text:
        db "VIDEO MEMORY",0
coprocessor_text:
        db "8089",0
floppy_text:
        db "FLOPPY CONTROLLER",0
keyboard_text:
        db "KEYBOARD",0
clock_text:
        db "ITS CLOCK ",0
done_text:
        db "DONE",10,0

        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/cells8086.asm"
        include "../common/ticks8086.asm"
        include "../common/wd8086.asm"
        include "../common/sn76489_8086.asm"
        include "../common/font.asm"

        org $FFF0
        jmp far $F000:start
        org $FFF6               ; the 8089 looks here first: a bus of 16 bits, and where the control block is
        dw 1,control_block,0
