; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Our own ROM for the PC-88VA and VA2: 8K, over and over in ROM 1. It tests the memory, the text's, the graphics' and the
; user's characters; the banks of the ROMs; the ways that the graphics memory is written; the graphics processor; shows
; the four planes, 16, 256 and 65536 colours, two screens, four strips of text and sprites; counts loops, the timer's clocks
; and the interval timer's; reads the calendar; asks the disk controller and the disk unit; and plays the beeper and the
; YM2608. Then it shows the codes and the matrix of the keys, and the joystick or the mouse.
        cpu 8086
window  equ $A000
ticks   equ $0500
log_next equ $0502
column  equ $0504
row     equ $0505
verdicts equ $0506              ; four of them: the RAM, the text memory, the graphics memory and its other half
seen    equ $0510
intervals equ $0518
queue_in equ $051A
queue_out equ $051C
others  equ $051E               ; which other interrupts came
top_segment equ $0520
queue   equ $0600               ; 256 bytes
log_start equ $0800
list    equ $1000               ; for the graphics processor
stack   equ $7000
tick_vector equ $0A
last_row equ 19
columns equ 80
attributes_at equ $1000         ; in the text memory
strips_at equ $7F00
sprites_at equ $7E00
shapes_at equ $6000
map     equ $152
text_bank equ $4110
graphics_bank equ $4410
single_bank equ $5410
character_bank equ $4910
timer_ports equ $FFE8
interrupt_ports equ $FFE0
dma_ports equ $FFD0

        org $E000
start:
        cli
        cld
        xor ax,ax
        mov ds,ax
        mov ss,ax
        mov dx,$A000
        mov bp,.sized
        jmp size8086
.sized:
        mov sp,dx
        xor bx,bx
        mov bp,.tested
        jmp ram8086
.tested:
        mov ax,sp
        mov sp,stack
        mov [top_segment],ax
        lahf
        mov [verdicts],ah
        mov ax,text_bank
        mov dx,map
        out dx,ax
        mov bx,window
        mov dx,$B000
        mov bp,.text
        jmp ram8086
.text:
        lahf
        mov [verdicts+1],ah
        mov ax,graphics_bank
        mov dx,map
        out dx,ax
        mov bx,window
        mov dx,$E000
        mov bp,.graphics
        jmp ram8086
.graphics:
        lahf
        mov [verdicts+2],ah

; ---- the processor's own devices, and the two interrupt controllers ----
        mov si,ports
.port:
        mov dx,[cs:si]
        or dx,dx
        jz .set
        mov al,[cs:si+2]
        add si,3
        out dx,al
        jmp short .port
.set:
        mov word [log_next],log_start
        mov word [$09*4],key_interrupt
        mov [$09*4+2],cs
        mov word [$15*4],interval_interrupt
        mov [$15*4+2],cs
        mov word [$10*4],graphics_interrupt
        mov [$10*4+2],cs
        mov word [$14*4],sound_interrupt
        mov [$14*4+2],cs
        call text_screen
        call start_ticks

; ---- the first picture: four planes ----
        mov si,planes_registers
        call registers
        call plane_bars
        mov ax,10
        call wait_ticks

        mov si,title_text
        call print
        mov si,ram_text
        call print
        mov ax,[top_segment]
        mov cl,6
        shr ax,cl
        call print_number
        mov al,'K'
        call put_char
        mov ah,[verdicts]
        sahf
        call print_verdict
        mov si,text_text
        call print
        mov ah,[verdicts+1]
        sahf
        call print_verdict
        mov si,graphics_text
        call print
        mov ah,[verdicts+2]
        sahf
        call print_verdict
        call banks
        call user_characters
        call read_font
        call show_loops
        call timers
        call clock
        call plane_logic
        call single_logic
        call dma
        call disk
        call unit
        call pictures
        call graphics_processor
        call sprites
        call sounds
        mov si,done_text
        call print
        jmp keys

