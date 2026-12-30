; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A program of our own in place of the PocketStation's ROM. It has five verdicts of six letters, on the display and in the
; RAM from LOG on:
;   CPU  long products, a call of the ROM, a refused access, a routine in Thumb code
;   TIM  a timer's interrupts, measured with another timer
;   RTC  the clock: two minutes set by hand, and a second that passes by itself
;   FLS  64 halfwords written into the flash memory, and the program of ours in it (program.asm), mapped to where
;        programs run; its tone comes through the fast interrupt
;   KEY  all five buttons, each a line of dots until then
; Bytes can't be read from the ROM or the flash memory, so the letters are read in pairs.
; python tools/testrom/asm.py tests/roms/pockstat/pockstat.asm tests/roms/pockstat/pockstat.bin --size 0x1000

        cpu arm7tdmi
TICKS   equ $200
SECONDS equ $204
REFUSED equ $208
ROW     equ $20C
END     equ $210                ; of the text in LOG
LEVEL   equ $214
LOG     equ $400
FLASHR  equ $06000000
INT     equ $0A000000
TIMERS  equ $0A800000
CLOCK   equ $0B000000
DATE    equ $0B800000
LCD     equ $0D000000
SOUND   equ $0D800000

        org $04000000
        b start
        b hang
        b hang
        b hang
        b hang
        b hang
        b hang
        b hang
start:  ldi r0,moved                    ; from the ROM's image at 0 to the ROM
        mov pc,r0
moved:  ldi r0,vectors
        mov r1,#0
.vector: ldr r2,[r0],#4
        str r2,[r1],#4
        cmp r1,#$40
        bne .vector
        ldi r0,FLASHR
        mov r1,#3
        str r1,[r0]                     ; the RAM comes to 0
        mov r0,#$D1
        msr cpsr,r0
        mov sp,#$200
        mov r0,#$D2
        msr cpsr,r0
        mov sp,#$180
        mov r0,#$D7
        msr cpsr,r0
        mov sp,#$100
        mov r0,#$D3
        msr cpsr,r0
        mov sp,#$800
        mov r0,#$200
        mov r1,#0
.clear: str r1,[r0],#4
        cmp r0,#$700
        bne .clear
        ldi r0,LOG
        ldi r1,END
        str r0,[r1]
        ldi r0,CLOCK
        mov r1,#7                       ; 4 MHz
        str r1,[r0]
        ldi r0,LCD+$100
        mov r1,#0
        mov r2,#32
