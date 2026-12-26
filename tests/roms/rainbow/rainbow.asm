; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The DEC Rainbow's test ROM: 8K at the top of the memory, with the Z80's program in it.
        cpu 8086
column equ $400
row equ $401
diagnostic equ $402             ; what its port was given last
answer equ $403                 ; from the Z80
answers equ $404
ticks equ $406
log_next equ $408
keys_in equ $40A
keys_out equ $40B
wide equ $40C
keys equ $410                   ; 16 codes from the keyboard
stack equ $800
log equ $1000
second_program equ $8000        ; the Z80's address 0
counter equ $9000
second_ram equ $9010
second_floppy equ $9011
mailbox equ $00
timing equ $04
modem_speeds equ $06
options equ $08
diagnostic_port equ $0A
control equ $0C
printer_speed equ $0E
keyboard equ $10
modem equ $40
printer equ $41
modem_control equ $42
printer_control equ $43
graphics equ $50
disk_card equ $60
z80_runs equ $01
video_shown equ $02
graphics_chosen equ $04
looped equ $20
keep equ $40
recall equ $80
line_bytes equ $90
first_row equ 2                 ; those before pass before the picture begins
screen_segment equ $EE00
attributes equ $1000
plain equ $0E
tick_vector equ $20
results_end equ 16
keys_end equ 21

        org $E000
start:
        cli
        cld
        xor al,al               ; the Z80 stands still
        out diagnostic_port,al
        mov dx,$E000
        mov bp,sized
        jmp size8086
sized:
        xor bx,bx
        mov bp,tested
        jmp ram8086
tested:
        mov ax,0
        mov ds,ax
        mov ss,ax
        mov sp,stack
        pushf
        push dx
        mov word [log_next],log
        call test_screen
        pushf
        call start_screen
        call start_interrupts
        mov bp,sp
        mov si,title
        call print
        mov si,show_screen
        call print
        popf
        call print_verdict
        mov si,show_ram
        call print
        pop ax
        mov cl,6
        shr ax,cl
        call print_number
        popf
        call print_verdict
        mov si,show_settings
        call print
        call test_settings
        call print_verdict
        mov si,show_second
        call print
        call test_second
        call print_verdict
        mov si,show_floppy
        call print
        cmp byte [second_floppy],1
        call print_verdict
        mov si,show_together
        call print
        call test_together
        call print_verdict
        mov si,show_speed
        call print
        call measure_second
        call print_number
        mov al,10
        call put_char
        mov si,show_keyboard
        call print
        call test_keyboard
        call print_verdict
        mov si,show_serial
        call print
        call test_serial
        call print_verdict
        call use_printer
        in al,options
        test al,1
        jnz .no_disk
        mov si,show_disk
        call print
        call test_disk_card
        call print_verdict
.no_disk:
        in al,options
        test al,4
        jnz .no_graphics
        mov si,show_graphics
        call print
        call draw_graphics
        call print_verdict
.no_graphics:
        mov al,10
        call put_char
        mov byte [row],results_end
        jmp show_keys

title:
        db "VITRINE RAINBOW TEST",10,0
show_screen:
        db "SCREEN MEMORY",0
show_ram:
        db "RAM ",0
show_settings:
        db "SETTINGS",0
show_second:
        db "Z80",0
show_floppy:
        db "FLOPPY CONTROLLER",0
show_together:
        db "MAILBOXES",0
show_speed:
        db "Z80 COUNTS ",0
show_keyboard:
        db "KEYBOARD",0
show_serial:
        db "SERIAL PORTS",0
show_disk:
        db "HARD DISK CARD",0
show_graphics:
        db "GRAPHICS",0

; ---- the screen ----

; Its memory keeps what it is given.
test_screen:
        mov ax,screen_segment
        mov es,ax
        mov bx,$A55A
.pattern:
        xor di,di
        mov cx,$1000
.fill:
        mov ax,di
        xor ax,bx
        stosw
        loop .fill
        xor di,di
        mov cx,$1000
.check:
        mov ax,di
        xor ax,bx
        scasw
        jne .end
        loop .check
        not bx
        cmp bx,$A55A
        jne .pattern
.end:
        ret