; Pairs of a port and its byte, until 0
ports:
        dw $FFFC
        db $FF
        dw $FFFB
        db lo(dma_ports)
        dw $FFFA
        db lo(interrupt_ports)
        dw $FFF9
        db lo(timer_ports)
        dw $FFF8
        db $C0
        dw $FFF0
        db $00
        dw $FFFD
        db $0F
        dw interrupt_ports
        db $11
        dw interrupt_ports+2
        db $08
        dw interrupt_ports+2
        db $80
        dw interrupt_ports+2
        db $09
        dw interrupt_ports+2
        db $79                  ; the keys, the field and the other controller
        dw $184
        db $11
        dw $186
        db $10
        dw $186
        db $07
        dw $186
        db $09
        dw $186
        db $CE                  ; the graphics processor, the sound and the interval
        dw timer_ports+6
        db $34
        dw timer_ports
        db 0
        dw timer_ports
        db 0
        dw $1CF
        db $92
        dw $1CD
        db $FF
        dw $32
        db $00
        dw $1A8
        db $80                  ; 120 times a second
        dw 0

; ---- interrupts ----
end_tick:
        push dx
        mov dx,interrupt_ports
        mov al,$20
        out dx,al
        pop dx
        ret
key_interrupt:
        push ax
        push bx
        push dx
        mov dx,$1C1
        in al,dx
        mov bx,[queue_in]
        mov [queue+bx],al
        inc byte [queue_in]
        call end_tick
        pop dx
        pop bx
        pop ax
        iret
interval_interrupt:
        inc word [intervals]
        push ax
        jmp short end_second
graphics_interrupt:
        push ax
        or byte [others],1
        push dx
        mov dx,$504
        xor al,al
        out dx,al
        pop dx
        jmp short end_second
sound_interrupt:
        push ax
        or byte [others],2
        mov al,$27
        out $44,al
        mov al,$30              ; the chip's timers stop
        out $45,al
end_second:
        push dx
        mov dx,$184
        mov al,$20
        out dx,al
        pop dx
        call end_tick
        pop ax
        iret

; ---- memory ----
; The window's bank, and the ROM's: AX. Changes DX
select:
        mov dx,map
        out dx,ax
        ret

; Banks 0 to 9 of ROM 0, two of the dictionary, and the other of ROM 1, which is the same as this one
banks:
        mov si,banks_text
        call print
        xor bx,bx
        xor cx,cx
.next:
        mov ax,text_bank
        or al,cl
        call select
        mov ax,$E000
        mov es,ax
        cmp [es:$FFFF],cl
        jne .wrong
        cmp [es:0],cl
        je .right
.wrong:
        inc bx
.right:
        inc cl
        cmp cl,10
        jne .next
        mov ax,$4C10
        call select
        mov ax,$D000
        mov es,ax
        cmp byte [es:$1234],12
        je .first
        inc bx
.first:
        mov ax,$4D00            ; and we go on in the other bank
        call select
        cmp byte [es:$1234],13
        je .second
        inc bx
.second:
        mov ax,text_bank
        call select
        or bx,bx
        jmp print_verdict

; The user's 16K, and the switches at their end, which are locked and unlocked
user_characters:
        mov si,user_text
        call print
        mov ax,character_bank
        call select
        mov ax,$B000
        mov es,ax
        xor bx,bx
        xor di,di
        mov cx,$0FE0
.fill:
        mov ax,di
        mov al,ah
        xor ax,di
        stosw
        loop .fill
        xor di,di
        mov cx,$0FE0
.check:
        mov ax,di
        mov al,ah
        xor ax,di
        scasw
        je .same
        inc bx
.same:
        loop .check
        mov dx,$19A
        out dx,al
        mov byte [es:$1FD0],$5A
        mov dx,$198
        out dx,al
        mov byte [es:$1FD0],$A5
        cmp byte [es:$1FD0],$5A
        je .locked
        inc bx
.locked:
        xor di,di               ; a character of our own, 16 by 16
        mov ax,$FFFF
        mov cx,16
.line:
        stosw
        mov ax,$0180
        cmp cx,3
        jne .middle
        mov ax,$FFFF
.middle:
        loop .line
        mov ax,text_bank
        call select
        or bx,bx
        jmp print_verdict

; A character's lines by its port, against the same in the window
read_font:
        mov si,font_text
        call print
        mov ax,character_bank
        call select
        mov ax,window
        mov es,ax
        mov dx,$14C
        mov al,'R'
        out dx,al
        inc dx
        xor al,al
        out dx,al
        xor cx,cx
        xor bx,bx
        mov di,'R'*16
