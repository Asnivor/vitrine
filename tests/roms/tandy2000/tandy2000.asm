; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Tandy 2000, 8K in the place of its two ROMs: the even bytes are U48's and the odd ones U47's.
; It finds and tests the memory, puts our letters into the characters' memory and sets the CRT9007 up for 25 rows of 80 from
; address 8000h, counts the pictures by the vertical retrace's interrupt through the second 8259 and the 80186's INT1,
; measures its own speed against them, reads the floppy controller's status and the clock board's answer, sounds the
; loudspeaker through the 8253, and writes the bytes that the keyboard sends. After four of those it draws eight bars in the
; graphics board's three planes and shows them; after eight the text is back. A line of the text has the CRT9021's two graphics
; modes and its underline.
        cpu 8086

peripherals equ $FF00           ; the 80186's own
end_interrupt equ peripherals+$22
interrupt_mask equ peripherals+$28
int1_priority equ peripherals+$3A

enables equ $00                 ; 01 the keyboard, 04 the 8253's tone, 08 the loudspeaker's own bit, 20 the floppy controller runs
floppy_status equ $30
timer0  equ $40
timer_mode equ $46
keyboard equ $52
port_c  equ $54
ppi_mode equ $56
second_8259 equ $70
vpac    equ $100                ; a register every two ports; the high byte says where the text is
vpac_start equ vpac+2*$15
vpac_status equ vpac+2*$3A
palette equ $180
planes  equ $1A0
clock_board equ $2FC

text_segment equ $0800          ; the text, at 8000h
where_text equ $41              ; which is A15 alone; and eight dots to a character
shapes_segment equ $F800
wide_graphics equ $00           ; a character's attributes: the CRT9021's four modes
plain   equ $08
thin_graphics equ $10
underlined equ $18
planes_segment equ $E000

stack_top equ $6F00
log_next equ $6F00
column  equ $6F02
row     equ $6F03
frames  equ $6F04
keys_in equ $6F06
keys_out equ $6F07
count   equ $6F08
ring    equ $6F20               ; 32 bytes
log     equ $7000

key_vector equ $28              ; the second 8259's first
frame_vector equ $29

        org $E000
start:
        cli
        cld
        mov dx,$E000            ; no more than 896K
        mov bp,.sized
        jmp size8086
.sized:
        xor bx,bx
        mov bp,.tested
        jmp ram8086
.tested:
        mov ax,0
        mov ds,ax
        mov es,ax
        mov ss,ax
        mov sp,stack_top
        mov word [log_next],log
        push dx
        pushf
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

; ---- the pictures' interrupt ----
        mov word [key_vector*4],on_key
        mov [key_vector*4+2],cs
        mov word [frame_vector*4],on_frame
        mov [frame_vector*4+2],cs
        mov al,$13              ; edges, one controller, a fourth word to come
        out second_8259,al
        mov al,key_vector
        out second_8259+2,al
        mov al,$01              ; the 8086's way
        out second_8259+2,al
        mov al,$FC              ; the keyboard and the picture
        out second_8259+2,al
        mov dx,int1_priority
        mov ax,$0020            ; the vector comes from outside
        out dx,ax
        mov dx,interrupt_mask
        mov ax,$00DD
        out dx,ax
        mov al,$82              ; the 8255: A and C out, B in
        out ppi_mode,al
        mov al,$02              ; port B reads the keyboard
        out port_c,al
        mov al,$21
        out enables,al
        sti

        mov si,frames_text
        call print
        mov cx,2
        call wait_frames
        call print_verdict

        mov si,loops_text
        call print
        mov cx,1
        call wait_frames
        mov bx,[frames]
        add bx,4
        xor ax,ax
.loop:
        inc ax
        cmp bx,[frames]
        jne .loop
        call print_word

        mov si,disk_text
        call print
        in al,floppy_status
        call print_byte

        mov si,clock_text
        call print
        mov dx,clock_board+2
        mov al,$02              ; what is the time?
        out dx,al
        mov dx,clock_board
        in al,dx
        call print_byte

; ---- a tone of 1 kHz for ten pictures ----
        mov al,$36
        out timer_mode,al
        mov al,lo(1000)
        out timer0,al
        mov al,hi(1000)
        out timer0,al
        mov al,$2D
        out enables,al
        mov cx,10
        call wait_frames
        mov al,$21
        out enables,al

        mov si,keys_text
        call print
.key:
        mov al,[keys_in]
        cmp al,[keys_out]
        je .key
        mov bl,[keys_out]
        xor bh,bh
        mov al,[ring+bx]
        inc bl
        and bl,$1F
        mov [keys_out],bl
        call print_byte
        inc byte [count]
        cmp byte [count],4
        jne .text
        call draw_planes
        mov dx,planes
        mov al,$20              ; the graphics board's picture
        out dx,al
.text:
        cmp byte [count],8
        jne .key
        mov dx,planes
        mov al,0
        out dx,al
        jmp .key

; Waits for CX pictures: Z if they came. Changes AX, CX, DX.
wait_frames:
        mov ax,[frames]
        add ax,cx
        mov cx,40
