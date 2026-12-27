; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the PC-98s, from the V30's to the 80486's: 8K, over and over. It tests the memory, beyond the first
; megabyte too by an 80286's protected mode and a reset of the processor, the text's and both banks of the graphics', fills
; with the GRCG and the EGC, lets the uPD7220 draw a line, shows sixteen colours and the PC-9821's 256, counts loops and the
; timer's clocks between two fields, reads the calendar, asks the disk controller, and plays the beeper, the FM chip and the
; 86 board's samples. Then it shows the codes of the keys, the joystick and the mouse.
        cpu 8086
text_segment equ $A000
attribute_segment equ $A200
graphics_segment equ $A800
ticks   equ $0500
log_next equ $0502
column  equ $0504
row     equ $0505
extended equ $0506              ; megabytes
verdict equ $0508               ; of the first 640K
seen    equ $0510
gdt     equ $0600
log_start equ $0800
stack   equ $7000
tick_vector equ $0A
last_row equ 20

        org $E000
start:
        cli
        cld
        xor ax,ax
        mov ds,ax
        mov ss,ax
        mov sp,stack
        in al,$35               ; this bit falls before we reset the processor ourselves
        test al,$80
        jnz cold
        mov al,$0F
        out $37,al
        jmp warm
cold:
        xor bx,bx
        mov dx,$A000
        mov bp,.tested
        jmp ram8086
.tested:
        mov sp,stack
        lahf
        mov [verdict],ah
        mov byte [extended],0
        in al,$42
        test al,2
        jz .beyond
        jmp warm                ; a V30

; ---- beyond the first megabyte ----
.beyond:
        out $F2,al              ; address line 20
        mov si,.table
        mov di,gdt
        xor ax,ax
        mov es,ax
        mov cx,11
.copy:
        mov ax,[cs:si]
        inc si
        inc si
        stosw
        loop .copy
        db $0F,$01,$16          ; lgdt [gdt+16]
        dw gdt+16
        db $0F,$01,$E0          ; smsw ax
        or al,1
        db $0F,$01,$F0          ; lmsw ax
        mov bl,1
.next:
        call .select
        mov cx,$8000
        rep stosw
        call .select
        mov cx,$8000
        repe scasw
        jne .counted
        inc bl
        cmp bl,15
        jne .next
.counted:
        dec bl
        mov bh,bl               ; and nobody was there twice
.again:
        or bl,bl
        jz .store
        call .select
        cmp [es:0],ax
        jne .store
        dec bl
        jmp short .again
.store:
        or bl,bl
        jz .right
        mov bh,$FF
.right:
        mov [extended],bh
        mov al,$0E
        out $37,al
        out $F0,al
.wait:
        jmp short .wait
.select:                        ; ES is megabyte BL, and AX its word
        mov al,bl
        mov cl,4
        shl al,cl
        mov [gdt+12],al
        mov ax,8
        mov es,ax
        mov ah,bl
        mov al,$5A
        xor di,di
        ret
.table:
        dw 0,0,0,0
        dw $FFFF,0,$9200,0
        dw 15,gdt,0

; ---- the display: the text's uPD7220 makes 640 by 400 at 24.8 kHz, or 200 lines at 15.7 ----
warm:
        mov si,gdc_24
        in al,$33
        test al,8
        jnz .scan
        mov si,gdc_15
.scan:
        mov dx,$62
        call gdc
        mov dx,$A2
        call gdc
        mov si,mode_ports
.mode:
        mov al,[cs:si]
        inc si
        or al,al
        jz .set
        mov dl,al
        xor dh,dh
        mov al,[cs:si]
        inc si
        out dx,al
        jmp short .mode
.set:
        mov word [log_next],log_start
        mov word [column],0

; ---- the pictures' own memory ----
        mov ax,text_segment
        mov es,ax
        mov cx,$0FF0
        call memory
        push ax
        mov ax,attribute_segment ; only the even bytes
        mov es,ax
        xor di,di
        xor bx,bx
