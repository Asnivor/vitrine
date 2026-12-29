; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A test ROM for the Saturn, in the place of its BIOS: the memories, the manager, both SH-2s, the SCU's interrupts,
; transfers and DSP, the 68000 with the SCSP, the CD block, and a picture of both VDPs; then it shows what the
; controllers send. A European console does it at the faster clock with 352 dots and 240 lines.
; python tests/roms/saturn/build.py
;
; r8 to r14 stay as they are in every subroutine. gbr: the variables.

        cpu sh2
        org 0

RAM     equ $06000000
VARS    equ $06001000
TEXT    equ $06002000           ; the text again, 32 bytes a line
WORK    equ $06010000
OPEN    equ $20000000           ; past the cache
SCREEN  equ $25E04000
; in VARS
MASK    equ $9792               ; these seven are let through
FAULTS  equ 0
AREA    equ 4
PAD1    equ 8
PAD2    equ 12
SEEN1   equ 16
SEEN2   equ 20
SUM     equ 24                  ; from the second SH-2
COUNTS  equ $06001080           ; of the interrupts: the picture's end, lines, timer 0, DSP, sound, transfers, VDP1

        long start,$06001000,start,$06001000

start:  mov.l @(.control,pc),r1
        mov.l @r1,r0
        mov.l @(.slave,pc),r2
        tst r2,r0
        bf second
        mov.l @(.vars,pc),r0
        ldc r0,gbr
        mov r0,r1
        mov #64,r2
        mov #0,r0
.clear: mov.l r0,@r1
        dt r2
        bf/s .clear
        add #4,r1
        bra go
        nop
        align 4
.control: long $FFFFFFE0
.slave: long $8000
.vars:  long VARS

; ---- the second SH-2: when it is called it adds up a stretch of memory, and calls back ----
second: mov.l @(.stack,pc),sp
        mov.l @(.timer,pc),r1
.wait:  mov.b @r1,r0
        tst #$80,r0
        bt .wait
        mov.l @(.from,pc),r2
        mov.l @(.count,pc),r3
        mov #0,r0
.add:   mov.l @r2+,r4
        dt r3
        bf/s .add
        add r4,r0
        mov.l @(.sum,pc),r1
        mov.l r0,@r1
        mov.l @(.call,pc),r1
        mov.w r0,@r1
.stop:  bra .stop
        nop
        align 4
.stack: long $06000F00
.timer: long $FFFFFE11
.from:  long WORK+OPEN
.count: long $1000
.sum:   long VARS+SUM+OPEN
.call:  long $21800000

; ---- the first one's way ----
go:     mov.l @(.ram,pc),r1     ; every exception goes nowhere, but for ours
        ldc r1,vbr
        mov.l @(.nothing,pc),r0
        mov.l @(.many,pc),r2
.fill:  mov.l r0,@r1
        dt r2
        bf/s .fill
        add #4,r1
        mov.l @(.handlers,pc),r1
        mov.l @(.places,pc),r2
.next:  mov.l @r1+,r3
        tst r3,r3
        bt .set
        mov.l @r1+,r4
        bra .next
        mov.l r4,@r3
.set:   mov.l @(.cache,pc),r1
        mov #$11,r0
        mov.b r0,@r1
        bsr manager
        nop
        bsr picture_registers
        nop
        bsr letters_in
        nop
        mov.l @(.title,pc),r4
        bsr print
        mov #2,r5
        mov.l @(.tests,pc),r8
.each:  mov.l @r8+,r0
        tst r0,r0
        bt .through
        jsr @r0
        nop
        bra .each
        nop
.through: mov.l @(.pads,pc),r0
        jmp @r0
        nop
        align 4
.ram:   long RAM
.nothing: long nothing
.many:  long 128
.handlers: long handlers
.places: long 0
.cache: long $FFFFFE92
.title: long title
.tests: long tests
.pads:  long pads

tests:  long memories,slave,interrupts,transfers,processor,sound,scene,disc,0
title:  db "VITRINE SATURN TEST",0
        align 4

; ---- the interrupts: each adds one to its count ----
handlers: long RAM+$100,on_end,RAM+$108,on_line,RAM+$10C,on_timer,RAM+$114,on_processor
        long RAM+$118,on_sound,RAM+$12C,on_transfer,RAM+$134,on_sprites,0
on_end: mov.l r0,@-sp
        bra count
        mov #0,r0
on_line: mov.l r0,@-sp
        bra count
        mov #4,r0
on_timer: mov.l r0,@-sp
        bra count
        mov #8,r0
on_processor: mov.l r0,@-sp
        bra count
        mov #12,r0
on_sound: mov.l r0,@-sp
        bra count
        mov #16,r0
on_transfer: mov.l r0,@-sp
        bra count
        mov #20,r0
on_sprites: mov.l r0,@-sp
        mov #24,r0
count:  mov.l r1,@-sp
        mov.l @(counts_at,pc),r1
        add r0,r1
        mov.l @r1,r0
        add #1,r0
        mov.l r0,@r1
        mov.l @(scu_mask,pc),r1 ; the SCU has shut itself to all others
        mov.l @(mask_is,pc),r0
        mov.l r0,@r1
        mov.l @sp+,r1
        mov.l @sp+,r0
nothing: rte
        nop
        align 4
counts_at: long COUNTS
scu_mask: long $25FE00A0
mask_is: long MASK

; Waits for the end of the picture.
frame:  mov.l @(.counts,pc),r1
        mov.l @r1,r2
.wait:  mov.l @r1,r0
        cmp/eq r0,r2
        bt .wait
        rts
        nop
        align 4
.counts: long COUNTS

