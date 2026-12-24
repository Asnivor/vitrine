; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The TeleNova Compis's test ROM: 32K at F8000, in the upper half of a file of 64K, so that both sizes of the machine's
; chips can be cut from it. The even bytes are in one chip and the odd ones in the other (--lanes). The keyboard has a
; program of ours too: keyboard.asm.
; It tests all RAM, the 80186's timers, DMA and interrupts, the 80130's interrupts and timer, the 8253, the 8255, the 8274,
; the clock, the disk controller, the video memory through the uPD7220, the coprocessor if there is one, and the keyboard
; both ways, and draws each of the uPD7220's figures. After DONE each change of a row of the keyboard is shown: the row and
; its closed contacts.
        cpu 8086

; Ports: the 8255, the keyboard's 8251 and the DMA to the disk controller are on the odd bytes.
parallel equ $0001
timers equ $0080
clock equ $0100
kernel equ $0280
kernel_timers equ $0288
keyboard equ $0311              ; and its control at $0313
serial equ $0320
graphics equ $0330              ; written: a parameter, read: the status
graphics_command equ $0332      ; read: the data
graphics_board equ $0334
disk equ $0340

vertical_sync equ $20           ; the uPD7220's status, the board's bit
drawing equ $08
queue_empty equ $04
queue_full equ $02
data_ready equ $01

variables equ $0400
log_next equ variables
column equ variables+2
row equ variables+4
ticks equ variables+6
kernel_ticks equ variables+8
pitch equ variables+10          ; words in a line
number equ variables+12
stack_top equ $0600
log equ $0600
dma_from equ $2000
dma_to equ $2400

        org $0000               ; nothing in the lower half
        db $FF
        org $8000
start:
        cli
        cld
        mov dx,upper_select     ; the ROM's 128K
        mov ax,$E038
        out dx,ax

        mov dx,$C000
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
        push dx
        pushf
        call set_vectors
        call start_picture
        mov si,title_text
        call print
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

        mov si,video_text
        call print
        call test_video
        call print_verdict

        mov si,loops_text
        call print
        mov cx,1
        call wait_frames
        mov dx,graphics
        xor cx,cx
.in_sync:
        inc cx
        in al,dx
        test al,vertical_sync
        jnz .in_sync
.in_picture:
        inc cx
        in al,dx
        test al,vertical_sync
        jz .in_picture
        mov ax,cx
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

        mov si,kernel_text
        call print
        call count_kernel
        call print_number
        call new_line

; The 8253's spare counter, a frame long: 1.92 MHz.
        mov si,counter_text
        call print
        mov dx,timers+6
        mov al,$74              ; counter 1, both bytes, mode 2
        out dx,al
        mov cx,1
        call wait_frames
        mov dx,timers+2
        mov al,$FF
        out dx,al
        out dx,al
        mov cx,1
        call wait_frames
        mov dx,timers+6
        mov al,$40              ; held
        out dx,al
        mov dx,timers+2
        in al,dx
        mov ah,al
        in al,dx
        xchg al,ah
        neg ax
        call print_number
        call new_line

        mov si,parallel_text
        call print
        call test_parallel
        call print_verdict

        mov si,serial_text
        call print
        call test_serial
        call print_verdict

        mov si,clock_text
        call print
        mov dx,clock+4          ; seconds to months, a digit each
        mov cx,11
.digit:
        in al,dx
        and al,$0F
        add al,'0'
        call put_char
        add dx,2
        loop .digit
        call new_line

        mov si,disk_text
        call print
        call test_disk
        call new_line

        call test_coprocessor

        mov si,keyboard_text
        call print
        call start_keyboard
        call test_keyboard
        call print_verdict

        call draw_figures
        mov si,done_text
        call print
        jmp show_keys

; ---- the picture ----

; AL as a command, or a parameter, when there is room for it.
command:
        push dx
        mov dx,graphics_command
        jmp short send_graphics
parameter:
        push dx
        mov dx,graphics
send_graphics:
        push ax
        push dx
        mov dx,graphics
.waiting:
        in al,dx
        test al,queue_full
        jnz .waiting
        pop dx
        pop ax
        out dx,al
        pop dx
        ret

; AX as two parameters, the low one first.
parameters:
        call parameter
        xchg al,ah
        call parameter
        xchg al,ah
        ret

; What is at CS:SI: how many parameters, a command, and those; up to FF.
send_commands:
        push ax
        push cx
.next:
        mov cl,[cs:si]
        inc si
        cmp cl,$FF
        je .end
        mov ch,0
        mov al,[cs:si]
        inc si
        call command
        jcxz .next
.parameter:
        mov al,[cs:si]
        inc si
        call parameter
        loop .parameter
        jmp short .next
