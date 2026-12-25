; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The FM-11's test ROM for its 8088 card: the megabyte's last 4K. What it finds, it has display.asm show.
        cpu 8086
ticks   equ $400
log_next equ $402
faults  equ $404
seen    equ $406                ; the display's events
calls   equ $408
stack   equ $600
log     equ $600
tick_vector equ $08             ; the interrupt controller's first
key_vector equ $09              ; the keyboard's and BREAK's
call_vector equ $0B

requests equ $00                ; the 8259
dma     equ $10
pages   equ $20
mailbox equ $FC80
keys    equ $FD00
mask    equ $FD02
causes  equ $FD03
events  equ $FD04
control equ $FD05
small   equ $FD18
switches equ $FD23
disk    equ $FD30
timer   equ $FD38
palette equ $FD98

        org 0
start:
        cli
        cld
        mov dx,$F000            ; the last 64K have this ROM at their end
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
        mov al,$1B              ; as the machine's own ROM sets it: levels, alone, the vectors from 8
        out requests,al
        mov al,8
        out requests+1,al
        mov al,9
        out requests+1,al
        mov al,$F4              ; the timer, BREAK and the display
        out requests+1,al
        mov word [call_vector*4],called
        mov [call_vector*4+2],cs
        mov word [key_vector*4],called
        mov [key_vector*4+2],cs

        mov si,colours
        mov dx,palette
        mov cx,8
.colour:
        mov al,[cs:si]
        inc si
        out dx,al
        inc dx
        loop .colour

        mov dx,control          ; the display is testing its memory
.ready:
        in al,dx
        test al,$80
        jnz .ready
        mov dx,events
        in al,dx
        mov al,0
        out dx,al

        mov si,ram_text
        call print
        pop ax
        mov cl,6
        shr ax,cl
        call print_number
        popf
        call print_verdict
        call test_dma
        call test_disk

        call start_timer
        call start_ticks
        call show_loops
        mov al,$40              ; the display's interrupt, until it is taken
        mov dx,control
        out dx,al
        mov ax,20
        call wait_ticks
        mov al,0
        mov dx,control
        out dx,al
        mov si,tone_text
        call print
        mov ax,50
        call wait_ticks
        mov si,calls_text
        call print
        cmp word [calls],0
        mov ax,0                ; the flags are kept
        je .none
        cmp ax,ax
        jmp short .calls
.none:
        or sp,sp
.calls:
        call print_verdict
        mov si,done_text
        call print
        mov al,0                ; the timer is still; the keys go to the display
        mov dx,mask
        out dx,al

.break:
        test byte [seen],2
        jz .break
        cli                     ; polled: a key that waits holds the interrupt line
        mov al,$80              ; and now to this side
        mov dx,mask
        out dx,al
        mov si,mine_text
        call print
.keys:
        mov dx,causes
        in al,dx
        test al,$40
        jz .keys
        mov dx,keys
        in al,dx
        call print_byte
        inc dx
        in al,dx
        call print_byte
        mov al,' '
        call put_char
        jmp .keys

; ---- the text: one letter at a time through the mailbox, and each is answered ----
put_char:
        push ax
        push dx
        push ax
        mov dx,mailbox
.busy:
        in al,dx
        or al,al
        jnz .busy
        pop ax
        call log_char
        inc dx
        out dx,al
        inc dx
        mov al,0
        out dx,al
        mov dx,mailbox
        inc al
        out dx,al
.wait:
        in al,dx
        or al,al
        jnz .wait
        pop dx
        pop ax
        ret

; ---- the chips: that their registers are there, and keep what they are given ----
test_dma:
        out dma+13,al           ; the 8237's reset
        mov al,$34
        out dma+2,al
        mov al,$12
        out dma+2,al
        mov al,$78
        out dma+3,al
        mov al,$56
        out dma+3,al
        mov al,$0A
        out pages+1,al
        out dma+12,al           ; the low bytes are next
        in al,dma+2
        mov bl,al
        in al,dma+2
        mov bh,al
        in al,dma+3
        mov cl,al
        in al,dma+3
        mov ch,al
        in al,pages+1
        mov si,dma_text
        call print
        cmp bx,$1234
        jne .end
        cmp cx,$5678
        jne .end
        cmp al,$0A
.end:
        jmp print_verdict
test_disk:
        mov dx,switches
        in al,dx
        mov dx,small
        cmp al,$DF
        je .chosen
        mov dx,disk
.chosen:
        mov al,$D0              ; stop, and the head's place is kept
        out dx,al
        inc dx
        mov al,$2A
        out dx,al
        inc dx
        mov al,$15
        out dx,al
        in al,dx
        mov bl,al
        dec dx
        in al,dx
        mov bh,al
        mov si,disk_text
        call print
        cmp bx,$2A15
        jmp print_verdict

; ---- the timer: 19,200 Hz over 192, a hundred interrupts a second; its square wave is the tone ----
start_timer:
        mov al,1
        mov dx,timer+1
        out dx,al
        mov al,0
        dec dx
        out dx,al
        mov dx,timer+2
        out dx,al
        inc dx
        mov al,191
        out dx,al
        mov al,$C0              ; the outside clock, its interrupt and its output
        mov dx,timer
        out dx,al
        mov al,$10
        mov dx,mask
        out dx,al
        ret
end_tick:
        push dx
        mov dx,timer+1          ; its flag, and its count, clear it
        in al,dx
        inc dx
        in al,dx
        inc dx
        in al,dx
        mov al,$20
        out requests,al
        pop dx
        ret

; The display calls, or BREAK's own wire
called:
        push ax
        push dx
        mov dx,events
        in al,dx
        or [seen],al
        out dx,al
        inc word [calls]
        mov al,$20
        out requests,al
        pop dx
        pop ax
        iret

colours:
        db 0,9,10,3,12,5,14,7   ; bright and dim
ram_text:
        db "MAIN RAM ",0
dma_text:
        db "8237",0
disk_text:
        db "DISK CONTROLLER",0
tone_text:
        db "TONE",7,10,0
calls_text:
        db 6,"CALLS",0
done_text:
        db "DONE",10,0
mine_text:
        db "KEYS TO THE MAIN PROCESSOR ",0

        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/ticks8086.asm"

        org $0FF0
        jmp far $FF00:start