; ---- text ----
; The text at r4, at the place r5: 64 a line. r5 is behind it afterwards.
print:  mov.l @(.screen,pc),r1
        mov.l @(.text,pc),r2
        mov r5,r3
        add r3,r1
        add r3,r1
        mov r5,r0
        and #31,r0
        add r0,r2
        mov r5,r0
        shlr2 r0
        shlr2 r0
        shlr2 r0
        shll2 r0
        shll2 r0
        shll r0
        add r0,r2
.next:  mov.b @r4+,r0
        tst r0,r0
        bt .done
        mov.w r0,@r1
        mov.b r0,@r2
        add #2,r1
        add #1,r2
        bra .next
        add #1,r5
.done:  rts
        nop
        align 4
.screen: long SCREEN
.text:  long TEXT

; r4 as r6 digits, at the place r5.
hex:    sts.l pr,@-sp
        mov.l @(.end,pc),r1
        mov #0,r0
        mov.b r0,@r1
.next:  mov r4,r0
        and #15,r0
        mov #10,r2
        cmp/ge r2,r0
        bf .digit
        add #7,r0
.digit: add #48,r0
        mov.b r0,@-r1
        shlr2 r4
        dt r6
        bf/s .next
        shlr2 r4
        bsr print
        mov r1,r4
        lds.l @sp+,pr
        rts
        nop
        align 4
.end:   long VARS+$7F

; After the name at r4, on the line r5: whether r0 is 0.
verdict: sts.l pr,@-sp
        mov.l r0,@-sp
        mov r5,r0
        shll2 r0
        shll2 r0
        shll2 r0
        add #2,r0
        bsr print
        mov r0,r5
        mov.l @sp+,r0
        tst r0,r0
        mov.l @(.good,pc),r4
        bt .right
        mov.l @(FAULTS,gbr),r0
        add #1,r0
        mov.l r0,@(FAULTS,gbr)
        mov.l @(.bad,pc),r4
.right: bsr print
        nop
        lds.l @sp+,pr
        rts
        nop
        align 4
.good:  long good
.bad:   long bad
good:   db " GOOD",0
bad:    db " FAULT",0
        align 4

; The number r4 with r6 digits after the name at r0, on the line r5.
number: sts.l pr,@-sp
        mov.l r4,@-sp
        mov.l r6,@-sp
        mov r0,r4
        mov r5,r0
        shll2 r0
        shll2 r0
        shll2 r0
        add #2,r0
        bsr print
        mov r0,r5
        mov.l @sp+,r6
        mov.l @sp+,r4
        bsr hex
        nop
        lds.l @sp+,pr
        rts
        nop

; Words to where they belong, from r4: the address, how many, the words; 0 ends it.
put:    mov.l @r4+,r1
        tst r1,r1
        bt .done
        mov.l @r4+,r2
.word:  mov.w @r4+,r0
        mov.w r0,@r1
        dt r2
        bf/s .word
        add #2,r1
        mov r4,r0
        tst #2,r0
        bt put
        bra put
        add #2,r4
.done:  rts
        nop

; ---- the memories ----
memories: sts.l pr,@-sp
        mov.l r9,@-sp
        mov.l r10,@-sp
        mov.l @(.table,pc),r9
        mov #2,r10
.next:  mov.l @r9+,r4           ; the name
        tst r4,r4
        bt .done
        mov.l @r9+,r1           ; from
        mov.l @r9+,r2           ; how many long words
        mov r1,r3
        mov r2,r5
        mov.l @(.start,pc),r6
        mov.l @(.step,pc),r7
.fill:  mov.l r6,@r3
        add r7,r6
        dt r5
        bf/s .fill
        add #4,r3
        mov.l @(.start,pc),r6
        mov #0,r0
.check: mov.l @r1+,r3
        cmp/eq r3,r6
        bt .same
        add #1,r0
.same:  dt r2
        bf/s .check
        add r7,r6
        bsr verdict
        mov r10,r5
        bra .next
        add #1,r10
.done:  mov.l @(.backup,pc),r1  ; which has every other byte, from the middle on
        mov #0,r2
        mov #0,r3
.bytes: mov r2,r0
        mov.b r0,@r1
        add #1,r1
        mov.b r0,@r1
        add #1,r2
        mov #64,r0
        cmp/eq r0,r2
        bf/s .bytes
        add #1,r1
        mov.l @(.backup,pc),r1
        mov #0,r2
.look:  mov.w @r1+,r0
        extu.b r0,r0
        cmp/eq r0,r2
        bt .kept
        add #1,r3
.kept:  add #1,r2
        mov #64,r0
        cmp/eq r0,r2
        bf .look
        mov r3,r0
        mov.l @(.backup_name,pc),r4
        bsr verdict
        mov r10,r5
        add #1,r10
        mov.l @(.slot,pc),r1    ; 4M in the slot?
        mov.b @r1,r0
        cmp/eq #$5C,r0
        bf .none
        mov.l @(.cartridge,pc),r1
        mov.l @(.apart,pc),r2
        mov r1,r3
        add r2,r3
        mov.l r1,@r1
        mov.l r3,@r3
        mov.l @r1,r0
        sub r1,r0
        mov.l @r3,r5
        sub r3,r5
        or r5,r0
        mov.l @(.cartridge_name,pc),r4
        bsr verdict
        mov r10,r5
        bra .out
        nop
.none:  mov r10,r5
        shll2 r5
        shll2 r5
        shll2 r5
        add #2,r5
        mov.l @(.no_cartridge,pc),r4
        bsr print
        nop
.out:   mov.l @sp+,r10
        mov.l @sp+,r9
        lds.l @sp+,pr
        rts
        nop
        align 4