start_screen:
        mov al,$20              ; 60 pictures a second, all lines in each
        out timing,al
        mov al,$0D              ; 24 lines of text
        out control,al
        mov al,$0B
        out control,al
        xor al,al
        out control,al
        mov al,4
        out control,al
        mov al,video_shown
        out diagnostic_port,al
        mov [diagnostic],al
        mov bp,80
        call clear_screen
        mov si,samples          ; every attribute, and the letters' sizes
        mov di,22*line_bytes
.line:
        mov al,[cs:si]
        inc si
        cmp al,1
        je .next_line
        cmp al,2
        je .end
        cmp al,$20
        jae .character
        mov bl,al               ; an attribute, turned round and moved so that it is below a space
        sub bl,3
        jmp short .line
.character:
        mov [es:di],al
        mov [es:di+attributes],bl
        inc di
        jmp short .line
.next_line:
        mov ax,di
        xor dx,dx
        mov cx,line_bytes
        div cx
        inc ax
        mul cx
        mov di,ax
        jmp short .line
.end:
        ret
; 3 and the attribute: 1 reverse, 2 not bold, 4 not blinking, 8 not underlined
samples:
        db 3+14,"PLAIN ",3+12,"BOLD ",3+10,"BLINK ",3+6,"LINE ",3+15,"REVERSE ",3+13,"BOLD REVERSE ",3+0,"BOLD BLINK LINE ",3+3,"ALL BUT BOLD",1
        db 3+14,"RAINBOW TWICE AS HIGH",1
        db 3+14,"RAINBOW TWICE AS HIGH",1
        db 3+14,"TWICE AS WIDE",2

; Empty, with BP characters in each of its 26 lines. ES is the screen after it.
clear_screen:
        mov ax,screen_segment
        mov es,ax
        xor di,di
        mov bx,line_ends
.line:
        push di
        mov ah,plain
        mov cx,bp
.space:
        mov byte [es:di],' '
        mov [es:di+attributes],ah
        inc di
        loop .space
        mov byte [es:di],$FF
        pop ax
        add ax,line_bytes
        cmp ax,26*line_bytes
        jne .more
        xor ax,ax
.more:
        mov [es:di+1],ax        ; where the next line is
        mov dl,[cs:bx]          ; and how large
        mov [es:di+attributes+1],dl
        inc bx
        mov di,ax
        or ax,ax
        jnz .line
        mov byte [column],0
        mov byte [row],first_row
        ret
line_ends:                      ; of the line after each: 6 plain, 4 the upper half of tall letters, 0 the lower, 2 wide
        db 6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,4,0,2,6

put_char:
        call log_char
        push ax
        push bx
        push di
        push es
        cmp al,10
        je .new_line
        mov bx,screen_segment
        mov es,bx
        mov di,ax
        and di,$FF
        push di
        mov al,line_bytes
        mul byte [row]
        mov di,ax
        mov al,[column]
        xor ah,ah
        add di,ax
        pop ax
        mov [es:di],al
        inc byte [column]
        cmp byte [column],78
        jne .end
.new_line:
        mov byte [column],0
        inc byte [row]
        cmp byte [row],keys_end+1
        jne .end
        mov byte [row],results_end+1
.end:
        pop es
        pop di
        pop bx
        pop ax
        ret

; ---- interrupts ----
start_interrupts:
        mov bx,tick_vector*4+4
        mov cx,5
.unused:
        mov word [bx],nothing
        mov [bx+2],cs
        add bx,4
        loop .unused
        mov word [bx],key_sent
        mov [bx+2],cs
        mov word [bx+4],called
        mov [bx+6],cs
        mov al,$4E              ; the keyboard's chip: eight bits, a sixteenth of its clock
        out keyboard+1,al
        mov al,$16              ; it hears. Its DTR leaves the vectors where they are
        out keyboard+1,al
        jmp start_ticks

end_tick:
        mov al,9
        out control,al
        ret
nothing:
        iret
key_sent:
        push ax
        push bx
        in al,keyboard
        mov bl,[keys_in]
        and bx,15
        mov [bx+keys],al
        inc byte [keys_in]
        pop bx
        pop ax
        iret
called:
        push ax
        in al,mailbox
        mov [answer],al
        inc byte [answers]
        pop ax
        iret