.blank: str r1,[r0],#4
        subs r2,r2,#1
        bne .blank
        ldi r0,LCD
        mov r1,#$48
        str r1,[r0]
        ldi r0,INT
        ldi r1,$2280                    ; the timers 0 and 2, and the clock
        str r1,[r0,#8]
        mov r0,#$13
        msr cpsr,r0

; ---- CPU ----
        mov r11,#0                      ; faults
        ldi r0,$89ABCDEF
        ldi r1,$FEDCBA98
        umull r2,r3,r0,r1
        smull r5,r6,r0,r1
        sub r7,r3,r0                    ; signed from unsigned: less each factor where the other is negative
        sub r7,r7,r1
        cmp r5,r2
        cmpeq r6,r7
        addne r11,r11,#1
        mov r0,#40
        swi $000002
        cmp r0,#42
        addne r11,r11,#1
        ldi r0,$05000000
        ldr r1,[r0]                     ; nobody is there
        ldi r0,REFUSED
        ldr r0,[r0]
        cmp r0,#1
        addne r11,r11,#1
        ldi r1,words
        mov r2,#8
        ldi r3,turned+1
        mov lr,pc
        bx r3
        ldi r1,$F9A813AE
        cmp r0,r1
        addne r11,r11,#1
        ldi r0,says_cpu
        bl verdict

; ---- TIM ----
        mov r11,#0
        ldi r4,TIMERS
        mov r0,#$FF
        orr r0,r0,#$FF00
        str r0,[r4,#$10]                ; timer 1 runs down freely
        str r0,[r4,#$14]
        mov r0,#4
        str r0,[r4,#$18]
        ldi r0,999                      ; timer 0: each 32000 cycles
        str r0,[r4]
        str r0,[r4,#4]
        mov r0,#5
        str r0,[r4,#8]
        bl tick
        ldr r5,[r4,#$14]
        bl tick
        ldr r6,[r4,#$14]
        sub r5,r5,r6
        mov r5,r5,lsl #16
        mov r5,r5,lsr #16
        ldi r0,16000
        subs r5,r5,r0
        rsbmi r5,r5,#0
        cmp r5,#40
        addhi r11,r11,#1
        mov r0,#0
        str r0,[r4,#$18]
        ldi r0,says_tim
        bl verdict

; ---- RTC ----
        mov r11,#0
        ldi r4,DATE
        mov r0,#3                       ; stopped, and the minutes chosen
        str r0,[r4]
        ldi r5,SECONDS
        mov r2,#2
.minute: mov r0,#0
        str r0,[r5]
        str r0,[r4,#4]                  ; asked twice before a pulse, it takes one step
        str r0,[r4,#4]
.pulse: ldr r0,[r5]
        cmp r0,#0
        beq .pulse
        subs r2,r2,#1
        bne .minute
        ldr r0,[r4,#8]
        ldi r1,$06000200
        cmp r0,r1
        addne r11,r11,#1
        mov r0,#0
        str r0,[r4]
        str r0,[r5]
.second: ldr r0,[r5]
        cmp r0,#0
        beq .second
        ldr r0,[r4,#8]
        ldi r1,$06000201
        cmp r0,r1
        addne r11,r11,#1
        ldr r0,[r4,#12]
        ldi r1,$00990101
        cmp r0,r1
        addne r11,r11,#1
        ldi r0,says_rtc
        bl verdict

; ---- FLS ----
        mov r11,#0
        ldi r4,FLASHR
        mov r0,#$20
        str r0,[r4,#16]
        ldi r0,$080055AA
        ldi r1,$FFAA
        strh r1,[r0]
        ldi r2,$08002A54
        ldi r1,$FF55
        strh r1,[r2]
        ldi r1,$FFA0
        strh r1,[r0]
        ldi r0,$0801E000
        mov r1,#64
        ldi r2,$1234
.write: strh r2,[r0],#2
        add r2,r2,#$35
        subs r1,r1,#1
        bne .write
.ready: ldr r0,[r4,#16]
        tst r0,#4
        beq .ready
        mov r0,#0
        str r0,[r4,#16]
        ldi r0,$0801E000
        strh r0,[r0]                    ; shut again: this isn't written
        mov r1,#64
        ldi r2,$1234
.read:  ldrh r3,[r0],#2
        cmp r3,r2
        addne r11,r11,#1
        add r2,r2,#$35
        subs r1,r1,#1
        bne .read
        mov r0,#0                       ; the card's first file to the first place
        str r0,[r4,#$104]
        mov r0,#2
        str r0,[r4,#8]
        ldi r0,$0200005C
        ldr r0,[r0]                     ; where it says that it starts
        mov lr,pc
        bx r0
        cmp r0,#$43                     ; the C of its title
        addne r11,r11,#1
        ldi r0,says_fls
        bl verdict

; ---- KEY ----
        ldi r4,INT
        ldi r5,LCD+$100+24*4
        mov r6,#0
.keys:  bl tick
        ldr r0,[r4,#4]
        and r0,r0,#$1F
        orr r6,r6,r0
        mov r1,#0
.dots:  mov r2,r6,lsr r1
        and r2,r2,#1
        rsb r2,r2,#0                    ; a line for each
        ldi r3,$55555555
        and r2,r2,r3
        str r2,[r5,r1,lsl #2]
        add r1,r1,#1
        cmp r1,#5
        bne .dots
        cmp r6,#$1F
        bne .keys
        mov r0,#0
        mov r1,#0
.wipe:  str r0,[r5,r1,lsl #2]
        add r1,r1,#1
        cmp r1,#5
        bne .wipe
        mov r11,#0
        ldi r0,says_key
        bl verdict
        ldi r0,TIMERS
        mov r1,#0
        str r1,[r0,#8]
.sleep: ldi r0,CLOCK
        mov r1,#1
        str r1,[r0,#4]                  ; asleep, but for the clock
        b .sleep

hang:   b hang

; ---- parts ----
tick:   ldi r0,TICKS                    ; waits for timer 0
        ldr r1,[r0]
.wait:  ldr r2,[r0]
        cmp r1,r2
        beq .wait
        mov pc,lr

; The eight characters at r0, with NO in place of the last two if r11 has faults.
verdict: push r4,r5,r6,r7,r8,r9,lr
        mov r4,r0
        ldi r5,ROW
        ldr r6,[r5]
        add r0,r6,#1
        str r0,[r5]
        add r6,r6,r6,lsl #1             ; the line's place: 24 bytes each
        ldi r7,LCD+$100
        add r6,r7,r6,lsl #3
        ldi r5,END
        ldr r9,[r5]
        mov r8,#0
.letter: ldi r0,says_no-4
        cmp r8,#4
        movcc r0,r4
        cmp r11,#0
        moveq r0,r4
        add r0,r0,r8
        bic r1,r0,#1
        ldrh r1,[r1]
        tst r0,#1
        movne r1,r1,lsr #8
        and r1,r1,#$FF
        strb r1,[r9],#1
        subs r1,r1,#65
        bmi .past
        ldi r0,font
        add r0,r0,r1,lsl #1
        ldrh r0,[r0]
        mov r1,#0
.line:  and r2,r0,#7
        mov r3,r8,lsl #2
        mov r2,r2,lsl r3
        ldr r3,[r6,r1,lsl #2]
        orr r3,r3,r2
        str r3,[r6,r1,lsl #2]
        mov r0,r0,lsr #3
        add r1,r1,#1
        cmp r1,#5
        bne .line
.past:  add r8,r8,#1
        cmp r8,#6
        bne .letter
        mov r1,#10
        strb r1,[r9],#1
        str r9,[r5]
        pop r4,r5,r6,r7,r8,r9,lr
        mov pc,lr

call:   push r1                         ; the ROM's only one adds its number
        ldr r1,[lr,#-4]
        bic r1,r1,#$FF000000
        add r0,r0,r1
        pop r1
        movs pc,lr

refused: push r0,r1
        ldi r0,REFUSED
        ldr r1,[r0]
        add r1,r1,#1
        str r1,[r0]
        pop r0,r1
        subs pc,lr,#4

interrupt: push r0,r1,r2,r3
        ldi r0,INT
        ldr r1,[r0]
        and r1,r1,#$280
        str r1,[r0,#16]
        tst r1,#$80
        ldi r2,TICKS
        ldr r3,[r2]
        tst r1,#$80
        addne r3,r3,#1
        str r3,[r2]
        tst r1,#$200
        ldi r2,SECONDS
        ldr r3,[r2]
        tst r1,#$200
        addne r3,r3,#1
        str r3,[r2]
        pop r0,r1,r2,r3
        subs pc,lr,#4

quick:  push r0,r1                      ; timer 2: the tone's other half
        ldi r0,INT
        mov r1,#$2000
        str r1,[r0,#16]
        ldi r0,LEVEL
        ldr r1,[r0]
        eor r1,r1,#$3F00
        str r1,[r0]
        ldi r0,SOUND
        str r1,[r0,#$14]
        pop r0,r1
        subs pc,lr,#4

        cpu thumb
turned: push r4,lr                      ; the sum of r2 halfwords at r1, each time turned by three
        mov r0,#0
        mov r4,#3
.next:  ldrh r3,[r1,#0]
        ror r0,r4
        add r0,r0,r3
        add r1,#2
        sub r2,#1
        bne .next
        pop r4
        pop r3
        bx r3
        cpu arm7tdmi
        align 4

vectors: ldr pc,[pc,#$18]
        ldr pc,[pc,#$18]
        ldr pc,[pc,#$18]
        ldr pc,[pc,#$18]
        ldr pc,[pc,#$18]
        ldr pc,[pc,#$18]
        ldr pc,[pc,#$18]
        ldr pc,[pc,#$18]
        word hang,hang,call,hang,refused,hang,interrupt,quick
words:  dw $1234,$5678,$9ABC,$DEF0,$0F1E,$2D3C,$4B5A,$6978
says_cpu: db "CPU OK"
says_tim: db "TIM OK"
says_rtc: db "RTC OK"
says_fls: db "FLS OK"
says_key: db "KEY OK"
says_no: db "NO"
        align 2
font:                                   ; A to Z, three dots in each of five lines, from the left and the top
        dw $5BEF,$0000,$724F,$0000,$72CF,$12CF,$0000,$5BED,$7497
        dw $0000,$5AED,$7249,$5BFD,$5B6B,$7B6F,$13EF,$0000,$5AEB
        dw $79CF,$2497,$7B6D,$0000,$0000,$0000,$25ED,$0000
