; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Victor 9000's test ROM: the top 8K of the memory, in two ROMs one after the other. keyboard.asm is its keyboard's
; 8021, motor.asm the 8048 for the disks' motors, gcr.asm the disk controller's table.
        cpu 8086
column equ $400
row equ $401
top_row equ $402
attribute equ $404
ticks equ $406
log_next equ $408
stack equ $600
log equ $600
tick_vector equ $22             ; the 8253's last timer is on the 8259's input 2

chips equ $E000                 ; the segment of every chip
interrupts equ $0000            ; the 8259
timers equ $0020                ; the 8253
crtc equ $8000
parallel equ $8020              ; 6522s: the printer and how loud the codec is
panel equ $8040                 ; the keyboard and the brightness
codec equ $8060                 ; the 6852
user equ $8080                  ; the codec's clock
motors equ $80A0                ; the disk controller's
drives equ $80C0
bytes equ $80E0
port_b equ 0                    ; a 6522's registers
port_a equ 1
direction_b equ 2
direction_a equ 3
timer_low equ 4
timer_high equ 5
shift equ 10
auxiliary equ 11
peripheral equ 12
flags equ 13
enable equ 14

        org $E000
start:
        cli
        cld
        mov dx,$E000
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
        call test_cells
        pushf
        call make_letters
        mov si,chip_setup
        call set_chips
        call start_ticks

        call make_picture       ; 16 dots a cell
        mov si,picture_mode
        call set_crtc
        mov ax,20
        call wait_ticks
        call test_cells
        mov si,text_mode
        call set_crtc

        mov si,title
        call print
        pop bx                  ; the cells' verdict
        pop ax                  ; the segment after the memory
        mov cl,6
        shr ax,cl
        mov si,ram_text
        call print
        call print_number
        popf
        call print_verdict
        push bx
        mov si,cells_text
        call print
        popf
        call print_verdict
        call show_attributes
        call show_loops
        call count_picture

        mov si,motor_text
        call print
        call test_motors
        call print_verdict
        mov si,gcr_text
        call print
        call test_gcr
        call print_verdict
        call play_codec
        call show_brightness
        mov si,done_text
        call print
        mov al,[row]
        mov [top_row],al
        mov ax,chips
        mov es,ax
.keys:
        test byte [es:panel+flags],4 ; the shift register has eight bits
        jz .keys
        mov cx,100              ; the keyboard has to see that it was heard, which reading them ends
        loop $
        mov al,[es:panel+shift]
        call print_byte
        mov al,' '
        call put_char
        jmp short .keys

; Bytes for the chips from CS:SI: the address and the value, up to FFFF.
set_chips:
        push es
        mov ax,chips
        mov es,ax
.next:
        mov bx,[cs:si]
        cmp bx,$FFFF
        je .end
        mov al,[cs:si+2]
        mov [es:bx],al
        add si,3
        jmp short .next
.end:
        pop es
        ret

; Sixteen registers of the 6845 from CS:SI.
set_crtc:
        mov ax,chips
        mov es,ax
        xor bl,bl
.next:
        mov [es:crtc],bl
        mov al,[cs:si]
        inc si
        mov [es:crtc+1],al
        inc bl
        cmp bl,16
        jne .next
        ret

; "LOOPS A PICTURE nnnnn": between two vertical syncs, which are on the panel's 6522.
count_picture:
        mov si,picture_text
        call print
        mov ax,chips
        mov es,ax
        call .next_sync
        call .next_sync
        call print_number
        mov al,10
        jmp put_char
.next_sync:
        xor ax,ax
.out:
        inc ax
        test byte [es:panel+port_a],$80
        jnz .out
.in:
        inc ax
        test byte [es:panel+port_a],$80
        jz .in
        ret

; Z is set if the motors' 8048 answers: our program for it turns two of its lines over.
test_motors:
        mov ax,chips
        mov es,ax
        xor bl,bl
.next:
        mov [es:motors+port_a],bl
        mov cx,100
        loop $
        mov al,[es:drives+port_b]
        and al,3
        xor al,3
        cmp al,bl
        jne .end
        inc bl
        cmp bl,4
        jne .next
        cmp al,al
