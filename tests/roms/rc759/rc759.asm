; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The RC759 Piccoline's test ROM: 32K, which the machine has four times from E0000 up. It tests the RAM and the pixel memory,
; the display chip's modes, rows, cursors and interrupt, the 80186's timers and DMA, the battery memory, the clock, both
; sounds, the printer, the disk controller and the keyboard. After DONE each code of the keyboard is shown.
; First it shows its 32K pixel memory as a picture, in both resolutions.
        cpu 8086

; Ports: the even bytes.
pic equ $0000
keyboard equ $0020
sound_strobe equ $0056
sound_data equ $005A
clock_strobe equ $005C
port_a equ $0070
port_b equ $0072
port_c equ $0074
port_control equ $0076
settings equ $0080
palette equ $0180
picture_over equ $0230
attention equ $0240
printer equ $0250
printer_control equ $0260
disk equ $0280
disk_lines equ $0288

picture_input equ $10           ; bits of the 8259's requests
keyboard_input equ $02

variables equ $0400
log_next equ variables
column equ variables+2
row equ variables+4
ticks equ variables+6
pictures equ variables+8
stack_top equ $0600
log equ $0600
intermediate equ $0800          ; the display chip's
block equ $0810
modes equ $0840
list equ $0880
status_row equ $08F0
text equ $1000                  ; rows of 64 words and the word that ends them
dma_from equ $2000
dma_to equ $2400
row_bytes equ 130
columns equ 64
rows equ 23

        org $8000
start:
        cli
        cld
        mov dx,upper_select     ; the ROM's 128K
        mov ax,$E038
        out dx,ax

        mov dx,$D000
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
        call start_parts
        call test_pixels
        pushf
        call start_picture
        call show_pixels
        call show_text
        mov si,title_text
        call print
        mov si,pixel_text
        call print
        popf
        call print_verdict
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

        mov si,switches_text
        call print
        mov dx,port_a
        in al,dx
        call print_byte
        mov dx,port_b
        in al,dx
        call print_byte
        call new_line

        mov si,loops_text
        call print
        mov cx,1
        call wait_frames
        mov dx,pic
        xor cx,cx
.in_picture:
        inc cx
        in al,dx
        test al,picture_input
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

        mov si,interrupt_text
        call print
        call test_interrupt
        call print_verdict

        mov si,settings_text
        call print
        call test_settings
        call print_verdict

        mov si,clock_text
        call print
        call show_clock

        mov si,sound_text
        call print
        call play
        call print_verdict

        mov si,printer_text
        call print
        call test_printer
        call print_verdict

        mov si,disk_text
        call print
        call test_disk
        call print_verdict

        call show_colours

        mov si,keyboard_text
        call print
        call start_keyboard
        call print_verdict
        mov si,done_text
        call print
show_keys:
        call take_key
        jz show_keys
        call print_byte
        jmp short show_keys

; ---- the parts ----

; Pairs of a port and a byte for it, up to FFFF.
send:
        mov dx,[cs:si]
        cmp dx,$FFFF
        je .end
        mov al,[cs:si+2]
        add si,3
        out dx,al
        jmp short send
.end:
        ret

start_parts:
        mov si,.parts
        call send
        mov dx,palette          ; white on black, and then 15 colours on black and black on 16
        mov al,$F0
        out dx,al
        mov cx,31
        mov al,$10
.colour:
        add dx,2
        out dx,al
        add al,$10
        jnc .same
        mov al,$F0
.same:
        loop .colour
        ret
.parts:
        dw port_control
        db $92                  ; A and B in, C out
        dw port_c
        db $40                  ; letters, the keyboard off
        dw sound_data
        db $9F
        dw sound_strobe
        db 0
        dw pic
        db $1B                  ; one controller, levels
        dw pic+2
        db $20                  ; vectors from 20h
        dw pic+2
        db $01                  ; an 8086's
        dw pic+2
        db $FF
        dw pic
        db $0A                  ; the requests are read
        dw $FFFF

; Each word of the pixel memory holds its own address, and then the opposite. Z if it does.
test_pixels:
        push es
        mov ax,$D000
        mov es,ax
        xor bx,bx
.pass:
        xor di,di
.write:
        mov ax,di
        xor ax,bx
        stosw
        cmp di,$8000
        jne .write
        xor di,di
.read:
        mov ax,di
        xor ax,bx
        scasw
        jne .end
        cmp di,$8000
        jne .read
        not bx
        or bx,bx
        jnz .pass