.end:
        pop cx
        pop ax
        ret

wait_drawn:
        push ax
        push dx
        mov dx,graphics
.waiting:
        in al,dx
        test al,queue_empty
        jz .waiting
        test al,drawing
        jnz .waiting
        pop dx
        pop ax
        ret

; The ultra board has a clock four times as fast and 128K: what is written at the word 4000h is at the word 0 too in the
; 32K of the other. It shows 1280 by 800.
start_picture:
        mov si,.normal
        call send_commands
        mov word [pitch],40
        mov bx,$0000
        mov ax,0
        call fill_block
        mov bx,$4000
        mov ax,$FFFF
        call fill_block
        mov bx,$0000
        call read_word
        or ax,ax
        jnz .ready
        mov dx,graphics_board
        mov al,$80
        out dx,al
        mov word [pitch],80
        mov si,.ultra
        call send_commands
.ready:
        mov word [column],0
        mov word [row],0
        mov cx,4                ; all of it dark
        mov bx,0
.clear:
        push cx
        mov si,.all
        call set_address
        call send_commands
        pop cx
        add bh,$40
        loop .clear
        jmp wait_drawn
.normal:                        ; 40 words and 13 more, 400 lines and 25 more
        db 0,$00
        db 8,$0F,$06,38,$03,$09,5,7,$90,$29
        db 0,$6F                ; it gives the syncs
        db 1,$47,40             ; from one line to the next
        db 1,$46,0
        db 3,$4B,0,0,0
        db 4,$70,0,0,0,$19      ; 400 lines from the address 0
        db 2,$78+2,0,0
        db 0,$0D
        db $FF
.ultra:                         ; 80 words, and 400 lines in each of two fields
        db 8,$0F,$0F,78,$07,$15,11,7,$90,$29
        db 1,$47,80
        db 4,$70,0,0,0,$32
        db 0,$0D
        db $FF
.all:
        db 2,$4A,$FF,$FF
        db 3,$4C,2,$FF,$3F      ; 16,384 words
        db 2,$20,0,0
        db $FF

; The cursor to the word BX.
set_address:
        push ax
        mov al,$49
        call command
        mov ax,bx
        call parameters
        mov al,0
        call parameter
        pop ax
        ret

; 256 words from BX to AX, which is all ones or zeros.
fill_block:
        push si
        call set_address
        mov si,.figure
        call send_commands
        push ax
        mov al,$20
        call command
        pop ax
        call parameters
        call wait_drawn
        pop si
        ret
.figure:
        db 2,$4A,$FF,$FF
        db 3,$4C,2,$FF,0
        db $FF

; AX: the word at BX.
read_word:
        push dx
        call set_address
        mov si,.figure
        call send_commands
        call .byte
        mov ah,al
        call .byte
        xchg al,ah
        pop dx
        ret
.byte:
        mov dx,graphics
.waiting:
        in al,dx
        test al,data_ready
        jz .waiting
        mov dx,graphics_command
        in al,dx
        ret
.figure:
        db 3,$4C,2,1,0
        db 0,$A0
        db $FF

; Below the first text, each block of 256 words is ones if its number has an odd number of bits set, else zeros, and then
; the opposite; the first and the last word of each are read back.
test_video:
        mov di,0
.pass:
        mov bx,$1C00            ; words
.write:
        call .pattern
        call fill_block
        add bh,1
        call .last
        jne .write
        mov bx,$1C00
.read:
        call read_word
        mov dx,ax
        call .pattern
        cmp ax,dx
        jne .end
        push bx
        mov bl,$FF
        call read_word
        pop bx
        cmp ax,dx
        jne .end
        add bh,1
        call .last
        jne .read
        not di
        or di,di
        jnz .pass
        mov bx,$1C00
.clear:
        mov ax,0
        call fill_block
        add bh,1
        call .last
        jne .clear
        xor ax,ax
.end:
        ret
.pattern:
        mov ax,di
        test bh,$FF
        jpe .even
        not ax
.even:
        ret
.last:                          ; Z after the last block
        cmp word [pitch],40
        jne .ultra
        cmp bh,$40
        ret
.ultra:
        cmp bh,$00
        ret

new_line:
        push ax
        mov al,10
        call put_char
        pop ax
        ret

; The uPD7220 draws the letters itself, from its parameter memory: the bottom row first, and the lowest bit leftmost.
put_char:
        push ax
        push bx
        push cx
        push dx
        push si
        call log_char
        cmp al,10
        je .new_line
        sub al,font_first
        cmp al,font_count
        jb .known
        mov al,'!'-font_first   ; a frame
