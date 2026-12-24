; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The RM Nimbus PC-186's test ROM: 64K at F0000, the even bytes in one chip and the odd ones in the other (--lanes).
; It tests every bank of RAM in both maps, the video memory through its counters, each update of the video array, the 80186's
; timers, DMA and interrupts, the 8031's mailbox, the 6522's timer, the sound chip and the voice chip, and shows each mode.
; After DONE every byte of the keyboard is shown, with the joysticks beside it.
        cpu 8086

; The video array's ports
to_x equ $02
to_y equ $0C
next_y_draw equ $14
next_y equ $04
move_to equ $20
update_mode equ $22
pens equ $24
screen_mode equ $26
video_status equ $28
palette equ $28

wide equ $20
low_screen equ $40
fine equ $10

memory_map equ $80
enables equ $92

; Variables, in the segment 0
variables equ $0400
log_next equ variables
column equ variables+2
row equ variables+4
ticks equ variables+6
voice_ticks equ variables+8
masks equ variables+10
bad_masks equ variables+12
stack_top equ $0600
log equ $0600
dma_from equ $1000
dma_to equ $1400

        org $0000
start:
        cli
        cld
        mov dx,upper_select
        mov ax,$F038            ; the ROM's 64K
        out dx,ax
        mov al,0
        out enables,al
        mov ax,fine|3           ; a border while the memory is tested
        out screen_mode,ax
        mov ax,$3210
        out palette,ax
        mov ax,$7654
        out palette+2,ax
        mov ax,$BA98
        out palette+4,ax
        mov ax,$FEDC
        out palette+6,ax

; Each block of 128K, in the map of small banks and in that of large ones. DS and SS, which are of no use yet, keep a bit for
; each block that is there and one for each that is wrong.
        xor ax,ax
        mov ds,ax
        mov ss,ax
        mov al,$07
small_map:
        out memory_map,al
        xor bx,bx
test_block:
        mov es,bx
        mov ax,ds
        shl ax,1
        mov ds,ax
        mov ax,ss
        shl ax,1
        mov ss,ax
        mov word [es:0],$A55A
        mov word [es:2],0       ; so that nothing is left on the bus
        cmp word [es:0],$A55A
        jne .next
        mov ax,ds
        inc ax
        mov ds,ax
        mov dx,bx
        add dx,$2000
        cmp bx,$E000
        jne .whole
        mov dx,$F000            ; the ROM has the rest
.whole:
        mov bp,.tested
        jmp ram8086
.tested:
        jz .next
        mov ax,ss
        inc ax
        mov ss,ax
.next:
        add bx,$2000
        jnz test_block
        in al,memory_map
        cmp al,$1F
        mov al,$1F
        jne small_map

        mov bx,ds
        mov cx,ss
        xor ax,ax
        mov ds,ax
        mov es,ax
        mov ss,ax
        mov sp,stack_top
        mov [masks],bx
        mov [bad_masks],cx
        mov word [log_next],log

        call set_vectors
        call show_modes
        mov ax,fine
        out screen_mode,ax
        call clear_screen

        mov si,title_text
        call print
        mov si,small_text       ; the blocks from the left are 00000 to E0000
        call print
        mov al,[masks+1]
        mov ah,[bad_masks+1]
        call print_blocks
        mov si,large_text
        call print
        mov al,[masks]
        mov ah,[bad_masks]
        call print_blocks

        mov si,video_text
        call print
        call test_video
        call print_verdict

; How often a loop goes round in a frame: the processor's speed.
        mov si,loops_text
        call print
        call wait_frame
        xor cx,cx
.in_blank:
        inc cx
        in ax,video_status
        test al,4
        jnz .in_blank
.in_picture:
        inc cx
        in ax,video_status
        test al,4
        jz .in_picture
        mov ax,cx
        call print_word
        call new_line

; A hundred in a second.
        mov si,timer_text
        call print
        mov cx,25
        call count_timer
        call print_number
        call new_line

        mov si,dma_text
        call print
        call test_dma
        call print_verdict

        mov si,controller_text
        call print
        call test_controller
        call print_verdict

; The 6522's timer 1, 5,000 of its clocks.
        mov si,via_text
        call print
        mov dx,$0496            ; one time only
        mov al,0
        out dx,al
        mov dx,$0488
        mov al,lo(5000)
        out dx,al
        mov dx,$048A
        mov al,hi(5000)
        out dx,al
        mov dx,$049A            ; the flags
        xor cx,cx
.waiting:
        inc cx
        jz .never
        in al,dx
        test al,$40
        jz .waiting
.never:
        mov ax,cx
        call print_word
        call new_line

        mov si,sound_text
        call print
        call test_sound
        call print_verdict

        mov si,voice_text
        call print
        call play_voice
        mov ax,[voice_ticks]
        call print_number
        call new_line

        call draw_updates
        mov si,done_text
        call print
        jmp show_keys