.table: long memory_table
.start: long $01234567
.step:  long $1357ABCF
.backup: long $20184000
.backup_name: long backup_name
.slot:  long $24FFFFFF
.cartridge: long $22400000
.apart: long $3FFFF0
.cartridge_name: long cartridge_name
.no_cartridge: long no_cartridge
memory_table: long high_name,WORK,$30000,low_name,$20200000,$40000,sprite_name,$25C40000,$2000
        long picture_name,$25E70000,$2000,sound_name,$25A08000,$2000,0
high_name: db "HIGH RAM",0
low_name: db "LOW RAM",0
sprite_name: db "VDP1 RAM",0
picture_name: db "VDP2 RAM",0
sound_name: db "SOUND RAM",0
backup_name: db "BACKUP RAM",0
cartridge_name: db "CARTRIDGE RAM",0
no_cartridge: db "NO CARTRIDGE RAM",0
        align 4

; ---- the manager ----
; The command r4.
order:  mov.l @(.ports,pc),r1
.busy:  mov.b @(2,r1),r0
        tst #1,r0
        bf .busy
        mov #1,r0
        mov.b r0,@(2,r1)
        add #-66,r1
        mov r4,r0
        mov.b r0,@(0,r1)
        add #66,r1
.wait:  mov.b @(2,r1),r0
        tst #1,r0
        bf .wait
        rts
        nop
        align 4
.ports: long $20100061

; Who and when it is; a European console goes to its faster clock.
manager: sts.l pr,@-sp
        mov.l @(.in,pc),r1
        mov #1,r0
        mov.b r0,@r1
        mov #0,r0
        mov.b r0,@(2,r1)
        mov #-16,r0
        mov.b r0,@(4,r1)
        bsr order
        mov #$10,r4
        mov.l @(.out,pc),r1
        mov.b @(18-8,r1),r0     ; OREG9, eight bytes on
        mov.l r0,@(AREA,gbr)
        and #15,r0
        cmp/eq #12,r0
        bf .slow
        bsr order
        mov #$0E,r4
.slow:  lds.l @sp+,pr
        rts
        nop
        align 4
.in:    long $20100001
.out:   long $20100029

; ---- the other SH-2 ----
slave:  sts.l pr,@-sp
        mov.l @(.from,pc),r1
        mov.l @(.count,pc),r2
        mov #0,r0
        mov #0,r3
.fill:  mov.l r3,@r1
        add r3,r0
        add #3,r3
        dt r2
        bf/s .fill
        add #4,r1
        mov.l r0,@-sp
        bsr order
        mov #2,r4
        mov.l @(.pause,pc),r1
.start: dt r1
        bf .start
        mov.l @(.call,pc),r1
        mov.w r0,@r1
        mov.l @(.timer,pc),r1
        mov.l @(.long,pc),r2
.wait:  mov.b @r1,r0
        tst #$80,r0
        bf .called
        dt r2
        bf .wait
.called: mov.l @(.sum,pc),r1
        mov.l @r1,r0
        mov.l @sp+,r1
        sub r1,r0
        mov.l @(.name,pc),r4
        bsr verdict
        mov #9,r5
        lds.l @sp+,pr
        rts
        nop
        align 4
.from:  long WORK+OPEN
.count: long $1000
.pause: long $1000
.long:  long $100000
.call:  long $21000000
.timer: long $FFFFFE11
.sum:   long VARS+SUM+OPEN
.name:  long slave_name
slave_name: db "SECOND SH-2",0
        align 4

; ---- the interrupts of the picture ----
interrupts: sts.l pr,@-sp
        mov.l @(.control,pc),r1 ; the vectors come from the SCU
        mov #1,r0
        mov.w r0,@r1
        mov.l @(.scu,pc),r1
        mov.l @(.mask,pc),r0
        mov.l r0,@r1
        add #-16,r1
        mov #100,r0
        mov.l r0,@r1            ; timer 0 at line 100
        mov #1,r0
        mov.l r0,@(8,r1)
        mov #0,r0
        ldc r0,sr
        bsr frame
        nop
        mov.l @(.counts,pc),r1
        mov.l @(4,r1),r0
        mov.l r0,@-sp
        mov.l @(8,r1),r0
        mov.l r0,@-sp
        bsr frame
        nop
        mov.l @(.counts,pc),r1
        mov.l @(8,r1),r4
        mov.l @sp+,r0
        sub r0,r4
        mov.l @(4,r1),r0
        mov.l @sp+,r2
        sub r2,r0
        shll8 r0
        add r0,r4
        mov.l @(.name,pc),r0
        mov #6,r6
        bsr number
        mov #10,r5
        lds.l @sp+,pr
        rts
        nop
        align 4
.control: long $FFFFFEE0
.scu:   long $25FE00A0
.mask:  long MASK
.counts: long COUNTS
.name:  long lines_name
lines_name: db "LINES ",0
        align 4

; ---- the SCU's transfers: one at once, and one from a list ----
transfers: sts.l pr,@-sp
        mov.l @(.scu,pc),r1
        mov.l @(.from,pc),r0
        mov.l r0,@r1
        mov.l @(.to,pc),r0
        mov.l r0,@(4,r1)
        mov.l @(.size,pc),r0
        mov.l r0,@(8,r1)
        mov.l @(.steps,pc),r0
        mov.l r0,@(12,r1)
        mov #7,r0
        mov.l r0,@(20,r1)
        mov.l @(.on,pc),r0
        mov.l r0,@(16,r1)
        bsr settle
        nop
        mov.l @(.list,pc),r2
        mov.l @(.list_rom,pc),r3
        mov #6,r4