.end:
        pop es
        ret

; ---- the picture ----

; The mode of the monitor that is there.
start_picture:
        mov si,fast_mode
        mov dx,port_b
        in al,dx
        test al,$40
        jnz .copy
        mov si,slow_mode
.copy:
        push es
        push ds
        pop es
        mov di,modes
        mov cx,23
        push ds
        push cs
        pop ds
        rep movsw
        mov si,block_values
        mov di,intermediate
        mov cx,4
        rep movsw
        mov di,block
        mov cx,19
        rep movsw
        pop ds
        pop es
        mov word [status_row],$8000
        call letters_list
        mov ah,4                ; the modes, the interrupts, and then the display goes on
        call command
        mov ah,6
        call command
        mov ah,1
; AH as a command of the display chip.
command:
        push ax
        push dx
        mov al,$FF
        mov [block],ax
        mov dx,attention
        out dx,al
.waiting:
        cmp byte [block],0
        jne .waiting
        pop dx
        pop ax
        ret
fast_mode:                          ; 57 of 16 dots, 378 lines
        dw $0802,$3805,$0633,$0633,1,13,13,6,$070D,$000D,$0C0D,$0D0D,0,$0179,4,$16,$015D,0,0,$4701,$4703,$FE00,$FFFD
slow_mode:                          ; 48 of 16 dots, 313 lines
        dw $0802,$2F04,$072A,$072A,1,9,9,5,$0609,$0009,$0809,$0909,0,$0138,5,$24,$0114,0,0,$4701,$4703,$FE00,$FFF9
block_values:
        dw $00FF,block,0,1      ; addresses of 32 bits
        dw $00FF,0,0,list,0,list,0,0,0,0,0,0,0,$FFFF,$FFFF,modes,0,status_row,0

; The rows of the text.
letters_list:
        push ax
        push bx
        push cx
        push di
        mov di,text             ; spaces
        mov cx,rows
.row:
        push cx
        mov ax,' '
        mov cx,columns
        rep stosw
        mov ax,$8200            ; the row and its string end
        stosw
        pop cx
        loop .row
        mov word [di-2],$8100   ; and the frame's rows
        mov bx,text
        mov di,list
        mov cx,rows
.pointer:
        mov ax,bx
        stosw
        xor ax,ax
        stosw
        add bx,row_bytes
        loop .pointer
        pop di
        pop cx
        pop bx
        pop ax
        ret

; The pixel memory as a picture: cells of 16 by 16 dots, in columns of 22, or 16. High resolution, then low, and then a
; row that scrolls. Rows are 16 lines here, which a command in the row says.
show_pixels:
        mov bx,22
        mov bp,45
        mov dx,port_b
        in al,dx
        test al,$40
        jnz .sized
        mov bx,16
        mov bp,35
.sized:
        push es
        mov ax,$D000
        mov es,ax
        xor di,di               ; a pattern with every bit in it
        mov ax,$ACE1
.fill:
        shr ax,1
        jnc .no
        xor ax,$B400
.no:
        test di,$0200
        jz .noise
        mov [es:di],di
        jmp short .next
.noise:
        mov [es:di],ax
.next:
        add di,2
        cmp di,$8000
        jne .fill
        pop es
        mov dx,port_control
        mov al,$0C              ; graphics
        out dx,al
        mov si,0                ; the attributes
.resolution:
        call .rows
        mov cx,12
        call wait_frames
        add si,$4C00
        cmp si,$9800
        jne .resolution
        mov dx,port_control
        mov al,$0D
        out dx,al
        ret
.rows:                          ; BX rows of BP cells from `text` on, and their pointers
        push si
        mov di,text
        xor cx,cx
.row:
        push bx
        mov bx,cx
        shl bx,1
        shl bx,1
        mov [bx+list],di
        mov word [bx+list+2],0
        pop bx
        mov ax,$8303            ; the row has 16 lines, all of them the characters'
        stosw
        mov ax,15
        stosw
        stosw
        stosw
        push cx
        mov ax,cx
        add ax,si
        mov cx,bp
.cell:
        stosw
        add ax,bx
        loop .cell
        pop cx
        mov ax,$8200
        stosw
        inc cx
        cmp cx,bx
        jne .row
        mov word [di-2],$8100
        pop si
        ret