.attribute:
        mov [es:di],di
        mov ax,di
        cmp [es:di],al
        je .even
        inc bx
.even:
        add di,2
        cmp di,$1FE0
        jne .attribute
        pop ax
        add bx,ax
        push bx
        call clear_text
        xor bp,bp
        mov si,1
.bank:
        mov ax,si
        out $A6,al
        mov bx,graphics_segment
.plane:
        mov es,bx
        mov cx,$4000
        push bx
        call memory
        pop bx
        add bp,ax
        add bx,$0800
        cmp bx,$C000
        jb .plane
        mov bx,$E000
        je .plane
        dec si
        jns .bank

; ---- interrupts: only the field's ----
        mov al,$11
        out $00,al
        out $08,al
        mov al,$08
        out $02,al
        mov al,$10
        out $0A,al
        mov al,$80
        out $02,al
        mov al,7
        out $0A,al
        mov al,$1D
        out $02,al
        mov al,$09
        out $0A,al
        mov al,$FB
        out $02,al
        mov al,$FF
        out $0A,al
        mov al,$34              ; the timer goes round and round
        out $77,al
        xor al,al
        out $71,al
        out $71,al
        out $64,al
        call start_ticks

; ---- sixteen colours, in both banks, and characters of twice the width ----
        call bars
        mov ax,10
        call wait_ticks
        mov al,$80              ; black behind the text, from the GRCG
        out $7C,al
        xor al,al
        out $7E,al
        out $7E,al
        out $7E,al
        out $7E,al
        mov ax,graphics_segment
        mov es,ax
        xor di,di
        mov cx,340*40
        rep stosw
        xor al,al
        out $7C,al
        mov si,title_text
        call print
        mov al,$05
        out $68,al
        mov ax,20
        call wait_ticks
        mov al,$04
        out $68,al

        mov si,ram_text
        call print
        mov ah,[verdict]
        sahf
        call print_verdict
        mov si,extended_text
        call print
        mov al,[extended]
        cmp al,$FF
        je .bad
        xor ah,ah
        call print_number
        xor ax,ax
.bad:
        or ah,ah
        call print_verdict
        mov si,text_text
        call print
        pop ax
        or ax,ax
        call print_verdict
        mov si,graphics_text
        call print
        or bp,bp
        call print_verdict
        call show_loops         ; (an 80486 goes past 65535 and round)

; ---- the timer's clocks in a field ----
        mov si,timer_text
        call print
        mov ax,1
        call wait_ticks
        call read_timer
        mov bx,ax
        mov ax,1
        call wait_ticks
        call read_timer
        sub bx,ax
        mov ax,bx
        call print_number
        mov al,10
        call put_char

        call clock
        call user_character
        call grcg
        call egc
        call line
        call colours256
        call disk
        call midi
        call attributes
        call sounds
        mov si,done_text
        call print
        jmp keys

; ---- parts ----
; ES:0 on, CX words: AX is how many are wrong. The memory is left clear
memory:
        xor di,di
        xor bx,bx
        push cx
.fill:
        mov ax,di
        mov dx,es
        add ax,dx
        stosw
        loop .fill
        pop cx
        push cx
        xor di,di
.check:
        mov ax,di
        add ax,dx
        cmp ax,[es:di]
        je .good
        inc bx
.good:
        not ax
        mov [es:di],ax
        cmp ax,[es:di]
        je .good2
        inc bx
.good2:
        add di,2
        loop .check
        pop cx
        xor di,di
        xor ax,ax
        rep stosw
        mov ax,bx
        ret

; Commands for the uPD7220 at DX (its parameters go two below) from CS:SI: the command, how many parameters, and they. A
; command of $FF ends them
gdc:
        mov al,[cs:si]
        inc si
        cmp al,$FF
        je .end
        out dx,al
        mov cl,[cs:si]
        inc si
        xor ch,ch
        jcxz gdc
        dec dx
        dec dx
