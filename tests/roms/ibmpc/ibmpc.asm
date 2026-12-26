; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The IBM PC family's test ROM: 8K at the top of the memory, for the machines like the PC, the XT and the AT. It finds
; out itself which kind it runs on, and whether the display is a monochrome adapter, a colour adapter or a VGA.
        cpu 8086
column equ $600
row equ $601
top_row equ $602
attribute equ $603
ticks equ $606
log_next equ $608
is_at equ $60A
display equ $60B                ; 0 monochrome, 1 colour, 2 VGA
screen equ $60C
kilobytes equ $60E
answer equ $610
stack equ $580                  ; the ES-1840's and the AT's vectors are below
log equ $800
interrupts equ $20
timers equ $40
lines equ $61
tick_vector equ 8
tick_count equ 20000            ; 1.19 MHz
dma equ 0
floppy equ $3F0
serial equ $3F8
memory_board equ $2B0

        org $E000
start:
        cli
        cld
        mov al,$99              ; an XT's 8255; an AT has nothing there
        out $63,al
        mov al,$08              ; the loudspeaker off, the keyboard's clock low
        out lines,al
        xor al,al               ; no NMI on an XT, and the DMA controller at work
        out $A0,al
        out dma+13,al
        out dma+8,al
        mov al,$54              ; the refresh: the second timer asks for it, on an XT through DMA channel 0
        out timers+3,al
        mov al,18
        out timers+1,al
        mov al,$FF
        out dma+1,al
        out dma+1,al
        mov al,$58
        out dma+11,al
        xor al,al
        out dma+10,al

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
        mov cl,6
        shr dx,cl
        mov [kilobytes],dx
        mov word [log_next],log
        mov byte [attribute],7
        mov al,$5A              ; only an AT's second interrupt controller keeps its mask
        out $A1,al
        jmp short .settle
.settle:
        in al,$A1
        cmp al,$5A
        jne .xt
        inc byte [is_at]
.xt:
        call find_display
        pushf
        call start_interrupts
        call show_modes
        mov si,title
        call print
        mov si,xt_text
        cmp byte [is_at],0
        je .kind
        mov si,at_text
.kind:
        call print
        mov bl,[display]
        xor bh,bh
        shl bx,1
        mov si,[cs:bx+displays]
        call print
        popf
        call print_verdict
        mov si,ram_text
        call print
        mov ax,[kilobytes]
        call print_number
        popf
        call print_verdict
        call test_memory_board
        mov si,dma_text
        call print
        call test_dma
        call print_verdict
        cmp byte [display],0    ; whose vertical sync can't be read
        je .no_frame
        mov si,frame_text
        call print
        call test_frame
        call print_verdict
.no_frame:
        mov si,timer_text
        call print
        call test_timer
        call print_verdict
        call show_loops
        mov si,floppy_text
        call print
        call test_floppy
        call print_verdict
        mov si,serial_text
        call print
        call test_serial
        call print_verdict
        mov si,printer_text
        call print
        call test_printer
        call print_verdict
        cmp byte [is_at],0
        je .keyboard
        mov si,controller_text
        call print
        call test_controller
        call print_verdict
        mov si,a20_text
        call print
        call test_a20
        call print_verdict
        mov si,cmos_text
        call print
        call test_cmos
        call print_verdict
.keyboard:
        call show_colours
        call play_notes
        mov si,done_text
        call print
        mov al,[row]
        mov [top_row],al
        jmp show_keys

; ---- interrupts and the timer ----

start_interrupts:
        mov al,$13              ; an XT's 8259: alone, vectors from 8, an 8086's
        cmp byte [is_at],0
        je .first
        mov al,$11              ; an AT's two, the second on line 2 with vectors from 70h
.first:
        out interrupts,al
        mov al,8
        out interrupts+1,al
        cmp byte [is_at],0
        je .last
        mov al,4
        out interrupts+1,al
        mov al,$11
        out $A0,al
        mov al,$70
        out $A1,al
        mov al,2
        out $A1,al
        mov al,1
        out $A1,al
        mov al,$FF
        out $A1,al
