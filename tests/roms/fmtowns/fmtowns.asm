; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Our own ROM for the FM Towns, the UX, the HR and the Marty: 8K, over and over in the system ROM. It is an 8086's program but
; for `view`, which goes into the processor's protected mode for a moment to have 64K of its 4 gigabytes for ES. It tests the
; memory, the video memory and its ways to be written, the sprites', the sounds' and the CMOS RAM, and the banks of the ROMs;
; shows the CRTC's pictures at 31, 24 and 15 kHz with 16, 256 and 32768 colours, two layers and sprites; counts loops and the
; timer's clocks; reads the clock; asks the floppy, CD, SCSI and serial controllers; and plays the beeper, the YM3438 and the
; RF5C68. Then it shows the codes of the keys, and what is in the two pad ports.
        cpu 8086
ticks   equ $0500
log_next equ $0502
column  equ $0504
row     equ $0505
verdict equ $0506
places  equ $0508               ; which of the tables below is for this machine
salt    equ $050A
seen    equ $0510
gdt     equ $0600
log_start equ $0800
stack   equ $7000
tick_vector equ $13
planes  equ $C000               ; the FM-R's: a bit a dot, 80 bytes to a line
font    equ $CB00
last_row equ 23
; What `view` can show, as the index of its first 64K in the tables
video   equ 0
packed  equ 2
sprites_memory equ 4
dos     equ 6
dictionary equ 8
letters equ 10
waves   equ 12
extra   equ 14

        org $E000
start:
        cli
        cld
        xor ax,ax
        mov ds,ax
        mov ss,ax
        mov dx,$404             ; RAM instead of the FM-R's windows
        mov al,$80
        out dx,al
        xor bx,bx
        mov dx,$F000
        mov bp,.tested
        jmp ram8086
.tested:
        mov sp,stack
        lahf
        mov [verdict],ah
        mov dx,$404
        xor al,al
        out dx,al
        mov dx,$FF99            ; the characters are at CA000 and CB000
        mov al,1
        out dx,al
        in al,$30               ; an 80386SX has other addresses, and the Marty others yet
        and al,7
        mov si,of_24_bits
        cmp al,3
        je .place
        mov si,of_32_bits
.place:
        in al,$31
        cmp al,$4A
        jne .placed
        mov si,of_the_marty
.placed:
        mov [places],si
        mov word [log_next],log_start
        mov word [column],0
        mov si,.descriptor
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

; ---- interrupts: only the field's ----
        mov si,ports
.port:
        mov dx,[cs:si]
        cmp dx,$FFFF
        je .set
        mov al,[cs:si+2]
        add si,3
        out dx,al
        jmp short .port
.descriptor:
        dw 0,0,0,0
        dw $FFFF,0,$9200,0
        dw 15,gdt,0
.set:
        xor bp,bp
        mov ax,video            ; before there is a picture
        call place
        mov cx,8
        call pages
        push bx
        mov ax,sprites_memory
        call place
        mov cx,2
        call pages
        push bx
        call start_ticks
        call pictures

        mov si,mode_31
        call mode
        call text_layer
        mov si,title_text
        call print
        in al,$31
        call print_byte
        in al,$30
        call print_byte
        mov al,10
        call put_char
        mov si,ram_text
        call print
        mov ah,[verdict]
        sahf
        call print_verdict
        call more_memory
        pop bx
        pop ax
        push bx
        mov si,video_text
        call print
        or ax,ax
        call print_verdict
        pop bx
        mov si,sprite_text
        call print
        or bx,bx
        call print_verdict
        call ways
        call roms
        call cmos
        call kanji
        call show_loops
        mov dx,$5E0             ; without wait states
        xor al,al
        out dx,al
        mov dx,$5EC
        inc ax
        out dx,al
        call show_loops
        call timer
        call clock
        call dma
        call floppy
        call disc
        call scsi
        call serial
        call sprites
        call sounds
        mov si,done_text
        call print
        jmp keys