.known:
        cbw
        mov cl,3
        shl ax,cl
        add ax,font
        mov si,ax
        mov ax,10
        mul word [row]
        add ax,8
        mul word [pitch]
        mov bx,[column]
        shr bx,1
        add ax,bx
        mov bx,ax
        mov al,$49
        call command
        mov ax,bx
        call parameters
        mov al,[column]
        and al,1
        mov cl,7
        shl al,cl               ; the word's dot 0 or 8
        call parameter
        call put_glyph
        mov si,.figure
        call send_commands
        inc word [column]
        cmp word [column],80
        jb .end
.new_line:
        mov word [column],0
        inc word [row]
.end:
        pop si
        pop dx
        pop cx
        pop bx
        pop ax
        ret
.figure:
        db 0,$20                ; over what is there
        db 7,$4C,$12,7,0,8,0,8,0
        db 0,$68
        db $FF

; The letter at CS:SI into the parameter memory, once the last one is drawn.
put_glyph:
        push ax
        push bx
        push cx
        call wait_drawn
        mov al,$78
        call command
        mov cx,8
.line:
        mov bl,[cs:si]
        inc si
        push cx
        mov cx,8
.bit:
        shr bl,1
        rcl al,1
        loop .bit
        pop cx
        call parameter
        loop .line
        pop cx
        pop bx
        pop ax
        ret

; A line, a rectangle, an eighth of a circle, a straight run of dots, and a letter upright and slanted, four times the size;
; then the same line once more, exclusive or.
draw_figures:
        mov bx,.places
        mov si,.figures
.next:
        cmp byte [cs:si],$FE
        je .end
        push bx
        mov ax,[pitch]
        mul word [cs:bx]        ; the line
        add ax,[cs:bx+2]        ; and the word in it
        mov bx,ax
        call wait_drawn
        call set_address
        pop bx
        add bx,4
        call send_commands
        jmp short .next
.end:
        ret
.places:
        dw 300,2,300,8,350,14,300,20,360,24,360,30,300,2
.figures:
        db 2,$78,$FF,$FF
        db 0,$23
        db 11,$4C,$09,60,0,$BC,$3F,$80,$3F,56,0,0,0     ; 60 across and 28 down
        db 0,$6C,$FF
        db 11,$4C,$40,3,0,50,0,60,0,$FF,$3F,0,0
        db 0,$6C,$FF
        db 11,$4C,$22,28,0,39,0,78,0,$FF,$3F,0,0
        db 0,$6C,$FF
        db 2,$78,$33,$0F        ; dashes, down
        db 3,$4C,0,60,0
        db 0,$6C,$FF
        db 8,$78,$1F,$01,$01,$0F,$01,$01,$01,0
        db 1,$46,3
        db 7,$4C,$12,7,0,8,0,8,0
        db 0,$68,$FF
        db 7,$4C,$92,7,0,8,0,8,0
        db 0,$68,$FF
        db 1,$46,0
        db 2,$78,$FF,$FF
        db 0,$21
        db 11,$4C,$09,60,0,$BC,$3F,$80,$3F,56,0,0,0
        db 0,$6C,$FF
        db $FE

; ---- time ----

; Waits for CX vertical syncs.
wait_frames:
        push ax
        push dx
        mov dx,graphics
.high:
        in al,dx
        test al,vertical_sync
        jnz .high
.low:
        in al,dx
        test al,vertical_sync
        jz .low
        loop .high
        pop dx
        pop ax
        ret

; ---- the other parts ----

; The 80130's first timer at 200 Hz, through its own interrupt controller, which gives INT0 the vector. AX: how often in 25
; frames.
count_kernel:
        mov si,.setting
        mov cx,7
.set:
        mov dx,[cs:si]
        mov al,[cs:si+2]
        add si,3
        out dx,al
        loop .set
        mov word [$23*4],on_kernel
        mov word [kernel_ticks],0
        mov dx,int0_priority
        mov ax,$0020            ; the vector comes from outside
        out dx,ax
        mov dx,interrupt_mask
        mov ax,$00ED
        out dx,ax
        sti
        mov cx,25
        call wait_frames
        cli
        mov dx,interrupt_mask
        mov ax,$00FD
        out dx,ax
        mov dx,kernel+2
        mov al,$FF
        out dx,al
        mov ax,[kernel_ticks]
        ret
.setting:
        dw kernel_timers+6
        db $34                  ; mode 2, 38,400 clocks
        dw kernel_timers
        db lo(38400)
        dw kernel_timers
        db hi(38400)
        dw kernel
        db $13                  ; one controller, edges
        dw kernel+2
        db $20                  ; vectors from 20h
        dw kernel+2
        db $01                  ; an 8086's
        dw kernel+2
        db $F7                  ; input 3 alone