; ---- the settings' memory of 256 times four bits, and what keeps it ----
test_settings:
        mov ax,$ED00
        mov es,ax
        xor di,di
.fill:
        mov ax,di
        mov cl,4
        shr al,cl
        xor ax,di
        stosb
        cmp di,256
        jne .fill
        mov al,keep
        call pulse
        xor di,di
        mov cx,256
        xor al,al
        rep stosb
        mov al,recall
        call pulse
        xor di,di
.check:
        mov ax,di
        mov cl,4
        shr al,cl
        xor ax,di
        xor al,[es:di]
        and al,15
        jnz .end
        inc di
        cmp di,256
        jne .check
.end:
        ret
pulse:
        or al,[diagnostic]
        out diagnostic_port,al
        mov al,[diagnostic]
        out diagnostic_port,al
        ret

; ---- the Z80 ----

; Puts its program where it starts, and waits for it. Z is set if its own 2K of memory are good.
test_second:
        push ds
        pop es
        mov si,z80_start
        mov di,second_program
        mov cx,z80_end-z80_start
.copy:
        mov al,[cs:si]
        inc si
        stosb
        loop .copy
        mov byte [answers],0
        or byte [diagnostic],z80_runs
        mov al,[diagnostic]
        out diagnostic_port,al
        mov ax,20
        call wait_ticks
        cmp word [answer],$0152 ; one, an R
        jne .end
        cmp byte [second_ram],1
.end:
        ret

; What goes into one mailbox comes out of the other, upside down.
test_together:
        mov bl,$35
.next:
        mov byte [answers],0
        mov al,bl
        out mailbox,al
        mov ax,2
        call wait_ticks
        mov al,bl
        not al
        cmp al,[answer]
        jne .end
        cmp byte [answers],1
        jne .end
        rol bl,1
        cmp bl,$35
        jne .next
.end:
        ret

; How far it counts in half a second, while this processor waits.
measure_second:
        mov ax,1
        call wait_ticks
        mov bx,[counter]
        mov ax,30
        call wait_ticks
        mov ax,[counter]
        sub ax,bx
        ret

; ---- the keyboard ----

; It tests itself and sends four bytes. Then its lamps, a loud bell, and clicks.
test_keyboard:
        mov byte [keys_in],0
        mov si,.reset
        call send_keyboard
        mov ax,10
        call wait_ticks
        cmp byte [keys_in],4
        jne .end
        cmp word [keys],$0001
        jne .end
        cmp word [keys+2],0
.end:
        pushf
        mov si,.commands
        call send_keyboard
        popf
        ret
.reset:
        db $FD,0
.commands:
        db $13,$85,$23,$80,$1B,$80,$A7,0

; Those at CS:SI up to a 0.
send_keyboard:
        cli
        mov al,$17              ; it also sends
        out keyboard+1,al
.next:
        mov al,[cs:si]
        inc si
        or al,al
        jz .end
        out keyboard,al
.wait:
        in al,keyboard+1
        test al,4
        jz .wait
        jmp short .next
.end:
        mov al,$16
        out keyboard+1,al
        sti
        ret

; ---- the serial ports: each hears itself, or the keyboard's chip the printer ----
test_serial:
        mov al,$77              ; 1200 baud both ways, or near it
        out modem_speeds,al
        mov al,6                ; 4800
        out printer_speed,al
        mov dx,modem_control
        call start_port
        mov dx,printer_control
        call start_port
        mov al,[diagnostic]
        or al,looped
        out diagnostic_port,al
        mov al,$5A
        out modem,al
        mov ax,3
        call wait_ticks
        in al,modem_control
        test al,1
        jz .wrong
        in al,modem
        cmp al,$5A
        jne .wrong
        mov bl,[keys_in]
        mov al,$A3
        out printer,al
        mov ax,3
        call wait_ticks
        and bx,15
        cmp byte [bx+keys],$A3
.wrong:
        mov al,[diagnostic]
        out diagnostic_port,al
        mov al,[keys_in]
        mov [keys_out],al
        ret
start_port:
        mov si,.registers
        mov cx,7
.next:
        mov al,[cs:si]
        inc si
        out dx,al
        loop .next
        ret