.copy:  mov.l @r3+,r0
        mov.l r0,@r2
        dt r4
        bf/s .copy
        add #4,r2
        mov.l @(.scu,pc),r1
        add #32,r1
        mov.l @(.list,pc),r0
        mov.l r0,@(4,r1)
        mov.l @(.steps,pc),r0
        mov.l r0,@(12,r1)
        mov.l @(.by_list,pc),r0
        mov.l r0,@(20,r1)
        mov.l @(.on,pc),r0
        mov.l r0,@(16,r1)
        bsr settle
        nop
        mov.l @(.source,pc),r1  ; what came: $400 bytes as they were, then two parts the other way round
        mov.l @(.target,pc),r2
        mov.l @(.words,pc),r3
        mov #0,r0
.check: mov.l @r1+,r4
        mov.l @r2+,r5
        cmp/eq r4,r5
        bt .same
        add #1,r0
.same:  dt r3
        bf .check
        mov.l @(.source,pc),r1
        mov.l @(.second,pc),r2
        mov.l @r1,r4
        mov.l @(16,r2),r5
        cmp/eq r4,r5
        bt .first
        add #1,r0
.first: mov.l @(16,r1),r4
        mov.l @r2,r5
        cmp/eq r4,r5
        bt .both
        add #1,r0
.both:  mov.l @(.name,pc),r4
        bsr verdict
        mov #11,r5
        lds.l @sp+,pr
        rts
        nop
        align 4
.scu:   long $25FE0000
.from:  long WORK
.to:    long $05E70000
.size:  long $400
.steps: long $101
.on:    long $101
.list:  long $06008000+OPEN
.list_rom: long .entries
.by_list: long $01000007
.source: long WORK+OPEN
.target: long $25E70000
.words: long $100
.second: long $25C40000
.name:  long transfers_name
.entries: long 16,$05C40000,WORK+16,16,$05C40010,WORK+$80000000
transfers_name: db "TRANSFERS",0
        align 4
settle: mov.l @(.pause,pc),r0
.wait:  dt r0
        bf .wait
        rts
        nop
        align 4
.pause: long $1000

; ---- the SCU's DSP: 3*7 + 5*11 + -2*13 + 100*1000 ----
processor: sts.l pr,@-sp
        mov.l @(.port,pc),r1
        mov.l @(.start,pc),r0
        mov.l r0,@r1
        mov.l @(.program,pc),r2
        mov #11,r3
.load:  mov.l @r2+,r0
        dt r3
        bf/s .load
        mov.l r0,@(4,r1)
        mov #0,r0
        mov.l r0,@(8,r1)
        mov #4,r3
.first: mov.l @r2+,r0
        dt r3
        bf/s .first
        mov.l r0,@(12,r1)
        mov #64,r0
        mov.l r0,@(8,r1)
        mov #4,r3
.other: mov.l @r2+,r0
        dt r3
        bf/s .other
        mov.l r0,@(12,r1)
        mov.l @(.run,pc),r0
        mov.l r0,@r1
        bsr settle
        nop
        mov.l @(.port,pc),r1
        mov.l @(.result,pc),r0
        mov.l r0,@(8,r1)
        mov.l @(12,r1),r0
        mov.l @(.wanted,pc),r2
        sub r2,r0
        mov.l @(.counts,pc),r1  ; and its interrupt
        mov.l @(12,r1),r2
        mov #1,r3
        sub r3,r2
        or r2,r0
        mov.l @(.name,pc),r4
        bsr verdict
        mov #12,r5
        lds.l @sp+,pr
        rts
        nop
        align 4
.port:  long $25FE0080
.start: long $8000
.run:   long $18000
.result: long $80
.wanted: long 21+55-26+100000
.counts: long COUNTS
.program: long dsp_program
.name:  long processor_name
CLEAR   equ 1<<17
KEEP    equ 2<<17
TOP     equ 1<<12               ; mov #n,...
LOADS   equ 1<<25|4<<20|1<<19|5<<14 ; mov mc0,x  mov mc1,y
TIMES   equ 2<<23               ; mov mul,p
ADDS    equ 6<<26               ; ad2
dsp_program:
        long CLEAR|TOP|$C<<8, TOP|$D<<8, TOP|$E<<8, LOADS, TIMES|LOADS, ADDS|KEEP|TIMES|LOADS, ADDS|KEEP|TIMES|LOADS
        long ADDS|KEEP|TIMES, ADDS|KEEP|$3209, $F8000000, 0
        long 3,5,-2,100, 7,11,13,1000
processor_name: db "SCU DSP",0
        align 4

; ---- the 68000 and the SCSP ----
sound:  sts.l pr,@-sp
        bsr order
        mov #7,r4
        mov.l @(.chip,pc),r1
        mov.w @(.volume,pc),r0
        mov.w r0,@r1
        mov.l @(.from,pc),r1
        mov.l @(.to,pc),r2
        mov.l @(.words,pc),r3
.copy:  mov.w @r1+,r0
        mov.w r0,@r2
        dt r3
        bf/s .copy
        add #2,r2
        bsr order
        mov #6,r4
        mov #12,r3              ; it needs a few frames
.wait:  bsr frame
        nop
        dt r3
        bf .wait
        mov.l @(.said,pc),r1
        mov.w @r1,r4            ; how often its timer has called it in that time
        extu.w r4,r4
        mov.l @(.name,pc),r0
        mov #4,r6
        bsr number
        mov #13,r5
        mov.l @(.said,pc),r1
        mov.w @(2,r1),r0        ; its sum
        extu.w r0,r0
        mov.l @(.wanted,pc),r2
        sub r2,r0
        mov.l @(.counts,pc),r1  ; and its call to us
        mov.l @(16,r1),r2
        mov #1,r3
        sub r3,r2
        or r2,r0
        mov.l @(.done,pc),r4
        bsr verdict
        mov #14,r5
        lds.l @sp+,pr
        rts
        nop