.last:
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

; Z is set if the third counter turns as often as it should, seen in port 62 or an AT's port 61.
test_timer:
        mov ax,2000             ; 596 Hz: 40 changes in two interrupts
        call start_tone
        mov al,$09
        out lines,al
        mov dx,lines+1
        cmp byte [is_at],0
        je .port
        mov dx,lines
.port:
        mov ax,1
        call wait_ticks
        mov bx,[ticks]
        add bx,2
        xor di,di
        in al,dx
        and al,$20
        mov ah,al
.look:
        in al,dx
        and al,$20
        cmp al,ah
        je .same
        mov ah,al
        inc di
.same:
        cmp bx,[ticks]
        jne .look
        mov al,$08
        out lines,al
        sub di,38
        cmp di,4
        ja .end
        cmp ax,ax
.end:
        ret

; Z is set if a picture takes as long as it should, by the third counter.
test_frame:
        cli
        mov al,$B4
        out timers+3,al
        xor al,al
        out timers+2,al
        out timers+2,al
        mov al,$09
        out lines,al
        call wait_picture
        call read_counter
        mov bx,ax
        call wait_picture
        call read_counter
        sti
        sub bx,ax               ; it counts down
        mov ax,912*262/12
        cmp byte [display],1
        je .time
        mov ax,17024            ; 900 by 449 dots of 28.322 MHz
.time:
        sub ax,24
        sub bx,ax
        cmp bx,48
        ja .end
        cmp ax,ax
.end:
        ret
wait_picture:
        mov dx,$3DA
.in_it:
        in al,dx
        test al,8
        jnz .in_it
.before:
        in al,dx
        test al,8
        jz .before
        ret
read_counter:
        mov al,$80
        out timers+3,al
        in al,timers+2
        mov ah,al
        in al,timers+2
        xchg al,ah
        ret

; Three notes.
play_notes:
        mov si,.notes
        mov cx,3
.note:
        mov ax,[cs:si]
        add si,2
        call start_tone
        mov al,$0B
        out lines,al
        mov ax,6
        call wait_ticks
        loop .note
        mov al,$08
        out lines,al
        ret
.notes:
        dw 2712,2152,1810       ; A, C sharp and E

; ---- the other chips ----

; Z is set if the registers of the DMA controller's channels 1 and 3 keep what they are given.
test_dma:
        mov bx,$A55A
.pattern:
        out dma+12,al           ; the low byte first
        mov dx,dma+2
        call .write
        mov dx,dma+7
        call .write
        out dma+12,al
        mov dx,dma+2
        call .read
        jne .end
        mov dx,dma+7
        call .read
        jne .end
        not bx
        cmp bx,$A55A
        jne .pattern
.end:
        ret
.write:
        mov al,bl
        out dx,al
        mov al,bh
        out dx,al
        ret
.read:
        in al,dx
        mov ah,al
        in al,dx
        xchg al,ah
        cmp ax,bx
        ret

; Z is set if the floppy disk controller says after a reset that the lines of all four drives changed.
test_floppy:
        mov dx,floppy+2
        xor al,al
        out dx,al
        mov ax,2
        call wait_ticks
        mov al,$0C
        out dx,al
        mov ax,2
        call wait_ticks
        mov bl,$C0
.drive:
        mov al,8                ; sense interrupt status
        call .send
        jc .wrong
        call .take
        jc .wrong
        mov [answer],al
        call .take
        jc .wrong
        cmp [answer],bl
        jne .end
        inc bl
        cmp bl,$C4
        jne .drive
        ret
.wrong:
        or al,1
.end:
        ret
; Both come back with the carry set if the controller doesn't want it.
.send:
        mov ah,al
        mov bh,$80
        call .ready
        jc .over
        mov al,ah
        inc dx
        out dx,al
        ret