.registers:
        db $18,4,$44,3,$C1,5,$EA ; a reset; a sixteenth of the clock, a stop bit; eight bits; and it sends

use_printer:
        mov si,.line
.next:
        in al,printer_control
        test al,4
        jz .next
        mov al,[cs:si]
        inc si
        or al,al
        jz .end
        out printer,al
        jmp short .next
.end:
        ret
.line:
        db "RAINBOW",13,10,0

; The hard disk card's registers.
test_disk_card:
        mov bl,$55
.pattern:
        mov al,bl
        out disk_card+3,al
        not al
        out disk_card+4,al
        in al,disk_card+3
        cmp al,bl
        jne .end
        in al,disk_card+4
        not al
        cmp al,bl
        jne .end
        not bl
        cmp bl,$55
        jne .pattern
.end:
        ret

; ---- the graphics option: sixteen bars of 384 dots, and lines over them ----
draw_graphics:
        mov al,0
        out graphics,al
        mov al,$90              ; coarse, writes, the picture on
        call set_mode
        mov si,coarse
        call send_commands
        mov al,$DF              ; the colours
        out graphics+3,al
        xor bl,bl
.first:
        mov al,bl               ; red grows and green goes
        mov cl,4
        shl al,cl
        mov ah,15
        sub ah,bl
        or al,ah
        not al
        out graphics+1,al
        inc bl
        cmp bl,16
        jne .first
        xor bl,bl
.second:
        mov al,bl               ; the brightness on a monochrome monitor, and blue
        mov cl,4
        shl al,cl
        mov ah,bl
        add ah,bl
        add ah,bl
        and ah,15
        or al,ah
        not al
        out graphics+1,al
        inc bl
        cmp bl,16
        jne .second
        mov al,$EF              ; all planes, replacing
        out graphics+3,al
        xor al,al
        out graphics+1,al
        out graphics+4,al
        out graphics+5,al
        mov byte [wide],0
.bar:
        call wait_drawn
        mov al,$F7              ; both of its colours
        out graphics+3,al
        mov al,[wide]
        mov cl,4
        mov ah,al
        shl al,cl
        or al,ah
        out graphics+1,al
        mov al,$49              ; where
        call send_command
        mov ax,480
        mul word [wide]
        push ax
        call send_parameter
        pop ax
        mov al,ah
        call send_parameter
        mov si,bar
        call send_commands
        inc byte [wide]
        cmp byte [wide],16
        jne .bar
        mov byte [wide],0
        call wait_drawn
        mov al,$92              ; now lines
        call set_mode
        mov al,$F7
        out graphics+3,al
        mov al,$0F
        out graphics+1,al
        mov al,$FB
        out graphics+3,al
        mov al,$33
        out graphics+1,al
        mov al,$FD
        out graphics+3,al
        mov al,$0C
        out graphics+1,al
        mov si,lines
        call send_commands
        call wait_drawn
        mov al,$90
        call set_mode
        mov ax,1
        call wait_ticks
                                ; and is a word of the last bar there?
        mov si,look
        call send_commands
.data:
        in al,graphics+6
        test al,1
        jz .data
        in al,graphics+7
        cmp al,$FF
        ret

set_mode:
        push ax
        mov al,$BF
        out graphics+3,al
        pop ax
        out graphics+1,al
        ret

; Commands with their parameters: how many there are, the command, and those; ends with a 0.
send_commands:
        mov cl,[cs:si]
        inc si
        or cl,cl
        jz .end
        xor ch,ch
        mov al,[cs:si]
        inc si
        call send_command
        dec cl
        jz send_commands
.next:
        mov al,[cs:si]
        inc si
        call send_parameter
        loop .next
        jmp short send_commands
.end:
        ret
send_command:
        call wait_fifo
        out graphics+7,al
        ret
send_parameter:
        call wait_fifo
        out graphics+6,al
        ret
; Until the chip has nothing more to do: what it writes takes its colours from the card then.
wait_drawn:
        mov cx,8
.wait:
        in al,graphics+6
        and al,12
        cmp al,4
        jne wait_drawn
        loop .wait
        ret
wait_fifo:
        push ax
