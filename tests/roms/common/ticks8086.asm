; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; For any 8086: an interrupt a number of times a second, and what is measured with it. DS is 0. The including file sets
;   ticks      a word of RAM
;   tick_vector  the interrupt's number
; and gives end_tick, which tells the chips that the interrupt is over and may change AX.
start_ticks:
        mov word [ticks],0
        mov word [tick_vector*4],tick
        mov [tick_vector*4+2],cs
        sti
        ret
tick:
        push ax
        inc word [ticks]
        call end_tick
        pop ax
        iret

; Waits for AX interrupts, which a POPF may have turned off.
wait_ticks:
        sti
        push ax
        add ax,[ticks]
.wait:
        cmp ax,[ticks]
        jne .wait
        pop ax
        ret

; Loops between two interrupts, in AX: the processor's speed, with what the display takes of it.
count_loops:
        push bx
        mov ax,1
        call wait_ticks
        xor ax,ax
        mov bx,[ticks]
.loop:
        inc ax
        cmp bx,[ticks]
        je .loop
        pop bx
        ret

; "LOOPS A TICK nnnnn"
show_loops:
        mov si,loops_text
        call print
        call count_loops
        call print_number
        mov al,10
        jmp put_char
loops_text:
        db "LOOPS A TICK ",0