.volume: dwbe $0208
        align 4
.chip:  long $25B00400
.from:  long driver
.to:    long $25A00000
.words: long (driver_end-driver)>>1
.said:  long $25A07000
.wanted: long 5050
.counts: long COUNTS
.name:  long timer_name
.done:  long sound_done
timer_name: db "68000 TIMER ",0
sound_done: db "68000",0
        align 4

; ---- the picture ----
picture_registers: sts.l pr,@-sp
        mov.l @(.table,pc),r4
        bsr put
        nop
        mov.l @(AREA,gbr),r0
        and #15,r0
        cmp/eq #12,r0
        bf .usual
        mov.l @(.wide,pc),r4
        bsr put
        nop
.usual: lds.l @sp+,pr
        rts
        nop
        align 4
.table: long registers
.wide:  long registers_wide
registers:
        long $25F80000,8
        dwbe $8000,0,0,0,0,0,0,$03E0
        long $25F80010,24
        dwbe $04EE,$EEEE,$5EEE,$EEEE,$EEEE,$EEEE,$EEEE,$EEEE
        dwbe $0001,0,0,0,$0200,$1000,$0100,0       ; the letters first
        dwbe $8000,0,0,0,$800C,0,$0010,0
        long $25F80040,24
        dwbe $0202,$0202,0,0,0,0,0,0,$2020,$2020,$2020,$2020,$2020,$2020,$2020,$2020
        dwbe 0,0,0,0,0,0,0,0
        long $25F80070,24
        dwbe 0,0,0,0,1,0,1,0,0,0,0,0,1,0,1,0,0,0,0,0,0,$0200,0,0
        long $25F800A0,24
        dwbe 0,0,0,$9000,0,0,0,$A000,0,0,0,0,0,0,0,$8000
        dwbe 400,150,560,190,0,0,0,0
        long $25F800D0,32
        dwbe $0200,0,0,0,0,0,0,0,$0020,0,0,$0032,0,0,$0002,0
        dwbe $0505,$0505,$0505,$0505,$0207,0,$0001,0
        dwbe 0,0,0,0,$0F00,0,0,0
        long $25F80110,8
        dwbe 0,0,0,0,0,0,0,0
        long $25F00000,4
        dwbe 0,$FFFF,$83FF,$801F
        long $25E14000,1
        dwbe $A104
        dwbe 0
        long 0
registers_wide:
        long $25F80000,1
        dwbe $8011
        dwbe 0
        long 0

; The letters, in cells of four bits a dot, and a clean page.
letters_in: mov.l @(.from,pc),r1
        mov.l @(.to,pc),r2
        mov.w @(.lines,pc),r3
.line:  mov.b @r1+,r4
        shll16 r4
        shll8 r4
        mov #0,r5
        mov #8,r6
.dot:   shll2 r5
        shll2 r5
        shll r4
        movt r0
        dt r6
        bf/s .dot
        or r0,r5
        mov.l r5,@r2
        dt r3
        bf/s .line
        add #4,r2
        mov.l @(.page,pc),r1
        mov.l @(.places,pc),r2
        mov.l @(.blanks,pc),r0
.clear: mov.l r0,@r1
        dt r2
        bf/s .clear
        add #4,r1
        mov.l @(.text,pc),r1
        mov.w @(.lines,pc),r2
        shlr r2
        mov r0,r3
        shll8 r3
        or r3,r0
.words: mov.l r0,@r1
        dt r2
        bf/s .words
        add #4,r1
        rts
        nop
.lines: dwbe 512
        align 4
.from:  long letters
.to:    long $25E00400
.page:  long SCREEN
.places: long $800
.blanks: long $00200020
.text:  long TEXT

; Two planes behind the letters, one of them turned, and the VDP1's list.
scene:  sts.l pr,@-sp
        mov.l @(.bitmap,pc),r1  ; slanting bars, 512 by 256 with four bits a dot
        mov #0,r2               ; the line
.row:   mov r2,r3
        shlr2 r3
        shlr r3
        mov #64,r4
.eight: mov r3,r0
        and #15,r0
        mov r0,r5
        shll2 r5
        shll2 r5
        or r0,r5
        mov r5,r0
        shll8 r5
        or r0,r5
        extu.w r5,r5
        mov r5,r0
        shll16 r5
        or r0,r5
        mov.l r5,@r1
        add #1,r3
        dt r4
        bf/s .eight
        add #4,r1
        add #1,r2
        mov.w @(.rows,pc),r0
        cmp/eq r0,r2
        bf .row
        mov.l @(.waves,pc),r1   ; how far each line is moved
        mov.l @(.line_table,pc),r2
        mov.w @(.rows,pc),r3
.wave:  mov r3,r0
        and #31,r0
        mov #16,r4
        cmp/gt r4,r0
        bf .up
        neg r0,r0
        add #32,r0
.up:    shll16 r0
        mov.l r0,@r2
        dt r3
        bf/s .wave
        add #4,r2
        mov.l @(.map,pc),r1     ; the turned plane: 64 by 64 cells of 64 bytes, sixteen kinds
        mov #0,r2
.cell:  mov r2,r0
        shlr2 r0
        shlr2 r0
        shlr2 r0
        xor r2,r0
        and #15,r0
        shll r0
        mov.w r0,@r1
        add #1,r2
        mov.w @(.cells,pc),r0
        cmp/eq r0,r2
        bf/s .cell
        add #2,r1
        mov.l @(.dots,pc),r1
        mov #0,r2