; The letters into the pixel memory: 16 words each, the dots on the left and then ones for how narrow it is.
show_text:
        push es
        mov ax,$D000
        mov es,ax
        xor di,di
        xor ax,ax
        mov cx,$4000
        rep stosw
        mov si,font
        mov di,font_first*32
        mov bx,font_count
.letter:
        mov cx,8
.line:
        mov ah,[cs:si]
        inc si
        mov al,$7F
        stosw
        loop .line
        mov cx,8
        mov ax,$007F
        rep stosw
        dec bx
        jnz .letter
        pop es
        call letters_list
        mov word [column],0
        mov word [row],0
        mov word [block+26],$1402       ; an underline that blinks, and a block, in the last rows
        mov word [block+28],$1506
        mov ah,9
        jmp command

new_line:
        push ax
        mov al,10
        call put_char
        pop ax
        ret

put_char:
        push ax
        push bx
        push dx
        call log_char
        cmp al,10
        je .new_line
        push ax
        mov ax,row_bytes
        mul word [row]
        mov bx,ax
        pop ax
        add bx,[column]
        add bx,[column]
        mov ah,0
        mov [bx+text],ax
        inc word [column]
        cmp word [column],columns
        jne .end
.new_line:
        mov word [column],0
        inc word [row]
        cmp word [row],rows
        jne .end
        mov word [row],rows-2   ; the last rows again and again
.end:
        pop dx
        pop bx
        pop ax
        ret

; Two rows of letters with each of the 32 choices of colours; the last 16 blink, and some are underlined.
show_colours:
        mov bx,[row]
        mov ax,row_bytes
        mul bx
        add ax,text
        mov di,ax
        mov ax,'A'
        mov cx,32
.letter:
        stosw
        stosw
        add ax,$0401
        and ax,$7FFF
        loop .letter
        inc word [row]
        ret

; Waits for the end of CX pictures.
wait_frames:
        push ax
        push dx
.next:
        mov dx,picture_over
        out dx,al
        mov dx,pic
.waiting:
        in al,dx
        test al,picture_input
        jz .waiting
        loop .next
        mov dx,picture_over
        out dx,al
        pop dx
        pop ax
        ret

; ---- the other parts ----

; Ten pictures' interrupts, through the 8259's vector. Z if they came.
test_interrupt:
        mov word [$24*4],on_picture
        mov word [pictures],0
        mov dx,int0_priority
        mov ax,$0020            ; the vector comes from outside
        out dx,ax
        mov dx,interrupt_mask
        mov ax,$00ED
        out dx,ax
        mov dx,pic+2
        mov al,~picture_input & $FF
        out dx,al
        sti
        mov cx,0
.waiting:
        cmp word [pictures],10
        jae .came
        push ax
        pop ax
        push ax
        pop ax
        loop .waiting
.came:
        cli
        mov dx,pic+2
        mov al,$FF
        out dx,al
        mov dx,interrupt_mask
        mov ax,$00FD
        out dx,ax
        cmp word [pictures],10
        ret

on_picture:
        push ax
        push dx
        inc word [pictures]
        mov dx,picture_over
        out dx,al
        mov dx,pic
        mov al,$20
        out dx,al
        jmp end_of_interrupt

; Every nibble keeps what is written, and gets back what was there. Z if they do.
test_settings:
        mov bl,$40              ; port C: the four banks
.bank:
        mov dx,port_c
        mov al,bl
        out dx,al
        mov dx,settings
        mov cx,64
.nibble:
        in al,dx
        mov bh,al
        mov ah,cl
        and ah,$0F
        mov al,ah
        out dx,al
        in al,dx
        and al,$0F
        cmp al,ah
        jne .end
        mov al,bh
        out dx,al
        add dx,2
        loop .nibble
        add bl,$10
        cmp bl,$80
        jne .bank
        mov dx,port_c
        mov al,$40
        out dx,al
        cmp al,al
.end:
        ret

; Month, day, hours, minutes and seconds.
show_clock:
        mov si,.registers
        mov cx,5
.register:
        mov dx,clock_strobe
        mov al,[cs:si]
        inc si
        out dx,al
        or al,$20
        out dx,al
        in al,dx
        call print_byte
        mov al,0
        out dx,al
        loop .register
        jmp new_line
.registers:
        db $87,$86,$84,$83,$82

; A byte for the sound chip, when it is ready.
sound:
        push dx
        push ax
        mov dx,port_b
