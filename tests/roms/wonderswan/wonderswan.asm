; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A test cartridge for the WonderSwan, the WonderSwan Color and the SwanCrystal: the processor's sums, strings and
; interrupts, the timers, a cartridge's EEPROM and its clock, the DMA of the later chips, two layers with a window and
; sprites, four voices and the keys.
; python tools/testrom/asm.py tests/roms/wonderswan/wonderswan.asm tests/roms/wonderswan/wonderswan.ws --size 0x2000

        cpu 8086
        org $E000

; The chip's memory.
cursor equ $0400                ; where the next character goes in the map
log_next equ $0402
frames equ $0404                ; the interrupts count these
lines equ $0406
keys equ $0408
traps equ $040A
seen equ $040C                  ; the keys that have been pressed
spare equ $0420                 ; 64 bytes
log equ $0600
back_map equ $0800              ; 32 by 32
front_map equ $1000
sprites equ $1800
waves equ $1A00
stack_top equ $2000
tiles equ $2000
dma_target equ $4000
colours equ $FE00

start:
        cli
        cld
        xor ax,ax
        mov ds,ax
        mov es,ax
        mov ss,ax
        mov sp,stack_top
        out $B2,al              ; no interrupts
        out $00,al              ; no picture
        xor di,di
        mov cx,$1000
        rep stosw
        mov word [log_next],log
        mov word [cursor],back_map

; ---- our letters as the characters 32 to 95, in the third colour ----
        mov si,letters
        mov di,tiles+32*16
        mov cx,64*8
.letter:
        mov al,[cs:si]
        inc si
        stosb
        stosb
        loop .letter

; ---- the greys, which the later ones have as well ----
        mov ax,$6420
        out $1C,ax
        mov ax,$FCA8
        out $1E,ax
        mov ax,$7000            ; black on white
        out $20,ax
        mov ax,$5000            ; and grey on nothing
        out $28,ax
        mov ax,$6000            ; for sprites: dark on white
        out $30,ax
        mov ax,$3000            ; and light on nothing
        out $38,ax
        in al,$A0
        test al,2
        jz .grey
        mov al,$8A              ; colours, two bits a dot; the cartridge's RAM and ports slow
        out $60,al
        mov di,colours
        mov cx,$100
        mov ax,$0FFF
        rep stosw
        mov word [colours+6],$0000
        mov word [colours+4*32+6],$0F00
        mov word [colours+8*32],$08F8
        mov word [colours+8*32+6],$000F
        mov word [colours+12*32+6],$00A0
.grey:
        mov al,1
        out $14,al
        mov al,$21              ; the two maps
        out $07,al
        mov al,1
        out $00,al

        mov si,title
        call print

; ---- sums ----
        mov ax,$1234
        mov bx,$5678
        mul bx
        cmp dx,$0626
        jne .sums
        cmp ax,$0060
        jne .sums
        mov ax,-100
        cwd
        mov bx,7
        idiv bx
        cmp ax,-14
        jne .sums
        cmp dx,-2
        jne .sums
        mov al,$19
        add al,$28
        daa
        cmp al,$47
        jne .sums
        imul ax,bx,5
        cmp ax,35
        jne .sums
        stc
        db $D6                  ; the carry in all of AL
        cmp al,$FF
        jne .sums
        mov ax,$1000
        mov bx,$0234
        db $8D,$C8              ; LEA CX with a register for its memory: BX and AX here
        cmp cx,$1234
        jne .sums
        mov ax,$8001
        mov cl,4
        rol ax,cl
        cmp ax,$0018
.sums:
        mov si,sums_text
        call verdict

; ---- strings ----
        mov si,letters
        mov di,spare
        mov cx,32
        rep cs: movsw
        mov si,spare
        mov ax,cs
        mov es,ax
        mov di,letters
        mov cx,32
        repe cmpsw
        jne .strings
        xor ax,ax
        mov es,ax
        mov di,spare
        mov cx,64
        mov byte [spare+40],$A5
        mov al,$A5
        repne scasb
        jne .strings
        cmp di,spare+41
        jne .strings
        mov si,spare+40
        std
        lodsb
        cld
        cmp si,spare+39
        jne .strings
        cmp al,$A5