; ---- the picture ----

; AL has a bit for each block that is there and AH one for each that is wrong.
print_blocks:
        mov cx,8
.block:
        mov bl,'-'
        shl al,1
        jnc .none
        mov bl,'+'
.none:
        shl ah,1
        jnc .good
        mov bl,'X'
.good:
        push ax
        mov al,bl
        call put_char
        pop ax
        loop .block
        or ah,ah                ; the shifts have taken the bits away
        call new_line
        ret

new_line:
        push ax
        mov al,10
        call put_char
        pop ax
        ret

put_char:
        push ax
        push bx
        push cx
        push si
        call log_char
        cmp al,10
        je .new_line
        mov bl,al
        mov ax,[column]
        out to_x,ax
        mov al,10
        mul byte [row]
        add ax,4
        out to_y,ax             ; it goes down before it draws
        mov ax,$0F
        out pens,ax
        mov al,1
        out update_mode,al
        mov al,bl
        sub al,font_first
        cmp al,font_count
        jb .known
        mov al,'!'-font_first   ; a frame
.known:
        cbw
        mov cl,3
        shl ax,cl
        mov si,ax
        mov cx,8
.line:
        mov al,[cs:si+font]
        inc si
        mov ah,0
        out next_y_draw,ax
        loop .line
        inc word [column]
        cmp word [column],80
        jb .end
.new_line:
        mov word [column],0
        inc word [row]
.end:
        pop si
        pop cx
        pop bx
        pop ax
        ret

clear_screen:
        mov al,6
        out update_mode,al
        mov bx,79
.column:
        mov ax,bx
        out to_x,ax
        mov ax,-1
        out to_y,ax
        xor ax,ax
        mov cx,250
.dot:
        out next_y_draw,ax
        loop .dot
        dec bx
        jns .column
        mov word [column],0
        mov word [row],0
        ret

; A word that depends on its place in all 640 by 250, and then its opposite. Z if it came back.
test_video:
        mov al,6
        out update_mode,al
        xor di,di
.pass:
        mov bx,79
.write_column:
        call .at_top
.write:
        add si,$3A17
        mov ax,si
        xor ax,di
        out next_y_draw,ax
        loop .write
        dec bx
        jns .write_column
        mov bx,79
.read_column:
        call .at_top
.read:
        add si,$3A17
        in ax,next_y
        xor ax,di
        cmp ax,si
        loope .read
        jne .end
        dec bx
        jns .read_column
        not di
        or di,di
        jnz .pass
        call redraw
        xor ax,ax               ; good
.end:
        ret
.at_top:                        ; below the text that is there
        mov ax,bx
        out to_x,ax
        mov ax,99
        out to_y,ax
        mov cx,150
        mov ax,bx
        mov si,257
        mul si
        mov si,ax
        ret

; The lower part of the screen blank again.
redraw:
        mov bx,79
.column:
        call test_video.at_top
        xor ax,ax
.dot:
        out next_y_draw,ax
        loop .dot
        dec bx
        jns .column
        ret

; Sixteen colours as bars in 320 and 400 columns, at 250 and 200 rows, four frames each.
show_modes:
        mov al,0
        out screen_mode,al
        mov al,6
        out update_mode,al
        mov bx,99               ; words of four pixels
.column:
        mov ax,bx
        out to_x,ax
        mov ax,-1
        out to_y,ax
        mov ax,bx
        mov cl,6
        div cl                  ; a bar is 24 pixels
        and ax,$0F
        mov dx,$1111
        mul dx
        mov cx,250
.dot:
        out next_y_draw,ax
        loop .dot
        dec bx
        jns .column
        mov si,.modes
.next:
        mov al,[cs:si]
        inc si
        cmp al,$FF
        je .end
        out screen_mode,al
        mov cx,4
        call wait_frames
        jmp short .next
.end:
        ret
.modes:
        db 0,wide|1,low_screen|2,wide|low_screen|4,fine|5,$FF

; What the array does besides whole words: masked words, pixels, exclusive or, and a row moved.
draw_updates:
        mov ax,$0A
        out pens,ax
        mov al,4                ; masked: only the bits that the upper half names
        out update_mode,al
        mov ax,2
        out to_x,ax
        mov ax,199
        out to_y,ax
        mov ax,$3CFF
        mov cx,20
.masked:
        out next_y_draw,ax
        loop .masked
        mov al,3                ; a pixel at a time, down a slope
        out update_mode,al
        mov bx,200
.pixel:
        mov ax,bx
        out to_x,ax
        mov cl,3
        shr ax,cl
        add ax,180
        out to_y,ax
        out next_y_draw,ax
        inc bx
        cmp bx,440
        jb .pixel
        mov al,9                ; text over it, exclusive or
        out update_mode,al
        mov ax,35
        out to_x,ax
        mov ax,205
        out to_y,ax
        mov cx,20
        mov ax,$00F0