; Pairs of a port and its byte, until $FFFF
ports:
        dw $00
        db $19
        dw $02
        db $08
        dw $02
        db $80
        dw $02
        db $0D
        dw $02
        db $7F
        dw $10
        db $19
        dw $12
        db $10
        dw $12
        db $07
        dw $12
        db $09
        dw $12
        db $F7
        dw $46
        db $34
        dw $40
        db 0
        dw $40
        db 0
        dw $604
        db 0
        dw $4D5
        db 3
        dw $4EC
        db $40
        dw $FFFF
end_tick:
        push dx
        mov dx,$5CA
        out dx,al
        mov al,$20
        out $10,al
        out $00,al
        pop dx
        ret

; ---- memory ----
; The high words of the addresses, as the first model has them and as the others have
of_32_bits: dw $8000,$8010,$8100,$C200,$C208,$C210,$C220,0
of_24_bits: dw $00A0,$00B0,$00C0,$00E0,$00E8,$00F0,$00F8,0
of_the_marty: dw $00A0,$00B0,$00C0,$0060,$00E8,$00F0,$00F8,$0068
place:                          ; of AX in DX
        push si
        mov si,[places]
        add si,ax
        mov dx,[cs:si]
        pop si
        ret
; ES is now the 64K whose address has the high word DX, until ES is loaded again
view:
        push ax
        pushf
        cli
        mov [gdt+12],dl
        mov [gdt+15],dh
        db $0F,$01,$16          ; lgdt [gdt+16]
        dw gdt+16
        db $0F,$20,$C0          ; mov eax,cr0
        or al,1
        db $0F,$22,$C0          ; mov cr0,eax
        jmp short .protected
.protected:
        mov ax,8
        mov es,ax
        db $0F,$20,$C0
        and al,$FE
        db $0F,$22,$C0
        jmp short .real
.real:
        popf
        pop ax
        ret
view_place:                     ; the same for the part AX
        push dx
        call place
        call view
        pop dx
        ret

; CX times 64K from the high word DX on: BX is how many words were wrong. The memory is left clear
pages:
        mov word [salt],0
        xor bx,bx
.pass:
        push cx
        push dx
.fill:
        call .part
.word:
        stosw
        add ax,3
        or di,di
        jne .word
        inc dx
        loop .fill
        pop dx
        pop cx
        push cx
        push dx
.check:
        call .part
.same:
        scasw
        je .right
        inc bx
.right:
        add ax,3
        or di,di
        jne .same
        inc dx
        loop .check
        pop dx
        pop cx
        not word [salt]
        cmp word [salt],0
        jne .pass
.clear:
        call .part
        xor ax,ax
        push cx
        mov cx,$8000
        rep stosw
        pop cx
        inc dx
        loop .clear
        ret
.part:
        call view
        mov ax,dx
        xor ax,[salt]
        xor di,di
        ret

; What there is beyond the first megabyte: a word of its own for each 64K
more_memory:
        mov si,more_text
        call print
        mov dx,$5E8
        in al,dx
        xor ah,ah
        call print_number
        mov cl,4
        shl ax,cl
        sub ax,$10
        mov bp,ax               ; how many
        mov dx,$10
        xor bx,bx
.fill:
        call .part
        rep stosw
        inc dx
        dec bp
        jnz .fill
.check:
        dec dx
        call .part
        repe scasw
        je .right
        inc bx
.right:
        mov cx,$8000
        xor ax,ax
        rep stosw
        cmp dx,$10
        jne .check
        or bx,bx
        jmp print_verdict
.part:
        call view
        mov ax,dx
        xor ax,$5AA5
        xor di,di
        mov cx,$8000
        ret

; One layer's double words are the two layers' in turn; the mask for what is written; and the FM-R's planes
ways:
        mov si,ways_text
        call print
        xor bx,bx
        mov ax,packed
        call place
        add dx,4
        call view
        mov word [es:$FF00],$1234
        mov word [es:$FF04],$5678
        mov ax,video
        call place
        add dx,2
        call view
        cmp word [es:$7F80],$1234
        je .first
        inc bx