.dot:   mov r2,r0
        shlr2 r0
        and #$F0,r0
        mov r0,r3
        mov r2,r0
        and #7,r0
        or r3,r0
        mov r2,r3
        shlr2 r3
        shlr r3
        mov r0,r4
        mov r3,r0
        and #7,r0
        add r4,r0
        add #1,r0
        mov.b r0,@r1
        add #1,r2
        mov.w @(.bytes,pc),r0
        cmp/eq r0,r2
        bf/s .dot
        add #1,r1
        mov.l @(.colours,pc),r1 ; 768 of them from the 256th on
        mov.l @(.shade,pc),r2
        mov.l @(.first,pc),r0
        mov.w @(.shades,pc),r3
.colour: mov.w r0,@r1
        add r2,r0
        dt r3
        bf/s .colour
        add #2,r1
        mov.l @(.tables,pc),r4
        bsr put
        nop
        mov.l @(.picture,pc),r1 ; a sprite of 16 by 16 dots in RGB
        mov #0,r2
.rgb:   mov r2,r0
        and #15,r0
        shll r0
        mov r0,r3
        mov r2,r0
        and #$F0,r0
        shll2 r0
        or r3,r0
        mov.l @(.blue,pc),r3
        or r3,r0
        mov.w r0,@r1
        add #1,r2
        mov.w @(.rows,pc),r0
        cmp/eq r0,r2
        bf/s .rgb
        add #2,r1
        mov.l @(.counts,pc),r1
        mov.l @(24,r1),r0
        mov.l r0,@-sp
        mov.l @(.sprites,pc),r4 ; the VDP1 begins with the next picture
        bsr put
        nop
        bsr frame
        nop
        bsr frame
        nop
        bsr frame
        nop
        mov.l @(.counts,pc),r1
        mov.l @(24,r1),r4
        mov.l @sp+,r0
        sub r0,r4
        mov.l @(.name,pc),r0
        mov #2,r6
        bsr number
        mov #15,r5
        lds.l @sp+,pr
        rts
        nop
.rows:  dwbe 256
.cells: dwbe 4096
.bytes: dwbe 1024
.shades: dwbe 768
        align 4
.bitmap: long $25E20000
.waves: long 0
.line_table: long $25E12000
.map:   long $25E40000
.dots:  long $25E60000
.colours: long $25F00200
.shade: long $0C63
.first: long $8421
.tables: long scene_tables
.picture: long $25C10000
.blue:  long $C000
.counts: long COUNTS
.sprites: long sprite_registers
.name:  long lists_name
lists_name: db "VDP1 LISTS ",0
        align 4

ONE     equ $10000
COS     equ $0DD8               ; of 30 degrees, times 4096; and halves
scene_tables:
        long $25E10000,48       ; how the plane is turned about the picture's middle
        dwbe 0,0,0,0,0,0,0,0,1,0,1,0,0,0
        dwbe 0,$DD80,$FFFF,$8000,0,0,0,$8000,0,$DD80,0,0
        dwbe 160,112,0,0,160,112,0,0,0,0,0,0,1,0,1,0,0,0,0,0,0,0
        long $25F80020,1
        dwbe $0013
        dwbe 0
        long $25C10200,16       ; an arrow in 16 colours, eight by eight
        dwbe $1111,$1110,$1222,$2100,$1222,$1000,$1222,$2100,$1212,$2210,$1101,$2221,$1000,$1221,$0000,$0110
        long $25C10240,4        ; four colours for the corners
        dwbe $801F,$83E0,$FC00,$FFFF
        long $25C00000,176
        dwbe 9,0,0,0,0,0, 0,0,0,0,351,255,0,0,0,0
        dwbe 10,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0
        dwbe 0,0,0,$20,$2040,$0108, 200,20,0,0,0,0,0,0,0,0
        dwbe $30,0,0,$20,$2040,$0108, 220,20,0,0,0,0,0,0,0,0
        dwbe 1,0,0,$30,$2040,$0108, 240,16,0,0,279,39,0,0,0,0
        dwbe 2,0,$0028,0,$2000,$0210, 210,60,280,50,300,110,200,100,0,0
        dwbe 4,0,$0004,$C210,0,0, 60,150,140,140,150,200,40,190,$2048,0
        dwbe 4,0,$0100,$83FF,0,0, 100,160,190,165,180,205,110,210,0,0
        dwbe 5,0,0,$FC1F,0,0, 190,130,300,130,290,210,200,205,0,0
        dwbe 6,0,$0004,$C210,0,0, 10,215,310,195,0,0,0,0,$2048,0
        dwbe $8000,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0
        long 0
sprite_registers:
        long $25D00000,6
        dwbe 0,0,2,0,0,$58FF
        long 0

; ---- the disc ----
; A command from r4 (a table of four words), to the CD block; its answers are at r9 afterwards.
ask:    mov.l @(.flags,pc),r1
        mov.w @(.asked,pc),r0
        mov.w r0,@r1            ; takes the last answer's flag back
        mov.l @(.words,pc),r2
        mov #4,r3
.put:   mov.w @r4+,r0
        mov.w r0,@r2
        dt r3
        bf/s .put
        add #4,r2
.wait:  mov.w @r1,r0
        tst #1,r0
        bt .wait
        mov.l @(.words,pc),r2
        mov.l @(.answers,pc),r9
        mov #4,r3
.get:   mov.w @r2,r0
        extu.w r0,r0
        mov.l r0,@r9
        add #4,r9
        dt r3
        bf/s .get
        add #4,r2
        add #-16,r9
        rts
        nop
.asked: dwbe $FFFE
        align 4