.over:
        out next_y_draw,ax
        loop .over
        mov al,5                ; row 210 to row 240, sixteen pixels at a time
        out update_mode,al
        mov ax,240
        out move_to,ax
        mov bx,39
.move:
        mov ax,bx
        out to_x,ax
        mov ax,209
        out to_y,ax
        out next_y_draw,ax
        dec bx
        jns .move
        ret

; ---- time ----

wait_frame:
        push ax
.blank:
        in ax,video_status
        test al,4
        jnz .blank
.picture:
        in ax,video_status
        test al,4
        jz .picture
        pop ax
        ret
wait_frames:
        call wait_frame
        loop wait_frames
        ret

on_voice:
        push ax
        push dx
        inc word [voice_ticks]
        mov al,[voice_ticks]
        mov dx,$E2
        out dx,al               ; the next four bits: the sound chip's port A
        jmp end_of_interrupt

; ---- the other parts ----

; The 8031 has every byte back with its bits turned round.
test_controller:
        mov bl,0
.byte:
        mov al,bl
        out $C0,al
        xor cx,cx
.waiting:
        in al,$C2
        test al,4
        loopz .waiting
        jz .silent
        in al,$C0
        not al
        cmp al,bl
        jne .end
        add bl,$33
        jnc .byte
        xor ax,ax
.end:
        ret
.silent:
        or al,1
        ret

; Every register keeps what is written, and then a tone on each channel, noise and a fading one. Z if the registers did.
sound:                          ; AH to the register AL
        out $E0,al
        xchg al,ah
        out $E2,al
        xchg al,ah
        ret
test_sound:
        mov ax,$5500
        call sound
        mov ax,$0A01
        call sound
        mov al,0
        out $E0,al
        in al,$E0
        cmp al,$55
        jne .end
        mov al,1
        out $E0,al
        in al,$E0
        cmp al,$0A
        jne .end
        mov si,.tones
.next:
        mov cx,8
        call wait_frames
.write:
        mov ax,[cs:si]
        add si,2
        cmp al,$FF
        je .next
        cmp al,$FE
        je .good
        call sound
        jmp short .write
.good:
        xor ax,ax
.end:
        ret
.tones:                         ; the register in the low half; FF waits, FE ends
        dw $FE00,$0001,$0F08,$3E07,$00FF
        dw $0008,$7F02,$0003,$0F09,$3D07,$00FF
        dw $0009,$4004,$0005,$0F0A,$3B07,$00FF
        dw $1006,$1F07,$00FF
        dw $000B,$100C,$090D,$100A,$3B07,$00FF
        dw $000A,$FF07,$00FE

; The voice chip asks for its data through INT0, whose vectors the board gives.
play_voice:
        mov word [$84*4],on_voice
        mov al,$0F              ; port B: 4 bits at 8 kHz
        out $E0,al
        out $B0,al
        mov al,7
        out $E2,al
        mov al,$0E
        out $E0,al
        mov dx,int0_priority
        mov ax,$0020            ; the vector comes from outside
        out dx,ax
        mov dx,interrupt_mask
        mov ax,$00ED
        out dx,ax
        call wait_frame
        mov al,4
        out enables,al
        sti
        mov cx,10
        call wait_frames
        cli
        mov al,0
        out enables,al
        ret

; ---- the keyboard ----
show_keys:
        mov si,.serial
        mov cx,8
.set:
        mov al,[cs:si]
        inc si
        out $F4,al
        loop .set
.again:
        in al,$F4
        test al,1
        jz .none
        in al,$F0
        call print_byte
.none:
        mov al,0                ; the first joystick, and then the second with the mouse's buttons
        out $A0,al
        in al,$A0
        mov bl,al
        out $A2,al
        in al,$A4
        shl al,1
        xor al,bl
        and al,$0F
        or al,fine
        out screen_mode,al      ; as the border's colour
        jmp short .again
.serial:                        ; eight bits, one stop bit, 16 clocks a bit, both ways on, no interrupts
        db 4,$44,3,$C1,5,$68,1,0

title_text:
        db "VITRINE NIMBUS TEST",10,0
small_text:
        db "SMALL BANKS ",0
large_text:
        db "LARGE BANKS ",0
video_text:
        db "VIDEO MEMORY",0
loops_text:
        db "LOOPS A FRAME ",0
timer_text:
        db "TIMER IN 25 FRAMES ",0
dma_text:
        db "DMA",0
controller_text:
        db "8031 MAILBOX",0
via_text:
        db "PRINTER PORT TIMER ",0
sound_text:
        db "SOUND CHIP",0
voice_text:
        db "VOICE CHIP IN 10 FRAMES ",0
done_text:
        db "DONE",10,0

        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/i80186.asm"
        include "../common/font.asm"

        org $FFF0               ; where an 80186 starts
        jmp far $F000:start