.take:
        mov bh,$C0
        call .ready
        jc .over
        inc dx
        in al,dx
        clc
.over:
        ret
.ready:
        mov dx,floppy+4
        mov cx,10000
.look:
        in al,dx
        and al,$C0
        cmp al,bh
        je .is
        loop .look
        stc
        ret
.is:
        clc
        ret

; Z is set if a byte goes round the 8250.
test_serial:
        mov dx,serial+3
        mov al,$80
        out dx,al
        mov dx,serial
        mov al,12               ; 9600 a second
        out dx,al
        inc dx
        xor al,al
        out dx,al
        mov dx,serial+3
        mov al,3
        out dx,al
        inc dx
        mov al,$10
        out dx,al
        mov dx,serial
        in al,dx
        mov al,$A5
        out dx,al
        mov ax,2
        call wait_ticks
        mov dx,serial+5
        in al,dx
        and al,$61
        cmp al,$61
        jne .end
        mov dx,serial
        in al,dx
        cmp al,$A5
.end:
        ret

; Z is set if a printer port keeps its data: at 3BC, 378 or 278.
test_printer:
        mov dx,$3BC
        call .port
        je .end
        mov dx,$378
        call .port
        je .end
        mov dx,$278
.port:
        mov al,$96
        out dx,al
        in al,dx
        cmp al,$96
        jne .end
        mov al,$69
        out dx,al
        in al,dx
        cmp al,$69
.end:
        ret

; The later ES machines' register for their memory boards. A line is only shown where there is one.
test_memory_board:
        mov dx,memory_board
        in al,dx
        cmp al,$FF
        je .none
        mov bl,al
        mov ax,$2000            ; the second 128K, in the first one's place
        mov es,ax
        mov word [es:0],$1234
        mov word [0],$5678
        cli
        mov al,bl
        or al,1
        out dx,al
        mov cx,[0]              ; the stack isn't here now
        mov al,bl
        out dx,al
        sti
        cmp cx,$1234
        pushf
        mov si,board_text
        call print
        popf
        call print_verdict
.none:
        ret

; ---- what only an AT has ----

; Sends the command AL to the keyboard controller, once it has taken the last one.
command_8042:
        push ax
.busy:
        in al,$64
        test al,2
        jnz .busy
        pop ax
        out $64,al
.taken:
        in al,$64
        test al,2
        jnz .taken
        ret
test_controller:
        mov al,$AA
        call command_8042
.wait:
        in al,$64
        test al,1
        jz .wait
        in al,$60
        cmp al,$55
        pushf
        mov al,$60              ; codes like an XT's, and no interrupts
        call command_8042
        mov al,$44
        out $60,al
        mov al,$AE
        call command_8042
        popf
        ret

; Z is set if the address 100000 is the address 0 with the line held and isn't without.
test_a20:
        mov ax,$FFFF
        mov es,ax
        mov word [0],$1234
        mov ah,$DF
        call .set
        mov word [es:$10],$5678
        cmp word [0],$1234
        jne .end
        mov ah,$DD
        call .set
        mov word [es:$10],$4321
        cmp word [0],$4321
.end:
        ret
.set:
        mov al,$D1
        call command_8042
        mov al,ah
        out $60,al
        mov al,$FF
        call command_8042
        ret

; Z is set if the clock chip keeps what it is given, in the 50 bytes after its own.
test_cmos:
        mov ah,$55
.pattern:
        mov bl,14
.write:
        mov al,bl
        out $70,al
        mov al,ah
        xor al,bl
        out $71,al
        inc bl
        cmp bl,64
        jne .write
        mov bl,14
.read:
        mov al,bl
        out $70,al
        in al,$71
        xor al,bl
        cmp al,ah
        jne .end
        inc bl
        cmp bl,64
        jne .read
        not ah
        cmp ah,$55
        jne .pattern