.flags: long $25890008
.words: long $25890018
.answers: long VARS+$C0

; Waits for any of the flags r4 of the CD block, whose word is r0 then.
flag:   mov.l @(.flags,pc),r1
        mov.l @(.long,pc),r2
.wait:  mov.w @r1,r0
        tst r4,r0
        bf .there
        dt r2
        bf .wait
.there: rts
        extu.w r0,r0
        align 4
.flags: long $25890008
.long:  long $200000

disc:   sts.l pr,@-sp
        mov.l r9,@-sp
        mov.l r10,@-sp
        mov.l r11,@-sp
        mov.l @(.words,pc),r1   ; it says its name first
        mov.w @r1,r0
        cmp/eq #$43,r0
        mov #0,r0
        bt .name
        mov #1,r0
.name:  mov.l @(.block,pc),r4
        bsr verdict
        mov #16,r5
        mov.l @(.initial,pc),r4
        bsr ask
        nop
        mov #120,r11            ; until it stands still
.spin:  bsr frame
        nop
        mov.l @(.status,pc),r4
        bsr ask
        nop
        mov.l @r9,r0
        shlr8 r0
        and #15,r0
        cmp/eq #7,r0
        bt .none
        cmp/eq #1,r0
        bt .ready
        dt r11
        bf .spin
.none:  mov.l @(.no_disc,pc),r4
        mov.w @(.place,pc),r5
        bsr print
        nop
        bra .out
        nop
.place: dwbe 17*64+2
        align 4
.words: long $25890018
.block: long block_name
.initial: long ask_initial
.status: long ask_status
.no_disc: long no_disc

.ready: mov.l @(.genuine,pc),r4 ; whose disc it is
        bsr ask
        nop
        mov.w @(.files,pc),r4
        bsr flag
        nop
        mov.l @(.whose,pc),r4
        bsr ask
        nop
        mov.l @(4,r9),r4
        mov.l @(.kind,pc),r0
        mov #4,r6
        bsr number
        mov #17,r5
        mov.l @(.contents,pc),r4 ; the tracks
        bsr ask
        nop
        bsr flag
        mov #2,r4
        mov.l @(.port,pc),r1
        mov #102,r3
        mov #0,r10
.track: mov.l @r1,r0
        dt r3
        bf/s .track
        add r0,r10
        mov.l @(.finish,pc),r4
        bsr ask
        nop
        mov r10,r4
        mov.l @(.tracks,pc),r0
        mov #8,r6
        bsr number
        mov #18,r5
        mov.l @(.connect,pc),r4 ; eight sectors from the sixteenth on
        bsr ask
        nop
        mov.l @(.length,pc),r4
        bsr ask
        nop
        mov.l @(.play,pc),r4
        bsr ask
        nop
        mov.w @(.most,pc),r11
.read:  bsr frame
        nop
        mov.l @(.count,pc),r4
        bsr ask
        nop
        mov.l @(12,r9),r0
        cmp/eq #8,r0
        bt .here
        dt r11
        bf .read
.here:  mov.l @(.fetch,pc),r4
        bsr ask
        nop
        bsr flag
        mov #2,r4
        mov.l @(.scu,pc),r1     ; by the SCU
        mov.l @(.port_bus,pc),r0
        mov.l r0,@r1
        mov.l @(.to,pc),r0
        mov.l r0,@(4,r1)
        mov.l @(.size,pc),r0
        mov.l r0,@(8,r1)
        mov #2,r0
        mov.l r0,@(12,r1)
        mov #7,r0
        mov.l r0,@(20,r1)
        mov.w @(.on,pc),r0
        mov.l r0,@(16,r1)
        bsr frame
        nop
        bsr frame
        nop
        mov.l @(.finish,pc),r4
        bsr ask
        nop
        mov.l @(4,r9),r10       ; as many words as there were
        mov.l @(.half,pc),r0
        sub r0,r10
        mov.l @(.loaded,pc),r1
        mov.l @(.longs,pc),r2
        mov #0,r0
.sum:   mov.l @r1+,r3
        dt r2
        bf/s .sum
        add r3,r0
        mov.l @r1,r3
        sub r3,r0
        or r10,r0
        mov.l @(.data,pc),r4
        bsr verdict
        mov #19,r5
        mov.l @(.music,pc),r4   ; and the second track is heard
        bsr ask
        nop
.out:   mov.l @sp+,r11
        mov.l @sp+,r10
        mov.l @sp+,r9
        lds.l @sp+,pr
        rts
        nop
.files: dwbe $200
.most:  dwbe 200
.on:    dwbe $101
        align 4
.genuine: long ask_genuine
.whose: long ask_whose
.kind:  long kind_name
.contents: long ask_contents
.port:  long $25818000
.port_bus: long $05818000
.finish: long ask_finish
.tracks: long tracks_name
.connect: long ask_connect
.length: long ask_length
.play:  long ask_play
.count: long ask_count
.fetch: long ask_fetch
.scu:   long $25FE0000
.to:    long WORK
.size:  long 8*2048
.half:  long 4*2048
.loaded: long WORK+OPEN
.longs: long 8*512-1
.data:  long data_name
.music: long ask_music

ask_status: dwbe 0,0,0,0
ask_initial: dwbe $0400,0,0,$040F
ask_genuine: dwbe $E000,0,0,0
ask_whose: dwbe $E100,0,0,0
ask_contents: dwbe $0200,0,0,0
ask_finish: dwbe $0600,0,0,0
ask_connect: dwbe $3000,0,0,0
ask_length: dwbe $6000,0,0,0
ask_play: dwbe $1080,166,$0080,8
ask_count: dwbe $5100,0,0,0
ask_fetch: dwbe $6300,0,0,8
ask_music: dwbe $1000,$0201,0,$0201
block_name: db "CD BLOCK",0
no_disc: db "NO DISC",0
kind_name: db "DISC ",0
tracks_name: db "TRACKS ",0
data_name: db "DATA",0
        align 4

