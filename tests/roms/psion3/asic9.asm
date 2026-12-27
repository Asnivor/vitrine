; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The test ROM of the Psions with ASIC9: the Series 3a to 3mx, the second Pocket Book, the Siena and the Workabouts. 8K
; that repeat through all of the machine's ROM. All see the letters as on the largest display, 60 bytes to a line; those
; on the smaller ones' right side are lost, so there is nothing that matters there.
        cpu 8086
tick_vector equ $79
sound_vector equ $78
keep_awake equ $10
key_columns equ 8
control equ $E400               ; the display on, both timers fast and starting again (or else the first)
kind equ $6018                  ; of memory chips: their size's number

        org $E000
start:
        cli
        cld
        out keep_awake,al
        mov bp,.tested
        jmp test_first
.tested:
        mov bx,0
        mov ds,bx
        mov ss,bx
        mov sp,stack
        pushf
        out keep_awake,al
        mov word [log_next],log
        mov byte [columns],26
        mov byte [rows],12
        mov word [line_bytes],60
        mov word [row_bytes],480
        mov word [dots_segment],0
        mov word [dots_start],$400
        mov ax,14*$800+599
        out $04,ax
        mov ax,control
        out $02,ax
        xor ax,ax
        out $08,ax
        out $28,ax
        call set_vectors
        mov word [sound_vector*4],sound
        mov [sound_vector*4+2],cs

        mov si,first_text
        call print
        popf
        call print_verdict
        call count_pages
        out keep_awake,al

        out $0C,ax
        mov al,2                ; the ticks
        out $08,al
        sti
        call measure
        call try_guard
        call try_timers
        call grey
        call find_disks
        call play
        mov si,done_text
        call print
        mov al,[row]
        mov [top_row],al
        jmp show_keys

; How much memory there is with each of the four sizes of chip that ASIC9 can be told of: a word in each of its 128
; pages, the lowest page last, and then how many still have their own.
count_pages:
        mov cx,4
        mov word [kind],0
        mov si,pages_text
        call print
.kind:
        mov al,[kind]
        push cx
        mov cl,3
        shl al,cl
        pop cx
        xor ah,ah
        or ax,control
        out $02,ax
        mov ax,$6000
        mov es,ax
        mov bx,127
.mark:
        mov al,bl
        out $28,al
        mov [es:$FF00],bx
        dec bx
        jns .mark
        xor bx,bx
        xor dx,dx
.look:
        mov al,bl
        out $28,al
        mov word [es:$FF02],$FFFF ; what an empty page would still seem to say
        cmp [es:$FF00],bx
        jne .other
        cmp word [es:$FF02],$FFFF
        jne .other
        inc dx
.other:
        inc bx
        cmp bx,128
        jb .look
        out keep_awake,al
        mov al,' '
        call put_char
        mov ax,dx
        call print_byte
        inc word [kind]
        loop .kind
        mov al,10
        call put_char
        mov ax,control          ; the smallest again
        out $02,ax
        ret

try_guard:
        mov si,guard_text
        call print
        mov ax,$FFFF
        out $08,ax              ; no NMI waiting
        mov al,2
        out $08,al
        mov word [$7000],0
        mov ax,$06FF
        out $16,ax
        xor ax,ax
        out $18,ax
        mov word [nmis],0
        out $14,al
        mov word [$7000],$4321
        mov word [$5000],$4321
        in al,$14
        cmp word [nmis],1
        jne .end
        cmp word [$7000],0
        jne .end
        cmp word [$5000],$4321
.end:
        jmp print_verdict

; 8000 counts are a 64th of a second.
try_timers:
        mov si,timers_text
        call print
        mov ax,1
        call wait_ticks
        mov ax,20000
        out $12,ax
        mov ax,30000
        out $1E,ax
        mov ax,1
        call wait_ticks
        in ax,$12
        push ax
        in ax,$1E
        mov bx,ax
        pop ax
        call print_word
        mov al,' '
        call put_char
        mov ax,bx
        call print_word
        mov al,10
        jmp put_char

; The grey plane, after the black one: bars on the lines under the letters.
grey:
        xor ax,ax
        mov es,ax
        mov di,$400+9600+60*88
        mov cx,30*8
        mov ax,$0FF0
        rep stosw
        ret

; The timer's buzzer, and then a square wave of A-law bytes from the queue.
play:
        mov ax,255
        out $12,ax
        mov ax,$20
        out $2C,ax
        mov ax,4
        call wait_ticks
        mov ax,127
        out $12,ax
        mov ax,4
        call wait_ticks
        xor ax,ax
        out $26,ax              ; the sound chip and its amplifier
        mov ax,$4008
        out $24,ax
        mov ax,$0080
        out $2C,ax
        mov word [phase],0
        out $1C,al
        mov al,3
        out $08,al
        mov ax,control+$800
        out $02,ax
        mov ax,8
        call wait_ticks
        mov ax,control
        out $02,ax
        mov al,2
        out $08,al
        xor ax,ax
        out $24,ax
        out $2C,ax
        ret
phase equ $601A
sound:
        push ax
        out $1C,al
        inc word [phase]
        mov al,[phase]
        and al,8
        mov cl,4
        shl al,cl
        or al,$2A               ; the loudest one way or the other
        out $1A,al
        pop ax
        iret

read_column:
        or al,8
        xor ah,ah
        out $2C,ax
        in ax,$20
        or al,ah                ; a button for an application is in the high byte
        ret
send_wait:
        nop                     ; the chip holds the processor
        ret
end_tick:
        out $0C,al
        out keep_awake,al
        ret
end_nmi:
        push ax
        mov al,$FF
        out $09,al
        pop ax
        ret

channels:
        db $01,$02,$04,$08,$10,$20,$40,$80
first_text:
        db "ASIC9 0000",0
pages_text:
        db "RAM",0
guard_text:
        db "GUARD",0
timers_text:
        db "TIMERS ",0
done_text:
        db "DONE",10,0
        include "psion.asm"
        org $FFF0
        jmp far $F000:start