.busy:
        in al,dx
        test al,4
        jz .busy
        pop ax
        mov dx,sound_data
        out dx,al
        mov dx,sound_strobe
        out dx,al
        pop dx
        ret

; Three tones and noise from the chip, and then the 80186's second timer to the loudspeaker.
play:
        mov si,.tones
.next:
        mov al,[cs:si]
        inc si
        or al,al
        jz .beep
        cmp al,1
        je .wait
        call sound
        jmp short .next
.wait:
        mov cx,8
        call wait_frames
        jmp short .next
.beep:
        mov dx,timer1+2
        mov ax,750              ; 1.5 MHz: 1 kHz
        out dx,ax
        mov dx,timer1+4
        out dx,ax
        mov dx,timer1+6
        mov ax,$C003
        out dx,ax
        mov cx,8
        call wait_frames
        mov ax,$4000
        out dx,ax
        cmp ax,ax
        ret
.tones:
        db $8E,$08,$90,1,$AF,$02|$04,$B4,1,$CA,$03|$08,$D8,1,$E5,$F0,1,$9F,$BF,$DF,$FF,0

; It is ready, busy after a letter, and ready again. Z if so.
test_printer:
        mov dx,printer_control
        mov al,$80              ; no interrupt
        out dx,al
        in al,dx
        test al,1
        jnz .end
        mov si,title_text
.letter:
        mov dx,printer
        mov al,[cs:si]
        inc si
        or al,al
        jz .end
        out dx,al
        mov dx,printer_control
        mov al,$81
        out dx,al
        mov al,$80
        out dx,al
        in al,dx
        test al,1
        jz .never
        mov cx,0
.busy:
        in al,dx
        test al,1
        loopnz .busy
        jz .letter
        ret
.never:
        or dl,dl                ; not Z
.end:
        ret

; The track register keeps a byte, and a restore without a disk ends with an interrupt request. Shows the status.
test_disk:
        mov dx,disk_lines
        mov al,$82              ; the first drive's motor, ready
        out dx,al
        mov dx,disk+2
        mov al,$5A
        out dx,al
        mov cx,20
.settle:
        loop .settle
        in al,dx
        cmp al,$5A
        jne .end
        mov dx,disk
        mov al,$08
        out dx,al
        mov cx,40
        call wait_frames
        mov dx,pic
        in al,dx
        test al,1               ; its request
        mov dx,disk
        in al,dx
        pushf
        call print_byte
        mov dx,disk+2
        in al,dx
        call print_byte
        mov dx,disk_lines
        mov al,0
        out dx,al
        popf
        jz .none
        cmp al,al
        ret
.none:
        or dl,dl
.end:
        ret

; ---- the keyboard ----

; After its power comes on it tests itself, and says FF and its language. Z if it does.
start_keyboard:
        mov dx,port_c
        mov al,$C0
        out dx,al
        mov cx,150
.waiting:
        push cx
        mov cx,1
        call wait_frames
        pop cx
        call take_key
        jnz .came
        loop .waiting
        or dl,dl
        ret
.came:
        cmp al,$FF
        jne .end
.second:
        call take_key
        jz .second
        call print_byte
        cmp al,al
.end:
        ret

take_key:                       ; a byte in AL, or Z
        mov dx,pic
        in al,dx
        test al,keyboard_input
        jz .none
        mov dx,keyboard
        in al,dx
        or dl,dl                ; not Z
.none:
        ret

title_text:
        db "VITRINE RC759 TEST",10,0
pixel_text:
        db "PIXEL MEMORY",0
ram_text:
        db "RAM ",0
switches_text:
        db "SWITCHES ",0
loops_text:
        db "LOOPS A FRAME ",0
timer_text:
        db "TIMER IN 25 FRAMES ",0
dma_text:
        db "DMA",0
interrupt_text:
        db "PICTURE INTERRUPT",0
settings_text:
        db "SETTINGS",0
clock_text:
        db "CLOCK ",0
sound_text:
        db "SOUND",0
printer_text:
        db "PRINTER",0
disk_text:
        db "DISK CHIP ",0
keyboard_text:
        db "KEYBOARD ",0
done_text:
        db "DONE",10,0

        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/i80186.asm"
        include "../common/font.asm"

        org $FFF0               ; where an 80186 starts
        jmp far $F000:start
        org $FFF6               ; and what the display chip reads: a bus of 16 bits, and where its block is told
        dw 1
        org $FFFC
        dw intermediate,0