.long:
        xor dx,dx
.short:
        cmp ax,[frames]
        je .came
        dec dx
        jnz .short
        loop .long
        or cx,1                 ; they never came
        ret
.came:
        xor cx,cx
        ret

on_frame:
        push ax
        push dx
        inc word [frames]
        mov dx,vpac_status
        in al,dx                ; which takes the interrupt away
        jmp short ended
on_key:
        push ax
        push dx
        push bx
        in al,keyboard
        mov bl,[keys_in]
        xor bh,bh
        mov [ring+bx],al
        inc bl
        and bl,$1F
        mov [keys_in],bl
        pop bx
ended:
        mov al,$20
        out second_8259,al
        mov dx,end_interrupt
        mov ax,$8000
        out dx,ax
        pop dx
        pop ax
        iret

; ---- the picture ----
start_picture:
        mov ax,shapes_segment   ; our letters, each row twice, a byte to a word
        mov es,ax
        mov di,font_first*32
        mov si,font
        mov cx,font_count*8
.shape:
        mov al,[cs:si]
        inc si
        mov [es:di],al
        mov [es:di+2],al
        add di,4
        loop .shape
        mov ax,text_segment
        mov es,ax
        xor di,di
        mov ax,plain*256+32
        mov cx,2000
        rep stosw
        mov di,160*20           ; each block and each stroke by itself, and three letters with a line under them
        mov ah,wide_graphics
        call eight_bits
        mov ah,thin_graphics
        call eight_bits
        mov ax,underlined*256+65
        mov cx,3
.letter:
        stosw
        inc ax
        loop .letter
        xor ax,ax
        mov es,ax
        mov [column],ax
        mov [frames],ax
        mov [keys_in],ax
        mov [count],al

        mov si,colours
        mov dx,palette
        mov cx,8
.colour:
        mov al,[cs:si]
        inc si
        out dx,al
        add dx,2
        loop .colour
        mov si,registers
.register:
        mov dl,[cs:si]
        cmp dl,$FF
        je .set
        xor dh,dh
        shl dx,1
        add dx,vpac
        mov al,[cs:si+1]
        mov ah,where_text
        out dx,ax
        add si,2
        jmp short .register
.set:
        mov dx,vpac_start
        mov al,0
        out dx,al
        ret

eight_bits:
        mov al,1
        mov cx,8
.bit:
        stosw
        shl al,1
        loop .bit
        ret

; The CRT9007's registers: 106 characters and 440 lines in all, 25 rows of 80 by 16 lines one after another from address 0,
; and an interrupt as each picture ends.
registers:
        db $00,106, $01,79, $02,6, $03,8, $04,3, $05,20, $06,0, $07,24, $08,$2F, $09,$B8
        db $0A,0, $0B,$02, $0C,0, $0D,0, $18,24, $19,79, $1A,$40, $FF
; Intensity, red, green and blue: the graphics board's eight, of which the text has 4 and 5, and 6 and 7 when it is bright
colours:
        db $00,$09,$0A,$0B,$00,$0A,$00,$0F

put_char:
        push ax
        push bx
        push di
        push es
        call log_char
        cmp al,10
        je .new_line
        push ax
        mov al,[row]
        mov bl,160
        mul bl
        mov di,ax
        mov bl,[column]
        xor bh,bh
        add di,bx
        add di,bx
        mov ax,text_segment
        mov es,ax
        pop ax
        mov ah,plain
        mov [es:di],ax
        inc byte [column]
        cmp byte [column],80
        jb .end
.new_line:
        mov byte [column],0
        inc byte [row]
.end:
        pop es
        pop di
        pop bx
        pop ax
        ret

; Eight bars, ten bytes wide: the bar's number is its colour, a bit of it in each plane.
draw_planes:
        push ax
        push bx
        push cx
        push dx
        push di
        push es
        mov bl,1
.plane:
        mov dx,planes
        mov al,bl
        out dx,al
        mov ax,planes_segment
        mov es,ax
        xor di,di
        mov cx,400
.line:
        push cx
        xor bh,bh
.byte:
        mov al,bh
        xor ah,ah
        mov cl,10
        div cl
        test al,bl
        mov al,0
        jz .put
        mov al,$FF
.put:
        stosb
        inc bh
        cmp bh,80
        jb .byte
        pop cx
        loop .line
        shl bl,1
        cmp bl,8
        jb .plane
        pop es
        pop di
        pop dx
        pop cx
        pop bx
        pop ax
        ret

title_text:
        db "TEST ROM - TANDY 2000",10,0
ram_text:
        db "RAM K ",0
frames_text:
        db "PICTURES",0
loops_text:
        db "LOOPS ",0
disk_text:
        db 10,"DISK ",0
clock_text:
        db 10,"CLOCK ",0
keys_text:
        db 10,"KEYS ",0
        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/font.asm"

        org $FFF0               ; where an 80186 starts
        jmp far $F000:start
        ds $FFFF-$,$FF
        db $FF
