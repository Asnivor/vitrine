; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Sanyo MBC-550's test ROM: 8K at the top of the memory.
        cpu 8086
column equ $400
row equ $401
planes equ $402                 ; which planes a letter goes to: 1 green, 2 red, 4 blue
sticks equ $403
ticks equ $406
log_next equ $408
paddles equ $410                ; how long each was high
stack equ $800
log equ $800
interrupts equ $00
floppy_port equ $08
floppy_step equ 2
green_page equ $10
game_port equ $18
printer_data equ $1A
drives equ $1C
ports_control equ $1E
timers equ $20
crtc equ $30
serial equ $38
tick_vector equ 8
tick_count equ 1311             ; of 78.67 kHz: 60 a second
text_page equ 4
text_segment equ $0C00

        org $E000
start:
        cli
        cld
        mov si,crtc_table       ; the picture first
        xor ah,ah
        mov cx,16
.register:
        mov al,ah
        out crtc,al
        mov al,[cs:si]
        out crtc+2,al
        inc si
        inc ah
        loop .register
        mov al,text_page
        out green_page,al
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
        push dx
        mov word [log_next],log
        mov byte [planes],7
        mov al,$98              ; the 8255: the game port and the printer's lines in, its data and the drives out
        out ports_control,al
        xor al,al
        out printer_data,al
        call test_planes
        pushf
        call start_interrupts
        call start_serial
        mov bp,sp
        mov dx,[bp+2]
        call show_pages
        mov si,title
        call print
        mov byte [planes],1
        mov si,show_video
        call print
        popf
        call print_verdict
        mov si,show_ram
        call print
        pop ax
        mov cl,6
        shr ax,cl
        call print_number
        popf
        call print_verdict
        mov si,show_rom
        call print
        call test_rom
        call print_verdict
        mov si,show_second
        call print
        call test_second
        call print_verdict
        mov si,show_third
        call print
        call test_third
        call print_verdict
        mov si,show_floppy
        call print
        call test_floppy
        call print_verdict
        mov si,show_serial
        call print
        call play_notes
        call print_verdict
        mov si,show_printer
        call print
        call test_printer
        call print_verdict
        mov si,show_done
        call print
        call clear_planes
        call read_sticks
        mov [sticks],al
        jmp show_keys

; The ROM is there twice.
test_rom:
        mov ax,$FC00
        mov es,ax
        xor di,di
        mov si,start
        mov cx,$1000
.word:
        mov ax,[cs:si]
        add si,2
        scasw
        loope .word
        ret

; The red and the blue plane keep what they are given.
test_planes:
        mov ax,$F000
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
        jne .end
        loop .check
        not bx
        cmp bx,$A55A
        jne .pattern
.end:
        ret

clear_planes:
        push es
        mov ax,$F000
        mov es,ax
        xor di,di
        xor ax,ax
        mov cx,$4000
        rep stosw
        pop es
        ret

; Every colour, as eight stripes over each place that the green plane can have in the memory, which ends at segment DX.
; Every page has another pattern in its left half.
show_pages:
        mov si,.places
.page:
        mov bx,[cs:si]
        cmp bx,dx
        jae .next
        call stripes
        mov ax,si
        sub ax,.places
        shr ax,1
        out green_page,al
        mov ax,20
        call wait_ticks
.next:
        add si,2
        cmp si,.places_end
        jne .page
        mov al,text_page
        out green_page,al
        mov ax,text_segment
        mov es,ax
        xor di,di
        xor ax,ax
        mov cx,$2000
        rep stosw
        jmp clear_planes
.places:
        dw $0400,$1400,$2400,$3400,$0C00,$1C00,$2C00,$3C00
.places_end:

; BX is the green plane's segment, SI goes into its pattern.
stripes:
        push dx
        xor di,di
.byte:
        mov ax,di
        mov cl,5
        shr ax,cl               ; eight cells' bytes for a stripe
        mov dl,al
        mov es,bx
        xor al,al
        test dl,1
        jz .green
        mov al,$FF
.green:
        test di,$20
        jz .put
        mov ax,si
        xor al,$5A
.put:
        mov [es:di],al
        mov ax,$F000
        mov es,ax
        xor al,al
        test dl,2
        jz .red
        mov al,$FF
.red:
        mov [es:di],al
        xor al,al
        test dl,4
        jz .blue
        mov al,$F0
.blue:
        mov [es:di+$4000],al
        inc di
        cmp di,$4000
        jne .byte
        pop dx
        ret

start_interrupts:
        mov al,$13              ; the 8259: alone, vectors from 8, an 8086's
        out interrupts,al
        mov al,8
        out interrupts+2,al
        mov al,1
        out interrupts+2,al
        mov al,$FE
        out interrupts+2,al
        mov al,$36              ; the 8253's first counter: a square wave
        out timers+6,al
        mov ax,tick_count
        out timers,al
        mov al,ah
        out timers,al
        mov al,$74              ; the second counts the first's turns, and the third 1.79 MHz
        out timers+6,al
        xor al,al
        out timers+2,al
        out timers+2,al
        mov al,$B4
        out timers+6,al
        xor al,al
        out timers+4,al
        out timers+4,al
        jmp start_ticks

end_tick:
        mov al,$20
        out interrupts,al
        ret

test_second:
        mov ax,2
        call wait_ticks
        mov al,$40
        mov dx,timers+2
        call read_counter
        mov bx,ax
        mov ax,30
        call wait_ticks
        mov al,$40
        call read_counter
        sub bx,ax
        cmp bx,30
        ret