.end:
        ret

; ---- the keyboard ----

; Shows the code of each key that goes down, for ever.
show_keys:
        cmp byte [is_at],0
        jne .at
        mov al,$C8              ; an XT's: the last code is cleared, and the next may come
        out lines,al
        mov al,$48
        out lines,al
.xt:
        mov al,$0A              ; what asks for an interrupt
        out interrupts,al
        in al,interrupts
        test al,2
        jz .xt
        in al,$60
        mov ah,al
        mov al,$C8
        out lines,al
        mov al,$48
        out lines,al
        call .show
        jmp .xt
.at:
        in al,$64
        test al,1
        jz .at
        in al,$60
        mov ah,al
        call .show
        jmp .at
.show:
        or ah,ah
        js .up
        mov al,ah
        call print_byte
        mov al,' '
        call put_char
.up:
        ret

; ---- the displays ----

; Which display there is, and Z set if its memory is good.
find_display:
        mov dx,$3C3             ; a VGA on the system board, or a card
        mov al,1
        out dx,al
        mov dx,$3CE             ; only a VGA's graphics controller can be read back
        mov al,8
        out dx,al
        inc dx
        mov al,$5A
        out dx,al
        in al,dx
        cmp al,$5A
        je .vga
        mov ax,$B800
        mov es,ax
        mov word [es:0],$A55A
        mov word [es:2],0
        cmp word [es:0],$A55A
        je .colour
        mov ax,$B000
        mov cx,$800
        jmp short .test
.vga:
        mov byte [display],2
        call vga_text
        jmp short .own
.colour:
        mov byte [display],1
        call load_colour_characters
.own:
        mov ax,$B800
        mov cx,$2000
.test:
        mov [screen],ax
        mov es,ax
        cmp byte [display],0
        jne .go
        call load_characters
.go:
        mov dx,cx
        mov bx,$A55A
.pattern:
        xor di,di
        mov cx,dx
.fill:
        mov ax,di
        xor ax,bx
        stosw
        loop .fill
        xor di,di
        mov cx,dx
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
        mov ax,$0720
        xor di,di
        mov cx,dx
        rep stosw
        popf
        ret

; The ES-1840's characters are at DC000, a word for each of 16 lines. On other machines nothing is there.
load_characters:
        push es
        push cx
        mov ax,$DC00
        mov es,ax
        mov si,font
        mov di,font_first*32
        mov cx,font_count
.letter:
        push cx
        xor ax,ax
        stosw
        stosw
        mov cx,8
.line:
        mov al,[cs:si]
        inc si
        xor ah,ah
        stosw
        loop .line
        mov cx,6
        rep stosw
        pop cx
        loop .letter
        pop cx
        pop es
        ret
; The ES-1841's take the display memory's place, 8 lines each. Another adapter only gets 512 bytes in it.
load_colour_characters:
        mov dx,$3DF
        mov al,1
        out dx,al
        mov si,font
        mov di,font_first*8
        mov cx,font_count*4
.next:
        mov ax,[cs:si]
        add si,2
        stosw
        loop .next
        xor al,al
        out dx,al
        ret

; A 6845's first 14 registers, the mode and the colours, from CS:SI. DX is its port.
set_display:
        xor ah,ah
.next:
        mov al,ah
        out dx,al
        inc dx
        mov al,[cs:si]
        inc si
        out dx,al
        dec dx
        inc ah
        cmp ah,14
        jne .next
        add dx,4
        mov al,[cs:si]
        out dx,al
        inc dx
        mov al,[cs:si+1]
        out dx,al
        ret
mono_mode:
        db 97,80,82,15,25,6,25,25,2,13,32,0,0,0,$29,0
text_mode:
        db 113,80,90,10,31,6,25,28,2,7,32,0,0,0,$29,0
wide_mode:                      ; 40 letters a line, the background bright
        db 56,40,45,10,31,6,25,28,2,7,32,0,0,0,$08,1
