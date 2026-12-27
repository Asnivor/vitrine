; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What the test ROMs of both kinds of Psion Series 3 share: letters on a display whose leftmost dot is a byte's lowest
; bit, the memory's test, the serial bus and the keys. The including file sets
;   tick_vector, tick_line_port, timer_port, keep_awake
; and gives read_column (column AL's keys in AL), send_wait (until the serial bus is free) and end_tick.
column equ $6000
row equ $6001
top_row equ $6002
ticks equ $6004
log_next equ $6006
columns equ $6008
rows equ $6009
row_bytes equ $600A             ; of a line of letters
line_bytes equ $600C
dots_segment equ $600E
dots_start equ $6010
nmis equ $6012
segments equ $6014              ; the segment after the last memory
keys_seen equ $6020             ; what each column had last
log equ $6100
stack equ $5FF0
serial_data equ $8A
serial_control equ $8C
serial_select equ $8E

put_char:
        call log_char
        push ax
        push bx
        push cx
        push dx
        push di
        push es
        cmp al,10
        je .newline
        xor ah,ah
        sub al,font_first
        mov cl,3
        shl ax,cl
        add ax,font
        mov bx,ax
        mov al,[row]
        xor ah,ah
        mul word [row_bytes]
        mov di,ax
        mov al,[column]
        xor ah,ah
        add di,ax
        add di,[dots_start]
        mov es,[dots_segment]
        mov cx,8
.line:
        mov al,[cs:bx]
        inc bx
        mov dx,8                ; turned round
.bit:
        shl al,1
        rcr ah,1
        dec dx
        jnz .bit
        mov [es:di],ah
        add di,[line_bytes]
        loop .line
        inc byte [column]
        mov al,[column]
        cmp al,[columns]
        jb .end
.newline:
        mov byte [column],0
        inc byte [row]
        mov al,[row]
        cmp al,[rows]
        jb .end
        mov al,[top_row]
        mov [row],al
.end:
        pop es
        pop di
        pop dx
        pop cx
        pop bx
        pop ax
        ret

; The first 64K without a stack, then BP. Z is set if they are good.
test_first:
        xor bx,bx
        mov dx,$1000
        jmp ram8086

; The other 64Ks, one at a time, for the watchdog wants to be told within three quarters of a second that all is well.
; Z is set if they are good.
test_rest:
        mov bx,$1000
.next:
        cmp bx,[segments]
        je .end
        out keep_awake,al
        mov dx,bx
        add dx,$1000
        push bx
        mov bp,.back
        jmp ram8086
.back:
        pop bx
        jnz .end
        add bx,$1000
        jmp .next
.end:
        ret

; The non-maskable interrupt: counted.
nmi:
        inc word [nmis]
        call end_nmi
        iret

set_vectors:
        mov word [ticks],0
        mov word [nmis],0
        mov word [tick_vector*4],tick
        mov [tick_vector*4+2],cs
        mov word [2*4],nmi
        mov [2*4+2],cs
        ret

; Loops between two ticks: the processor's speed.
measure:
        mov si,speed_text
        call print
        mov ax,1
        call wait_ticks
        xor bx,bx
        mov ax,[ticks]
.count:
        inc bx
        cmp ax,[ticks]
        je .count
        mov ax,bx
        call print_word
        mov al,10
        jmp put_char

; ---- the serial bus ----
send_control:                   ; AL
        call send_wait
        out serial_control,al
        jmp send_wait
send_data:
        call send_wait
        out serial_data,al
        jmp send_wait
receive:                        ; to AL
        call send_wait
        in al,serial_data
        ret

; Which channels have a disk, and what it is. One of RAM is written to and read back.
find_disks:
        mov cx,8
        xor bx,bx
.next:
        mov al,[cs:channels+bx]
        out serial_select,al
        mov al,$42              ; what are you?
        call send_control
        call receive
        or al,al
        jz .none
        push ax
        mov si,disk_text
        call print
        mov al,bl
        call print_byte
        mov al,' '
        call put_char
        pop ax
        call print_byte
        call try_disk
        call print_verdict
.none:
        inc bx
        loop .next
        ret

try_disk:
        push cx
        call set_address
        mov al,$90              ; bytes to it
        call send_control
        mov cx,64
        mov al,$A7
.write:
        call send_data
        add al,$1D
        loop .write
        call set_address
        mov al,$D0              ; and from it
        call send_control
        mov cx,64
        mov ah,$A7
.read:
        call receive
        cmp al,ah
        jne .end
        add ah,$1D
        loop .read
        xor ax,ax
.end:
        pop cx
        ret
set_address:                    ; 1200h, by a counter for its low byte
        mov al,$82
        call send_control
        xor al,al
        call send_data
        mov al,$93
        call send_control
        mov al,$12
        call send_data
        xor al,al
        jmp send_data

; ---- the keys ----
; For ever: a column's number and its contacts, whenever they change to something.
show_keys:
        mov ax,1
        call wait_ticks
        out keep_awake,al
        xor bx,bx
.next:
        mov al,bl
        call read_column
        cmp al,[keys_seen+bx]
        je .same
        mov [keys_seen+bx],al
        or al,al
        jz .same
        push ax
        mov al,bl
        add al,'0'
        call put_char
        pop ax
        call print_byte
        mov al,' '
        call put_char
.same:
        inc bx
        cmp bx,key_columns
        jb .next
        jmp show_keys

speed_text:
        db "SPEED ",0
disk_text:
        db "DISK ",0
        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/ticks8086.asm"
        include "../common/font.asm"