.line:
        mov dx,$14F
        mov al,cl
        out dx,al
        dec dx
        in al,dx
        scasb
        je .same
        inc bx
.same:
        inc cl
        cmp cl,16
        jne .line
        mov ax,text_bank
        call select
        or bx,bx
        jmp print_verdict

; ---- time ----
timers:
        mov si,timer_text
        call print
        mov ax,1
        call wait_ticks
        call .read
        mov bx,ax
        mov ax,1
        call wait_ticks
        call .read
        sub bx,ax
        mov ax,bx
        call print_number
        mov al,10
        call put_char
        mov si,interval_text
        call print
        mov word [intervals],0
        mov ax,20
        call wait_ticks
        mov ax,[intervals]
        call print_number
        mov al,10
        jmp put_char
.read:
        push dx
        mov dx,timer_ports+6
        xor al,al
        out dx,al
        mov dx,timer_ports
        in al,dx
        mov ah,al
        in al,dx
        xchg al,ah
        pop dx
        ret

; The calendar: 48 bits, the seconds first
clock:
        mov si,clock_text
        call print
        mov al,3                ; what the time is
        call .command
        mov al,1                ; and out with it
        call .command
        mov bx,seen
        mov dl,6
.byte:
        mov cx,8
.bit:
        in al,$40
        mov cl,4
        shr al,cl
        shr al,1
        rcr ah,1
        mov al,$04
        out $40,al
        xor al,al
        out $40,al
        inc ch
        cmp ch,8
        jne .bit
        mov [bx],ah
        inc bx
        dec dl
        jnz .byte
        mov cx,6
.show:
        dec bx
        mov al,[bx]
        call print_byte
        loop .show
        mov al,10
        jmp put_char
.command:
        out $10,al
        mov al,2
        out $40,al
        xor al,al
        out $40,al
        ret

; ---- how the graphics memory is written ----
; The four planes together: an operation, a pattern, and what is read when they are compared
plane_logic:
        mov si,planes_text
        call print
        mov ax,graphics_bank
        call select
        mov ax,window
        mov es,ax
        mov si,.start
        call registers
        mov byte [es:$7F00],$0F
        mov si,.patterns
        call registers
        mov byte [es:$7F00],$F0 ; what is there and not written, or the pattern
        xor bx,bx
        mov al,[es:$7F00]       ; the only dots that have the colours of 520 to 526
        cmp al,$58
        je .compared
        inc bx
.compared:
        mov si,.end
        call registers
        cmp byte [es:$7F00],$8F
        je .first
        inc bx
.first:
        mov ax,$B000
        mov es,ax
        cmp byte [es:$7F00],$4F
        je .second
        inc bx
.second:
        mov ax,$D000
        mov es,ax
        cmp byte [es:$7F00],$0F ; the last plane was masked
        je .last
        inc bx
.last:
        mov ax,text_bank
        call select
        or bx,bx
        jmp print_verdict
.start:
        dw $510,1, $512,0, $514,0, $516,0, $518,$10, $550,0, 0
; there | pattern, so that $0F and the plane's pattern are together; the bytes compared are what is there but for bits
.patterns:
        dw $516,8, $518,$20, $530,$80, $532,$40, $534,$20, $560,$FA, $562,$FA, $564,$FA
        dw $520,$88, $522,$C8, $524,$88, $526,$88, $514,$0A, 0
.end:
        dw $518,0, $514,0, $516,0, $510,0, 0

; The single plane: the same with words
single_logic:
        mov si,single_text
        call print
        mov ax,single_bank
        call select
        mov ax,window
        mov es,ax
        mov dx,$580
        mov al,$10
        out dx,al
        mov word [es:$FF00],$1234
        mov dx,$590
        mov ax,$00FF
        out dx,ax
        mov dx,$5A0
        mov ax,$6666            ; what is there against what is written
        out dx,ax
        mov dx,$580
        xor al,al
        out dx,al
        mov word [es:$FF00],$FFFF
        xor bx,bx
        cmp word [es:$FF00],$EDCB
        je .operation
        inc bx