.parameter:
        call gdc_ready
        mov al,[cs:si]
        inc si
        out dx,al
        loop .parameter
        inc dx
        inc dx
        jmp short gdc
.end:
        ret
gdc_ready:                      ; room in its queue
        push dx
        and dl,$FD
        cmp dl,$A0
        je .ask
        mov dl,$60
.ask:
        in al,dx
        test al,2
        jnz .ask
        pop dx
        ret
gdc_24: db $00,8,$10,$4E,$07,$25,$07,$07,$90,$65, $47,1,$50, $4B,3,$0F,$C0,$7B, $70,4,0,0,0,$19, $49,3,0,0,0, $0D,0,$FF
        db $00,8,$06,$26,$03,$11,$83,$07,$90,$65, $47,1,$28, $4B,3,$00,$C0,$03, $70,4,0,0,0,$19, $0D,0,$FF
gdc_15: db $00,8,$10,$4E,$07,$25,$0D,$0F,$C8,$94, $47,1,$50, $4B,3,$07,$C0,$3B, $70,4,0,0,$80,$0C, $49,3,0,0,0, $0D,0,$FF
        db $00,8,$06,$26,$03,$11,$86,$0F,$C8,$94, $47,1,$28, $4B,3,$00,$C0,$03, $70,4,0,0,$80,$0C, $0D,0,$FF
; The scrolling's rows, the display's switches, 16 colours, the first bank, and the keyboard's serial chip
mode_ports:
        db $70,0, $72,$0F, $74,$10, $76,0, $78,0, $7A,0
        db $68,0, $68,2, $68,4, $68,7, $68,8, $68,$0A, $68,$0C, $68,$0F, $6A,1, $A4,0, $A6,0, $7C,0
        db $43,0, $43,0, $43,0, $43,$40, $43,$5E, $43,$16, 0

clear_text:
        push es
        mov ax,text_segment
        mov es,ax
        xor di,di
        mov cx,$0FF0
        mov ax,' '
        rep stosw
        mov ax,attribute_segment
        mov es,ax
        xor di,di
        mov cx,$0FF0
        mov ax,$E1              ; white, and to be seen
        rep stosw
        pop es
        ret

read_timer:
        xor al,al
        out $77,al
        in al,$71
        mov ah,al
        in al,$71
        xchg al,ah
        ret

end_tick:
        out $64,al              ; the next field may interrupt too
        mov al,$20
        out $00,al
        ret

; Bars of sixteen colours in the bank that is written to
bars:
        xor bx,bx
.palette:
        mov al,bl
        out $A8,al
        mov al,bl               ; red, green, blue and light are bits of the number
        and al,1
        call .shade
        out $AE,al
        mov al,bl
        and al,2
        call .shade
        out $AC,al
        mov al,bl
        and al,4
        call .shade
        out $AA,al
        inc bx
        cmp bx,16
        jne .palette
        mov bx,graphics_segment
        mov dx,1                ; the plane's bit
.plane:
        mov es,bx
        xor di,di
        mov cx,400*80
.byte:
        mov ax,di               ; the bar: five bytes each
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
        add bx,$0800
        cmp bx,$C000
        jb .plane
        mov bx,$E000
        cmp dl,8
        je .plane
        ret
.shade:                         ; a colour's part: 0, 7, 8 or 15
        jz .none
        mov al,8
.none:
        test bl,8
        jz .soft
        add al,7
.soft:
        ret

; ---- the calendar: 48 bits, the seconds first ----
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
        in al,$33
        shr al,1
        rcr ah,1
        mov al,$11
        out $20,al
        mov al,$01
        out $20,al
        loop .bit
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
        out $20,al
        or al,8
        out $20,al
        and al,7
        out $20,al
        ret

; ---- a kanji of our own: written, read back and shown, with some of the ROM's ----
user_character:
        mov si,user_text
        call print
        mov al,$21
        out $A1,al
        mov al,$56
        out $A3,al
        xor bx,bx
        mov cx,64