.strings:
        mov si,strings_text
        call verdict
        xor ax,ax
        mov es,ax

; ---- interrupts by the program ----
        mov di,0
        mov cx,8
.vector:
        mov ax,on_trap
        stosw
        mov ax,cs
        stosw
        loop .vector
        mov ax,1000
        xor bx,bx
        div bl                  ; by nought: 0
        mov ax,$7FFF
        add ax,1
        into                    ; 4
        int3                    ; 3
        mov word [spare],10
        mov word [spare+2],20
        mov ax,21
        bound ax,[spare]        ; 5
        mov ax,20
        bound ax,[spare]        ; not that one
        cmp word [traps],4
        mov si,traps_text
        call verdict

; ---- the timers against the picture ----
        mov word [$46*4],on_picture
        mov [$46*4+2],cs
        mov word [$47*4],on_lines
        mov [$47*4+2],cs
        mov word [$41*4],on_key
        mov [$41*4+2],cs
        mov al,$40
        out $B0,al
        mov al,$FF
        out $B6,al
        mov al,$C2              ; the picture, its lines' timer and the keys
        out $B2,al
        sti
        mov cx,1
        call wait_frames
        mov ax,10
        out $A4,ax
        mov al,3
        out $A2,al
        mov word [lines],0
        mov cx,10
        call wait_frames
        mov dx,[lines]
        mov al,0
        out $A2,al
        mov si,timer_text
        call print
        mov ax,dx
        call print_number
        sub dx,158              ; ten pictures of 159 lines
        cmp dx,3
        sbb ax,ax
        inc ax
        mov si,nothing_text
        call verdict

; ---- the cartridge's EEPROM of 64 words ----
        mov ax,$0130            ; open to writes
        out $C6,ax
        mov al,$40
        out $C8,al
        mov ax,$BEEF
        out $C4,ax
        mov ax,$0145
        out $C6,ax
        mov al,$20
        call eeprom
        mov ax,$1234
        out $C4,ax
        mov ax,$0146
        out $C6,ax
        mov al,$20
        call eeprom
        mov ax,$0185
        out $C6,ax
        mov al,$10
        call eeprom
        in ax,$C4
        cmp ax,$BEEF
        mov si,eeprom_text
        call verdict

; ---- its clock: seven bytes, from the year ----
        mov al,$15
        out $CA,al
        mov di,spare
        mov cx,7
.clock:
        in al,$CA
        test al,$80
        jz .clock
        in al,$CB
        stosb
        loop .clock
        cmp word [spare],$0101
        jne .calendar
        cmp word [spare+2],$0101
        jne .calendar
        cmp byte [spare+4],$12
.calendar:
        mov si,clock_text
        call verdict

; ---- the later chips' DMA ----
        in al,$A0
        test al,2
        jnz .later
        mov si,first_text
        call print
        jmp short .pictures
.later:
        mov ax,letters
        out $40,ax
        mov al,$0F
        out $42,al
        mov ax,dma_target
        out $44,ax
        mov ax,512
        out $46,ax
        mov al,$80
        out $48,al
        mov si,letters
        mov di,dma_target
        mov cx,256
        repe cs: cmpsw
        jne .moved
        in ax,$46
        or ax,ax
.moved:
        mov si,dma_text
        call verdict

; ---- the second layer in its window, and sprites ----
.pictures:
        mov di,front_map
        mov cx,32*32
        mov ax,'+'+$0800        ; the palette with a hole
        rep stosw
        mov ax,$6EA0
        out $08,ax
        mov ax,$8ADA
        out $0A,ax
        mov al,3
        out $12,al
        mov si,sprite_table
        mov di,sprites
        mov cx,8
        rep cs: movsw
        mov al,sprites>>9
        out $04,al
        mov ax,$0400            ; four, from the first
        out $05,ax
        mov al,$27
        out $00,al

; ---- the voices one after another ----
        mov di,waves
        mov cx,8
        mov ax,$0000
        rep stosw
        mov di,waves
        mov cx,4
        mov ax,$FFFF
        rep stosw
        mov di,waves+16
        mov cx,8
        mov ax,$FEDC
        rep stosw
        mov si,waves
        mov di,waves+32
        mov cx,16
        rep movsw
        mov al,waves>>6
        out $8F,al
        mov ax,2048-220
        out $80,ax
        mov ax,2048-160
        out $82,ax
        mov ax,2048-300
        out $84,ax
        mov ax,2048-40
        out $86,ax
        mov ax,$AFFA            ; one more to the right, one more to the left
        out $88,ax
        mov ax,$AAAA
        out $8A,ax
        mov al,4
        out $8C,al
        mov al,0
        out $8D,al
        mov al,$18
        out $8E,al
        mov al,$0F
        out $91,al
        out $94,al              ; samples as loud as they go
        mov si,voice_table
.voice:
        mov al,[cs:si]
        inc si
        out $90,al
        or al,al
        jz .quiet
        mov cx,12
        call wait_frames
        jmp short .voice
.quiet:
        mov si,voices_text
        call print

; ---- the keys: three groups of four ----
.keys:
        mov cx,1
        call wait_frames
        mov al,$10
        call group
        mov bl,al
        mov al,$20
        call group
        mov cl,4
        shl al,cl
        or bl,al
        mov al,$40
        call group
        mov bh,al
        or [seen],bx
        mov al,$70
        out $B5,al
        cmp word [seen],$0EFF
        jne .keys
        cmp word [keys],0
        je .keys
        mov si,keys_text
        call print
        mov al,4                ; and the console's own segment for level
        out $15,al
.stop:
        hlt
        jmp short .stop

; ---- routines ----
group:                          ; the four keys of a group, in AL
        out $B5,al
        in al,$B5
        and al,$0F
        ret

eeprom:                         ; does what AL says and waits for it
        out $C8,al
.busy:
        in al,$C8
        test al,2
        jz .busy
        ret

wait_frames:
        push ax
        mov ax,[frames]
        add ax,cx
.wait:
        hlt
        cmp ax,[frames]
        jne .wait
        pop ax
        ret

verdict:                        ; the text at SI, and GOOD if Z is set
        pushf
        call print
        popf
        jmp print_verdict

on_trap:
        inc word [traps]
        iret
on_picture:
        push ax
        inc word [frames]
        mov al,$40
        out $B6,al
        pop ax
        iret
on_lines:
        push ax
        inc word [lines]
        mov al,$80
        out $B6,al
        pop ax
        iret
on_key:
        push ax
        inc word [keys]
        mov al,$02
        out $B6,al
        pop ax
        iret

put_char:
        push ax
        push bx
        call log_char
        mov bx,[cursor]
        cmp al,10
        je .line
        xor ah,ah
        mov [bx],ax
        add bx,2
        jmp short .end
.line:
        and bx,$FFC0
        add bx,64
.end:
        mov [cursor],bx
        pop bx
        pop ax
        ret

        include "../common/text8086.asm"

title:
        db "VITRINE WONDERSWAN TEST",10,10,0
sums_text:
        db "SUMS",0
strings_text:
        db "STRINGS",0
traps_text:
        db "TRAPS",0
timer_text:
        db "TIMER ",0
nothing_text:
        db 0
eeprom_text:
        db "EEPROM",0
clock_text:
        db "CLOCK",0
dma_text:
        db "DMA",0
first_text:
        db "THE FIRST CHIP",10,0
voices_text:
        db "SIX SOUNDS",10,0
keys_text:
        db "ALL KEYS SEEN",10,0

; A character, its attributes, down and across.
sprite_table:
        db 'S',$20,112,20
        db 'W',$68,112,30       ; mirrored, the other kind of palette
        db 'A',$A0,112,40       ; upside down
        db 'N',$08,112,170      ; behind the second layer

; Each alone, the third with its slide, the fourth as noise, and the second with samples that stand still.
voice_table:
        db $01,$02,$44,$88,$0F,$22,0

        align 16
letters:
        font 8

        org $FFF0
        db $EA                  ; to the start
        dw start,$F000
        db 0,0,1,0,0,0          ; for the later ones as well
        db $10                  ; an EEPROM of 128 bytes
        db $04                  ; sixteen bits wide, level
        db $01                  ; a clock
        dw 0
