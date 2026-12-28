; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The VIS's own test ROM: 8K, which stands in both halves of the machine's 1M over and over. It tests both parts of the
; RAM, reads the disc by DMA, plays a sound by DMA and a note, writes and reads the memory card, and then shows the hand
; control. Its picture has a byte for each dot; the control's A shows bands in 16-bit colour, and B in YUV.
        cpu 8086
log_next equ $600
place equ $602                  ; of the next letter, in the picture
asked equ $606                  ; the samples' interrupts
kept equ $608
seconds equ $60A
bytes equ $620
log equ $800
stack equ $5F0
sector equ $1000
wave equ $2000
row_bytes equ 320

        org $E000
start:
        cli
        cld
        mov al,$02              ; address line 20
        out $92,al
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
        mov es,ax
        mov ss,ax
        mov sp,stack
        pushf
        mov word [log_next],log
        mov word [place],row_bytes*8+16
        mov word [asked],0
        call start_video
        mov si,title
        call print
        mov si,ram_text
        call print
        popf
        call verdict
        mov si,high_text
        call print
        call test_high
        call verdict
        call start_board
        mov si,disc_text
        call print
        call read_disc
        mov si,sector
        call print_ram
        mov si,card_text
        call print
        call test_card
        call verdict
        mov si,sound_text
        call print
        call play
        call verdict
        mov si,pad_text
        call print
        mov ax,[place]
        mov [kept],ax

show_pad:
        mov ax,[kept]
        mov [place],ax
        mov word [log_next],pad_log
        mov dx,$268
        in ax,dx
        mov bx,ax
        in ax,dx                ; the second control's
        push bx
        mov al,bh
        call print_byte
        pop bx
        push bx
        mov al,bl
        call print_byte
        pop bx
        test bl,$04             ; A
        jz .no_a
        jmp bands16
.no_a:  test bl,$20             ; B
        jz .no_b
        jmp bands_yuv
.no_b:
        mov cx,$4000
.wait:  loop .wait
        jmp show_pad
pad_log equ $C00

; ---- the picture ----
start_video:
        mov dx,$3C2
        mov al,$63              ; 25 MHz, the ports at 3D0h
        out dx,al
        mov si,sequencer
        mov dx,$3C4
        call registers
        mov dx,$3D4
        mov ax,$0011            ; the first registers can be written
        out dx,al
        inc dx
        mov al,ah
        out dx,al
        dec dx
        mov si,crtc
        call registers
        mov dx,$3CE
        mov si,graphics
        call registers
        mov dx,$3DA
        in al,dx
        mov dx,$3C0
        xor cx,cx
.attribute:
        mov al,cl
        out dx,al
        cmp cl,16
        jne .palette
        mov al,$41
.palette:
        out dx,al
        inc cx
        cmp cl,17
        jne .attribute
        mov al,$20
        out dx,al
        mov dx,$3C8             ; colour 0 is dark blue, 1 white
        xor al,al
        out dx,al
        inc dx
        out dx,al
        out dx,al
        mov al,20
        out dx,al
        mov al,63
        out dx,al
        out dx,al
        out dx,al
        mov ax,$A000            ; clear 128K
        mov es,ax
        xor di,di
        xor ax,ax
        mov cx,$8000
        rep stosw
        mov ax,$B000
        mov es,ax
        xor di,di
        mov cx,$8000
        rep stosw
        ret

; pairs of a number and its value, up to $FF
registers:
        mov al,[cs:si]
        inc si
        cmp al,$FF
        je .done
        out dx,al
        inc dx
        mov al,[cs:si]
        inc si
        out dx,al
        dec dx
        jmp registers
.done:  ret

; DL is what the converter makes of the bytes
set_converter:
        mov bl,al
        mov dx,$3C6
        in al,dx
        in al,dx
        in al,dx
        in al,dx
        mov al,bl
        out dx,al
        ret

bands16:
        mov al,$C1
        call set_converter
        call fill_bands
stop:   jmp stop
bands_yuv:
        mov al,$C4
        call set_converter
        call fill_bands
        jmp stop

; 64K that count up
fill_bands:
        mov ax,$A000
        mov es,ax
        xor di,di
        xor ax,ax
.next:  stosw
        add ax,$0821
        or di,di
        jnz .next
        ret

; ---- words on it, and in the RAM for the test to read ----
print:  mov al,[cs:si]
        inc si
        or al,al
        jz .done
        call letter
        jmp print
.done:  ret
print_ram:
        mov al,[si]
        inc si
        or al,al
        jz .done
        call letter
        jmp print_ram