.write:
        call .line
        out $A9,al
        loop .write
        mov cx,64
.read:
        call .line
        mov ah,al
        in al,$A9
        cmp al,ah
        je .same
        inc bx
.same:
        loop .read
        mov al,[row]
        xor ah,ah
        mov dx,160
        mul dx
        add ax,60
        mov di,ax
        mov ax,text_segment
        mov es,ax
        mov ax,$2156
        call .pair
        mov ax,$2110
        mov cx,8
.kanji:
        call .pair
        inc ah
        loop .kanji
        or bx,bx
        jmp print_verdict
.line:                          ; line CX of either half, and its dots in AL
        mov al,cl
        and al,$2F
        out $A5,al
        and al,$0F
        mov ah,al
        shl al,1
        shl al,1
        shl al,1
        shl al,1
        xor al,ah
        ret
.pair:
        stosw
        or ah,$80
        stosw
        and ah,$7F
        ret

; ---- the GRCG: a tile goes into the four planes at once ----
grcg:
        mov si,grcg_text
        call print
        mov al,$C0
        out $7C,al
        mov al,$11
        out $7E,al
        mov al,$22
        out $7E,al
        mov al,$44
        out $7E,al
        mov al,$88
        out $7E,al
        mov ax,graphics_segment
        mov es,ax
        mov word [es:$7D00],$FF0F
        xor al,al
        out $7C,al
        mov bx,$1101            ; what is in the first plane then
planes_verdict:                 ; each next plane has twice as much
        xor dx,dx
        mov ax,graphics_segment
.plane:
        mov es,ax
        cmp [es:$7D00],bx
        je .good
        inc dx
.good:
        shl bx,1
        add ax,$0800
        cmp ax,$C000
        jb .plane
        mov ax,$E000
        jne .end
        je .plane
.end:
        or dx,dx
        jmp print_verdict

; ---- the EGC: a word of the foreground's colour, or no EGC ----
egc:
        mov si,egc_text
        call print
        mov ax,$E000            ; clear what the GRCG left
        mov es,ax
        mov word [es:$7D00],0
        mov al,$07              ; protected, until now
        out $6A,al
        mov al,$05
        out $6A,al
        mov al,$80
        out $7C,al
        mov si,.registers
        mov dx,$4A0
.next:
        mov ax,[cs:si]
        inc si
        inc si
        out dx,ax
        inc dx
        inc dx
        cmp dl,$B0
        jne .next
        mov ax,graphics_segment
        mov es,ax
        mov word [es:$7D00],$1234
        xor al,al
        out $7C,al
        mov al,$04
        out $6A,al
        mov al,$06
        out $6A,al
        xor dx,dx
        mov ax,[es:$7D00]
        cmp ax,$1111            ; the last tile
        je .none
        cmp ax,$FFFF
        jne .wrong
        mov ax,$B000
        mov es,ax
        cmp word [es:$7D00],0
        jne .wrong
        mov ax,$B800
        mov es,ax
        cmp word [es:$7D00],$FFFF
        je .right
.wrong:
        inc dx
.right:
        or dx,dx
        jmp print_verdict
.none:
        mov si,none_text
        jmp print
.registers:
        dw $FFF0,$40FF,$1000,5,$FFFF,0,0,15

; ---- the uPD7220 draws ----
line:
        mov si,line_text
        call print
        mov dx,$A2
        mov si,.commands
        call gdc
.busy:
        in al,$A0
        test al,8
        jnz .busy
        mov ax,$B000
        mov es,ax
        xor di,di
        mov cx,$3E80
        xor bx,bx
.count:
        mov ax,[es:di]
        add di,2
        or ax,ax
        jz .empty
        inc bx
.empty:
        loop .count
        mov ax,bx
        call print_number
        mov al,10
        jmp put_char
; from the red plane's start, 300 dots one way and 200 the other; before, the bars go
.commands:
        db $78,2,$FF,$FF, $49,3,0,$80,0, $4C,11,$09,$2C,$01,$64,$00,$38,$3F,$90,$01,$FF,$3F, $23,0, $6C,0, $FF