.end:
        ret

; Z is set if the disk controller's table, as ours is made, gives each byte that is to be written back.
test_gcr:
        mov ax,chips
        mov es,ax
        xor bl,bl
.next:
        mov [es:bytes+port_b],bl
        mov cx,20
        loop $
        cmp bl,[es:bytes+port_a]
        jne .end
        inc bl
        jnz .next
.end:
        ret

; The 6852 repeats its synchronising character to the codec: runs of ones and zeros, which it makes a tone of.
play_codec:
        mov ax,chips
        mov es,ax
        mov si,codec_steps
.step:
        mov byte [es:codec],$80 ; the character's register
        mov al,[cs:si]
        mov [es:codec+1],al
        mov al,[cs:si+1]        ; half a period of the codec's clock, in microseconds
        mov [es:user+timer_low],al
        mov byte [es:user+timer_high],0
        mov al,[cs:si+2]        ; how loud: the line at one level, or the shift register's
        mov [es:parallel+peripheral],al
        mov ax,6
        call wait_ticks
        add si,3
        cmp si,codec_steps_end
        jne .step
        ret
codec_steps:
        db $F0,60,$E0, $CC,60,$E0, $F0,30,$E0, $AA,30,$E0, $F0,60,$C0, $AA,30,$C0
codec_steps_end:

; What the brightness and the contrast keys do: eight steps of how far a dim letter is below the others, and eight of both.
show_brightness:
        mov ax,chips
        mov es,ax
        mov cx,16
        mov bl,$FC
.next:
        mov [es:panel+port_b],bl
        mov ax,2
        call wait_ticks
        sub bl,$20
        cmp cx,9
        ja .more
        add bl,$1C
.more:
        loop .next
        mov byte [es:panel+port_b],$1C
        ret

end_tick:
        push es
        mov ax,chips
        mov es,ax
        mov byte [es:interrupts],$20
        pop es
        ret

chip_setup:
        dw interrupts
        db $13                  ; edges, vectors from 20, only the timer
        dw interrupts+1
        db $20
        dw interrupts+1
        db $01
        dw interrupts+1
        db $FB
        dw timers+3
        db $B6                  ; 125 kHz / 2500
        dw timers+2
        db $C4
        dw timers+2
        db $09
        dw parallel+peripheral
        db $C0
        dw panel+direction_a
        db $00
        dw panel+port_b
        db $1C                  ; bright, and the keyboard's answer low
        dw panel+direction_b
        db $FF
        dw panel+auxiliary
        db $0C                  ; the shift register takes the keyboard's bits by its clock
        dw panel+enable
        db $84
        dw user+direction_b
        db $80
        dw user+auxiliary
        db $C0                  ; the timer goes on, and to a pin
        dw user+timer_low
        db 60
        dw user+timer_high
        db 0
        dw codec
        db $03                  ; the 6852 held; its second register: words of eight bits, and it sends the
        dw codec+1              ; synchronising character when it has nothing else
        db $40
        dw codec
        db $80
        dw motors+direction_a
        db $FF
        dw drives+port_b
        db $C0                  ; the motors' 8048 runs, and nothing steps
        dw drives+direction_b
        db $C4
        dw drives+peripheral
        db $0C                  ; the controller writes
        dw bytes+direction_b
        db $FF
        dw $FFFF

; 95 cells of 10 dots or 59 of 16, and 213 lines a field. The 6845's address chooses the kind of cell.
text_mode:
        db 94,80,80,$2A,25,5,25,25,3,14,$20,0,0,0,0,0
picture_mode:
        db 58,50,50,$2A,25,5,25,25,3,14,$20,0,$20,0,0,0

title:
        db "VITRINE VICTOR 9000 TEST",10,0
ram_text:
        db "RAM ",0
cells_text:
        db "VIDEO MEMORY",0
picture_text:
        db "LOOPS A PICTURE ",0
motor_text:
        db "MOTOR CONTROLLER",0
gcr_text:
        db "GCR TABLE",0
done_text:
        db "DONE",10,0

        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/cells8086.asm"
        include "../common/ticks8086.asm"
        include "../common/font.asm"

        org $FFF0
        jmp far $F000:start