.first:
        add dx,4
        call view
        cmp word [es:$7F80],$5678
        je .second
        inc bx
.second:
        push dx
        mov dx,$458
        xor al,al
        out dx,al
        mov dx,$45A
        mov ax,$F00F
        out dx,ax
        pop dx
        mov word [es:$7F80],$9999
        push dx
        mov dx,$45A
        mov ax,$FFFF
        out dx,ax
        pop dx
        cmp word [es:$7F80],$9679
        je .masked
        inc bx
.masked:
        mov ax,planes
        mov es,ax
        mov dx,$FF81
        mov al,$05
        out dx,al
        mov byte [es:$7FFF],$C5
        mov al,$8F              ; the third is read
        out dx,al
        cmp byte [es:$7FFF],$C5
        je .third
        inc bx
.third:
        mov al,$4F              ; and the second
        out dx,al
        cmp byte [es:$7FFF],0
        je .none
        inc bx
.none:
        or bx,bx
        jmp print_verdict

; The dictionary's sixteen banks at D0000, and the same and the DOS ROM's at their own places
roms:
        mov si,roms_text
        call print
        xor bx,bx
        mov dx,$480
        mov al,1
        out dx,al
        mov ax,$D000
        mov es,ax
        xor cx,cx
.bank:
        mov dx,$484
        mov al,cl
        out dx,al
        cmp [es:$7FFF],cl
        je .right
        inc bx
.right:
        inc cl
        cmp cl,16
        jne .bank
        mov dx,$480
        xor al,al
        out dx,al
        mov ax,dictionary
        call .read
        mov ax,dos
        call .read
        cmp word [places],of_the_marty
        jne .end
        mov ax,extra            ; three times as much here
        call .read
.end:
        or bx,bx
        jmp print_verdict
.read:
        call place
        xor cx,cx
.page:
        call view
        cmp [es:0],cl
        jne .wrong
        inc cl
        cmp [es:$8000],cl
        je .good
.wrong:
        inc bx
.good:
        inc cl
        inc dx
        cmp cl,16
        jb .page
        ret

; The CMOS RAM by its ports and at D8000
cmos:
        mov si,cmos_text
        call print
        xor bx,bx
        mov dx,$3000
        mov cx,$2000
.write:
        mov al,cl
        xor al,ch
        out dx,al
        inc dx
        inc dx
        loop .write
        mov dx,$480
        mov al,1
        out dx,al
        mov ax,$D800
        mov es,ax
        xor di,di
        mov cx,$2000
.check:
        mov al,cl
        xor al,ch
        scasb
        je .same
        inc bx
.same:
        loop .check
        mov dx,$480
        xor al,al
        out dx,al
        or bx,bx
        jmp print_verdict

; Eight kanji by their ports, against the ROM
kanji:
        mov si,kanji_text
        call print
        xor bx,bx
        mov al,[row]
        mov ah,80
        mul ah                  ; sixteen lines
        mov cl,4
        shl ax,cl
        add ax,40
        mov di,ax
        xor cx,cx
.next:
        mov dx,$FF94
        mov al,$21              ; the first row's letters from 21 on
        out dx,al
        inc dx
        add al,cl
        out dx,al
        mov si,cx
        push cx
        mov cl,5
        shl si,cl
        add si,33*32
        mov cx,16
.line:
        mov dx,$FF96
        in al,dx
        mov ah,al
        inc dx
        in al,dx
        xchg al,ah
        push ax
        mov ax,letters
        call view_place
        pop ax
        cmp [es:si],ax
        je .same
        inc bx
.same:
        push ax
        mov ax,planes
        mov es,ax
        pop ax
        mov [es:di],ax
        inc si
        inc si
        add di,80
        loop .line
        sub di,80*16-3
        pop cx
        inc cx
        cmp cl,8
        jne .next
        or bx,bx
        jmp print_verdict

