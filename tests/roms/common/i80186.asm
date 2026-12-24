; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The 80186's own parts: their ports, and a test of the timers, the DMA and the interrupts. DS and ES are 0.
; The machine's part gives
;   wait_frames     waits for CX frames and keeps the other registers
;   ticks           a word of RAM
;   stack_top       where the stack begins
;   dma_from, dma_to    512 bytes each, below 64K
peripherals equ $FF00
end_interrupt equ peripherals+$22
interrupt_mask equ peripherals+$28
timer_priority equ peripherals+$32
int0_priority equ peripherals+$38
int1_priority equ peripherals+$3A
int2_priority equ peripherals+$3C
int3_priority equ peripherals+$3E
timer0 equ peripherals+$50      ; the count, two limits and the mode
timer1 equ peripherals+$58
timer2 equ peripherals+$60
upper_select equ peripherals+$A0
lower_select equ peripherals+$A2
port_select equ peripherals+$A4
middle_select equ peripherals+$A6
select_mode equ peripherals+$A8
dma0 equ peripherals+$C0

; Every interrupt that nobody is there for goes to `stray`.
set_vectors:
        push ax
        push cx
        push di
        xor di,di
        mov cx,256
.vector:
        mov ax,stray
        stosw
        mov ax,cs
        stosw
        loop .vector
        pop di
        pop cx
        pop ax
        ret

stray:
        cli
        mov sp,stack_top
        mov si,stray_text
        call print
.stop:
        jmp short .stop
stray_text:
        db 10,"STRAY INTERRUPT FAULT",10,0

; Timer 2 counts 2,000 of the quarter clocks, and timer 0 ten of those, and then interrupts. AX is how often in CX frames.
; The other interrupts are off afterwards.
count_timer:
        push dx
        mov word [ticks],0
        mov word [$08*4],on_timer
        mov dx,timer_priority
        mov ax,0
        out dx,ax
        mov dx,interrupt_mask
        mov ax,$00FC            ; the timers alone
        out dx,ax
        mov dx,timer2+2
        mov ax,2000
        out dx,ax
        mov dx,timer0+2
        mov ax,10
        out dx,ax
        mov dx,timer0+6
        mov ax,$E009
        out dx,ax
        push cx
        mov cx,1
        call wait_frames
        pop cx
        mov dx,timer2+6
        mov ax,$C001
        out dx,ax
        sti
        call wait_frames
        cli
        mov dx,timer0+6
        mov ax,$4000            ; off again
        out dx,ax
        mov dx,timer2+6
        out dx,ax
        mov dx,interrupt_mask
        mov ax,$00FD
        out dx,ax
        mov ax,[ticks]
        pop dx
        ret

on_timer:
        push ax
        push dx
        inc word [ticks]
; The end of any interrupt handler that began with those two pushes.
end_of_interrupt:
        mov dx,end_interrupt
        mov ax,$8000
        out dx,ax
        pop dx
        pop ax
        iret

; 256 words by the first DMA channel, both addresses counting up and at once. Z if they are the same afterwards.
test_dma:
        mov di,dma_from
        mov ax,$1D2E
        mov cx,256
.fill:
        stosw
        add ax,$0B3D
        loop .fill
        mov si,.setting
        mov dx,dma0
        mov cx,6
.set:
        mov ax,[cs:si]
        add si,2
        out dx,ax
        add dx,2
        loop .set
        mov cx,2000
.moving:
        nop
        loop .moving
        mov si,dma_from
        mov di,dma_to
        mov cx,256
        repe cmpsw
        ret
.setting:
        dw dma_from,0,dma_to,0,256,$B607