dots_mode:                      ; 320 dots a line, bright colours
        db 56,40,45,10,127,6,100,112,2,1,32,0,0,0,$0A,$34
fine_mode:
        db 56,40,45,10,127,6,100,112,2,1,32,0,0,0,$1A,$0E

show_modes:
        cmp byte [display],1
        je .colour
        ja .vga
        mov dx,$3B8             ; the 6845 with its fast clock first
        mov al,1
        out dx,al
        mov dx,$3B4
        mov si,mono_mode
        jmp set_display
.vga:
        call vga_dots
        mov ax,20
        call wait_ticks
        jmp vga_text
.colour:
        call fill
        mov si,wide_mode
        call .show
        mov si,dots_mode
        call .show
        mov si,fine_mode
        call .show
        mov si,text_mode
        mov dx,$3D4
        call set_display
        jmp clear
.show:
        mov dx,$3D4
        call set_display
        mov ax,20
        jmp wait_ticks
fill:
        mov es,[screen]
        xor di,di
        mov cx,$2000
.next:
        mov ax,di
        mov al,ah
        xor ax,di
        stosw
        loop .next
        ret
clear:
        mov es,[screen]
        xor di,di
        mov cx,$2000
        mov ax,$0720
        rep stosw
        ret

; 80 letters of 16 lines on a VGA, with our letters in it.
vga_text:
        mov si,vga_text_mode
        call set_vga
        mov si,.open            ; the characters are in the third plane
        call set_pairs
        mov ax,$B800
        mov es,ax
        mov si,font
        mov di,font_first*32
        mov cx,font_count
.letter:
        push cx
        xor ax,ax
        stosw
        stosw
        mov cx,4
.line:
        mov ax,[cs:si]
        add si,2
        stosw
        loop .line
        xor ax,ax
        stosw
        stosw
        add di,16
        pop cx
        loop .letter
        mov si,.shut
        call set_pairs
        mov es,[screen]
        cmp word [screen],0
        je .end
        call clear
.end:
        ret
.open:
        dw $3C4,$0402,$3C4,$0704,$3CE,$0204,$3CE,$0005,$3CE,$0C06,0
.shut:
        dw $3C4,$0302,$3C4,$0304,$3CE,$0004,$3CE,$1005,$3CE,$0E06,0
; Ports and words from CS:SI up to a 0.
set_pairs:
        mov dx,[cs:si]
        or dx,dx
        jz .end
        mov ax,[cs:si+2]
        add si,4
        out dx,al
        inc dx
        mov al,ah
        out dx,al
        jmp set_pairs
.end:
        ret

; 320 by 200 dots of 256 colours, all of them.
vga_dots:
        mov si,vga_dots_mode
        call set_vga
        mov ax,$A000
        mov es,ax
        xor di,di
        xor bx,bx               ; the line
.line:
        mov cx,320
        mov dx,cx
.dot:
        mov ax,dx
        sub ax,cx
        push cx
        mov cl,4
        shr ax,cl
        mov ah,bl
        and ah,$F0
        or al,ah
        pop cx
        stosb
        loop .dot
        inc bx
        cmp bx,200
        jne .line
        ret

; From CS:SI: the clock register, 5 of the sequencer, 25 of the CRT controller, 9 of the graphics controller and 21 of
; the attribute controller. The palette's 256 colours are ours.
set_vga:
        mov dx,$3C2
        mov al,[cs:si]
        inc si
        out dx,al
        mov dx,$3C4
        mov ax,$0100            ; it stands still meanwhile
        out dx,al
        inc dx
        mov al,ah
        out dx,al
        dec dx
        mov bl,1
        inc si
        mov cx,4
        call .registers
        mov dx,$3C4
        xor al,al
        out dx,al
        inc dx
        mov al,3
        out dx,al
        mov dx,$3D4
        mov al,$11              ; the first registers may be written
        out dx,al
        inc dx
        xor al,al
        out dx,al
        dec dx
        xor bl,bl
        mov cx,25
        call .registers
        mov dx,$3CE
        xor bl,bl
        mov cx,9
        call .registers
        mov dx,$3DA
        in al,dx
        mov dx,$3C0
        xor bl,bl
        mov cx,21