; ---- 256 colours, on a PC-9821 ----
colours256:
        mov si,colours_text
        call print
        mov dx,$9A0
        mov al,4
        out dx,al
        in al,dx
        test al,$80
        jz .there
        mov si,none_text
        jmp print
.there:
        mov al,$07
        out $6A,al
        mov al,$21
        out $6A,al
        xor bx,bx
.palette:
        mov al,bl
        out $A8,al
        out $AA,al
        mov cl,3
        shl al,cl
        out $AC,al
        mov al,bl
        and al,$C0
        out $AE,al
        inc bl
        jnz .palette
        xor bx,bx               ; the bank, and BP the faults
        xor bp,bp
.bank:
        mov ax,$E000
        mov es,ax
        mov [es:4],bl
        mov ax,graphics_segment
        mov es,ax
        xor di,di
        mov cx,$4000
.fill:
        mov ax,di
        add al,ah
        mov ah,al
        xor ah,bl
        stosw
        loop .fill
        inc bl
        cmp bl,16
        jne .bank
.check:
        dec bl
        mov ax,$E000
        mov es,ax
        mov [es:4],bl
        mov ax,graphics_segment
        mov es,ax
        xor di,di
        mov cx,$4000
.word:
        mov ax,di
        add al,ah
        mov ah,al
        xor ah,bl
        scasw
        je .same
        inc bp
.same:
        loop .word
        or bl,bl
        jnz .check
        mov ax,30
        call wait_ticks
        mov al,$20
        out $6A,al
        mov al,$06
        out $6A,al
        or bp,bp
        jmp print_verdict

; ---- the floppy controller: nobody knows such a command ----
disk:
        mov si,disk_text
        call print
        in al,$90
        call print_byte
        mov al,' '
        call put_char
        xor al,al
        out $92,al
        mov cx,1000
.wait:
        in al,$90
        and al,$C0
        cmp al,$C0
        loopne .wait
        in al,$92
        cmp al,$80
        jmp print_verdict

; ---- MIDI: a reset is answered with $FE ----
midi:
        mov si,midi_text
        call print
        mov dx,$E0D2
        in al,dx
        cmp al,$FF
        je .none
        mov al,$FF
        out dx,al
        mov cx,0
.wait:
        in al,dx
        test al,$80
        loopnz .wait
        mov dl,$D0
        in al,dx
        cmp al,$FE
        jmp print_verdict
.none:
        mov si,none_text
        jmp print

; ---- letters of each colour, reverse, underlined and with a line beside them ----
attributes:
        mov al,[row]
        xor ah,ah
        mov dx,160
        mul dx
        mov di,ax
        mov cx,64
        mov bl,1
.letter:
        mov ax,text_segment
        mov es,ax
        mov word [es:di],'A'
        mov ax,attribute_segment
        mov es,ax
        mov [es:di],bl
        add bl,4
        add di,2
        loop .letter
        mov al,10
        jmp put_char

; ---- the beeper, the SSG's and an FM voice, and the 86's samples ----
sounds:
        mov si,sound_text
        call print
        mov al,$76              ; the timer's second channel
        out $77,al
        mov al,$00
        out $73,al
        mov al,$0A
        out $73,al
        mov al,$06
        out $37,al
        mov ax,10
        call wait_ticks
        mov al,$07
        out $37,al
        mov dx,$188
        in al,dx
        call print_byte
        cmp al,$FF
        je .end
        mov dx,$A460            ; an 86 also has its second half to be let in
        in al,dx
        call print_byte
        mov al,1
        out dx,al
        mov si,.registers
        mov dx,$188
        call fm
        mov ax,15
        call wait_ticks
        mov bx,$0828
        call write_fm
        mov bx,$0008
        call write_fm
        mov si,.second          ; a YM2608's second half
        mov dx,$188
        mov bx,$8029
        call write_fm
        mov dx,$18C
        call fm
        mov dx,$188
        mov bx,$F428
        call write_fm
        mov ax,15
        call wait_ticks
        mov bx,$0428
        call write_fm

        mov dx,$A466            ; samples
        mov al,$A0
        out dx,al
        mov dl,$68
        mov al,8
        out dx,al
        xor al,al
        out dx,al
        mov dl,$6A
        mov al,$72
        out dx,al
        mov dl,$6C
        mov cx,8192