; ---- pictures ----
; The CRTC's registers, the layers' switches and the priorities from CS:SI: pairs of a number and a word until $FF
mode:
        mov dx,$440
        mov al,[cs:si]
        inc si
        cmp al,$FF
        je .set
        out dx,al
        inc dx
        inc dx
        mov ax,[cs:si]
        inc si
        inc si
        out dx,ax
        jmp short mode
.set:
        mov dx,$448
        xor al,al
        out dx,al
        mov dx,$44A
        mov al,[cs:si]
        out dx,al
        mov dx,$448
        mov al,1
        out dx,al
        mov dx,$44A
        mov al,[cs:si+1]
        out dx,al
        mov dx,$FDA0
        mov al,$0F
        out dx,al
        ret
; 640 by 480 at 31 kHz: the second layer has lines of 512 bytes
mode_31:
        db $00,$60,0, $01,$C0,2, $02,0,0, $03,0,0, $04,$1F,3, $05,0,0, $06,4,0, $07,0,0, $08,$19,4
        db $09,$8A,0, $0A,$0A,3, $0B,$8A,0, $0C,$0A,3, $0D,$46,0, $0E,$06,4, $0F,$46,0, $10,$06,4
        db $11,0,0, $12,$8A,0, $13,0,0, $14,$50,0, $15,0,0, $16,$8A,0, $17,0,0, $18,$80,0
        db $1B,0,0, $1C,$3F,$80, $1D,2,0, $FF,$15,$08
; One layer of 256 colours, 1024 bytes to a line
mode_256: db $14,$80,0, $1C,$3F,$80, $FF,$08,$18
; 320 by 240 dots of 32768 colours behind
mode_true: db $14,$50,0, $18,0,1, $1B,0,$11, $1C,$37,$80, $FF,$14,$08
; 640 by 400 at 24 kHz
mode_24:
        db $00,$40,0, $04,$4F,3, $06,8,0, $08,$6F,3, $09,$9C,0, $0A,$1C,3, $0B,$9C,0, $0C,$1C,3
        db $0D,$40,0, $0E,$60,3, $0F,$40,0, $10,$60,3, $12,$9C,0, $16,$9C,0, $18,$80,0, $1B,0,0, $1C,$3F,$80, $1D,3,0, $FF,$15,$28
; The same at 15 kHz, interlaced: every other line is the second field's
mode_15:
        db $00,$74,0, $04,$17,6, $06,6,0, $08,$0C,2, $09,$E7,0, $0A,$E7,5, $0B,$E7,0, $0C,$E7,5
        db $0D,$2A,0, $0E,$BA,1, $0F,$2A,0, $10,$BA,1, $12,$E7,0, $16,$E7,0, $17,$80,0, $18,0,1, $1B,$11,0, $1D,1,0, $FF,$15,$08
; Sprites: 256 by 240 dots of 32768 colours, twice as large
mode_sprites: db $0B,$CA,0, $0C,$CA,2, $16,$CA,0, $18,$80,0, $1B,0,$11, $1C,$37,$80, $FF,$15,$08

pictures:
        mov si,mode_31          ; 256 colours in one layer
        call mode
        mov si,mode_256
        call mode
        xor bx,bx
.palette:
        mov al,bl
        mov dx,$FD90
        out dx,al
        inc dx
        inc dx
        out dx,al               ; blue
        inc dx
        inc dx
        mov cl,3
        shl al,cl
        out dx,al               ; red
        inc dx
        inc dx
        mov al,bl
        and al,$E0
        out dx,al               ; green
        inc bl
        jnz .palette
        mov ax,packed
        call place
        mov cx,8
.page:
        call view
        xor di,di
