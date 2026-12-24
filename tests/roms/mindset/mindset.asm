; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Mindset's test ROM: 32K at F8000, the even bytes in one chip and the odd ones in the other (--lanes). The three
; controllers have programs of ours too: system.asm, sound.asm (for both channels) and keyboard.asm.
; It tests RAM and video memory, the 80186's timers, DMA and interrupts, the coprocessor's fills and copies, the
; controllers' mailboxes, the record of accesses to a PC's ports and the disk controller, plays both sound channels, and
; shows each picture mode. After DONE each change of a line of the keyboard is shown: the line and its closed contacts. The
; border changes colour in the middle of the picture, at the raster's interrupt.
        cpu 8086

; Ports
notes equ $8040                 ; accesses to a PC's ports, and the end of their interrupt
notes_end equ $8048
disk_control equ $8050
disk_interrupt equ $805C
disk_status equ $8060
disk_data equ $8062
module equ $8080
system equ $8280
sound equ $82A0
coprocessor equ $8300
picture_data equ $8320
picture_control equ $8322
requests equ $FF2E              ; the interrupt pins as they are now
blanking equ $20
raster equ $40

; The picture's control register
large equ $0100                 ; 320 pixels across, not 640
halved equ $0200                ; half as many bits a pixel
quartered equ $0400
rows_400 equ $0800
as_pc equ $2000
second_bank equ $4000
text_mode equ halved
to_position equ 0               ; what picture_data is
to_border equ 1
to_raster equ 2
to_palette equ 4
status_shown equ $50

; In the video memory's segment
video equ $B800
orders equ $7D74

variables equ $0400
log_next equ variables
column equ variables+2
row equ variables+4
ticks equ variables+6
stack_top equ $0600
log equ $0600
dma_from equ $2000
dma_to equ $2400
copied equ $2800

        org $0000
start:
        cli
        cld
        mov dx,upper_select     ; the ROM's 32K
        mov ax,$F838
        out dx,ax

        xor bx,bx
        mov dx,$4000
        mov bp,.tested
        jmp ram8086
.tested:
        mov bx,es
        mov ax,0
        mov ds,ax
        mov es,ax
        mov ss,ax
        mov sp,stack_top
        mov word [log_next],log
        pushf
        call set_vectors
        call set_palette
        call show_modes
        call clear_screen
        mov dx,picture_control
        mov ax,text_mode
        out dx,ax

        mov si,title_text
        call print
        mov si,ram_text
        call print
        popf
        call print_verdict

        mov si,video_text
        call print
        call test_video
        call print_verdict

        mov si,loops_text
        call print
        mov cx,1
        call wait_frames
        mov dx,requests
        xor cx,cx
.in_blank:
        inc cx
        in ax,dx
        test al,blanking
        jnz .in_blank
.in_picture:
        inc cx
        in ax,dx
        test al,blanking
        jz .in_picture
        mov ax,cx
        call print_word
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

        mov si,coprocessor_text
        call print
        call test_coprocessor
        call print_verdict

        mov si,system_text
        call print
        call drain
        mov dx,system
        call test_mailbox
        call print_verdict

        mov si,ports_text
        call print
        call test_notes
        call print_verdict

        mov si,disk_text
        call print
        call test_disk
        call new_line

        mov si,sound_text
        call print
        mov dx,sound
        call test_mailbox
        call print_verdict
        mov dx,sound
        mov bl,2
        call play

; The first slot tells what it holds while the system controller's port 2 has bit 6 clear.
        mov si,module_text
        call print
        mov al,$BF
        mov dx,system+2
        call send
        mov cx,1
        call wait_frames
        mov dx,module
        in al,dx
        push ax
        call print_byte
        mov al,$FF
        mov dx,system+2
        call send
        mov cx,1
        call wait_frames
        pop ax
        cmp al,$13
        jne .no_module
        mov dx,module
        call test_mailbox
        call print_verdict
        mov dx,module
        mov bl,3
        call play
        jmp short .done
.no_module:
        call new_line
.done:
        mov si,done_text
        call print
        jmp show_keys

; ---- the picture ----

; What the picture's register is, with the mode as it is: AL; the value: BX.
set_picture:
        push ax
        push dx
        mov dx,picture_control
        and ax,7
        or ax,text_mode|status_shown
        out dx,ax
        mov dx,picture_data
        mov ax,bx
        out dx,ax
        pop dx
        pop ax
        ret

; Sixteen colours, three bits a gun, red in the lowest, and a word's bytes the other way round.
set_palette:
        mov bx,$0000
        mov al,to_border
        call set_picture
        mov si,.colours
        mov cx,16
