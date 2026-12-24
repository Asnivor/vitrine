; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Philips :YES's test ROM: 64K at F0000, the even bytes in one chip and the odd ones in the other (--lanes).
; It sets the picture up for the monitor that is connected, tests all RAM, the 80186's timers, DMA and interrupts, the 8256's
; timers with their interrupts, and the disk controller's registers, sounds the beeper, and shows each picture mode.
; After DONE every byte of the keyboard is shown.
        cpu 8086

; Ports
serial_chip equ $400            ; the 8256, a register on each even address
disk_chip equ $480
crtc equ $500
drive_select equ $580
keyboard equ $5A0
palette equ $5C0
picture_mode equ $5E0           ; written; read, the monitor in bits 6 and 7

wide equ $01                    ; the bits of the picture's mode
text_mode equ $02
fine equ $04
sixteen equ $08
enabled equ $10
beeper equ $20

variables equ $0400
log_next equ variables
column equ variables+2
row equ variables+4
ticks equ variables+6
chip_ticks equ variables+8
screen equ variables+10         ; the segment of the last 64K
key_count equ variables+12
stack_top equ $0600
log equ $0600
dma_from equ $1000
dma_to equ $1400

        org $0000
start:
        cli
        cld
        mov dx,upper_select     ; the ROM's 64K, and the ports from 400h
        mov ax,$F038
        out dx,ax
        mov dx,port_select
        mov ax,$0078
        out dx,ax
        mov dx,select_mode
        mov ax,$A0B8
        out dx,ax
        mov dx,picture_mode
        mov al,0
        out dx,al

        mov dx,$F000
        mov bp,.sized
        jmp size8086
.sized:
        xor bx,bx
        mov bp,.tested
        jmp ram8086
.tested:
        mov bx,es
        mov ax,0
        mov ds,ax
        mov es,ax
        mov ss,ax
        mov sp,stack_top
        mov word [log_next],log
        jz .good
        mov bx,$1000            ; the wrong block's place isn't told, and the text goes where there always is memory
        mov dx,0
.good:
        push dx
        pushf
        mov ax,dx
        or ax,ax
        jnz .known
        mov ax,$2000
.known:
        sub ax,$1000
        mov [screen],ax
        call set_vectors
        call set_palette
        call start_text
        call show_modes

        mov si,title_text
        call print
        mov dx,picture_mode
        in al,dx
        call print_byte
        call new_line
        mov si,ram_text
        call print
        popf
        pop ax
        pushf
        mov cl,6
        shr ax,cl               ; the segment as kilobytes
        call print_number
        popf
        call print_verdict

        mov si,loops_text
        call print
        call measure_frame
        call print_word
        call new_line

        mov si,timer_text
        call print
        mov cx,25
        call count_timer
        call print_number
        call new_line

        mov si,dma_text
        call print
        call test_dma
        call print_verdict

        mov si,chip_text
        call print
        call count_chip
        call print_number
        call new_line

        mov si,disk_text
        call print
        call test_disk
        call print_verdict

        mov si,colour_text
        call print
        call show_colours
        call beep
        mov si,done_text
        call print
        jmp show_keys

; ---- the picture ----

; AH to the CRTC's register AL.
set_crtc:
        push dx
        mov dx,crtc
        out dx,al
        xchg al,ah
        mov dx,crtc+2
        out dx,al
        xchg al,ah
        pop dx
        ret

; SI is at pairs of a register and a value, up to FF.
set_registers:
        push ax
.next:
        mov ax,[cs:si]
        add si,2
        cmp al,$FF
        je .end
        call set_crtc
        jmp short .next
.end:
        pop ax
        ret

; The monitor decides how long a line and a frame are.
start_text:
        mov si,.table
        mov dx,picture_mode
        in al,dx
        mov cl,2
        rol al,cl
        and al,3
        cbw
        mov bx,ax
        shl bx,1
        mov si,[cs:bx+text_timings]
        call set_registers
        mov si,.table
        call set_registers
        mov dx,picture_mode
        mov al,text_mode|enabled
        out dx,al
        ret
.table:                         ; what is the same for all: 80 characters, 11 lines each, no cursor
        db 1,40,8,0,9,10,10,$20,11,0,12,0,13,0,$FF,$FF
text_timings:
        dw .colour,.mono,.television,.television
.colour:                        ; 55 by 283
        db 0,54,2,44,3,$24,4,24,5,8,6,22,7,23,$FF,$FF
.mono:                          ; 49 by 380
        db 0,48,2,42,3,$24,4,33,5,6,6,30,7,31,$FF,$FF
.television:                    ; 57 by 312
        db 0,56,2,45,3,$24,4,27,5,4,6,22,7,25,$FF,$FF

; Dots: four lines a row.
start_dots:
        mov dx,picture_mode
        in al,dx
        mov cl,2
        rol al,cl
        and al,3
        cbw
        mov bx,ax
        shl bx,1
        mov si,[cs:bx+dot_timings]
        jmp set_registers
dot_timings:
        dw .colour,.mono,.television,.television
.colour:
        db 4,69,5,3,6,60,7,63,9,3,$FF,$FF
.mono:
        db 4,94,5,0,6,80,7,86,9,3,$FF,$FF
.television:
        db 4,77,5,0,6,60,7,69,9,3,$FF,$FF

set_palette:                    ; each entry its own colour; the chip takes the opposite
        mov dx,palette
        mov cx,16
        mov al,$FF
.entry:
        out dx,al
        add dx,2
        dec al
        loop .entry
        ret

clear_screen:
        push es
        mov es,[screen]
        xor di,di
        xor ax,ax
        mov cx,$8000
        rep stosw
        pop es
        mov word [column],0
        mov word [row],0
        ret

