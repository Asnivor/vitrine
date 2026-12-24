; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A test of RAM in steps of 64K for any 8086 or 80186, without a stack or a variable. It leaves the memory cleared.
;   BX  the first segment    DX  the segment after the last, a multiple of 1000h from BX    BP  where to go on
; Goes on with Z set if the memory is good. If not, ES:DI is at the wrong word or just after it, and the memory isn't cleared.
; Changes AX, CX, SI, DI, ES. Every block has a word of its own, so that two blocks which are one are found.
ram8086:
        cld
        mov si,$5A5A
.pattern:
        mov es,bx
.fill:
        mov ax,es
        add ax,si
        xor di,di
        mov cx,$8000
        rep stosw
        mov ax,es
        add ax,$1000
        mov es,ax
        cmp ax,dx
        jne .fill
        mov es,bx
.check:
        mov ax,es
        add ax,si
        xor di,di
        mov cx,$8000
        repe scasw
        jne .wrong
        mov ax,es
        add ax,$1000
        mov es,ax
        cmp ax,dx
        jne .check
        not si
        cmp si,$5A5A
        jne .pattern

        mov es,bx               ; each address line of a block, and then nothing in it
.lines:
        mov word [es:0],0
        mov di,2
.mark:
        mov [es:di],di
        shl di,1
        jnc .mark
        mov di,2
.read:
        cmp [es:di],di
        jne .wrong
        shl di,1
        jnc .read
        cmp word [es:0],0
        jne .wrong
        xor ax,ax
        xor di,di
        mov cx,$8000
        rep stosw
        mov ax,es
        add ax,$1000
        mov es,ax
        cmp ax,dx
        jne .lines
        jmp bp                  ; with Z set by the comparison
.wrong:
        mov ax,es
        cmp ax,dx               ; never the same here
        jmp bp

; How much there is from the address 0 up, 64K at a time: DX is the segment after it, and before, the one after the most
; there can be. Goes on at BP; changes AX, BX, ES. What isn't there mustn't read as what was written to it.
size8086:
        xor bx,bx
.next:
        mov es,bx
        mov word [es:0],$A55A
        mov word [es:2],0       ; so that nothing is left on the bus
        cmp word [es:0],$A55A
        jne .end
        add bx,$1000
        cmp bx,dx
        jne .next
.end:
        mov dx,bx
        jmp bp