.word:
        mov ax,di
        mov al,ah
        shr al,1
        shr al,1
        add ax,di
        mov ah,al
        inc ah
        stosw
        or di,di
        jnz .word
        inc dx
        loop .page
        mov ax,20
        call wait_ticks

        mov si,mode_true
        call mode
        mov ax,video
        call place
        add dx,4
        mov cx,4
.true_page:
        call view
        xor di,di
.true_word:
        mov ax,di
        shr ax,1
        mov bl,cl
        and bx,3
        push cx
        mov cl,13
        shl bx,cl
        pop cx
        xor ax,bx
        and ax,$7FFF
        stosw
        or di,di
        jnz .true_word
        inc dx
        loop .true_page
        mov ax,20
        call wait_ticks

        mov ax,video            ; bars of 16 colours in the second layer, squares in the first
        call place
        mov cx,4
.square_page:
        call view
        xor di,di
.square:
        mov ax,di
        and ah,$14
        and al,$08
        or al,ah
        mov ax,0
        jz .paper
        mov ax,$9999
.paper:
        stosw
        or di,di
        jnz .square
        inc dx
        loop .square_page
        mov cx,4
.bar_page:
        call view
        xor di,di
.bar:
        mov ax,di
        and ax,$01FF
        mov bl,20
        div bl
        mov ah,al
        push cx
        mov cl,4
        shl ah,cl
        or al,ah
        mov ah,al
        pop cx
        stosw
        or di,di
        jnz .bar
        inc dx
        loop .bar_page
        mov si,mode_24
        call mode
        xor bx,bx               ; the second layer's palette, of greys
.grey:
        mov dx,$FD90
        mov al,bl
        out dx,al
        mov cl,4
        shl al,cl
        inc dx
        inc dx
        out dx,al
        inc dx
        inc dx
        out dx,al
        inc dx
        inc dx
        not al
        out dx,al
        inc bx
        cmp bl,16
        jne .grey
        mov ax,20
        call wait_ticks
        mov si,mode_15
        call mode
        mov ax,20
        jmp wait_ticks

; The first layer is clear, and its planes are all written
text_layer:
        mov ax,video
        call place
        mov cx,4
.page:
        call view
        push cx
        xor di,di
        xor ax,ax
        mov cx,$8000
        rep stosw
        pop cx
        inc dx
        loop .page
        mov dx,$FF81
        mov al,$0F
        out dx,al
        mov dx,$FF82
        mov al,$67
        out dx,al
        mov dx,$FF83
        xor al,al
        out dx,al
        ret

; Sixteen sprites: eight of 16 colours turned each way, and eight of 32768, half as high or half as wide or both
sprites:
        mov si,sprites_text
        call print
        mov ax,sprites_memory
        call view_place
        mov di,$4000            ; the first pattern: the letter F, large, of two colours
        mov si,.shape
        mov cx,16
.line:
        mov dx,[cs:si]
        inc si
        inc si
        mov bx,8
.pair:
        xor al,al
        shl dx,1
        jnc .off
        mov al,$01
.off:
        shl dx,1
        jnc .off2
        or al,$20
.off2:
        stosb
        dec bx
        jnz .pair
        loop .line
        mov di,$4200            ; the second: a square of every colour, with a hole
        xor bx,bx
.dot:
        mov ax,bx
        mov cl,7
        shl ax,cl
        or al,bl
        and ax,$7FFF
        mov dx,bx
        and dx,$0066
        cmp dx,$0066
        jne .solid
        mov ax,$8000
.solid:
        stosw
        inc bx
        cmp bx,256
        jne .dot
        mov word [es:$2002],$7FFF ; the palette
        mov word [es:$2004],$03E0
        mov di,$1F80            ; and the last 16 in the table
        xor bx,bx
.entry:
        mov ax,bx               ; from left to right, up and down
        mov cl,4
        shl ax,cl
        stosw
        mov ax,bx
        and ax,3
        mov cl,3
        shl ax,cl
        add ax,180
        stosw
        mov ax,bx
        test bl,8
        jnz .true
        mov cl,12               ; turned in its own way, and moved by the offset
        shl ax,cl
        or ax,$8080
        stosw
        mov ax,$8100
        jmp short .stored