new_line:
        push ax
        mov al,10
        call put_char
        pop ax
        ret

put_char:
        push ax
        push bx
        push es
        call log_char
        cmp al,10
        je .new_line
        push ax
        mov al,160
        mul byte [row]
        mov bx,ax
        add bx,[column]
        add bx,[column]
        pop ax
        mov ah,$0A
        mov es,[screen]
        mov [es:bx],ax
        inc word [column]
        cmp word [column],80
        jb .end
.new_line:
        mov word [column],0
        inc word [row]
.end:
        pop es
        pop bx
        pop ax
        ret

; Every attribute, with a character of each half of both sets.
show_colours:
        push es
        mov es,[screen]
        mov ax,[row]
        inc ax
        mov cx,160
        mul cx
        mov di,ax
        mov ax,$0041
.next:
        stosw
        xor al,$C1^$41          ; a character without a letter every other time
        inc ah
        jnz .next
        pop es
        add word [row],5
        ret

; The same patterns as two planes, sixteen colours and wide dots, ten frames each.
show_modes:
        push es
        mov es,[screen]
        xor di,di
        mov ax,di
.fill:
        mov ax,di
        mov cl,3
        shr ax,cl
        xor ax,di
        stosw
        or di,di
        jnz .fill
        pop es
        call start_dots
        mov si,.modes
.next:
        mov al,[cs:si]
        inc si
        cmp al,$FF
        je .end
        mov dx,picture_mode
        out dx,al
        mov cx,10
        call wait_frames
        jmp short .next
.end:
        call clear_screen
        call start_text
        mov al,wide|text_mode|enabled   ; and characters of double width
        mov dx,picture_mode
        out dx,al
        mov si,title_text
        call print
        call new_line
        mov cx,10
        call wait_frames
        call clear_screen
        jmp start_text
.modes:
        db fine|enabled,sixteen|enabled,enabled,$FF

; ---- time ----

; Waits for CX vertical syncs.
wait_frames:
        push ax
        push dx
        mov dx,serial_chip+16
.high:
        in al,dx
        test al,8
        jnz .high
.low:
        in al,dx
        test al,8
        jz .low
        loop .high
        pop dx
        pop ax
        ret

; AX is how often a loop goes round between two syncs.
measure_frame:
        mov cx,1
        call wait_frames
        mov dx,serial_chip+16
        xor cx,cx
.high:
        inc cx
        in al,dx
        test al,8
        jnz .high
.low:
        inc cx
        in al,dx
        test al,8
        jz .low
        mov ax,cx
        ret

; ---- the other parts ----

; The 8256's timer 1 at 16 kHz, 160 counts, interrupts through INT1 with the chip's own vector. AX: how often in 25 frames.
count_chip:
        mov si,.setting
.set:
        mov dx,[cs:si]
        add si,2
        or dx,dx
        jz .ready
        mov al,[cs:si]
        inc si
        out dx,al
        jmp short .set
.ready:
        mov word [$40*4],on_chip
        mov dx,int1_priority
        mov ax,$0020            ; the vector comes from outside
        out dx,ax
        mov dx,interrupt_mask
        mov ax,$00DD
        out dx,ax
        sti
        mov cx,25
        call wait_frames
        cli
        mov dx,serial_chip+12   ; the timer's interrupt off
        mov al,$FF
        out dx,al
        mov ax,[chip_ticks]
        ret
.setting:
        dw serial_chip
        db $02                  ; an 8086's vectors, timers at 16 kHz
        dw serial_chip+2
        db $24                  ; the clock halved
        dw serial_chip+4
        db $E1                  ; reset
        dw serial_chip+20
        db 160
        dw serial_chip+10
        db $01
        dw 0

on_chip:
        push ax
        push dx
        inc word [chip_ticks]
        mov dx,serial_chip+20
        mov al,160
        out dx,al
        jmp end_of_interrupt

; The track, sector and data registers keep what they are given.
test_disk:
        mov dx,drive_select
        mov al,$80              ; the controller's reset
        out dx,al
        mov al,0
        out dx,al
        mov dx,disk_chip+2
        mov al,$5A
        out dx,al
        add dx,2
        mov al,$A5
        out dx,al
        in al,dx
        cmp al,$A5
        jne .end
        sub dx,2
        in al,dx
        cmp al,$5A
.end:
        ret

; Two hundred turns of the beeper at each of three pitches.
beep:
        mov bx,400
.pitch:
        mov cx,200
        mov dx,picture_mode
.turn:
        mov al,text_mode|enabled|beeper
        call .half
        mov al,text_mode|enabled
        call .half
        loop .turn
        shr bx,1
        cmp bx,50
        ja .pitch
        ret
.half:
        out dx,al
        push cx
        mov cx,bx
.wait:
        loop .wait
        pop cx
        ret

; ---- the keyboard ----
show_keys:
        mov dx,drive_select
        mov al,$40              ; its reset
        out dx,al
        mov cx,2
        call wait_frames
        mov al,0
        out dx,al
.again:
        mov dx,serial_chip+16
        in al,dx
        test al,$80             ; a byte is there
        jz .again
        mov dx,keyboard
        in al,dx
        call print_byte
        jmp short .again

title_text:
        db "VITRINE YES TEST, MONITOR ",0
ram_text:
        db "RAM ",0
loops_text:
        db "LOOPS A FRAME ",0
timer_text:
        db "TIMER IN 25 FRAMES ",0
dma_text:
        db "DMA",0
chip_text:
        db "8256 TIMER IN 25 FRAMES ",0
disk_text:
        db "DISK CHIP",0
colour_text:
        db "COLOURS",10,0
done_text:
        db "DONE",10,0

        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/i80186.asm"

        org $FFF0               ; where an 80186 starts
        jmp far $F000:start