.operation:
        mov al,$08
        out dx,al
        mov word [es:$FF00],0
        cmp word [es:$FF00],$00FF
        je .pattern
        inc bx
.pattern:
        mov al,$18
        out dx,al
        mov word [es:$FF00],$4444
        cmp word [es:$FF00],$00FF
        je .none
        inc bx
.none:
        mov al,$10
        out dx,al
        mov word [es:$FF00],0
        mov ax,text_bank
        call select
        or bx,bx
        jmp print_verdict

; ---- the DMA controller's registers, the disk controller and the disk unit ----
dma:
        mov si,dma_text
        call print
        mov dx,dma_ports+1
        mov al,3
        out dx,al
        mov dx,dma_ports+4
        mov ax,$A55A
        out dx,ax
        mov dx,dma_ports+1
        mov al,1
        out dx,al
        mov dx,dma_ports+4
        mov ax,$1234
        out dx,ax
        mov dx,dma_ports+1
        mov al,3
        out dx,al
        mov dx,dma_ports+4
        in ax,dx
        cmp ax,$A55A
        jmp print_verdict
disk:
        mov si,disk_text
        call print
        mov dx,$1B0
        mov al,1
        out dx,al
        mov dx,$1B6
        mov al,$80
        out dx,al
        xor al,al
        out dx,al
        mov dx,$1B8
        in al,dx
        call print_byte
        mov al,' '
        call put_char
        mov dx,$1BA
        xor al,al
        out dx,al
        mov cx,4000
        mov dx,$1B8
.wait:
        in al,dx
        and al,$C0
        cmp al,$C0
        loopne .wait
        mov dx,$1BA
        in al,dx
        mov ah,al
        mov dx,$1B0
        xor al,al
        out dx,al
        cmp ah,$80
        jmp print_verdict
unit:
        mov si,unit_text
        call print
        mov al,$91
        out $FF,al
        xor bx,bx
        mov ax,$9669
        call .ask
        mov ax,$34CB
        call .ask
        mov ax,$0147
        call .ask
        mov ax,$0280
        call .ask
        or bx,bx
        jmp print_verdict
.ask:                           ; sends AH, and AL is the answer
        xchg al,ah
        out $FD,al
        xchg al,ah
        mov dl,al
        out $FE,al
        and dl,$F0
        mov cx,20000
        mov dh,al
.wait:
        in al,$FC
        cmp al,dh
        loopne .wait
        je .answered
        inc bx
.answered:
        mov cl,4                ; and our lines come back
        shr dl,cl
        mov cx,1000
.lines:
        in al,$FE
        and al,$0F
        cmp al,dl
        loopne .lines
        je .end
        inc bx
.end:
        ret

; ---- the picture's registers ----
; Pairs of a port and its word or byte from CS:SI, until 0. Ports from 510 on have bytes
registers:
        mov dx,[cs:si]
        inc si
        inc si
        or dx,dx
        jz .end
        mov ax,[cs:si]
        inc si
        inc si
        cmp dh,5
        je .byte
        out dx,ax
        jmp short registers
.byte:
        out dx,al
        jmp short registers
.end:
        ret
; The text, the sprites, and then the graphics' two screens; no masks; colours 0 to 15 for all
planes_registers:
        dw $106,$BA98, $108,0, $10A,0, $10C,0, $10E,0, $110,$808F, $124,1, $126,1, $12E,1
        dw $200,0, $202,0, $204,320, $206,399, $208,0, $20A,0, $20C,0, $20E,0, $210,0, $212,400, $214,0, $216,0
        dw $220,0, $222,2, $224,320, $226,399, $228,0, $22A,0, $22C,0, $22E,0, $230,2, $232,200, $234,0, $236,0
        dw $244,0, $246,0, $252,0, $264,0, $266,0, $272,0
        dw $102,1, $100,$8000, 0
; Two screens of 16 colours in one plane, dots of two: the second is scrolled
sixteen_registers:
        dw $102,$1111, $204,160, $20A,0, $20C,100, $20E,160*100, $224,160, $232,400, $100,$8C00, 0
; 256 and 65536 colours, in front of which there is still the text
bytes_registers:
        dw $108,$98, $106,$98, $102,2, $204,640, $206,399, $20C,0, $20E,0, $100,$8400, 0