.true:
        and ax,3
        mov cl,10
        shl ax,cl
        or ax,$0084
        stosw
        xor ax,ax
        test bl,4
        jz .stored
        mov ax,$4000
.stored:
        stosw
        inc bx
        cmp bl,16
        jne .entry
        mov ax,video            ; both pages have the background in their first two lines
        call place
        add dx,4
        mov cx,4
.background:
        call view
        push cx
        xor di,di
        mov cx,$0200
        mov ax,$0408
        rep stosw
        pop cx
        inc dx
        loop .background
        mov si,mode_sprites
        call mode
        mov si,.registers
        xor cl,cl
.register:
        mov dx,$450
        mov al,cl
        out dx,al
        inc dx
        inc dx
        mov al,[cs:si]
        inc si
        out dx,al
        inc cl
        cmp cl,7
        jne .register
        mov ax,2
        call wait_ticks
        mov dx,$44C             ; busy drawing, and then not
        in al,dx
        mov bl,al
        mov cx,0
.busy:
        in al,dx
        test al,2
        loopnz .busy
        and bl,2
        xor bl,2
        or al,bl
        test al,2
        jmp print_verdict
.registers:
        db $F0,$83,4,0,2,0,0
.shape:
        dw 0,$7FFC,$7FFC,$6000,$6000,$6000,$6000,$7FC0,$7FC0,$6000,$6000,$6000,$6000,$6000,$6000,0

; ---- time ----
timer:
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
        jmp put_char
.read:
        xor al,al
        out $46,al
        in al,$40
        mov ah,al
        in al,$40
        xchg al,ah
        ret

; The clock's digits from the years to the seconds; the weekday is among them
clock:
        mov si,clock_text
        call print
        mov cl,12
.digit:
        mov al,cl
        out $70,al
        mov al,$81
        out $80,al
        mov al,$80
        out $80,al
        mov al,$84
        out $80,al
        in al,$70
        and al,15
        add al,'0'
        call put_char
        mov al,0
        out $80,al
        dec cl
        jns .digit
        mov al,10
        jmp put_char

; ---- the controllers ----
dma:
        mov si,dma_text
        call print
        mov al,3
        out $A1,al
        mov ax,$A55A
        out $A4,ax
        mov al,1
        out $A1,al
        mov ax,$1234
        out $A4,ax
        mov al,3
        out $A1,al
        in ax,$A4
        cmp ax,$A55A
        jmp print_verdict
floppy:
        mov si,floppy_text
        call print
        mov dx,$200
        mov al,$D0
        out dx,al
        mov dx,$202
        mov al,$5A
        out dx,al
        mov dx,$204
        mov al,$A5
        out dx,al
        mov cx,200
.wait:
        in al,dx
        loop .wait
        mov dx,$200
        in al,dx
        call print_byte
        mov al,' '
        call put_char
        mov dx,$208
        in al,dx
        call print_byte
        mov dx,$202
        in al,dx
        mov ah,al
        mov dx,$204
        in al,dx
        cmp ax,$5AA5
        jmp print_verdict
disc:                           ; the CD drive says how it is: four bytes
        mov si,disc_text
        call print
        mov dx,$4C0
        mov al,$C0
        out dx,al
        mov dx,$4C2
        mov al,$A0
        out dx,al
        mov dx,$4C4
        xor al,al
        mov cx,8
.parameter:
        out dx,al
        loop .parameter
        mov ax,20
        call wait_ticks
        mov bx,4
.byte:
        mov dx,$4C0
        in al,dx
        test al,2
        jz .end
        mov dx,$4C2
        in al,dx
        call print_byte
        dec bx
        jnz .byte
.end:
        or bx,bx
        jmp print_verdict