; One tick is 1311 x 182 of 14.3 MHz, that is 29825 of an eighth of that.
test_third:
        mov dx,timers+4
        mov ax,1
        call wait_ticks
        mov al,$80
        call read_counter
        mov bx,ax
        mov ax,1
        call wait_ticks
        mov al,$80
        call read_counter
        sub bx,ax
        sub bx,29825-40
        cmp bx,80
        ja .end
        cmp ax,ax
.end:
        ret

read_counter:
        out timers+6,al
        in al,dx
        mov ah,al
        in al,dx
        xchg al,ah
        ret

start_serial:
        mov cx,3                ; whatever it waits for, this ends in its taking a command
.none:
        xor al,al
        out serial+2,al
        loop .none
        mov al,$40
        out serial+2,al
        mov al,$7F              ; 1/64 of the clock, eight bits, even parity, a stop bit
        out serial+2,al
        mov al,$35
        out serial+2,al
        ret

; The loudspeaker is on the line that the serial chip sends by. Z is set if a byte takes eleven bits: 40 of them at 1229 baud
; are 21 or 22 ticks.
play_notes:
        mov si,.notes
        mov dx,[ticks]
        mov cx,40
.note:
        in al,serial+2
        test al,1
        jz .note
        mov al,cl
        and ax,3
        mov bx,ax
        mov al,[cs:si+bx]
        out serial,al
        loop .note
        mov ax,[ticks]
        sub ax,dx
        sub ax,20
        cmp ax,2
        ja .end
        cmp ax,ax
.end:
        ret
.notes:
        db $55,$33,$0F,$55

; The printer takes a line, its data upside down.
test_printer:
        mov si,.line
.next:
        in al,drives
        and al,$70              ; ready, with paper, selected
        cmp al,$50
        jne .end
        mov al,[cs:si]
        inc si
        or al,al
        jz .end
        not al
        and al,$7F              ; without the paddles' start
        out printer_data,al
        mov al,8
        out drives,al
        xor al,al
        out drives,al
        jmp short .next
.end:
        ret
.line:
        db "SANYO",13,10,0

; Starts the paddles and counts how long each is up. Gives in AL the place of each, 0 low, 1 in the middle and 2 high, in two
; bits.
read_sticks:
        xor ax,ax
        mov [paddles],ax
        mov [paddles+2],ax
        mov al,$7F
        out printer_data,al
        mov al,$FF
        out printer_data,al
        mov cx,180
.look:
        in al,game_port
        shl al,1
        adc byte [paddles+3],0
        shl al,1
        adc byte [paddles+2],0
        shl al,1
        adc byte [paddles+1],0
        shl al,1
        adc byte [paddles],0
        loop .look
        mov si,paddles+3
        mov cx,4
        xor ah,ah
        std
.each:
        lodsb
        shl ah,1
        shl ah,1
        cmp al,20
        jb .low
        inc ah
        cmp al,80
        jb .low
        inc ah
.low:
        loop .each
        cld
        mov al,ah
        ret

; Shows for ever what the keyboard sends, with a dot before what has the wrong parity, which is how it says CTRL; and the
; joysticks and their buttons when they change.
show_keys:
        in al,serial+2
        test al,2
        jz .no_key
        mov ah,al
        in al,serial
        test ah,8
        jz .even
        push ax
        mov al,$35
        out serial+2,al
        mov al,'.'
        call put_char
        pop ax
.even:
        call print_byte
        mov al,' '
        call put_char
        jmp short show_keys
.no_key:
        call read_sticks
        mov ah,al
        in al,game_port
        and al,15
        xor ah,al
        cmp ah,[sticks]
        je show_keys
        mov [sticks],ah
        xor ah,al
        xchg al,ah
        call print_word
        mov al,' '
        call put_char
        jmp short show_keys

; text8086.asm's: a letter is two rows of cells, each four lines of a byte.
put_char:
        call log_char
        push ax
        push bx
        push cx
        push dx
        push si
        push di
        push es
        cmp al,10
        je .newline
        sub al,font_first
        xor ah,ah
        mov cl,3
        shl ax,cl
        add ax,font
        mov si,ax
        mov al,[row]
        mov ah,160
        mul ah
        mov dl,[column]
        xor dh,dh
        add ax,dx
        mov cl,2
        shl ax,cl
        mov di,ax
        mov dl,[planes]
        mov ax,text_segment
        call .plane
        mov ax,$F000
        call .plane
        mov ax,$F400
        call .plane
        inc byte [column]
        cmp byte [column],80
        jb .end
.newline:
        mov byte [column],0
        inc byte [row]
        cmp byte [row],25
        jb .end
        mov byte [row],0
.end:
        pop es
        pop di
        pop si
        pop dx
        pop cx
        pop bx
        pop ax
        ret
.plane:
        shr dl,1
        jnc .not_there
        mov es,ax
        push di
        push si
        mov bl,2
.half:
        mov cx,4
.line:
        mov al,[cs:si]
        inc si
        stosb
        loop .line
        add di,316
        dec bl
        jnz .half
        pop si
        pop di
.not_there:
        ret

; 80 cells of 113 across, and 50 rows of 66 down, of four lines each.
crtc_table:
        db $70,$50,$59,$48,$41,$00,$32,$38,$00,$03,$00,$00,$00,$00,$00,$00

title:
        db "VITRINE MBC-550 TEST",10,0
show_video:
        db "RED AND BLUE",0
show_ram:
        db "RAM ",0
show_rom:
        db "SECOND ROM",0
show_second:
        db "SECOND TIMER",0
show_third:
        db "THIRD TIMER",0
show_floppy:
        db "FLOPPY CONTROLLER",0
show_serial:
        db "LOUDSPEAKER",0
show_printer:
        db "PRINTER",0
show_done:
        db "DONE",10,0

        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/ticks8086.asm"
        include "../common/wd8086.asm"
        include "../common/font.asm"

        org $FFF0
        jmp far $F000:start