on_kernel:
        push ax
        push dx
        inc word [kernel_ticks]
        mov dx,kernel
        mov al,$20
        out dx,al
        jmp end_of_interrupt

; The 8255's port A keeps what is written.
test_parallel:
        mov dx,parallel+6
        mov al,$82              ; A and C out, B in
        out dx,al
        mov dx,parallel
        mov al,$55
        out dx,al
        in al,dx
        cmp al,$55
        jne .end
        mov al,$AA
        out dx,al
        in al,dx
        cmp al,$AA
.end:
        ret

; The 8274's interrupt vector, written and read through its second channel.
test_serial:
        mov dx,serial+6
        mov al,2
        out dx,al
        mov al,$5A
        out dx,al
        mov al,2
        out dx,al
        in al,dx
        cmp al,$5A
        ret

; The disk controller's status after a reset by the 8255's bit 6, and what it says of the interrupt.
test_disk:
        mov dx,parallel+6
        mov al,$0D
        out dx,al
        mov al,$0C
        out dx,al
        mov cx,2
        call wait_frames
        mov dx,disk
        in al,dx
        call print_byte
        mov dx,disk+2
        mov al,$08
        out dx,al
        mov cx,1
        call wait_frames
        in al,dx
        call print_byte
        mov dx,disk             ; a second byte only if there was an interrupt
        mov cx,1
        call wait_frames
        in al,dx
        test al,$40
        jz .end
        mov dx,disk+2
        in al,dx
        call print_byte
.end:
        ret

; If there is a coprocessor: 3 and 3 times 3 are 12.
test_coprocessor:
        mov word [number],0
        db $DB,$E3              ; fninit
        mov cx,50
.waiting:
        loop .waiting
        db $D9,$3E              ; fnstcw [number]
        dw number
        mov cx,50
.storing:
        loop .storing
        mov ax,[number]
        cmp ax,$03FF
        jne .none
        mov si,coprocessor_text
        call print
        mov word [number],3
        db $9B,$DF,$06          ; fild word [number]
        dw number
        db $9B,$D9,$C0          ; fld st
        db $9B,$D8,$C8          ; fmul st
        db $9B,$DE,$C1          ; faddp
        db $9B,$DF,$1E          ; fistp word [number]
        dw number
        db $9B
        cmp word [number],12
        call print_verdict
.none:
        ret

; ---- the keyboard ----

; 1,344 bits a second: 16 of the 80130's third timer's pulses each, 357 clocks apart.
start_keyboard:
        mov dx,kernel_timers+6
        mov al,$B6              ; mode 3
        out dx,al
        mov dx,kernel_timers+4
        mov al,lo(357)
        out dx,al
        mov al,hi(357)
        out dx,al
        mov dx,keyboard+2
        mov al,$4E              ; 8 bits, 16 clocks a bit
        out dx,al
        mov al,$15              ; both ways on
        out dx,al
        mov cx,3
        call wait_frames
        mov dx,keyboard
        in al,dx
        ret

; Every byte comes back with its bits turned round, after a tone. Z if they do.
test_keyboard:
        mov bl,0
.byte:
        mov dx,keyboard
        mov al,bl
        out dx,al
        mov di,8
        xor cx,cx
.waiting:
        call take_key
        loopz .waiting
        jnz .answer
        dec di
        jnz .waiting
        or al,1
        ret
.answer:
        not al
        cmp al,bl
        jne .end
        add bl,$33
        jnc .byte
        xor ax,ax
.end:
        ret

take_key:                       ; a byte in AL, or Z
        mov dx,keyboard+2
        in al,dx
        test al,2
        jz .none
        mov dx,keyboard
        in al,dx
.none:
        ret

show_keys:
        call take_key
        jz show_keys
        mov bl,al
.second:
        call take_key
        jz .second
        xchg al,bl
        call print_byte
        mov al,bl
        call print_byte
        jmp short show_keys

title_text:
        db "VITRINE COMPIS TEST",10,0
ram_text:
        db "RAM ",0
video_text:
        db "VIDEO MEMORY",0
loops_text:
        db "LOOPS A FRAME ",0
timer_text:
        db "TIMER IN 25 FRAMES ",0
dma_text:
        db "DMA",0
kernel_text:
        db "80130 TIMER IN 25 FRAMES ",0
counter_text:
        db "8253 IN A FRAME ",0
parallel_text:
        db "8255",0
serial_text:
        db "8274",0
clock_text:
        db "CLOCK ",0
disk_text:
        db "DISK CHIP ",0
coprocessor_text:
        db "8087",0
keyboard_text:
        db "KEYBOARD",0
done_text:
        db "DONE",10,0

        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/i80186.asm"
        include "../common/font.asm"

        org $FFF0               ; where an 80186 starts
        jmp far $F000:start