.attribute:
        mov al,bl
        out dx,al
        inc bl
        mov al,[cs:si]
        inc si
        out dx,al
        loop .attribute
        mov al,$20              ; the display on
        out dx,al
        mov dx,$3C6
        mov al,$FF
        out dx,al
        mov dx,$3C8
        xor al,al
        out dx,al
        inc dx
        xor bx,bx
.colour:                        ; two bits each of red, green and blue by the text's colours, and shades from the rest
        mov ah,bl
        mov cl,2
        call .part
        mov cl,1
        call .part
        xor cl,cl
        call .part
        inc bl
        jnz .colour
        ret
.part:
        mov al,ah
        shr al,cl
        and al,1
        push bx
        mov bh,al
        mov al,ah
        push cx
        mov cl,3
        shr al,cl
        pop cx
        and al,$1F
        or bh,bh
        jz .dark
        add al,$20
.dark:
        out dx,al
        pop bx
        ret
.registers:
        mov al,bl
        out dx,al
        inc bl
        inc dx
        mov al,[cs:si]
        inc si
        out dx,al
        dec dx
        loop .registers
        ret
vga_text_mode:
        db $67,$03,$00,$03,$00,$02
        db $5F,$4F,$50,$82,$55,$81,$BF,$1F,$00,$4F,$20,$00,$00,$00,$00,$00,$9C,$8E,$8F,$28,$1F,$96,$B9,$A3,$FF
        db $00,$00,$00,$00,$00,$10,$0E,$00,$FF
        db $00,$01,$02,$03,$04,$05,$06,$07,$08,$09,$0A,$0B,$0C,$0D,$0E,$0F,$0C,$00,$0F,$08,$00
vga_dots_mode:
        db $63,$03,$01,$0F,$00,$0E
        db $5F,$4F,$50,$82,$54,$80,$BF,$1F,$00,$41,$20,$00,$00,$00,$00,$00,$9C,$8E,$8F,$28,$40,$96,$B9,$A3,$FF
        db $00,$00,$00,$00,$00,$40,$05,$0F,$FF
        db $00,$01,$02,$03,$04,$05,$06,$07,$08,$09,$0A,$0B,$0C,$0D,$0E,$0F,$41,$00,$0F,$00,$00

; A letter in each colour, or with each of the monochrome adapter's attributes.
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

put_char:
        call log_char
        push ax
        push bx
        push cx
        push es
        cmp al,10
        je .newline
        mov cl,al
        mov es,[screen]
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
        db "VITRINE IBM PC TEST, ",0
xt_text:
        db "XT",10,0
at_text:
        db "AT",10,0
displays:
        dw mono_text,colour_text,vga_name
mono_text:
        db "MONOCHROME MEMORY",0
colour_text:
        db "COLOUR MEMORY",0
vga_name:
        db "VGA MEMORY",0
ram_text:
        db "RAM ",0
board_text:
        db "MEMORY BOARD REGISTER",0
dma_text:
        db "DMA CONTROLLER",0
frame_text:
        db "FRAME",0
timer_text:
        db "THIRD TIMER",0
floppy_text:
        db "FLOPPY CONTROLLER",0
serial_text:
        db "SERIAL PORT",0
printer_text:
        db "PRINTER PORT",0
controller_text:
        db "KEYBOARD CONTROLLER",0
a20_text:
        db "ADDRESS LINE 20",0
cmos_text:
        db "CLOCK CHIP MEMORY",0
done_text:
        db "DONE",10,0

        include "../common/font.asm"
        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/ticks8086.asm"

        org $FFF0
        jmp far $F000:start