words_registers:
        dw $102,$13, 0
; 32 colours of the palette
five_registers:
        dw $10C,$1C0, $102,2, $106,$BA98, $108,0, $224,640, $226,399, $252,400, 0
; Then one of 16 colours, 640 dots across, for the rest
last_registers:
        dw $10C,0, $102,1, $106,$BA98, $108,0, $204,320, $224,0, $252,0, $10E,$0842, 0

; Bars of 16 colours in the four planes: five bytes each
plane_bars:
        mov ax,graphics_bank
        call select
        mov bx,window
        mov dl,1                ; the plane's bit
.plane:
        mov es,bx
        xor di,di
        mov cx,400*80
.byte:
        mov ax,di
        push bx
        push dx
        xor dx,dx
        mov bx,80
        div bx
        mov ax,dx
        mov bl,5
        div bl
        pop dx
        pop bx
        test al,dl
        mov al,0
        jz .off
        mov al,$FF
.off:
        stosb
        loop .byte
        shl dl,1
        add bx,$1000
        cmp bx,$E000
        jne .plane
        mov ax,text_bank
        jmp select

pictures:
        mov ax,single_bank
        call select
        mov ax,window           ; the first screen: slanting bars; the second: squares
        mov es,ax
        call .slant
        mov ax,$C000
        mov es,ax
        xor di,di
        mov cx,$8000
.square:
        mov ax,di
        mov dx,ax
        mov al,ah
        and al,$14
        and dl,$08
        mov ax,0
        jz .paper
        mov ax,$4444
.paper:
        stosw
        loop .square
        mov si,sixteen_registers
        call registers
        mov ax,20
        call wait_ticks

        mov bx,window           ; every byte of the four segments
.segment:
        mov es,bx
        xor di,di
        mov cx,$8000
.byte:
        mov ax,di
        add al,ah
        mov ah,al
        inc ah
        stosw
        loop .byte
        add bx,$1000
        cmp bx,$E000
        jne .segment
        mov si,bytes_registers
        call registers
        mov ax,20
        call wait_ticks
        mov si,words_registers
        call registers
        mov ax,20
        call wait_ticks
        mov cx,32               ; the second half of the palette: from blue to green
        mov dx,$300
        xor ax,ax
.colour:
        out dx,ax
        inc dx
        inc dx
        add ax,$0801
        loop .colour
        mov si,five_registers
        call registers
        mov ax,20
        call wait_ticks
        mov cx,16               ; and the sixteen colours again: blue, red, green and light
        mov dx,$300
        mov si,palette
.back:
        mov ax,[cs:si]
        inc si
        inc si
        out dx,ax
        inc dx
        inc dx
        loop .back
        mov si,last_registers
        call registers
        mov ax,text_bank
        jmp select
.slant:
        xor di,di
        mov cx,$8000
.word:
        mov ax,di
        add al,ah
        mov ah,al
        stosw
        loop .word
        ret
palette:
        dw $0000,$0015,$02A0,$02B5,$AC00,$AC15,$AEA0,$AEB5,$4210,$001F,$03E0,$03FF,$FC00,$FC1F,$FFE0,$FFFF

; ---- the graphics processor: clears, writes letters, fills with a pattern and draws lines ----
graphics_processor:
        mov si,processor_text
        call print
        xor ax,ax
        mov es,ax
        mov di,list
        mov si,.commands
        mov cx,.end-.commands
.copy:
        mov al,[cs:si]
        inc si
        stosb
        loop .copy
        and byte [others],2
        mov dx,$500
        mov ax,list
        out dx,ax
        inc dx
        inc dx
        xor ax,ax
        out dx,ax
        mov dx,$504
        mov al,4
        out dx,al
        mov dx,$506
        mov al,1
        out dx,al
        in al,dx                ; it is busy now
        mov bl,al
        mov cx,0
        xor di,di
.wait:
        in al,dx
        inc di
        test al,1
        loopnz .wait
        mov ax,di
        call print_number
        mov ax,2
        call wait_ticks
        mov ax,single_bank
        call select
        mov ax,$A000+280*20     ; a dot of the pattern, and one of the line
        mov es,ax
        mov ax,[es:24]
        cmp ax,$3333
        jne .fault
        mov al,bl
        and al,[others]
        and al,1
        xor al,1
        jmp short .show
