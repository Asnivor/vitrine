; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What the Poisk's and the MS 1502's test ROMs share: both have a PC's timer, interrupts and lines for the loudspeaker.
; Before it the including file sets
;   blanking   the bit of port 3DA that is up once a picture
;   frame_time the timer's clocks from one picture to the next
;   key_lines  how many lines the keyboard has
; and gives read_line, which reads the contacts of line AL, a bit up for a key down, into BX.
interrupts equ $20
timers equ $40
lines_out equ $61               ; the loudspeaker's bits: 0 lets the third timer run, 1 lets it be heard
lines_in equ $62                ; bit 5: that timer's output
tick_vector equ 8
tick_count equ 20000            ; 1.25 or 1.33 MHz

start_interrupts:
        mov al,$13              ; the 8259: alone, vectors from 8, an 8086's
        out interrupts,al
        mov al,8
        out interrupts+1,al
        mov al,1
        out interrupts+1,al
        mov al,$FE
        out interrupts+1,al
        mov al,$36              ; the 8253's first counter: a square wave
        out timers+3,al
        mov ax,tick_count
        out timers,al
        mov al,ah
        out timers,al
        jmp start_ticks

end_tick:
        mov al,$20
        out interrupts,al
        ret

; Z is set if a picture takes as long as it should, by the second counter.
test_frame:
        cli
        mov al,$74
        out timers+3,al
        xor al,al
        out timers+1,al
        out timers+1,al
        call wait_picture
        call read_counter
        mov bx,ax
        call wait_picture
        call read_counter
        sti
        sub bx,ax               ; it counts down
        sub bx,frame_time-12
        cmp bx,24
        ja .end
        cmp ax,ax
.end:
        ret
wait_picture:
        mov dx,$3DA
.in_it:
        in al,dx
        test al,blanking
        jnz .in_it
.before:
        in al,dx
        test al,blanking
        jz .before
        ret
read_counter:
        mov al,$40
        out timers+3,al
        in al,timers+1
        mov ah,al
        in al,timers+1
        xchg al,ah
        ret

; The third counter with a square wave of AX clocks a turn.
start_tone:
        push ax
        mov al,$B6
        out timers+3,al
        pop ax
        out timers+2,al
        mov al,ah
        out timers+2,al
        ret

; How often the bit BL of port 62 turns in 4000 looks, in DI.
count_turns:
        xor di,di
        mov cx,4000
        in al,lines_in
        and al,bl
        mov ah,al
.look:
        in al,lines_in
        and al,bl
        cmp al,ah
        je .same
        mov ah,al
        inc di
.same:
        loop .look
        ret

; Three notes.
play_notes:
        mov al,[lines]
        or al,3
        out lines_out,al
        mov si,.notes
        mov cx,3
.note:
        mov ax,[cs:si]
        add si,2
        call start_tone
        mov ax,6
        call wait_ticks
        loop .note
        mov al,[lines]
        out lines_out,al
        ret
.notes:
        dw 2840,2255,1895       ; A, C sharp and E at 1.25 MHz

; Shows line and contact of each key that goes down, for ever.
show_keys:
        mov byte [now_line],0
.line:
        mov al,[now_line]
        call read_line
        mov al,[now_line]
        xor ah,ah
        shl ax,1
        mov di,ax
        mov ax,[di+keys_before]
        mov [di+keys_before],bx
        not ax
        and bx,ax               ; those that weren't down
        mov byte [contact],0
.contact:
        shr bx,1
        jnc .up
        mov al,[now_line]
        mov cl,4
        shl al,cl
        or al,[contact]
        call print_byte
        mov al,' '
        call put_char
.up:
        inc byte [contact]
        or bx,bx
        jnz .contact
        inc byte [now_line]
        cmp byte [now_line],key_lines
        jne .line
        jmp show_keys

show_ram:
        db "RAM ",0
show_video:
        db "VIDEO MEMORY",0
show_frame:
        db "FRAME",0
show_timer:
        db "THIRD TIMER",0
show_floppy:
        db "FLOPPY CONTROLLER",0
show_done:
        db "DONE",10,0

; Z is set if the display's 32K at B8000 is good. It is left with 0 in it.
test_video:
        mov ax,$B800
        mov es,ax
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
.end:
        pushf
        xor ax,ax
        xor di,di
        mov cx,$4000
        rep stosw
        popf
        ret
