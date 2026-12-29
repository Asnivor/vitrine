; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The HP 150's test ROM: 32K, which stands in for each of its five.
        cpu 8086
column equ $400
row equ $401
look equ $402                   ; the characters' second byte
ticks equ $406
log_next equ $408
finger_row equ $40A
stack equ $800
log equ $800
text_segment equ $D000
graphics_segment equ $C000
registers equ $3000             ; the picture's, in the text's segment, two bytes apart
latch equ $30BE
row_table equ $2C00
serial equ $00
bus equ $04
rates equ $0C
interrupts equ $10
keys_data equ $18
keys_control equ $19
clock equ $40
tick_vector equ 8
; The bus chip's registers, whose address lines are crossed.
bus_status0 equ bus+4
bus_status1 equ bus+0
bus_mask0 equ bus+4
bus_mask1 equ bus+0
bus_command equ bus+2
bus_address equ bus+5
bus_data equ bus+3

        org $8000
start:
        cli
        cld
        mov dx,$B000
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
        mov byte [look],0
        call test_display
        pushf
        call start_picture
        call start_interrupts
        mov si,title
        call print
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
        mov si,show_settings
        call print
        call test_settings
        call print_verdict
        mov si,show_clock
        call print
        call test_clock
        call print_verdict
        mov si,show_serial
        call print
        call test_serial
        call print_verdict
        call show_drives
        mov si,show_keyboard
        call print
        call test_keyboard
        call print_verdict
        call show_looks
        call draw_lines
        mov si,show_bell
        call print
        call play_bells
        mov si,show_done
        call print
        jmp show_keys

; The characters' and the graphics' memories keep what they are given. They are left empty.
test_display:
        mov ax,text_segment
        mov cx,$1800
        call .memory
        jne .end
        mov ax,graphics_segment
        mov cx,$4000
        call .memory
.end:
        ret
.memory:
        mov es,ax
        mov bx,$A55A
        mov dx,cx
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
        jne .wrong
        loop .check
        not bx
        cmp bx,$A55A
        jne .pattern
        xor di,di
        xor ax,ax
        mov cx,dx
        rep stosw
        cmp ax,ax
.wrong:
        ret

; A table of 27 rows' addresses, in characters, and the picture on.
start_picture:
        mov ax,text_segment
        mov es,ax
        mov di,row_table
        xor ax,ax
        mov cx,27
.row:
        stosb
        inc di
        xchg al,ah
        stosb
        inc di
        xchg al,ah
        add ax,80
        loop .row
        mov byte [es:registers+$0C*2],row_table/2%256
        mov byte [es:registers+$0D*2],row_table/2/256
        mov byte [es:registers+$1A*2],$40       ; an interrupt at the end of each picture
        mov byte [es:registers+$15*2],0
        mov byte [es:latch],$11                 ; characters and graphics, a cursor
        xor ax,ax
        mov [column],ax
        ret

start_interrupts:
        mov al,$13              ; the 8259: alone, vectors from 8, an 8086's
        out interrupts,al
        mov al,8
        out interrupts+1,al
        mov al,1
        out interrupts+1,al
        mov al,$FE
        out interrupts+1,al
        jmp start_ticks

end_tick:
        push es
        mov ax,text_segment
        mov es,ax
        mov al,[es:registers+$3A*2]     ; reading the status ends it
        pop es
        mov al,$20
        out interrupts,al
        ret

; Four of the ROMs are above each other, the fifth is at B0000.
test_rom:
        mov si,.places
.place:
        mov ax,[cs:si]
        add si,2
        or ax,ax
        jz .end
        mov es,ax
        push si
        xor di,di
        mov si,start
        mov cx,$4000
.word:
        mov ax,[cs:si]
        add si,2
        scasw
        loope .word
        pop si
        je .place
.end:
        ret
.places:
        dw $E000,$E800,$F800,$B000,0

; Four bits in each of 256 places. What was there is put back.
test_settings:
        mov ax,$BC00
        mov es,ax
        xor di,di