; ---- what the controllers send, for ever ----
pads:   bsr frame
        nop
        mov.l @(.in,pc),r1
        mov #0,r0
        mov.b r0,@r1
        mov #8,r0
        mov.b r0,@(2,r1)
        mov #-16,r0
        mov.b r0,@(4,r1)
        bsr order
        mov #$10,r4
        mov.l @(.out,pc),r1     ; the first: its kind and three bytes; then the second one
        mov.l @(.kinds,pc),r7
        bsr take
        nop
        mov.l r5,@(0,r7)
        bsr take
        nop
        mov.l r5,@(4,r7)
        mov #0,r11
.show:  mov.l @(.kinds,pc),r7
        mov r11,r0
        mov.l @(r0,r7),r4
        mov r4,r3               ; which bits have been 0
        not r3,r3
        add #8,r0
        mov.l @(r0,r7),r2
        or r3,r2
        mov.l r2,@(r0,r7)
        mov r11,r5
        shlr2 r5
        add #20,r5
        mov #8,r6
        mov.l @(.name,pc),r0
        bsr number
        nop
        mov.l @(.kinds,pc),r7
        mov r11,r0
        add #8,r0
        mov.l @(r0,r7),r4
        add #1,r5
        bsr hex
        mov #8,r6
        add #4,r11
        mov r11,r0
        cmp/eq #8,r0
        bf .show
        mov.l @(FAULTS,gbr),r0
        mov r0,r4
        mov.l @(.faults,pc),r0
        mov #2,r6
        bsr number
        mov #22,r5
        bra pads
        nop
        align 4
.in:    long $20100001
.out:   long $20100021
.kinds: long VARS+PAD1
.name:  long pads_name
.faults: long faults_name
pads_name: db "PORT ",0
faults_name: db "COUNT OF ERRORS ",0
        align 4
; What is in a socket, from r1 on: r5, its kind and up to three bytes.
take:   mov.b @r1,r0
        add #2,r1
        and #15,r0
        tst r0,r0
        bt/s .empty
        mov #-1,r5
        mov.b @r1,r0
        add #2,r1
        extu.b r0,r5
        and #15,r0
        mov r0,r2
        mov #3,r3
.byte:  mov.b @r1,r0
        extu.b r0,r0
        cmp/pl r2
        bf .past
        add #2,r1
        bra .add
        add #-1,r2
.past:  mov #0,r0
.add:   shll8 r5
        dt r3
        bf/s .byte
        or r0,r5
.rest:  cmp/pl r2               ; longer ones
        bf .empty
        add #2,r1
        bra .rest
        add #-1,r2
.empty: rts
        nop

        align 4
letters: font 8

; ---- the 68000's program ----
        align 4
driver:
        cpu 68000
CHIP    equ $100000
        dwbe 0,$6000,0,begin-driver
        ds $60
        dwbe 0,tick-driver      ; level 2, at $68
        ds $94
begin:  move #$2700,sr
        lea CHIP,a0
        clr.w $7000
        moveq #0,d0             ; the numbers up to 100
        moveq #100,d1
.sum:   add.w d1,d0
        dbra d1,.sum
        move.w d0,$7002
        lea $2000,a1            ; a wave of 64 samples
        moveq #0,d1
.wave:  move.w d1,d2
        lsl.w #8,d2
        lsl.w #3,d2
        sub.w #$8000,d2
        cmp.w #32,d1
        blt .up
        neg.w d2
.up:    asr.w #1,d2
        move.w d2,(a1)+
        addq.w #1,d1
        cmp.w #64,d1
        bne .wave
        lea slots-driver,a1
        moveq #3,d1
        move.l a0,a2
.slot:  moveq #11,d2
        move.l a2,a3
        addq.l #2,a3
        addq.l #2,a1
.word:  move.w (a1)+,(a3)+
        dbra d2,.word
        lea 32(a2),a2
        dbra d1,.slot
        move.w #$00FF,$216(a0)  ; the CD's music, left and right
        move.w #$00EF,$236(a0)
        move.w #$0820,(a0)      ; the keys, the last one for all
        move.w #$0820,$20(a0)
        move.w #$0820,$40(a0)
        move.w #$1830,$60(a0)
        move.w #$0200,$418(a0)  ; timer A, every 1024 samples
        clr.w $424(a0)
        move.w #$40,$426(a0)
        clr.w $428(a0)
        move.w #$40,$422(a0)
        move.w #$40,$41E(a0)
        move.w #$20,$42A(a0)    ; and a call to the SH-2
        move.w #$20,$42C(a0)
        move #$2000,sr
.rest:  bra .rest
tick:   move.w #$40,CHIP+$422
        move.w #$0200,CHIP+$418
        addq.w #1,$7000
        rte
; the first word is written with the key; then where, the loop, the envelope, the level, who modulates, pitch, LFO, outputs
slots:  dwbe 0,$2000,0,63,$001F,$001F,$0040,0,$0000,0,0,$C000
        dwbe 0
        dwbe 0,$2000,0,63,$001F,$001F,$0050,0,$0800,0,0,$BF00
        dwbe 0
        dwbe 0,$2000,0,63,$001F,$001F,$0050,$A800,$0100,0,0,$AF00
        dwbe 0
        dwbe 0,$2000,0,63,$10DF,$0105,$0040,0,$1100,$8142,0,$C000
        dwbe 0
driver_end:
