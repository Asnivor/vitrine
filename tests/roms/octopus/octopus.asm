; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The LSI Octopus's test ROM: 16K at the top of the memory. The Z80, which has only RAM, runs a program that is copied there.
        cpu 8086
column equ $400
row equ $401
top_row equ $402
attribute equ $404
ticks equ $406
log_next equ $408
stack equ $600
log equ $600
tick_vector equ $28             ; the display is the first input of the second 8259

refresh_dma equ $00             ; the 8237A's third channel
floppy_dma equ $10
switches equ $20
z80_nmi equ $20
z80_go equ $28
z80_bank equ $33
keyboard_data equ $50
keyboard_control equ $51
disk_status equ $71
disk_clear equ $72
disk_data equ $73
timers equ $80
serial_control equ $A3          ; the SIO's channel B
interrupts equ $B0
more_interrupts equ $B4
display equ $C0
display_command equ $C1
display_cursor equ $C4
display_control equ $C8
display_character equ $C9
display_attribute equ $CA
floppy_port equ $D0
floppy_step equ 1
printer equ $F0
ppi equ $F8
letters equ $E400               ; the segment of the letters' dots
columns equ 80

        org $C000
start:
        cli
        cld
        mov al,$C0              ; the 8255
        out ppi+3,al
        mov al,$0B              ; the clock chip put away, no drive
        out ppi+1,al
        mov dx,$C000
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
        mov si,chip_setup
        call set_ports
        call test_letters
        pushf
        call make_letters
        call test_cells
        pushf
        mov si,wide_mode        ; 132 columns of 6 dots, at the faster clock
        call set_display
        call start_ticks
        call fill_picture
        mov ax,15
        call wait_ticks
        cli
        mov si,text_mode
        call set_display
        call clear
        sti

        call plain
        mov si,title
        call print
        pop bx                  ; the verdicts, of the cells
        pop bp                  ; and of the letters
        pop ax                  ; the segment after the memory
        mov cl,6
        shr ax,cl
        mov si,ram_text
        call print
        call print_number
        popf
        call print_verdict
        push bp
        mov si,letters_text
        call print
        popf
        call print_verdict
        push bx
        mov si,cells_text
        call print
        popf
        call print_verdict
        mov si,switches_text
        call print
        in al,switches
        call print_byte
        mov al,10
        call put_char
        call show_attributes
        call show_loops

        mov si,refresh_text
        call print
        call count_refresh
        call print_word
        mov al,10
        call put_char
        call test_z80
        mov si,floppy_text
        call print
        call test_floppy
        call print_verdict
        mov si,serial_text
        call print
        call test_serial
        call print_verdict
        call show_clock
        call show_hard_disk
        call play
        mov si,printed_text
        call send_text
        mov si,done_text
        call print
        call scroll

        mov al,[row]
        mov [top_row],al
.keys:
        in al,keyboard_control
        test al,2
        jz .keys
        in al,keyboard_data
        call print_byte
        mov al,' '
        call put_char
        jmp short .keys

; Bytes for the ports from CS:SI: the port and the value, up to FF.
set_ports:
        xor dh,dh
.next:
        mov dl,[cs:si]
        inc si
        cmp dl,$FF
        je .end
        mov al,[cs:si]
        inc si
        out dx,al
        jmp short .next
.end:
        ret

; ---- the display ----
; The control register and the SCN2674's fifteen from CS:SI. The display and its cursor are turned on.
set_display:
        mov al,0
        out display_command,al
        out display_command,al
        in al,switches
        not al
        and al,$80              ; no colour monitor: the other meaning of the attributes
        or al,[cs:si]
        inc si
        out display_control,al
        mov cx,15
.next:
        mov al,[cs:si]
        inc si
        out display,al
        loop .next
        xor al,al
        out display+2,al        ; the picture starts at cell 0
        out display+3,al
        out display+6,al
        mov al,$88              ; and after the second split at cell 0800
        out display+7,al
        mov al,$70              ; an interrupt at each vertical blanking
        out display_command,al
        mov al,$39
        out display_command,al
        ret

wait_display:
        push ax
.busy:
        in al,display_command
        test al,$20
        jz .busy
        pop ax
        ret

; The cursor to cell BX.
set_cursor:
        push ax
        call wait_display
        mov al,bl
        out display_cursor,al
        mov al,bh
        out display_cursor+1,al
        pop ax
        ret

; The attribute of plain letters: white in colour, none in monochrome.
plain:
        in al,switches
        rol al,1
        and al,1
        mov ah,7
        mul ah
        mov [attribute],al
        ret

; Every cell a space, by the chip's own block write, up to the pointer.
clear:
        xor bx,bx
        call set_cursor
        mov al,$1A
        out display_command,al
        mov al,$FF
        out display,al
        mov al,$0F
        out display,al
        mov al,' '
        out display_character,al
        call plain
        mov al,[attribute]
        out display_attribute,al
        mov al,$BB
        out display_command,al
        call wait_display
        mov bx,$800             ; the last row, which has its place after the split
        mov cx,columns
.last:
        call set_cursor
        mov al,'='
        out display_character,al
        mov al,$70              ; black on white, or reversed
        out display_attribute,al
        mov al,$AB
        out display_command,al
        inc bx
        loop .last
        ret

; Z is set if the display's own memory is good.
test_cells:
        mov si,$A55A
.pattern:
        xor bx,bx
        call set_cursor
.fill:
        mov ax,bx
        xor ax,si
        call wait_display
        out display_character,al
        mov al,ah
        out display_attribute,al
        mov al,$AB              ; write at the cursor, and on
        out display_command,al
        inc bx
        cmp bx,$1000
        jne .fill
        xor bx,bx
        call set_cursor
.check:
        call wait_display
        mov al,$AD              ; read at the cursor, and on
        out display_command,al
        call wait_display
        in al,display_attribute
        mov ah,al
        in al,display_character
        xor ax,si
        cmp ax,bx
        jne .end
        inc bx
        cmp bx,$1000
        jne .check
        not si
        cmp si,$A55A
        jne .pattern
.end:
        ret

; A character and an attribute of its own in every cell.
fill_picture:
        xor bx,bx
        call set_cursor
.next:
        call wait_display
        mov al,bl
        out display_character,al
        mov al,bl
        add al,bh
        and al,$77
        out display_attribute,al
        mov al,$AB
        out display_command,al
        inc bx
        cmp bx,$1000
        jne .next
        ret

; Z is set if the letters' memory is good.
test_letters:
        mov ax,letters
        mov es,ax
        mov bx,$A55A
.pattern:
        xor di,di
        mov cx,$800
.fill:
        mov ax,di
        xor ax,bx
        stosw
        loop .fill
        xor di,di
        mov cx,$800
.check:
        mov ax,di
        xor ax,bx
        scasw
        loope .check
        jne .end
        not bx
        cmp bx,$A55A
        jne .pattern
.end:
        ret

; Our letters, in the third to the tenth line of each shape. The other shapes are lines of dots.
make_letters:
        xor di,di
        mov cx,$1000
.pattern:
        mov ax,di
        mov bx,di
        shr bx,1
        shr bx,1
        xor ax,bx
        stosb
        loop .pattern
        mov si,font
        mov di,font_first*16
        mov cx,font_count
.letter:
        push cx
        xor ax,ax
        stosw
        mov cx,8
.row:
        mov al,[cs:si]
        inc si
        mov bl,8
.turn:
        shl al,1                ; the leftmost dot goes to the lowest bit
        rcr ah,1
        dec bl
        jnz .turn
        mov al,ah
        stosb
        loop .row
        xor ax,ax
        mov cx,3
        rep stosw
        pop cx
        loop .letter
        ret

; The same word with each bit of the attribute.
show_attributes:
        mov ah,1
.next:
        mov al,ah
        test al,7
        jnz .set
        or al,2                 ; green, where it says nothing of the letters' colour
.set:
        mov [attribute],al
        mov si,attribute_text
        call print
        shl ah,1
        jnz .next
        call plain
        mov al,10
        jmp put_char

put_char:
        call log_char
        push ax
        push bx
        cmp al,10
        je .newline
        push ax
        mov al,[row]
        mov bl,columns
        mul bl
        add al,[column]
        adc ah,0
        mov bx,ax
        call set_cursor
        pop ax
        out display_character,al
        mov al,[attribute]
        out display_attribute,al
        mov al,$AB
        out display_command,al
        inc byte [column]
        cmp byte [column],columns
        jb .end
.newline:
        mov byte [column],0
        inc byte [row]
        cmp byte [row],24
        jb .end
        mov al,[top_row]
        mov [row],al
.end:
        pop bx
        pop ax
        ret

; The rows between the splits go up a line at a time, and back down.
scroll:
        mov cx,12
        mov bl,1
.next:
        mov ax,1
        call wait_ticks
        call .set
        inc bl
        loop .next
        mov ax,10
        call wait_ticks
        xor bl,bl
.set:                           ; BL lines
        mov al,$1C
        out display_command,al
        mov al,$80+5
        out display,al
        mov al,$80+23
        out display,al
        mov al,bl
        out display,al
        ret

end_tick:
        mov al,$50
        out display_command,al
        mov al,$20
        out more_interrupts,al
        out interrupts,al
        ret

; ---- the processors and the 8237As ----
; Refresh cycles between two ticks, in AX.
count_refresh:
        mov ax,1
        call wait_ticks
        call .address
        mov bx,ax
        mov ax,1
        call wait_ticks
        call .address
        sub ax,bx
        ret
.address:
        cli
        out $0C,al              ; low byte first
        in al,$04
        mov ah,al
        in al,$04
        xchg al,ah
        sti
        ret

; The Z80's program at 10000: a sum, and memory of its own; then how far it counts between two ticks; then its NMI.
test_z80:
        mov si,z80_text
        call print
        mov ax,$1000
        mov es,ax
        xor di,di
        mov si,z80_program
        mov cx,z80_end-z80_program
        push ds
        mov ax,cs
        mov ds,ax
        rep movsb
        pop ds
        mov al,1
        out z80_bank,al
        call z80_run
        cmp word [es:$2000],$E2B5
        call print_verdict
        mov si,z80_loops_text
        call print
        mov ax,1
        call wait_ticks
        call z80_run            ; until the interrupt
        mov ax,[es:$2002]
        call print_number
        mov si,nmi_text
        call print
        out z80_nmi,al
        call z80_run
        cmp word [es:$2004],$1234
        jmp print_verdict
z80_run:
        out z80_go,al
        nop
        nop
        ret

        cpu z80
z80_program:
z80_at equ $
        ld hl,$1234
        ld de,$5678
        add hl,de               ; 68AC
        ld a,(z80_byte-z80_at)
        xor l
        ld l,a                  ; the byte is 19h, L becomes B5h
        ld a,h
        rlca
        xor $32                 ; H becomes E2h
        ld h,a
        ld ($2000),hl
        out (0),a               ; back to the 8088, which sends it on again
        ld hl,0
.count:
        inc hl
        ld ($2002),hl
        jr .count
z80_byte:
        db $19
        ds z80_program+$66-$
        ld hl,$1234             ; 0066: its NMI
        ld ($2004),hl
.stop:
        out (0),a
        jr .stop
z80_end:
        cpu 8086

; ---- other chips ----
; Z is set if the SIO gives back its vector's register.
test_serial:
        mov al,2
        out serial_control,al
        mov al,$5A
        out serial_control,al
        mov al,2
        out serial_control,al
        in al,serial_control
        and al,$F1              ; the others say what interrupts
        cmp al,$50
        ret

; Register AL of the clock chip, in AL.
read_clock:
        out ppi,al
        mov al,$0F              ; the address's strobe goes up
        out ppi+1,al
        mov al,$0B              ; and down
        out ppi+1,al
        mov al,$03              ; the chip chosen
        out ppi+1,al
        mov al,$01              ; the reading strobe
        out ppi+1,al
        in al,ppi
        push ax
        mov al,$0B
        out ppi+1,al
        pop ax
        ret
show_clock:
        mov si,clock_text
        call print
        mov si,clock_registers
.next:
        mov al,[cs:si]
        inc si
        cmp al,$FF
        je .end
        call read_clock
        call print_byte
        jmp short .next
.end:
        mov al,10
        jmp put_char

; What the hard disk's bus says before and after its board is chosen, and what its request for the sense has for an answer.
show_hard_disk:
        mov si,disk_text
        call print
        in al,disk_status
        call print_byte
        cmp al,$FF
        je .end
        mov al,1
        out disk_status,al
        call .wait
        call print_byte
        mov cx,6
        mov al,3                ; request sense
.send:
        out disk_data,al
        call .wait
        mov al,0
        loop .send
        mov cx,5                ; four bytes and the status
.take:
        in al,disk_data
        call print_byte
        call .wait
        loop .take
.end:
        mov al,10
        jmp put_char
.wait:
        in al,disk_status
        test al,$10
        jz .wait
        ret

; Three notes, and the 8251's other line, which beeps by itself.
play:
        mov si,notes
        mov al,$27              ; the speaker is the terminal ready line
        out keyboard_control,al
        mov al,$07
        out keyboard_control,al
.next:
        mov ax,[cs:si]
        add si,2
        or ax,ax
        jz .end
        out timers+2,al
        mov al,ah
        out timers+2,al
        mov ax,6
        call wait_ticks
        jmp short .next
.end:
        mov al,$05
        out keyboard_control,al
        mov ax,6
        call wait_ticks
        mov al,$25
        out keyboard_control,al
        mov ax,8
        jmp wait_ticks

; The text at CS:SI to the printer.
send_text:
        in al,printer+1
        test al,$80
        jnz send_text
        mov al,[cs:si]
        inc si
        or al,al
        jz .end
        out printer,al
        mov al,0
        out printer+1,al
        mov al,1
        out printer+1,al
        jmp short send_text
.end:
        ret

chip_setup:
        db interrupts,$19,interrupts+1,$20,interrupts+1,$80,interrupts+1,$01,interrupts+1,$7F
        db more_interrupts,$19,more_interrupts+1,$28,more_interrupts+1,$07,more_interrupts+1,$01,more_interrupts+1,$FE
        db $0D,0,$1D,0,$08,$10,z80_bank,0
        db $04,0,$04,0,$05,$FF,$05,$FF,$0B,$5A,$0F,$0B ; the refresh alone
        db timers+3,$36,timers,$10,timers,0,timers+3,$76,timers+1,$10,timers+1,0,timers+3,$B6,timers+2,0,timers+2,$10
        db keyboard_control,0,keyboard_control,0,keyboard_control,0,keyboard_control,$40
        db keyboard_control,$4F,keyboard_control,$05
        db disk_clear,0,printer+1,1
        db $FF
; 9 dots at 16 MHz: 102 characters by 350 lines.
text_mode:
        db $39,$60,30,$20,7,$98,79,$BC,$2B,0,$F0,0,$0F,5,23,0
; 6 dots at 17.6 MHz: 162 characters by 348 lines, 29 rows of 11.
wide_mode:
        db $18,$50,40,$48,9,$1C,131,$9A,$0A,0,$F0,0,$0F,5,28,0
clock_registers:
        db 9,8,7,4,2,$FF
notes:
        dw 5585,4433,3726,0     ; 440, 554 and 660 Hz of 2.4576 MHz

title:
        db "VITRINE LSI OCTOPUS TEST",10,0
ram_text:
        db "RAM ",0
letters_text:
        db "LETTERS MEMORY",0
cells_text:
        db "DISPLAY MEMORY",0
switches_text:
        db "SWITCHES ",0
attribute_text:
        db "ATTR ",0
refresh_text:
        db "REFRESH ",0
z80_text:
        db "Z80",0
z80_loops_text:
        db "Z80 LOOPS ",0
nmi_text:
        db " NMI",0
floppy_text:
        db "FLOPPY CONTROLLER",0
serial_text:
        db "SERIAL CONTROLLER",0
clock_text:
        db "CLOCK ",0
disk_text:
        db "HARD DISK ",0
done_text:
        db "DONE",10,0
printed_text:
        db "PRINTED BY THE OCTOPUS",13,10,0

        include "../common/ram8086.asm"
        include "../common/text8086.asm"
        include "../common/ticks8086.asm"
        include "../common/wd8086.asm"
        include "../common/font.asm"

        org $FFF0
        jmp far $F000:start
        org $FFFF
        db 0