.fault:
        or al,1
.show:
        push ax
        mov ax,text_bank
        call select
        pop ax
        or al,al
        jmp print_verdict
; Blocks are: how many bits and the first dot, the width, the height, the bytes to a row, and the address
.commands:
        dw 6,0, 10,0,$20,0,2                    ; clear the 256K
        dw 6,$5555, 4,0,16,192,2,$0400,$10      ; letters from the kanji, magenta
        dw 5,1,16,192,320,$7DFA,$20, 7,$0005
        dw 4,1,4,4,2,list+.pattern-.commands,0  ; a pattern
        dw 5,1,160,48,320,$5E00,$21, 8,$0005
        dw 6,$CCCC, 9,$0005,1,320,100,320,$6B20,$21
        dw 6,$EEEE, 9,$0405,$31,320,100,320,$6BBE,$21
        dw 1
.pattern:
        dw $3333,$3003,$3003,$3333
.end:

; ---- sprites: sixteen of 32 by 32 dots in 16 colours, and one of one colour ----
sprites:
        mov si,sprites_text
        call print
        mov ax,text_bank
        call select
        mov ax,window
        mov es,ax
        mov di,shapes_at        ; a ball of two colours
        xor bx,bx
.line:
        xor cx,cx
.dots:
        push cx
        mov al,cl               ; how far from the middle
        sub al,8
        imul al
        mov dx,ax
        mov al,bl
        shr al,1
        sub al,8
        imul al
        add ax,dx
        mov dl,$00
        cmp ax,60
        ja .out
        mov dl,$FF
        cmp ax,20
        ja .out
        mov dl,$AA
.out:
        mov al,dl
        stosb
        pop cx
        inc cx
        cmp cl,16
        jne .dots
        inc bx
        cmp bl,32
        jne .line
        mov al,$82              ; where their table is
        call command
        mov al,hi(sprites_at)
        call parameter
        xor al,al
        call parameter
        in al,$40               ; twice as high with 400 lines
        and al,2
        xor al,2
        call parameter
        mov al,$84              ; and what they are, through the processor
        call command
        xor al,al
        call parameter
        xor bx,bx
.sprite:
        mov ax,bx               ; 32 lines, on: at line 90 + 4n
        mov cl,2
        shl ax,cl
        add ax,90+$1E00
        call .word
        mov ax,bx
        mov cl,5
        shl ax,cl
        add ax,220+$1800
        call .word
        mov ax,shapes_at/2
        call .word
        xor ax,ax
        call .word
        inc bx
        cmp bl,8
        jne .sprite
        mov ax,120+$3E00        ; 64 dots high, 32 wide, green
        call .word
        mov ax,540+$0400
        call .word
        mov ax,shapes_at/2
        call .word
        mov ax,$00C0
        call .word
        mov al,$85              ; the first one goes
        call command
        xor al,al
        call parameter
        test word [es:sprites_at],$0200
        call print_verdict
        mov al,$15              ; and is a blinking cursor
        call command
        mov al,$03
        jmp parameter
.word:
        call parameter
        mov al,ah
        jmp parameter
command:
        push dx
        mov dx,$142
        out dx,al
        pop dx
        ret
parameter:
        push dx
        mov dx,$146
        out dx,al
        pop dx
        ret

; ---- the text's four strips: the last three read their attributes in other ways ----
text_screen:
        mov ax,text_bank
        call select
        mov ax,window
        mov es,ax
        xor di,di
        mov cx,columns*25
        mov ax,' '
        rep stosw
        mov di,attributes_at
        mov cx,columns*25
        mov ax,$0F
        rep stosw
        mov di,columns*2*20     ; the user's character and some kanji
        mov ax,$0056
        call .pair
        mov ax,$2110
        mov cx,8
.kanji:
        call .pair
        inc ah
        loop .kanji
        mov cx,columns-18       ; letters
        mov ax,'0'
.letter:
        stosw
        inc ax
        cmp al,'['
        jne .on
        mov al,'0'
