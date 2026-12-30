; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Sega AI Computer: 64K at F0000. It tests the RAM and the V9938's, draws in each of the V9938's modes
; with its own commands, sounds the SN76489A, says two things of ours (speech.asm), and shows the pad and the panel.
        cpu 8086

vdp_data equ $00                ; and its registers, palette and indirect port
vdp equ $01
vdp_palette equ $02
vdp_indirect equ $03
pad equ $04
panel equ $05
ppi_control equ $07
tape_control equ $09
speech_mode equ $0B
sound_port equ $0C
speech equ $14
interrupts equ $16
panel_axis equ $1C
panel_ask equ $1D
panel_place equ $1E
tick_vector equ $F8             ; the V9938's

variables equ $0400
log_next equ variables
place equ variables+2           ; on the screen
ticks equ variables+4
shown equ variables+6           ; whether it is text at all
stack_top equ $0600
log equ $0600
keys_row equ 13

        org $0000
start:
        cli
        cld
        xor bx,bx
        mov dx,$2000
        mov bp,.tested
        jmp ram8086
.tested:
        mov ax,0
        mov ds,ax
        mov ss,ax
        mov sp,stack_top
        mov word [log_next],log
        mov byte [shown],0
        mov si,title
        call print
        mov si,ram_text
        call print
        call print_verdict
        mov al,$92              ; the pad and the lines in, the tape's motor out, which is still
        out ppi_control,al
        mov al,0
        out ppi_control-1,al

        mov si,registers
        call set_registers
        mov al,0
        out panel_axis,al
        mov al,1
        out interrupts,al
        call start_ticks
        call test_vram
        mov si,vram_text
        call print
        call print_verdict
        call set_colours
        call show_modes
        mov si,drawing_text
        call print
        call print_verdict
        call text_screen

        call show_loops
        in al,tape_control      ; the 8251, which has nothing to send
        mov ah,al
        mov al,$4E
        out tape_control,al
        mov al,$01
        out tape_control,al
        in al,tape_control
        and al,$05
        cmp al,$05
        mov si,serial_text
        call print
        call print_verdict
        mov si,sound_text
        call print
        call play_tones
        mov si,done_text
        call print
        mov si,speech_text
        call print
        mov al,0
        call say
        mov al,0                ; the ROM's other half
        out speech_mode,al
        mov al,0
        call say
        mov si,ready_text
        call print

; ---- the pad, the grey button and the panel ----
        mov bx,[log_next]
        mov cx,$FFFF
.keys:
        mov al,1
        out panel_ask,al
        in al,panel
        mov dl,al
        mov al,0
        out panel_ask,al
        in al,pad
        mov dh,al
        mov al,0
        out panel_axis,al
        in al,panel_place
        mov ah,al
        mov al,1
        out panel_axis,al
        in al,panel_place
        cmp dx,cx
        jne .show
        cmp ax,di
        je .keys
.show:
        mov cx,dx
        mov di,ax
        mov [log_next],bx
        mov word [place],keys_row*40
        mov si,pad_text
        call print
        mov ax,dx
        call print_word
        mov si,panel_text
        call print
        mov ax,di
        call print_word
        jmp short .keys

; Says AL, and shows how many ticks it takes.
say:
        out speech,al
        mov cx,[ticks]
.wait:
        mov ax,[ticks]
        sub ax,cx
        cmp ax,200
        je .end
        in al,pad
        test al,$40
        jz .wait
        mov ax,[ticks]
        sub ax,cx
        cmp ax,2
        jb .wait
.end:
        call print_byte
        mov al,' '
        jmp put_char

end_tick:                       ; reading the status is the answer
        in al,vdp
        ret

; ---- the V9938 ----
; Its register AH gets AL.
set_register:
        pushf
        cli
        out vdp,al
        xchg al,ah
        or al,$80
        out vdp,al
        xchg al,ah
        popf
        ret
; Pairs at CS:SI, up to FF.
set_registers:
        mov ax,[cs:si]
        add si,2
        cmp al,$FF
        je .end
        xchg al,ah
        call set_register
        jmp short set_registers
.end:
        ret
; The address DI to write from, or to read from.
write_at:
        push cx
        mov cl,$40
        jmp short read_at.set
read_at:
        push cx
        mov cl,0
.set:
        push ax
        mov ax,di
        rol ah,1
        rol ah,1
        and ah,3
        mov al,ah
        mov ah,14
        call set_register
        mov ax,di
        and ah,$3F
        or ah,cl
        pushf
        cli
        out vdp,al
        mov al,ah
        out vdp,al
        popf
        pop ax
        pop cx
        ret

; All 64K, twice; Z is set if it is good.
test_vram:
        mov bh,$A5
.pass:
        mov bl,bh
        xor di,di
.fill:
        call write_at
        mov cx,$4000
.write:
        mov al,bl
        out vdp_data,al
        add bl,$1D
        adc bl,0
        loop .write
        add di,cx
        add di,$4000
        jnz .fill
        mov bl,bh
.check:
        call read_at
        mov cx,$4000
.read:
        in al,vdp_data
        cmp al,bl
        jne .end
        add bl,$1D
        adc bl,0
        loop .read
        add di,$4000
        jnz .check
        not bh
        cmp bh,$A5
        jne .pass
.end:
        ret

set_colours:
        mov ax,$1000
        call set_register
        mov si,colours
        mov cx,32