scsi:
        mov si,scsi_text
        call print
        mov dx,$C32
        in al,dx
        call print_byte
        mov al,10
        jmp put_char
serial:
        mov si,serial_text
        call print
        mov dx,$A02
        mov al,$4E
        out dx,al
        mov al,$37
        out dx,al
        mov cx,200
.wait:
        in al,dx
        loop .wait
        mov bl,al
        mov dx,$A00             ; a byte goes on its way
        mov al,'V'
        out dx,al
        out dx,al
        mov dx,$A02
        in al,dx
        mov ah,al
        mov al,bl
        and ax,$0101
        cmp ax,$0001
        jmp print_verdict

; ---- the beeper, an FM voice on each side and samples through the last, and the RF5C68 ----
sounds:
        mov si,sound_text
        call print
        mov al,$B6              ; the timer's third channel
        out $46,al
        mov al,$2C
        out $44,al
        mov al,$01
        out $44,al
        mov al,4
        out $60,al
        mov ax,10
        call wait_ticks
        xor al,al
        out $60,al
        mov dx,$4D8
        mov si,.first
        call fm
        mov ax,10
        call wait_ticks
        mov bx,$0028
        call write_fm
        mov dx,$4DC
        mov si,.second
        call fm
        mov dx,$4D8
        mov bx,$F428
        call write_fm
        mov ax,10
        call wait_ticks
        mov bx,$0428
        call write_fm
        mov bx,$802B
        call write_fm
        mov di,8000
.sample:
        mov bh,$60
        test di,$40
        jz .up
        mov bh,$A0
.up:
        mov bl,$2A
        call write_fm
        dec di
        jnz .sample
        mov bx,$002B
        call write_fm
        in al,dx                ; its timer has come round
        and al,1
        xor al,1
        mov bl,al
; The waves: 64K in sixteen windows
        xor cx,cx
.bank:
        mov dx,$4F7
        mov al,cl
        or al,$80
        out dx,al
        mov ax,waves
        call view_place
        push cx
        xor di,di
        mov ax,cx
        mov cx,$1000
.wave:
        mov ax,di               ; a triangle whose bytes tell the banks apart
        test al,$40
        jz .rise
        not al
.rise:
        and al,$3F
        test al,$01
        jz .even
        pop dx
        push dx
        xor al,dl
.even:
        stosb
        loop .wave
        pop cx
        inc cx
        cmp cl,16
        jne .bank
.verify:
        dec cx
        mov dx,$4F7
        mov al,cl
        or al,$80
        out dx,al
        mov ax,waves
        call view_place
        mov al,[es:$0001]
        dec al
        xor al,cl
        je .right
        mov al,[es:$0001]
        xor al,1
        cmp al,cl
        je .right
        inc bl
.right:
        or cx,cx
        jnz .verify
        mov dx,$4EA
        mov al,$FF
        out dx,al
        mov cl,0                ; two channels, a side each
.channel:
        mov dx,$4F7
        mov al,cl
        or al,$C0
        out dx,al
        mov dx,$4F0
        mov al,$FF
        out dx,al
        inc dx
        mov al,$0F
        or cl,cl
        jz .side
        mov al,$F0
.side:
        out dx,al
        inc dx
        xor al,al
        out dx,al
        inc dx
        mov al,$20              ; and one is higher
        shr al,cl
        out dx,al
        inc dx
        xor al,al
        out dx,al
        inc dx
        out dx,al
        inc dx
        out dx,al
        inc cl
        cmp cl,2
        jne .channel
        mov dx,$4F8
        mov al,$FC
        out dx,al
        mov ax,30
        call wait_ticks
        mov al,$FF
        out dx,al
        mov dx,$4EB             ; it has said that it went from a half bank to the next
        in al,dx
        or al,al
        jnz .told
        inc bl
.told:
        mov dx,$4EA
        xor al,al
        out dx,al
        or bl,bl
        jmp print_verdict