.done:  ret
print_byte:
        push ax
        mov cl,4
        shr al,cl
        call .digit
        pop ax
        and al,15
.digit: add al,'0'
        cmp al,'9'+1
        jb letter
        add al,7
letter:
        push si
        push es
        mov bx,[log_next]
        mov [bx],al
        inc word [log_next]
        cmp al,10
        jne .draw
        mov ax,[place]          ; the start of the line after the next
        xor dx,dx
        mov cx,row_bytes*12
        div cx
        inc ax
        mul cx
        add ax,row_bytes*8+16
        mov [place],ax
        jmp .done
.draw:  xor ah,ah
        sub al,32
        shl ax,1
        shl ax,1
        shl ax,1
        add ax,font
        mov si,ax
        mov ax,$A000
        mov es,ax
        mov di,[place]
        mov bl,8
.row:   mov ah,[cs:si]
        inc si
        mov cx,8
.dot:   xor al,al
        shl ah,1
        adc al,0
        stosb
        loop .dot
        add di,row_bytes-8
        dec bl
        jnz .row
        add word [place],8
.done:  pop es
        pop si
        ret
; Z clear is a fault
verdict:
        mov si,good_text
        jz .say
        mov si,bad_text
.say:   jmp print

; ---- the RAM above 1M, its first 64K, and that the address line can be shut ----
test_high:
        push ds
        mov ax,$FFFF
        mov ds,ax
        mov bx,$10
.fill:  mov [bx],bx
        add bx,2
        jnz .fill
        mov bx,$10
.check: cmp [bx],bx
        jne .bad
        add bx,2
        jnz .check
        call keyboard_ready     ; the keyboard's controller lets go of the line too
        mov al,$D1
        out $64,al
        call keyboard_ready
        mov al,$DD
        out $60,al
        call keyboard_ready
        xor ax,ax
        mov es,ax
        mov word [es:$500],$1234
        mov al,0
        out $92,al
        mov ax,[$510]
        push ax
        mov al,2
        out $92,al
        pop ax
        pop ds
        cmp ax,$1234
        jne .shut
        cmp al,al
        ret
.bad:   pop ds
.shut:  or al,1
        ret

keyboard_ready:
        in al,$64
        test al,2
        jnz keyboard_ready
        ret

; ---- the interrupts and the DMA ----
start_board:
        push es
        xor ax,ax
        mov es,ax
        mov di,$20
        mov cx,8
.vector:
        mov ax,nothing
        stosw
        mov ax,cs
        stosw
        loop .vector
        mov word [$3C],sample_end
        pop es
        mov al,$11
        out $20,al
        mov al,8
        out $21,al
        mov al,4
        out $21,al
        mov al,1
        out $21,al
        mov al,$7F              ; the samples' only
        out $21,al
        xor al,al
        out $DA,al
        mov al,$C0              ; the second controller hands on the first
        out $D6,al
        ret
nothing:
        push ax
        mov al,$20
        out $20,al
        pop ax
        iret
sample_end:
        push ax
        push dx
        push ds
        xor ax,ax
        mov ds,ax
        inc word [asked]
        mov dx,$229
        in al,dx
        mov al,$20
        out $20,al
        pop ds
        pop dx
        pop ax
        iret

; ---- the disc: its first sector by DMA channel 5 ----
read_disc:
        mov byte [sector],0
        mov dx,$311
        out dx,al
        mov si,use_dma
        mov cx,3
        call command
        xor al,al
        out $D8,al
        mov al,$45              ; to the memory, one at a time
        out $D6,al
        mov ax,sector/2
        out $C4,al
        mov al,ah
        out $C4,al
        mov ax,1023
        out $C6,al
        mov al,ah
        out $C6,al
        xor al,al
        out $8B,al
        mov al,1                ; let it through
        out $D4,al
        mov si,read_first
        mov cx,7
        call command
        xor cx,cx
        mov bx,40
.wait:  in al,$D0
        test al,$02
        jnz .done
        loop .wait
        dec bx
        jnz .wait
.done:  ret
command:
        mov dx,$310
.byte:  mov al,[cs:si]
        inc si
        out dx,al
        loop .byte
.answer:
        mov dx,$311
        in al,dx
        test al,4
        jnz .done
        mov dx,$310
        in al,dx
        jmp .answer
.done:  ret
use_dma:
        db $90,$02,$01
read_first:
        db $C0,$00,$02,$00,0,0,1

; ---- the memory card ----
test_card:
        mov si,card_write
        call card_command
        mov si,card_words
        mov cx,4
        call card_send
        call card_end
        mov si,card_read
        call card_command
        mov al,$18              ; the controller fetches the bytes
        mov dx,$31A
        out dx,al
        mov dx,$318
        in al,dx
        mov di,0