.each:
        mov dl,[es:di]
        mov ax,di
        mov [es:di],al
        xor al,[es:di]
        and al,$0F
        jne .end
        mov ax,di
        not al
        mov [es:di],al
        xor al,[es:di]
        and al,$0F
        jne .end
        mov [es:di],dl
        inc di
        cmp di,$100
        jne .each
.end:
        ret

; The clock counts hundredths of a second: a second of ticks moves its seconds by one. The numbers are in decimal.
test_clock:
        in al,clock+2
        mov bl,al
        mov ax,60
        call wait_ticks
        in al,clock+2
        sub al,bl
        das
        jnc .same_minute
        add al,$60
        daa
.same_minute:
        cmp al,1
        je .end
        cmp al,2
.end:
        ret

; Twenty bytes at 1200 baud take ten ticks.
test_serial:
        mov al,$77
        out rates,al
        mov si,.set
.next:
        mov al,[cs:si]
        inc si
        cmp al,$FF
        je .send
        out serial+1,al
        jmp short .next
.send:
        mov ax,1
        call wait_ticks
        mov dx,[ticks]
        mov cx,20
.byte:
        in al,serial+1
        test al,4
        jz .byte
        mov al,cl
        out serial,al
        loop .byte
        mov ax,[ticks]
        sub ax,dx
        sub ax,8
        cmp ax,4
        ja .end
        cmp ax,ax
.end:
        ret
.set:
        db $18,4,$44,3,$C1,5,$6A,$FF    ; 1/16 of the clock, eight bits, a stop bit, both ways

; "DRIVE AT n: xx xx" for each of the bus's addresses 0 to 3 that says what it is.
show_drives:
        call start_bus
        xor dl,dl
.address:
        mov si,show_drive
        call print
        mov al,dl
        call print_byte
        mov al,' '
        call put_char
        call identify
        jne .nobody
        mov al,bl
        call print_byte
        mov al,' '
        call put_char
        mov al,bh
        call print_byte
        mov al,10
        call put_char
        jmp short .next
.nobody:
        mov si,show_nobody
        call print
.next:
        inc dl
        cmp dl,4
        jne .address
        ret

; The chip as the bus's controller, at address 30.
start_bus:
        mov al,$80
        out bus_command,al
        xor al,al
        out bus_mask0,al
        out bus_mask1,al
        mov al,30
        out bus_address,al
        xor al,al
        out bus_command,al
        mov al,$90              ; remote, and the interface cleared
        out bus_command,al
        mov al,$8F
        out bus_command,al
        mov ax,1
        call wait_ticks
        mov al,$0F
        out bus_command,al
        ret

; The two bytes with which address DL answers "identify", in BX, and Z; or NZ if nobody does.
identify:
        mov al,$5F              ; nobody talks, then the address as a secondary
        call send_command
        jne .end
        mov al,$60
        or al,dl
        call send_command
        jne .end
        mov al,$89              ; we listen, and let the others have the cable
        out bus_command,al
        mov al,$0B
        out bus_command,al
        call receive
        mov bl,al
        jne .done
        call receive
        mov bh,al
.done:
        pushf
        mov al,$0C              ; the cable is ours again
        out bus_command,al
        mov al,$09
        out bus_command,al
        mov al,$02
        out bus_command,al
        mov al,$5F
        call send_command
        popf
.end:
        ret

; Sends AL as a command. Z if it went.
send_command:
        push cx
        out bus_data,al
        mov cx,$1000
.wait:
        in al,bus_status0
        and al,$10
        loopz .wait
        xor al,$10
        pop cx
        ret

; A byte in AL. Z if one came.
receive:
        push cx
        mov cx,$1000
.wait:
        in al,bus_status0
        and al,$20
        loopz .wait
        jz .none
        in al,bus_data
        cmp al,al
        pop cx
        ret
.none:
        or al,1
        pop cx
        ret

; The keyboard's processor passes its own test and says that the touch screen works.
test_keyboard:
        mov al,$25
        out keys_control,al
        mov al,$26
        call .ask
        cmp al,$F9
        jne .end
        mov al,$21
        call .ask
        cmp al,$7F
        jne .end
        mov al,$24              ; now it may look at the keys
        out keys_control,al
        cmp al,al