.next:
        mov dx,picture_data     ; the display says when it can be done
        in ax,dx
        test al,$80
        jz .next
        mov bx,[cs:si]
        add si,2
        mov al,to_palette
        call set_picture
        loop .next
        mov al,to_position
        mov bx,$7700            ; in the middle
        call set_picture
        mov al,to_raster
        mov bx,$8080
        jmp set_picture
.colours:
        dwbe $000,$140,$028,$168,$1FF,$145,$02D,$092
        dwbe $124,$1C0,$038,$1F8,$007,$1C7,$03F,$0DB

show_modes:
        mov ax,video
        mov es,ax
        xor di,di
.fill:
        mov ax,di
        mov cl,3
        shr ax,cl
        xor ax,di
        stosw
        cmp di,orders-$74
        jb .fill
        xor ax,ax
        mov es,ax
        mov si,.modes
.next:
        mov ax,[cs:si]
        add si,2
        cmp ax,$FFFF
        je .end
        mov dx,picture_control
        out dx,ax
        mov cx,4
        call wait_frames
        jmp short .next
.end:
        ret
.modes:
        dw 0,large,rows_400,large|halved,as_pc,as_pc|large,second_bank|large|halved,$FFFF

clear_screen:
        push es
        mov ax,video
        mov es,ax
        xor di,di
        xor ax,ax
        mov cx,$4000
        rep stosw
        pop es
        mov word [column],0
        mov word [row],0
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
        push es
        call log_char
        cmp al,10
        je .new_line
        mov bl,al
        mov ax,720              ; nine lines of 80 bytes
        push dx
        mul word [row]
        pop dx
        add ax,[column]
        xchg ax,bx
        sub al,font_first
        cmp al,font_count
        jb .known
        mov al,'!'-font_first   ; a frame
.known:
        cbw
        mov cl,3
        shl ax,cl
        mov si,ax
        mov ax,video
        mov es,ax
        mov cx,8
.line:
        mov al,[cs:si+font]
        inc si
        mov [es:bx],al
        add bx,80
        loop .line
        inc word [column]
        cmp word [column],80
        jb .end
.new_line:
        mov word [column],0
        inc word [row]
.end:
        pop es
        pop si
        pop cx
        pop bx
        pop ax
        ret

; Each word from below the first hundred lines to the coprocessor's orders holds its own address, and then the opposite.
test_video:
        push es
        mov ax,video
        mov es,ax
        mov bx,0
.pass:
        mov di,8000
.write:
        mov ax,di
        xor ax,bx
        stosw
        cmp di,orders
        jb .write
        mov di,8000
.read:
        mov ax,di
        xor ax,bx
        scasw
        jne .end
        cmp di,orders
        jb .read
        not bx
        or bx,bx
        jnz .pass
        mov di,8000
        mov cx,(orders-8000)/2
        xor ax,ax
        rep stosw
        xor ax,ax
.end:
        pop es
        ret

; ---- time ----

; Waits for CX vertical blanks. The controller's own bits show the pins, whatever it lets through.
wait_frames:
        push ax
        push dx
        mov dx,requests
.high:
        in ax,dx
        test al,blanking
        jnz .high
.low:
        in ax,dx
        test al,blanking
        jz .low
        loop .high
        pop dx
        pop ax
        ret

; ---- the coprocessor ----

; Does the order at CS:SI and waits until it says that it is done.
draw:
        push es
        push ax
        push dx
        mov ax,video
        mov es,ax
        mov byte [es:orders+1],0
        mov word [es:orders+2],$0101
        mov ax,si
        xchg al,ah
        mov [es:orders+4],ax
        mov ax,cs
        xchg al,ah
        mov [es:orders+6],ax
        mov dx,coprocessor
        mov al,0
        out dx,al
.waiting:
        test byte [es:orders+1],7
        jz .waiting
        pop dx
        pop ax
        pop es
        ret

test_coprocessor:
        mov si,.orders
.next:
        cmp word [cs:si],$FFFF
        je .drawn
        call draw
        add si,26
        jmp short .next
.drawn:
        mov si,font             ; 64 bytes of the letters are in RAM now
        mov di,copied
        mov cx,64
.compare:
        mov al,[cs:si]
        inc si
        scasb
        loope .compare
        ret
; Each: mode, source and the top bit of its first pixel, destination and its, width and height in bits and lines, how far to
; the next line of both, the source's mask, both segments, the destination's mask. The words' high bytes come first.
; The coprocessor sees whole words only, so all of this and the letters are at even addresses.
        align 2