.next:
        mov al,[cs:si]
        inc si
        out vdp_palette,al
        loop .next
        ret

; Each mode for a third of a second: sixteen boxes and a line in those that have commands, and then the older ones on what is
; there. Z is set if a point has the colour that was drawn.
show_modes:
        mov si,modes
        xor dx,dx
.mode:
        cmp byte [cs:si],$FF
        je .end
        call set_registers
        mov al,[cs:si]          ; the boxes' step
        inc si
        or al,al
        jz .wait
        call draw
.wait:
        mov ax,20
        call wait_ticks
        jmp short .mode
.end:
        or dx,dx
        ret

draw:
        push si
        mov cl,al
        xor bx,bx
.box:
        call wait_command
        mov ax,$1124            ; the commands' registers one after another, from 36
        call set_register
        mov al,bl
        mul cl
        call .word
        mov al,bl
        mov ah,8
        mul ah
        call .word
        mov ax,120
        call .word
        mov ax,72
        call .word
        mov al,bl
        mov ah,$11
        mul ah
        out vdp_indirect,al
        mov al,0
        out vdp_indirect,al
        mov al,$C0              ; a box of whole bytes
        out vdp_indirect,al
        inc bx
        cmp bx,16
        jne .box
        call wait_command
        mov ax,$1124
        call set_register
        mov si,line_command
        mov bx,11
.line:
        mov al,[cs:si]
        inc si
        out vdp_indirect,al
        dec bx
        jnz .line
        call wait_command
        mov ax,$1120            ; is (0, 0) black?
        call set_register
        mov al,0
        out vdp_indirect,al
        out vdp_indirect,al
        out vdp_indirect,al
        out vdp_indirect,al
        mov ax,$2E40
        call set_register
        call wait_command
        mov ax,$0F07
        call status
        or al,al
        jz .good
        inc dx
.good:
        pop si
        ret
.word:
        out vdp_indirect,al
        mov al,ah
        out vdp_indirect,al
        ret

wait_command:
        mov ax,$0F02
        call status
        test al,1
        jnz wait_command
        ret
; The status register that AX chooses, in AL; the interrupt wants register 0.
status:
        pushf
        cli
        call set_register
        in al,vdp
        push ax
        mov ax,$0F00
        call set_register
        pop ax
        popf
        ret

; ---- the text: 40 by 24 ----
; Sets it up, with all that has been printed so far.
text_screen:
        mov si,text_registers
        call set_registers
        xor di,di
        call write_at
        mov cx,$0900
        mov al,' '
.clear:
        out vdp_data,al
        loop .clear
        mov di,$0800+32*8
        call write_at
        mov si,font
        mov cx,64*8
.letters:
        mov al,[cs:si]
        inc si
        out vdp_data,al
        loop .letters
        mov word [place],0
        mov byte [shown],1
        mov si,log
.again:
        cmp si,[log_next]
        je .end
        mov al,[si]
        inc si
        call show_char
        jmp short .again
.end:
        ret

put_char:
        call log_char
        cmp byte [shown],0
        jne show_char
        ret
show_char:
        push ax
        push dx
        push di
        cmp al,10
        je .newline
        mov di,[place]
        call write_at
        out vdp_data,al
        inc word [place]
        jmp short .end
.newline:
        mov ax,[place]
        mov dl,40
        div dl
        inc al
        mul dl
        mov [place],ax
.end:
        pop di
        pop dx
        pop ax
        ret

        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/ticks8086.asm"
        include "../common/sn76489_8086.asm"
        include "../common/font.asm"

registers:                      ; a register and its value; the picture off, and the interrupt on
        db 0,0, 1,$30, 8,$08, 9,$00, 15,0, 7,$01, 18,0, 23,0, 25,0, 45,0, $FF,$FF
text_registers:
        db 0,0, 1,$70, 2,0, 4,1, 7,$F4, 9,0, $FF,$FF
modes:                          ; each a list, and the boxes' step to the right: 4, 5, 6, 7 with 212 lines and interlaced
        db 0,$06, 1,$62, 2,$1F, 5,$EF, 11,1, 6,$1F, $FF,$FF, 8
        db 0,$08, $FF,$FF, 16
        db 0,$0A, $FF,$FF, 16
        db 0,$0E, $FF,$FF, 8
        db 9,$88, $FF,$FF, 0
        db 9,$00, 0,$04, 2,2, 3,$FF, 10,0, 4,3, $FF,$FF, 0
        db 0,$02, $FF,$FF, 0
        db 0,$00, $FF,$FF, 0
        db 1,$6A, $FF,$FF, 0
        db 0,$04, 1,$70, $FF,$FF, 0
        db $FF
line_command: db 10,0, 150,0, 200,0, 50,0, $FF, 0, $70
colours: db $00,0, $11,1, $07,0, $70,0, $04,0, $00,7, $07,7, $70,7, $33,3, $77,0, $40,0, $44,0, $00,4, $04,4, $40,4, $77,7

title:  db "VITRINE TESTS THE SEGA AI COMPUTER",10,10,0
ram_text: db "RAM 128K",0
vram_text: db "VIDEO RAM",0
drawing_text: db "DRAWING",0
serial_text: db "SERIAL",0
sound_text: db "SOUND",0
done_text: db " DONE",10,0
speech_text: db "SPEECH ",0
ready_text: db 10,"READY",10,0
pad_text: db "PAD ",0
panel_text: db " PANEL ",0

        org $FFF0
        jmp far $F000:start