.end:
        ret
.ask:
        out keys_control,al
        push cx
        mov cx,$1000
.wait:
        in al,keys_control
        test al,1
        loopz .wait
        in al,keys_data
        pop cx
        ret

; A word in each of the eight looks, and a row of every character of the eight sets.
show_looks:
        mov si,.looks
.look:
        mov al,[cs:si]
        inc si
        mov [look],al
        push si
        mov si,.word
        call print
        pop si
        cmp si,.looks_end
        jne .look
        mov byte [look],0
        mov al,10
        call put_char
        mov ax,text_segment
        mov es,ax
        mov di,21*160
        xor cx,cx
.cell:
        mov al,cl
        and al,$1F
        add al,$40
        stosb
        mov ax,cx
        push cx
        mov cl,5
        shr ax,cl
        pop cx
        stosb
        inc cx
        cmp cx,240
        jne .cell
        ret
.looks:
        db $00,$08,$10,$20,$40,$50,$70,$80
.looks_end:
.word:
        db "LOOK ",0

; A frame round the graphics' 512 x 390 dots, a dot 0 at each byte's right end, and a slope.
draw_lines:
        mov ax,graphics_segment
        mov es,ax
        xor di,di
        mov al,$FF
        mov cx,64
        rep stosb
        mov di,389*64
        mov cx,64
        rep stosb
        mov di,64
        mov cx,388
.side:
        or byte [es:di],1
        or byte [es:di+63],$80
        add di,64
        loop .side
        mov di,64*280
        mov cx,64
        mov al,1
.slope:
        stosb
        push ax
        push cx
        mov cx,7
.dot:
        shl al,1
        mov [es:di+63],al
        add di,64
        loop .dot
        pop cx
        pop ax
        sub di,64*6
        cmp di,64*380
        jb .in
        sub di,64*96
.in:
        loop .slope
        ret

; The sixteen pitches of the bell.
play_bells:
        mov al,$30
.bell:
        out keys_control,al
        push ax
        mov ax,8
        call wait_ticks
        pop ax
        inc al
        cmp al,$40
        jne .bell
        ret

; Everything the keyboard's processor says: what it is, and the byte.
show_keys:
        in al,keys_control
        test al,1
        jz show_keys
        mov ah,al
        in al,keys_data
        push ax
        mov al,ah
        push cx
        mov cl,4
        shr al,cl
        pop cx
        add al,'0'
        call put_char
        pop ax
        call print_byte
        mov al,' '
        call put_char
        jmp short show_keys

put_char:
        push ax
        push bx
        push di
        push es
        call log_char
        cmp al,10
        je .line
        push ax
        mov ax,text_segment
        mov es,ax
        mov al,160
        mul byte [row]
        mov di,ax
        mov al,[column]
        xor ah,ah
        add di,ax
        add di,ax
        pop ax
        mov ah,[look]
        stosw
        inc byte [column]
        cmp byte [column],80
        jne .cursor
.line:
        mov byte [column],0
        inc byte [row]
        cmp byte [row],27
        jne .cursor
        mov byte [row],24       ; the rows below the characters' sets are written over and over
.cursor:
        mov ax,text_segment
        mov es,ax
        mov al,[row]
        mov [es:registers+$18*2],al
        mov al,[column]
        mov [es:registers+$19*2],al
        pop es
        pop di
        pop bx
        pop ax
        ret

title:
        db "VITRINE HP 150 TEST",10,0
show_video:
        db "DISPLAY MEMORY",0
show_ram:
        db "RAM ",0
show_rom:
        db "ROMS",0
show_settings:
        db "SETTINGS",0
show_clock:
        db "CLOCK",0
show_serial:
        db "SERIAL PORT",0
show_drive:
        db "DRIVE AT ",0
show_nobody:
        db "NONE",10,0
show_keyboard:
        db "KEYBOARD",0
show_bell:
        db "BELL",10,0
show_done:
        db "DONE",10,0

        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/ticks8086.asm"
        include "../common/font.asm"

        org $FFF0
        jmp far $F000:start
