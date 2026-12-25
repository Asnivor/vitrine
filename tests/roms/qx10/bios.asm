; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The 8088's half of the test ROM for the Epson QX-16, 16K in the place of its BIOS: qx10.asm's Z80 program hands the machine
; over when its own tests are done. It sets the video emulation board up for the card and the monitor that the switches name,
; tests its 16K and the machine's memory past the first 64K, turns the interrupts' controller to the 8086's way and measures
; the processor against the fast timer's 100 a second, and shows the sixteen colours. Then it writes what the keyboard sends;
; after four characters it draws a picture of 320 by 200 in four colours, and after eight one of 640 by 200.
; The first 64K stay as the Z80 left them: what is printed goes on to its text (LOG).
        cpu 8086

vectors equ $20                 ; the interrupts' controller: 20h to 27h
tick_vector equ vectors+1
ticks   equ $4100
column  equ $4102
row     equ $4103
attribute equ $4104
screen  equ $4106               ; the segment
kind    equ $4108               ; the switches: 10h an IBM monitor, 60h a monochrome card
keys    equ $4109
log_next equ $F109              ; LOG in qx10.asm

        org $C000
start:
        cli
        cld
        xor ax,ax
        mov ds,ax
        mov ss,ax
        mov sp,$5000
        in al,$18
        mov [kind],al
        mov word [column],0
        mov word [attribute],$0700
        mov byte [keys],0
        call text_mode

        mov si,title_text
        call print
        mov es,[screen]
        call test_screen
        pushf
        call clear
        mov word [column],0
        mov si,title_text
        call print
        mov si,screen_text
        call print
        popf
        call print_verdict

        mov dx,$8000
        mov bp,sized
        jmp size8086
sized:
        mov si,ram_text
        call print
        mov ax,dx
        mov cl,6
        shr ax,cl
        call print_number
        mov bx,$1000
        mov bp,tested
        jmp ram8086
tested:
        call print_verdict

        mov al,$11              ; the controllers as an 8086 wants them
        out $08,al
        out $0C,al
        mov al,vectors
        out $09,al
        mov al,vectors+8
        out $0D,al
        mov al,$80
        out $09,al
        mov al,7
        out $0D,al
        mov al,1
        out $09,al
        out $0D,al
        mov al,$FD              ; the fast timer's alone
        out $09,al
        mov al,$FF
        out $0D,al
        call start_ticks
        call show_loops

        mov cx,16               ; the colours, bright letters, and backgrounds
        mov bl,0
.colour:
        mov bh,bl
        mov [attribute+1],bh
        mov al,'A'
        call put_char
        mov al,'B'
        call put_char
        inc bl
        loop .colour
        mov cx,8
        mov bl,$0F
.background:
        mov [attribute+1],bl
        mov al,' '
        call put_char
        mov al,'C'
        call put_char
        add bl,$10
        and bl,$7F
        loop .background
        mov byte [attribute+1],7
        mov al,10
        call put_char

        mov al,$5A              ; which the keyboard answers
        out $10,al
        mov si,keys_text
        call print
.key:
        in al,$12
        test al,1
        jz .key
        in al,$10
        call print_byte
        inc byte [keys]
        cmp byte [keys],5
        jne .not_yet
        mov bx,medium
        call picture
.not_yet:
        cmp byte [keys],9
        jne .key
        mov bx,high
        call picture
        jmp .key

end_tick:
        mov al,$20
        out $08,al
        ret

; ---- the video emulation board ----
text_mode:
        mov bx,epson_80
        mov al,[kind]
        mov ah,al
        and ah,$60
        mov cx,$B000
        cmp ah,$60
        je .segment
        mov cx,$B800
        cmp ah,$20
        jne .wide
        mov bx,epson_40
.wide:
        test al,$10
        jz .segment
        mov bx,ibm_80
        cmp ah,$20
        jne .segment
        mov bx,ibm_40
.segment:
        mov [screen],cx
        call registers
        jmp clear

; BX: fourteen registers of the 6845, the card's mode, its colours, and the monitor's lines. Both cards' ports are the same
; 6845.
registers:
        mov dx,$3B4
        cmp word [screen],$B000
        je .card
        mov dx,$3D4