.first:
        db $24,$80,$25,0,$27,$05, $B0,$3C,$B4,$80
        db $30,1,$34,1,$38,2,$3C,1, $40,$20,$44,$20,$48,$10,$4C,8, $50,$1F,$54,$1F,$58,$1F,$5C,$1F
        db $60,8,$64,8,$68,8,$6C,4, $70,0,$74,0,$78,0,$7C,0, $80,$25,$84,$25,$88,$25,$8C,$25
        db $A4,$22,$A0,$69, $28,$F0, $FF
.second:
        db $B0,0,$B4,$40, $B6,$C0
        db $30,1,$34,1,$38,1,$3C,1, $40,$7F,$44,$7F,$48,$7F,$4C,8, $50,$1F,$54,$1F,$58,$1F,$5C,$1F
        db $60,0,$64,0,$68,0,$6C,0, $70,0,$74,0,$78,0,$7C,0, $80,$0F,$84,$0F,$88,$0F,$8C,$0F
        db $A4,$2A,$A0,$69, $FF
; Pairs of register and value from CS:SI until $FF, to the half of the chip at DX; or BL and its value BH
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
.rest:
        mov cx,8
.wait:
        in al,dx
        loop .wait
        ret

; ---- for ever: the keys' codes, and the pads' or the mouse's ports ----
keys:
        mov dx,$600
        mov al,$A1              ; who is there?
        out dx,al
.next:
        mov dx,$602
        in al,dx
        test al,1
        jz .others
        mov dx,$600
        in al,dx
        call print_byte
        mov al,' '
        call put_char
        jmp short .next
.others:
        mov cx,4                ; four halves of the mouse's movement, or a pad four times
        mov di,56
        mov ah,$3F
.half:
        mov dx,$4D6
        mov al,ah
        out dx,al
        xor ah,$30
        mov dx,$4D0
        in al,dx
        call .show
        mov dx,$4D2
        in al,dx
        call .show
        inc di
        loop .half
        mov ax,1
        call wait_ticks
        jmp short .next
.show:                          ; AL at the place DI of the top row
        push ax
        push cx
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
        call draw
        inc di
        ret

; ---- text ----
; The character AL at the byte DI of the planes
draw:
        push ax
        push cx
        push si
        push di
        push ds
        push es
        xor ah,ah
        mov cl,4
        shl ax,cl
        mov si,ax
        mov ax,font
        mov ds,ax
        mov ax,planes
        mov es,ax
        mov cx,16
.line:
        movsb
        add di,79
        loop .line
        pop es
        pop ds
        pop di
        pop si
        pop cx
        pop ax
        ret
put_char:
        call log_char
        push ax
        push bx
        push dx
        push di
        cmp al,10
        je .newline
        push ax
        mov al,[row]
        xor ah,ah
        mov bx,16*80
        mul bx
        add al,[column]
        adc ah,0
        mov di,ax
        pop ax
        call draw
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
        pop di
        pop dx
        pop bx
        pop ax
        ret

        include "../common/text8086.asm"
        include "../common/ram8086.asm"
        include "../common/ticks8086.asm"
title_text: db "VITRINE TESTS THE FM TOWNS ",0
ram_text: db "RAM 960K",0
more_text: db "MEGABYTES ",0
video_text: db "VIDEO MEMORY",0
sprite_text: db "SPRITE MEMORY",0
ways_text: db "WAYS TO WRITE",0
roms_text: db "ROM BANKS",0
cmos_text: db "CMOS RAM",0
kanji_text: db "KANJI",0
timer_text: db "TIMER A FIELD ",0
clock_text: db "CLOCK ",0
dma_text: db "DMA",0
floppy_text: db "FLOPPY ",0
disc_text: db "CD ",0
scsi_text: db "SCSI ",0
serial_text: db "SERIAL",0
sprites_text: db "SPRITES",0
sound_text: db "SOUND",0
done_text: db "DONE",10,0

        org $FFF0
        jmp far $F000:start
        ds 11,$FF