.byte:  mov dx,$31A
.busy:  in al,dx
        test al,$80
        jnz .busy
        mov dx,$318
        in al,dx
        cmp al,[cs:di+card_words]
        jne .bad
        inc di
        cmp di,4
        jne .byte
        call card_end
        cmp al,al
        ret
.bad:   call card_end
        or al,1
        ret
card_command:
        mov dx,$31A
        xor al,al
        out dx,al
        mov cx,7
card_send:
        mov dx,$31A
        mov al,$10
        out dx,al
.byte:  mov dx,$318
        mov al,[cs:si]
        inc si
        out dx,al
        mov dx,$31A
.busy:  in al,dx
        test al,$80
        jnz .busy
        loop .byte
        ret
card_end:
        mov dx,$31A
        xor al,al
        out dx,al
        mov al,4
        out dx,al
        ret
; the card's number, the address with the command in its top bits, all of it, no checksum
card_write:
        db $E8,$20,$01,$88,0,0,0
card_read:
        db $E8,$20,$01,$30,0,0,0
card_words:
        db "Save"

; ---- the sound: a rectangle in 16 bits by DMA channel 7, and a note ----
play:
        xor ax,ax
        mov es,ax
        mov di,wave
        mov bx,8
.half:  mov ax,$1800
        mov cx,64
        rep stosw
        mov ax,$E800
        mov cx,64
        rep stosw
        dec bx
        jnz .half
        mov si,mixer
.level: mov dl,[cs:si]
        inc si
        or dl,dl
        jz .levels
        mov dh,2
        mov al,[cs:si]
        inc si
        out dx,al
        jmp .level
.levels:
        xor al,al
        out $D8,al
        mov al,$5B              ; from the memory, over and over
        out $D6,al
        mov ax,wave/2
        out $CC,al
        mov al,ah
        out $CC,al
        mov ax,1023
        out $CE,al
        mov al,ah
        out $CE,al
        xor al,al
        out $8A,al
        mov dx,$22C
        xor al,al
        out dx,al
        mov dx,$22E
        mov al,4
        out dx,al
        mov dx,$229
        mov al,2
        out dx,al
        mov al,3
        out $D4,al
        mov dx,$220
        mov al,$18              ; 16 bits in stereo at 44.1 kHz
        out dx,al
        sti
        xor cx,cx
        mov bx,20
.wait:  cmp word [asked],8
        jae .heard
        in al,$61
        loop .wait
        dec bx
        jnz .wait
        cli
        or al,1
        ret
.heard: cli
        mov dx,$220
        xor al,al
        out dx,al
        mov si,note
        mov dx,$388
.write: mov al,[cs:si]
        cmp al,$FF
        je .done
        out dx,al
        mov cx,20
.a:     loop .a
        inc dx
        inc si
        mov al,[cs:si]
        inc si
        out dx,al
        dec dx
        mov cx,60
.b:     loop .b
        jmp .write
.done:  cmp al,al
        ret
; ports and values: the second mixer's channels 0 and 1 at full
mixer:  db $25,4,$24,63,$25,5,$24,63,0
note:   db $20,$01,$40,$10,$60,$F0,$80,$77,$23,$01,$43,$00,$63,$F0,$83,$77,$C0,$30,$A0,$98,$B0,$31,$FF

; ---- the screen's registers ----
sequencer:
        db 0,3,1,1,2,15,3,0,4,6,$18,0,$19,0,$1C,0,$1D,0,$1E,3,$1F,$10,$25,$40,$FF
crtc:
        db 0,95,1,79,2,80,3,130,4,84,5,128,6,$BF,7,$1F,8,0,9,$41,$0C,0,$0D,0
        db $10,$9C,$11,$0E,$12,$8F,$13,40,$14,$40,$15,$96,$16,$B9,$17,$A3,$18,$FF,$30,$80,$FF
graphics:
        db 0,0,1,0,2,0,3,0,4,0,5,$40,6,$01,7,15,8,$FF,$FF

title:  db "VITRINE VIS TEST",10,10,0
ram_text: db "RAM 640K     ",0
high_text: db "RAM ABOVE 1M ",0
disc_text: db "DISC         ",0
card_text: db 10,"MEMORY CARD  ",0
sound_text: db "SAMPLES      ",0
pad_text: db "HAND CONTROL ",0
good_text: db "GOOD",10,0
bad_text: db "BAD",10,0

        include "../common/font.asm"
        include "../common/ram8086.asm"

        org $FFF0
        jmp far $F000:start