.sample:
        mov al,$40
        test cl,$20
        jz .high
        mov al,$C0
.high:
        out dx,al
        loop .sample
        mov dl,$68
        mov al,$83
        out dx,al
        mov ax,15
        call wait_ticks
        xor al,al
        out dx,al
.end:
        mov al,10
        jmp put_char
.registers:
        db 7,$BE, 0,$80, 1,1, 8,12
        db $30,1,$34,1,$38,2,$3C,1, $40,$20,$44,$20,$48,$20,$4C,8, $50,$1F,$54,$1F,$58,$1F,$5C,$1F
        db $60,8,$64,8,$68,8,$6C,4, $70,0,$74,0,$78,0,$7C,0, $80,$25,$84,$25,$88,$25,$8C,$25
        db $B0,$3C, $A4,$22,$A0,$69, $28,$F0, $FF
.second:
        db $30,1,$34,1,$38,1,$3C,1, $40,$7F,$44,$7F,$48,$7F,$4C,8, $50,$1F,$54,$1F,$58,$1F,$5C,$1F
        db $60,0,$64,0,$68,0,$6C,0, $70,0,$74,0,$78,0,$7C,0, $80,$0F,$84,$0F,$88,$0F,$8C,$0F
        db $B0,0, $B4,$C0, $A4,$2A,$A0,$69, $FF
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
        inc dx
        out dx,al
        dec dx
        dec dx
        call .rest
.rest:
        mov cx,8
.wait:
        in al,$42
        loop .wait
        ret

; ---- for ever: the keys' codes, and the joystick and the mouse as they are ----
keys:
        mov dx,$7FDF
        mov al,$93
        out dx,al
        mov bx,$BF07            ; the FM chip's port A reads
        mov dx,$188
        call write_fm
.next:
        in al,$43
        test al,2
        jz .others
        in al,$41
        call print_byte
        mov al,' '
        call put_char
.others:
        mov dx,$188
        mov bx,$800F
        call write_fm
        mov al,$0E
        out dx,al
        mov dx,$18A
        in al,dx
        mov di,156
        call .show
        mov dx,$7FDD            ; its counters, held, the low half of X
        mov al,$90
        out dx,al
        mov dx,$7FD9
        in al,dx
        mov di,316
        call .show
        jmp short .next
.show:                          ; AL at the place DI of the text
        mov bx,text_segment
        mov es,bx
        mov ah,al
        mov cl,4
        shr al,cl
        call .digit
        mov al,ah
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
        mov bl,80
        mul bl
        add al,[column]
        adc ah,0
        shl ax,1
        mov bx,ax
        mov ax,text_segment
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
        cmp byte [row],25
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
title_text: db "VITRINE TESTS THE PC-98",10,0
ram_text: db "RAM 640K",0
extended_text: db "MEGABYTES MORE ",0
text_text: db "TEXT MEMORY",0
graphics_text: db "GRAPHICS MEMORY",0
timer_text: db "TIMER A FIELD ",0
clock_text: db "CLOCK ",0
user_text: db "OWN CHARACTERS",0
grcg_text: db "GRCG",0
egc_text: db "EGC",0
line_text: db "WORDS OF THE LINE ",0
colours_text: db "256 COLOURS",0
disk_text: db "DISK CONTROLLER ",0
midi_text: db "MIDI",0
sound_text: db "SOUND ",0
none_text: db " NONE",10,0
done_text: db "DONE",10,0

        org $FFF0
        jmp far $F000:start
        ds 11,$FF