.card:
        xor ah,ah
.next:
        mov al,ah
        out dx,al
        inc dx
        mov al,[cs:bx]
        out dx,al
        dec dx
        inc bx
        inc ah
        cmp ah,14
        jne .next
        add dx,4                ; the mode
        mov al,[cs:bx]
        out dx,al
        inc dx
        mov al,[cs:bx+1]
        out dx,al
        mov dx,$3CE
        mov al,[cs:bx+2]
        out dx,al
        inc dx
        mov al,$E0              ; the monitor's picture is this board's from now on
        out dx,al
        ret

clear:
        push ax
        push cx
        push di
        push es
        mov es,[screen]
        xor di,di
        mov ax,$0720
        mov cx,$2000
        rep stosw
        pop es
        pop di
        pop cx
        pop ax
        ret

; Z if the board's memory is good
test_screen:
        mov bx,$A55A
.pattern:
        xor di,di
        mov cx,$2000
.fill:
        mov ax,di
        xor ax,bx
        stosw
        loop .fill
        xor di,di
        mov cx,$2000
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
        ret

; The picture that BX's registers show: every byte its place, both halves alike.
picture:
        cmp word [screen],$B000 ; not on a monochrome card
        je .end
        test byte [kind],$10
        jnz .ibm
        add bx,17
.ibm:
        call registers
        mov es,[screen]
        xor di,di
.next:
        mov ax,di
        and ax,$1FFF
        mov cl,3
        shr ax,cl
        xor ax,di
        stosb
        cmp di,$4000
        jne .next
.end:
        ret

put_char:
        call log_char
        push ax
        push bx
        push es
        mov bx,[attribute]
        cmp al,10
        je .newline
        mov ah,bh
        push ax
        mov bl,80
        mov ax,$60
        and al,[kind]
        cmp al,$20
        jne .wide
        mov bl,40
.wide:
        mov al,[row]
        mul bl
        add al,[column]
        adc ah,0
        shl ax,1
        inc byte [column]
        cmp [column],bl
        jb .same
        mov byte [column],0
        inc byte [row]
.same:
        mov bx,ax
        pop ax
        mov es,[screen]
        mov [es:bx],ax
        jmp short .end
.newline:
        mov byte [column],0
        inc byte [row]
.end:
        pop es
        pop bx
        pop ax
        ret

;          total shown sync width, rows and lines over, shown, sync, then lines, cursor, place; mode, colours, monitor
epson_40: db $34,$28,$2A,$A2,$19,$00,$19,$19,$02,$0F,$0D,$0E,0,0, $28,$00,$06
epson_80: db $69,$50,$54,$A4,$19,$00,$19,$19,$02,$0F,$0D,$0E,0,0, $29,$00,$06
ibm_40: db $3F,$28,$30,$35,$1F,$06,$19,$1C,$02,$07,$06,$07,0,0, $28,$00,$38
ibm_80: db $7F,$50,$60,$3A,$1F,$06,$19,$1C,$02,$07,$06,$07,0,0, $29,$00,$38
medium: db $3F,$28,$30,$35,$7F,$06,$64,$70,$02,$01,$06,$07,0,0, $0A,$11,$38
        db $34,$28,$2A,$A2,$67,$00,$64,$64,$02,$03,$0D,$0E,0,0, $0A,$11,$06
high:   db $3F,$28,$30,$35,$7F,$06,$64,$70,$02,$01,$06,$07,0,0, $1A,$0F,$38
        db $34,$28,$2A,$A2,$67,$00,$64,$64,$02,$03,$0D,$0E,0,0, $1A,$0F,$06

title_text:
        db "TEST ROM - QX-16, 8088",10,0
screen_text:
        db "SCREEN RAM",0
ram_text:
        db "RAM K ",0
keys_text:
        db "KEYS ",0
        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/ticks8086.asm"
        ds $FFF0-$,$FF
        jmp far $F000:start
        ds $FFFF-$,$FF
        db $FF

; ---- the board's characters: 256 of 16 lines, the upper halves first, and of 8, each twice ----
        ds $100,0
        font 8
        ds $D00,0
        ds $100,0
        font 8
        ds $500,0
        ds $100,0
        font 8
        ds $500,0
