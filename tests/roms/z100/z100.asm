; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Zenith Z-100's test ROM, 16K: the 8085 starts at its first byte, and the 8088 at its last sixteen. keyboard.asm is the
; keyboard's 8041A, memory.asm and video.asm the two PROMs.
        cpu 8086
column equ $400
row equ $401
top_row equ $402
ticks equ $406
log_next equ $408
faults equ $40A
second_stack equ $500           ; the 8085's, and what it leaves
second_answer equ $500
stack equ $600
log equ $600
dots_segment equ $C000          ; the blue plane: the writes go to all three
dots_start equ 0
row_bytes equ 2048
line_bytes equ 128
column_step equ 1
tick_vector equ $22             ; the 8253's first timer is on the 8259's input 2
floppy_port equ $B0
floppy_step equ 1

video equ $D8                   ; the video board's 6821: control, first line, and the filling of the planes
crtc equ $DC
main_port equ $E0               ; the main board's 6821
timers equ $E4
interrupts equ $F2
keyboard equ $F4
timer_status equ $FB
memory_control equ $FC
processors equ $FE
in_order equ $18                ; the memory control: the ROM at F8000 alone, parity, and the first map

        org $C000
        cpu z80                 ; the 8085, in the instructions it has in common with a Z80
        jp second
second:
        ld a,$14                ; the ROM in the upper half of each 64K
        out (memory_control),a
        ld a,$80                ; the 8088 goes on from here
        out (processors),a
        ld sp,second_stack      ; and here it has given the bus back
        ld hl,0
        ld bc,1000
.add:
        add hl,bc
        dec bc
        ld a,b
        or c
        jp nz,.add
        push hl
        pop de
        ex de,hl
        ld (second_answer),hl   ; 1000 * 1001 / 2
        ld a,$80
        out (processors),a
.end:
        jp .end

        cpu 8086
start:
        cli
        cld
        mov al,in_order
        out memory_control,al
        mov dx,$C000
        mov bp,sized
        jmp size8086
sized:
        xor bx,bx
        mov bp,tested
        jmp ram8086
; No stack until the maps have been tried, as they move the memory. SI has a bit for each fault.
tested:
        mov si,0
        jz .good
        mov si,1
.good:
        mov al,1                ; the first two banks change places
        mov bx,$1000
        mov bp,.second_map
        jmp test_map
.second_map:
        cmp dx,$3000
        jb .parity
        mov al,2                ; the first and the third
        mov bx,$2000
        mov bp,.parity
        jmp test_map
.parity:
        mov ax,0
        mov ds,ax
        mov ss,ax
        mov sp,stack
        push dx
        mov [faults],si
        call set_interrupts
        call test_parity
        jz .checked
        or byte [faults],4
.checked:
        mov al,0                ; its request goes
        out interrupts+1,al
        call set_interrupts
        mov word [log_next],log

        mov si,crtc_values
        xor bl,bl
.register:
        mov al,bl
        out crtc,al
        mov al,[cs:si]
        inc si
        out crtc+1,al
        inc bl
        cmp bl,16
        jne .register
        mov al,0                ; the video 6821: both ports are outputs, no line of the picture is left out
        out video+1,al
        out video+3,al
        mov al,$FF
        out video,al
        out video+2,al
        mov al,$3C
        out video+1,al
        out video+3,al
        mov al,$78              ; three planes seen, each written alone
        out video,al
        mov al,0
        out video+2,al
        call test_planes
        jz .planes_good
        or byte [faults],8
.planes_good:
        call test_fill
        jz .fill_good
        or byte [faults],16
.fill_good:

        mov al,$36              ; 250 kHz / 5000
        out timers+3,al
        mov ax,5000
        out timers,al
        mov al,ah
        out timers,al
        call start_ticks
        call draw_colours

        mov si,title
        call print
        mov si,ram_text
        call print
        pop ax
        mov cl,6
        shr ax,cl
        call print_number
        mov al,1
        call print_fault
        mov si,maps_text
        call print
        mov al,2
        call print_fault
        mov si,parity_text
        call print
        mov al,4
        call print_fault
        call video_size
        mov al,8
        call print_fault
        mov si,fill_text
        call print
        mov al,16
        call print_fault
        call show_loops
        call count_picture

        mov si,second_text
        call print
        call run_second
        call print_verdict
        mov si,floppy_text
        call print
        call test_floppy
        call print_verdict
        mov si,keyboard_text
        call print
        mov al,$35
        out keyboard,al
        call read_key
        cmp al,$CA
        call print_verdict
        call beep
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

; Whether the bit AL of the faults is set.
print_fault:
        test [faults],al
        jmp print_verdict

; With the map AL the bank at 0 and the one at the segment BX change places. Goes on at BP, with bit 1 of SI set if they
; don't.
test_map:
        mov ds,bx
        mov word [$100],$2222
        mov cx,0
        mov ds,cx
        mov word [$100],$1111
        or al,in_order
        out memory_control,al
        cmp word [$100],$2222
        jne .wrong
        mov ds,bx
        cmp word [$100],$1111
        je .end
.wrong:
        or si,2
.end:
        mov al,in_order
        out memory_control,al
        mov cx,0
        mov ds,cx
        mov word [$100],0
        mov ds,bx
        mov word [$100],0
        jmp bp

set_interrupts:
        mov al,$13              ; the 8259: edges, vectors from 20, only the timer
        out interrupts,al
        mov al,$20
        out interrupts+1,al
        mov al,$01
        out interrupts+1,al
        mov al,$FB
        out interrupts+1,al
        ret