.orders:
        dwbe $4000,font+$0,15,copied,15,512,1,0,0,$FFFF,$F800,0,$FFFF           ; whole words, to RAM
        dwbe $0200,.dots,15,186*80,15,80*12,1,0,0,$FFFF,$F800,video,$FFFF       ; filled
        dwbe $0100,font+$88,15,184*80+4,12,64,16,8,80,$FFFF,$F800,video,$FFFF   ; shifted
        dwbe $010C,font+$88,15,184*80+16,5,64,16,8,80,$FFFF,$F800,video,$FFFF   ; exclusive or
        dwbe $0940,font+$88,15,184*80+28,9,64,16,8,80,$FFFF,$F800,video,$FFFF   ; what isn't 0, in twos
        dwbe $0118,font+$88,11,184*80+40,3,61,16,8,80,$FFFF,$F800,video,$F0F0   ; its opposite or, masked
        dwbe $0100,font+$88,15,184*80+52,12,5,16,8,80,$FFFF,$F800,video,$FFFF   ; less than a word
        dw $FFFF
.dots:
        dwbe $CC33

; ---- the controllers ----

; AL to the controller's port DX, once it has taken the last one.
send:
        push ax
        push dx
        or dx,2
.waiting:
        in al,dx
        test al,2
        jnz .waiting
        pop dx
        pop ax
        out dx,al
        ret

; Takes whatever the system's controller has.
drain:
        mov cx,1
        call wait_frames
        mov dx,system+2
        in al,dx
        test al,1
        jz .end
        mov dx,system
        in al,dx
        jmp short drain
.end:
        ret

; Every byte comes back with its bits turned round. DX: the controller. Z if they do.
test_mailbox:
        mov bl,0
.byte:
        mov al,bl
        call send
        add dx,2
        xor cx,cx
.waiting:
        in al,dx
        test al,1
        loopz .waiting
        jz .silent
        sub dx,2
        in al,dx
        not al
        cmp al,bl
        jne .end
        add bl,$33
        jnc .byte
        mov al,0
        call send               ; and it is silent
        xor ax,ax
.end:
        ret
.silent:
        or al,1
        ret

; Three tones on the channel DX, the first of the pitch BL, each louder.
play:
        mov bh,$30
.next:
        mov al,bl
        call send
        push dx
        add dx,2
        mov al,bh
        call send
        pop dx
        mov cx,6
        call wait_frames
        shl bl,1
        add bh,$48
        jnc .next
        mov al,0
        add dx,2
        jmp send

; An access to one of a PC's ports leaves its port and its value, and an interrupt as they have been read.
test_notes:
        mov dx,disk_interrupt   ; the disk controller has the same interrupt
        in al,dx
        mov dx,$03D8
        mov ax,$2929
        out dx,ax
        mov dx,notes
        in ax,dx
        cmp ax,$03D8
        jne .end
        in ax,dx
        cmp ax,$2929
        jne .end
        mov dx,requests
        in ax,dx
        and al,$10
        cmp al,$10
        jne .end
        mov dx,notes_end
        in al,dx
        mov dx,requests
        in ax,dx
        test al,$10
.end:
        ret

; The disk controller's status after a reset, and its two bytes for the interrupt's reason.
test_disk:
        mov dx,disk_control
        mov al,4
        out dx,al
        mov al,0
        out dx,al
        mov cx,2
        call wait_frames
        mov dx,disk_status
        in al,dx
        call print_byte
        mov dx,disk_data
        mov al,$08
        out dx,al
        mov cx,1
        call wait_frames
        in al,dx
        call print_byte
        mov cx,1
        call wait_frames
        in al,dx
        call print_byte
        mov dx,disk_interrupt
        in al,dx
        ret

; ---- the keyboard ----
show_keys:
        call drain
.again:
        mov dx,requests
        in ax,dx
        test al,blanking
        jz .picture
        mov bx,$0000
        mov al,to_border
        call set_picture
.picture:
        test al,raster
        jz .same
        mov bx,$0700
        mov al,to_border
        call set_picture
.same:
        call .take
        jz .again
        mov bl,al
.second:
        call .take
        jz .second
        xchg al,bl
        call print_byte
        mov al,bl
        call print_byte
        jmp short .again
.take:                          ; a byte in AL, or Z
        mov dx,system+2
        in al,dx
        test al,1
        jz .none
        mov dx,system
        in al,dx
.none:
        ret

title_text:
        db "VITRINE MINDSET TEST",10,0
ram_text:
        db "RAM",0
video_text:
        db "VIDEO MEMORY",0
loops_text:
        db "LOOPS A FRAME ",0
timer_text:
        db ", TIMER IN 25 FRAMES ",0
dma_text:
        db "DMA",0
coprocessor_text:
        db "COPROCESSOR",0
system_text:
        db "SYSTEM CONTROLLER",0
ports_text:
        db "PC PORTS",0
disk_text:
        db "DISK CHIP ",0
sound_text:
        db "SOUND",0
module_text:
        db "MODULE ",0
done_text:
        db "DONE",10,0

        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/i80186.asm"
        align 2
        include "../common/font.asm"

        org $7FF0               ; where an 80186 starts
        jmp far $F800:start