.wait:
        in al,graphics+6
        test al,2
        jnz .wait
        pop ax
        ret

coarse:
        db 1,$00
        db 9,$0F,$12,22,$81,$04,2,2,240,$40 ; 24 words of 31, 240 lines of 262
        db 2,$47,32
        db 5,$70,0,0,0,$10
        db 2,$46,0
        db 3,$4A,$FF,$FF
        db 1,$6B
        db 1,$0D
        db 0
fine:
        db 1,$00
        db 9,$0F,$12,48,$83,$08,4,2,240,$40 ; 50 words of 62
        db 2,$47,64
        db 5,$70,0,0,0,$10
        db 2,$46,0
        db 1,$6B
        db 1,$0D
        db 0
bar:
        db 3,$4A,$FF,$FF
        db 4,$4C,$02,480-1 & 255,480-1 >> 8
        db 3,$22,$FF,$FF
        db 0
lines:
        db 3,$78,$FF,$FF        ; the chip's own pattern: every dot, for the card's to choose from
        db 4,$49,0,0,0          ; from the upper left corner
        db 1,$22                ; as Digital's programs do for all that they draw
        db 10,$4C,$09,300 & 255,300 >> 8,-100 & 255,$3F,-400 & 255,$3E,200,0 ; 300 across and 100 down
        db 1,$6C
        db 4,$49,$14,$08,$00    ; an upright one
        db 10,$4C,$08,150,0,-150 & 255,$3F,-300 & 255,$3E,0,0 ; 150 down
        db 1,$6C
        db 0
look:
        db 4,$49,480*15 & 255,480*15 >> 8,0
        db 4,$4C,$02,1,0
        db 1,$A0
        db 0

; ---- the keys ----
; Each code as it comes. F18 shows the option's picture, F19 its fine one, and F20 132 characters a line.
show_keys:
        mov al,[keys_out]
        cmp al,[keys_in]
        je show_keys
        mov bl,al
        and bx,15
        inc byte [keys_out]
        mov al,[bx+keys]
        call print_byte
        push ax
        mov al,' '
        call put_char
        pop ax
        cmp al,$83
        je .wide
        mov ah,al
        in al,options           ; the others are for the option
        test al,4
        jnz show_keys
        mov al,ah
        cmp al,$81
        je .graphics
        cmp al,$82
        je .fine
        jmp show_keys
.wide:
        mov al,$10
        out timing,al
        mov bp,132
        call clear_screen       ; the codes that follow show how it looks
        jmp show_keys
.graphics:
        or byte [diagnostic],graphics_chosen
        mov al,[diagnostic]
        out diagnostic_port,al
        jmp show_keys
.fine:
        mov al,$91
        call set_mode
        mov si,fine
        call send_commands
        jmp show_keys

        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/ticks8086.asm"

; ---- the Z80's program, for its address 0 ----
        cpu z80
z80_start:
        di
        jp second-z80_start
        ds $30-($-z80_start),0
        push af                 ; the 8088 has something for it
        in a,(0)
        ld ($1002),a
        pop af
        ei
        ret
; Its own 2K are at 8000h now.
second:
        ld hl,$8000
.fill:
        ld a,h
        xor l
        ld (hl),a
        inc hl
        ld a,h
        cp $88
        jr nz,.fill
        ld hl,$8000
.check:
        ld a,h
        xor l
        cp (hl)
        jr nz,.wrong
        inc hl
        ld a,h
        cp $88
        jr nz,.check
        ld a,1
        ld ($1010),a
.wrong:
        ld sp,$8800
        ld a,$55                ; the disk controller's registers
        out ($61),a
        cpl
        out ($62),a
        in a,($61)
        cp $55
        jr nz,.ready
        in a,($62)
        cp $AA
        jr nz,.ready
        ld a,1
        ld ($1011),a
.ready:
        im 0
        ei
        ld a,'R'
        out (0),a
.count:
        ld hl,($1000)
        inc hl
        ld ($1000),hl
        ld a,($1002)
        or a
        jr z,.count
        cpl
        out (0),a
        xor a
        ld ($1002),a
        jr .count
z80_end:

        cpu 8086
        ds $FFF0-$,0
        jmp far $F000:start
        ds $10000-$,0