.on:
        loop .letter
        push ds                 ; the same in the next strips
        push es
        pop ds
        mov si,columns*2*20
        mov cx,columns*4
        rep movsw
        pop ds
        mov di,attributes_at+columns*2*20
        xor bx,bx
.row:
        mov cx,columns
.attribute:
        mov ax,columns
        sub ax,cx
        cmp bl,3
        jb .shifted
        shl ax,1
.shifted:
        shl ax,1
        stosw
        loop .attribute
        inc bx
        cmp bl,5
        jne .row
        mov si,.tables
        mov di,strips_at
        mov cx,64
.table:
        mov ax,[cs:si]
        inc si
        inc si
        stosw
        loop .table
        in al,$40
        test al,2
        jz .define_it
        mov di,strips_at        ; 200 lines: each row has eight
        mov cx,4
.halve:
        shr word [es:di+20],1
        shr word [es:di+24],1
        add di,32
        loop .halve
.define_it:
        mov al,$14
        call command
        mov si,.define
        mov cx,6
.parameter:
        mov al,[cs:si]
        inc si
        cmp cl,3
        jne .as_it_is
        push ax
        in al,$40
        and al,2
        shl al,1
        shl al,1
        mov ah,al
        pop bx
        mov al,bl
        sub al,ah
.as_it_is:
        call parameter
        loop .parameter
        mov al,$12
        call command
        mov al,hi(strips_at)
        call parameter
        xor al,al
        call parameter
        call parameter
        mov dx,$148
        out dx,al
        ret
.pair:
        stosw
        or ah,$80
        stosw
        and ah,$7F
        ret
.define:
        db lo(attributes_at),hi(attributes_at),0,15,7,$10 ; the fourth, a row's lines, is less with 200 lines
; the buffer, rows, bytes across, colours and mode, line, first shown, height, width, place
.tables:
        dw 0,0,20,0,160,$F000,0,0,0,0,320,640,0,0,0,0
        dw columns*2*20,0,1,0,160,$F001,0,0,columns*2*20,0,16,640,320,0,0,0
        dw columns*2*21,0,1,0,160,$E102,0,0,columns*2*21,0,16,640,336,0,0,0
        dw columns*2*22,0,3,0,160,$E003,0,0,columns*2*22,0,48,640,352,0,0,0

; ---- the beeper, the SSG's, an FM voice, the drums and samples ----
sounds:
        mov si,sound_text
        call print
        mov dx,timer_ports+6    ; the timer's second channel
        mov al,$76
        out dx,al
        mov dx,timer_ports+2
        mov al,$00
        out dx,al
        mov al,$10
        out dx,al
        mov dx,$1CD
        mov al,$F7
        out dx,al
        mov ax,10
        call wait_ticks
        mov al,$FF
        out dx,al
        and byte [others],1
        mov dx,$44
        mov si,.registers
        call fm
        mov ax,15
        call wait_ticks
        mov bx,$0828
        call write_fm
        mov bx,$0008
        call write_fm
        mov bx,$3F10            ; every drum
        call write_fm
        mov ax,20
        call wait_ticks
        mov dx,$46              ; samples: 4K are written and played
        mov si,.samples
        call fm
        mov di,4096
.sample:
        mov bh,$77
        test di,$10
        jz .up
        mov bh,$FF
.up:
        mov bl,8
        call write_fm
        dec di
        jnz .sample
        mov si,.play
        call fm
        mov ax,15
        call wait_ticks
        mov bx,$0100
        call write_fm
        mov al,[others]         ; and the chip's timer has interrupted
        and al,2
        xor al,2
        jmp print_verdict
.registers:
        db 7,$BE, 0,$80, 1,1, 8,12, $29,$9F, $24,$80, $25,0, $27,$05
        db $30,1,$34,1,$38,2,$3C,1, $40,$20,$44,$20,$48,$20,$4C,8, $50,$1F,$54,$1F,$58,$1F,$5C,$1F
        db $60,8,$64,8,$68,8,$6C,4, $70,0,$74,0,$78,0,$7C,0, $80,$25,$84,$25,$88,$25,$8C,$25
        db $B0,$3C, $B4,$C0, $A4,$22,$A0,$69, $28,$F0
        db $11,$30, $18,$DF,$19,$DF,$1A,$DF,$1B,$DF,$1C,$DF,$1D,$DF, $FF
