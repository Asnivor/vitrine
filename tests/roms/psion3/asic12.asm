; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The test ROM of the Psions with ASIC1 and ASIC2: the Series 3 and 3s, the first Pocket Book, the HCs and the MCs. 8K
; that repeat through all of the machine's ROM.
        cpu 8086
tick_vector equ $78
timer_vector equ $7D
keep_awake equ $10
key_columns equ 10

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

        mov ax,$B800            ; an MC has its display's memory here
        mov es,ax
        mov word [es:0],$5AA5
        cmp word [es:0],$5AA5
        je .laptop
        mov byte [columns],20
        mov byte [rows],10
        mov word [line_bytes],32
        mov word [row_bytes],256
        mov word [dots_segment],0
        mov word [dots_start],$400
        mov ax,7*$400
        jmp .display
.laptop:
        xor di,di
        xor ax,ax
        mov cx,$4000
        rep stosw
        mov byte [columns],80
        mov byte [rows],25
        mov word [line_bytes],80
        mov word [row_bytes],640
        mov word [dots_segment],$B800
        mov word [dots_start],0
        mov ax,19*$400
.display:
        out $04,ax
        mov al,$27              ; the display on, all timers fast
        out $02,al
        xor al,al
        out $08,al
        call set_vectors
        mov word [timer_vector*4],timer
        mov [timer_vector*4+2],cs

        mov si,first_text
        call print
        popf
        call print_verdict
        mov dx,$A000
        mov bp,.sized
        jmp size8086
.sized:
        mov [segments],dx
        mov si,more_text
        call print
        mov ax,dx
        call print_word
        call test_rest
        call print_verdict
        out keep_awake,al

        out $0C,al
        mov al,1                ; the ticks
        out $08,al
        sti
        call measure
        call try_guard
        call try_timer
        call try_standby
        call find_disks
        call play
        mov si,done_text
        call print
        mov al,[row]
        mov [top_row],al
        jmp show_keys

; Outside of its bounds nothing can be written, and the processor hears of it.
try_guard:
        mov si,guard_text
        call print
        mov ax,$1000
        mov es,ax
        mov word [es:$20],$1234
        mov ax,$0FFF
        out $16,ax
        xor ax,ax
        out $18,ax
        mov word [nmis],0
        out $14,ax
        mov word [es:$20],$4321
        mov word [$7000],$4321
        in ax,$14
        cmp word [nmis],0
        je .bad
        cmp word [es:$20],$1234
        jne .end
        cmp word [$7000],$4321
.end:
        jmp print_verdict
.bad:
        cmp ax,1
        or ax,1
        jmp print_verdict

; 16000 counts are a 32nd of a second.
try_timer:
        mov si,timer_text
        call print
        mov ax,1
        call wait_ticks
        mov ax,24000
        out $12,ax
        mov ax,1
        call wait_ticks
        in ax,$12
        call print_word
        mov al,10
        jmp put_char

; With the display off and the timer slow, nothing comes until the timer does.
try_standby:
        mov si,standby_text
        call print
        cli
        mov al,$21
        out $08,al
        mov ax,2
        out $12,ax
        out $0C,al
        out $0E,al
        mov word [timers],0
        mov ax,[ticks]
        push ax
        mov al,$02
        out $02,al
        sti
.sleep:
        hlt
        cmp word [timers],0
        je .sleep
        out keep_awake,al
        mov al,$27
        out $02,al
        mov al,1
        out $08,al
        pop ax
        sub ax,[ticks]
        neg ax
        cmp ax,2
        ja .bad
        xor ax,ax
        jmp print_verdict
.bad:
        or ax,ax
        jmp print_verdict
timers equ $6016
timer:
        push ax
        inc word [timers]
        out $0E,al
        pop ax
        iret

; The timer's buzzer, quiet and loud, and three of the tone chip's codes: a note, a pair and nothing.
play:
        mov ax,255
        out $12,ax
        mov al,$10
        call .hold
        mov al,$18
        call .hold
        mov ax,127
        out $12,ax
        mov al,$18
        call .hold
        xor al,al
        call .hold
        mov dx,$200
        mov al,$31
        out dx,al
        mov ax,4
        call wait_ticks
        mov al,$15
        out dx,al
        mov ax,4
        call wait_ticks
        xor al,al
        out dx,al
        ret
.hold:
        out $86,al
        mov ax,4
        jmp wait_ticks

read_column:
        inc al
        out $84,al
        in al,$84
        ret
send_wait:
        push ax
.busy:
        in al,$88
        test al,$10
        jnz .busy
        pop ax
        ret
end_tick:
        out $0C,al
        out keep_awake,al
        ret
end_nmi:
        ret

channels:                       ; four have a bit, the others a number
        db $40,$01,$02,$04,$08,$50,$60,$70
first_text:
        db "ASIC1 0000",0
more_text:
        db "TO ",0
guard_text:
        db "GUARD",0
timer_text:
        db "TIMER ",0
standby_text:
        db "STANDBY",0
done_text:
        db "DONE",10,0
        include "psion.asm"
        org $FFF0
        jmp far $F000:start
