; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What the 8086 card runs in the place of its ROM: 16K at FC000. Its memory begins with the Z8001's segment 0, where the
; test ROM has left a word at 1F00. The 8086's instructions are written as bytes, for there are only these.
        org $0000
        db $31,$C0              ; xor ax,ax
        db $8E,$D8              ; mov ds,ax
        db $A1,$00,$1F          ; mov ax,[1F00h]
        db $05,$11,$11          ; add ax,1111h
        db $A3,$02,$1F          ; mov [1F02h],ax
        db $C6,$06,$04,$1F,$5A  ; mov byte [1F04h],5Ah, which the Z8001 has at 1F05
        db $BA,$20,$40          ; mov dx,4020h: the system latch
        db $EC                  ; in al,dx
        db $A2,$06,$1F          ; mov [1F06h],al
        db $BA,$FA,$7F          ; mov dx,7FFAh
        db $EF                  ; out dx,ax: the Z8001 goes on
        db $F4                  ; hlt
        db $EB,$FD              ; jmp to the hlt

        org $3FF0               ; where an 8086 starts
        db $EA,$00,$00,$00,$FC  ; jmp FC00:0000
        org $3FFF
        db 0