.samples:
        db $10,$00, $10,$80, $00,$61, $00,$60, $01,$00, $02,0,$03,0, $04,$FF,$05,$00, $0C,$FF,$0D,$FF, $FF
.play:
        db $00,$01, $00,$20, $01,$C0, $02,0,$03,0, $04,$FF,$05,$00, $09,$00,$0A,$40, $0B,$80, $00,$A0, $FF
; Pairs of register and value from CS:SI until $FF, to the chip at DX; or BL and its value BH
fm:
        mov bx,[cs:si]
        cmp bl,$FF
        je .end
        inc si
        inc si
        call write_fm
        jmp short fm
.end:
        ret
write_fm:
        mov al,bl
        out dx,al
        call .rest
        mov al,bh
        inc dx
        out dx,al
        dec dx
.rest:
        mov cx,8
.wait:
        in al,$40
        loop .wait
        ret

; ---- for ever: the keys' codes, their matrix, and the joystick or the mouse ----
keys:
        mov bx,$3F07            ; the YM2608's ports read
        mov dx,$44
        call write_fm
.next:
        mov bx,[queue_out]
        cmp bx,[queue_in]
        je .none
        inc byte [queue_out]
        mov al,[queue+bx]
        call print_byte
        mov al,' '
        call put_char
        jmp short .next
.none:
        xor dx,dx               ; the matrix at the top right, a row under another
        mov di,150
.matrix:
        in al,dx
        call .show
        add di,156
        inc dx
        cmp dl,15
        jne .matrix
        mov di,19*160+130
        mov al,$0E              ; four halves of the mouse's movement, or a stick four times
        out $44,al
        mov ah,$40
        mov cx,4
.nibble:
        mov al,ah
        out $40,al
        xor ah,$40
        push ax
        mov al,$0E
        out $44,al
        in al,$45
        call .show
        pop ax
        loop .nibble
        mov al,$0F
        out $44,al
        in al,$45
        call .show
        mov ax,1
        call wait_ticks
        jmp short .next
.show:                          ; AL at the place DI of the text
        push ax
        push cx
        mov bx,window
        mov es,bx
        mov ah,al
        mov cl,4
        shr al,cl
        call .digit
        mov al,ah
        call .digit
        pop cx
        pop ax
        ret
.digit:
        and al,15
        add al,$90
        daa
        adc al,$40
        daa
        mov [es:di],al
        add di,2
        ret

; ---- text ----
put_char:
        call log_char
        push ax
        push bx
        push es
        cmp al,10
        je .newline
        push ax
        mov al,[row]
        mov bl,columns
        mul bl
        add al,[column]
        adc ah,0
        shl ax,1
        mov bx,ax
        mov ax,window
        mov es,ax
        pop ax
        xor ah,ah
        mov [es:bx],ax
        inc byte [column]
        cmp byte [column],72
        jb .end
.newline:
        mov byte [column],0
        inc byte [row]
        cmp byte [row],last_row+1
        jb .end
        mov byte [row],last_row
.end:
        pop es
        pop bx
        pop ax
        ret

        include "../common/text8086.asm"
        include "../common/ram8086.asm"
        include "../common/ticks8086.asm"
title_text: db "VITRINE TESTS THE PC-88VA",10,0
ram_text: db "RAM ",0
text_text: db "TEXT MEMORY",0
graphics_text: db "GRAPHICS MEMORY",0
banks_text: db "ROM BANKS",0
user_text: db "OWN CHARACTERS",0
font_text: db "CHARACTERS",0
timer_text: db "TIMER A FIELD ",0
interval_text: db "INTERVALS IN 20 ",0
clock_text: db "CLOCK ",0
planes_text: db "PLANES",0
single_text: db "ONE PLANE",0
dma_text: db "DMA",0
disk_text: db "DISK CONTROLLER ",0
unit_text: db "DISK UNIT",0
processor_text: db "GRAPHICS PROCESSOR ",0
sprites_text: db "SPRITES",0
sound_text: db "SOUND",0
done_text: db "DONE",10,0

        org $FFF0
        jmp far $F000:start
        ds 11,$FF