; Z is set if a byte that was written without its parity asks for an interrupt when it is read, and one with it doesn't.
test_parity:
        mov al,$08              ; the parity isn't written
        out memory_control,al
        mov byte [$1000],1
        mov al,$38              ; it is, and it is checked
        out memory_control,al
        mov byte [$1001],1
        mov al,[$1001]
        call .requests
        jnz .end
        mov al,[$1000]
        call .requests
        cmp al,1
.end:
        pushf
        mov al,in_order
        out memory_control,al
        mov byte [$1000],0
        mov byte [$1001],0
        popf
        ret
.requests:
        mov al,$0A
        out interrupts,al
        in al,interrupts
        and al,1
        ret

; Z is set if what is seen of the three planes is good.
test_planes:
        mov bx,$C000
.plane:
        mov es,bx
        xor di,di
        mov dx,400              ; 25 rows of 16 lines, 80 bytes of the 128 in each: with 32K the rest is the same memory
.fill_line:
        mov cx,40
.fill:
        mov ax,di
        xor ax,bx
        stosw
        loop .fill
        add di,48
        dec dx
        jnz .fill_line
        add bx,$1000
        cmp bx,$F000
        jne .plane
        mov bx,$C000
.check_plane:
        mov es,bx
        xor di,di
        mov dx,400
.line:
        mov cx,40
.check:
        mov ax,di
        xor ax,bx
        scasw
        loope .check
        jne .end
        add di,48
        dec dx
        jnz .line
        add bx,$1000
        cmp bx,$F000
        jne .check_plane
        cmp bx,bx
.end:
        ret

; Z is set if the board fills its planes with ones and with zeros, which it is left with.
test_fill:
        mov al,$34              ; what: CB2 low is ones
        out video+3,al
        out video+1,al          ; and now
        mov ax,$FFFF
        call .check
        jne .end
        mov al,$3C
        out video+3,al
        out video+1,al
        mov ax,0
.check:
        mov bx,$C000
.plane:
        mov es,bx
        xor di,di
        mov cx,32768
        repe scasw
        jne .end
        add bx,$1000
        cmp bx,$F000
        jne .plane
        cmp bx,bx
.end:
        ret

; Eight columns, one in each colour, and then all three planes are written together.
draw_colours:
        mov bl,1                ; the plane's bit in the colour
        mov ax,$C000
.plane:
        mov es,ax
        mov di,17*row_bytes
.line:
        xor bh,bh
.colour:
        mov al,0
        test bh,bl
        jz .off
        mov al,$FF
.off:
        mov cx,10
        rep stosb
        inc bh
        cmp bh,8
        jne .colour
        add di,48
        cmp di,24*row_bytes
        jb .line
        mov ax,es
        add ax,$1000
        shl bl,1
        cmp ax,$F000
        jne .plane
        mov al,$08
        out video,al
        ret

; "VIDEO MEMORY 64K": 32K has the last row's memory in a place on the screen.
video_size:
        mov si,video_text
        call print
        mov ax,$C000
        mov es,ax
        mov byte [es:25*row_bytes],$55
        mov byte [es:31*row_bytes+127],$AA
        mov si,small_text
        cmp byte [es:25*row_bytes+47],$AA
        je .show
        mov si,large_text
.show:
        mov byte [es:31*row_bytes+127],0
        mov byte [es:25*row_bytes],0
        jmp print

; "LOOPS A PICTURE nnnnn": between two vertical syncs, which are on the main 6821.
count_picture:
        mov si,picture_text
        call print
        mov al,$04
        out main_port+1,al
        call .next_sync
        call .next_sync
        mov ax,bx
        call print_number
        mov al,10
        jmp put_char
.next_sync:
        xor bx,bx
.out:
        inc bx
        in al,main_port
        test al,$10
        jnz .out
.in:
        inc bx
        in al,main_port
        test al,$10
        jz .in
        ret

; Gives the 8085 the bus, and has Z set if it did its sum.
run_second:
        cli
        mov al,$14
        out memory_control,al
        mov al,0
        out processors,al
        nop                     ; the 8085 has run when the 8088 is here
        mov al,in_order
        out memory_control,al
        sti
        cmp word [second_answer],41748
        ret

; Clicks and the bell, which are commands to the keyboard.
beep:
        mov bl,3
.click:
        mov al,1
        out keyboard+1,al
        mov ax,3
        call wait_ticks
        dec bl
        jnz .click
        mov al,2
        out keyboard+1,al
        mov ax,10
        jmp wait_ticks

; The next byte from the keyboard, in AL.
read_key:
        in al,keyboard+1
        and al,1
        jz read_key
        in al,keyboard
        ret

end_tick:
        mov al,0
        out timer_status,al
        mov al,$20
        out interrupts,al
        ret

crtc_values:                    ; 112 cells and 263 lines; 25 rows of 9 lines
        db 111,80,88,8,28,2,25,26,0,8,$20,0,0,0,0,0

title:
        db "VITRINE Z-100 TEST",10,0
ram_text:
        db "RAM ",0
maps_text:
        db "MEMORY MAPS",0
parity_text:
        db "PARITY",0
video_text:
        db "VIDEO MEMORY ",0
small_text:
        db "32K",0
large_text:
        db "64K",0
fill_text:
        db "FILLING IT",0
picture_text:
        db "LOOPS A PICTURE ",0
second_text:
        db "8085",0
floppy_text:
        db "FLOPPY CONTROLLER",0
keyboard_text:
        db "KEYBOARD",0
done_text:
        db "DONE",10,0

        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/dots8086.asm"
        include "../common/ticks8086.asm"
        include "../common/wd8086.asm"
        include "../common/font.asm"

        org $FFF0
        jmp far $F000:start
