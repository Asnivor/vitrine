; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Vitrine's own test ROM for Casio's Loopy, in the place of the 32K inside the processor: the memories, the sums, what
; the SH-1 hasn't got yet, the picture's interrupts, a timer, DMA, the converter, a cartridge, a bitmap with a map and
; an object on the other screen, three notes, every key, and a sticker.
; python tools/testrom/asm.py tests/roms/loopy/loopy.asm tests/roms/loopy/loopy.rom.bin --size 0x8000

        cpu sh2                         ; only what the SH-1 has too
        org 0
RAM     equ $09000000
FRAMES  equ RAM                         ; counted by the interrupts
MATCHES equ RAM+4
THIRDS  equ RAM+8
TRAPS   equ RAM+12
UNKNOWN equ RAM+16
LINE    equ RAM+20
LOG     equ RAM+$1000                   ; the text again, 40 bytes a line
BLOCK   equ RAM+$2000                   ; 4K that DMA moves
COLOURS equ RAM+$4000
JOB     equ RAM+$5000
BITMAP  equ $0C000000
TILES   equ $0C040000
OBJECTS equ $0C050000
PALETTE equ $0C051000
VIDEO   equ $0C058000
CHIP    equ $05FFFE00

        long start,$0F000400,start,$0F000400
        long unknown,fault,fault,fault,fault,fault,fault,frame
        long fault,fault,fault,fault,fault,fault,fault,fault,fault,fault
        long fault,fault,fault,fault,fault,fault,fault,fault,fault,fault
        long fault,fault,fault,fault,fault,fault,fault,fault
        long trap                       ; 40
        long fault,fault,fault,fault,fault,fault,fault,fault,fault,fault,fault,fault
        long fault,fault,fault,fault,fault,fault,fault,fault,fault,fault,fault
        long match,fault,third,fault    ; 64

        org $0400
fault:  bra fault
        nop

; Each of these counts one of the numbers at the memory's start.
frame:  mov.l r0,@-sp
        bra count
        mov #FRAMES-RAM,r0
match:  mov.l r0,@-sp
        bra count
        mov #MATCHES-RAM,r0
third:  mov.l r0,@-sp
        bra count
        mov #THIRDS-RAM,r0
trap:   mov.l r0,@-sp
        bra count
        mov #TRAPS-RAM,r0
; an instruction that isn't one: go on after it
unknown: mov.l r0,@-sp
        mov.l @(4,sp),r0
        add #2,r0
        mov.l r0,@(4,sp)
        mov #UNKNOWN-RAM,r0
count:  mov.l r1,@-sp
        mov.l r2,@-sp
        mov.l @(c_ram,pc),r1
        add r0,r1
        mov.l @r1,r2
        add #1,r2
        mov.l r2,@r1
        mov.l @sp+,r2
        mov.l @sp+,r1
        mov.l @sp+,r0
        rte
        nop
        align 4
c_ram:  long RAM

; ---- the places that the console's own ROM prints from ----
        org $06D4
print_seal: mov.l r14,@-sp
        bra print_end
        nop
        org $0FD0
print_end: nop
        rts
        mov.l @sp+,r14

        org $2000
; ---- the memory: every long word holds its own address ----
start:  mov.l @(s_ram,pc),r1
        mov.l @(s_top,pc),r2
        mov r1,r3
.fill:  mov.l r3,@r3
        add #4,r3
        cmp/eq r2,r3
        bf .fill
        mov #0,r9
        mov r1,r3
.look:  mov.l @r3,r0
        cmp/eq r0,r3
        bt .same
        add #1,r9
.same:  add #4,r3
        cmp/eq r2,r3
        bf .look
        mov r1,r3
        mov #0,r0
.clear: mov.l r0,@r3
        add #4,r3
        cmp/eq r2,r3
        bf .clear

; ---- the picture: a bitmap for the text on screen A ----
        mov.l @(s_video,pc),r8
        mov.l @(s_pairs,pc),r1
.pair:  mov.w @r1+,r0                   ; where, and what
        mov.w @r1+,r2
        tst r0,r0
        bt .paired
        mov.w r2,@(r0,r8)
        bra .pair
        nop
.paired: mov.l @(s_pal,pc),r3           ; the colours: black, white, two more, and all sorts
        mov.l @(s_col,pc),r4
        mov #0,r2
        mov.l @(s_many,pc),r5
.shade: mov r2,r0
        mulu.w r5,r0
        sts macl,r0
        mov.w r0,@r4
        mov.w r0,@r3
        add #2,r3
        add #2,r4
        add #1,r2
        mov r2,r0
        shlr8 r0
        tst r0,r0
        bt .shade
        mov.l @(s_pal,pc),r3
        mov.l @(s_white,pc),r0
        mov.l r0,@r3
        mov.l @(s_two,pc),r0
        mov.l r0,@(4,r3)

; ---- the processor's own registers ----
        mov.l @(s_a8,pc),r1
        mov.w @(s_dram,pc),r0
        mov.w r0,@r1
        mov.l @(s_c8,pc),r1
        mov.w @(s_pins,pc),r0
        mov.w r0,@r1
        mov.l @(s_84,pc),r1
        mov.w @(s_levels,pc),r0
        mov.w r0,@r1
        mov.w @(s_edges,pc),r0
        mov.w r0,@(10,r1)
        mov #0,r0
        ldc r0,sr

        mov r9,r10
        mov #0,r9
        mov.l @(s_title,pc),r4
        bsr print
        nop
        mov r10,r9
        mov.l @(s_good,pc),r4
        bsr report
        nop
        bra memories
        nop
s_dram: dwbe $5D00
s_pins: dwbe $1D02                      ; three pins for interrupts and DMA
s_levels: dwbe $A0A0
s_edges: dwbe $00E0
        align 4
s_ram:  long RAM
s_top:  long RAM+$80000
s_video: long VIDEO
s_pairs: long pairs
s_pal:  long PALETTE
s_col:  long COLOURS
s_many: long 1237
s_white: long $00007FFF
s_two:  long $7D0003F0
s_a8:   long CHIP+$1A8
s_c8:   long CHIP+$1C8
s_84:   long CHIP+$184
s_title: long t_title
s_good: long t_ram
; from VIDEO on: where, and what
pairs:  dwbe $1010,0,$1020,$00FF,$1028,$00DF,$1030,0
        dwbe $2000,$0001,$200A,$0000,$2010,0,$2012,0,$2020,0
        dwbe $3000,0,$3002,$1245,$3004,$0060,$3006,0,$3008,$1800
        dwbe $4002,10,$4004,100,$4000,$00A6
        dwbe 0,0

; ---- the cartridge's RAM, and the console's on a bus of eight bits ----
        align 4
memories: mov.l @(m_video,pc),r1
        mov #$10,r0                     ; the pad is looked at
        mov.w r0,@r1
        mov.l @(m_saves,pc),r1
        mov #0,r2
.fill:  mov r2,r0
        mov.b r0,@(r0,r1)
        add #1,r2
        mov r2,r0
        cmp/eq #127,r0
        bf .fill
        mov.l @(4,r1),r0
        mov.l @(m_four,pc),r1
        bsr check
        nop
        mov.l @(m_low,pc),r2
        mov.l @(m_wide,pc),r3
        mov.w @(m_word,pc),r0
        mov.w r0,@r3
        mov.w @r2,r0
        extu.w r0,r0
        mov.l @(m_twice,pc),r1
        bsr check
        nop
        mov.l @(m_text,pc),r4
        bsr report
        nop
        bra sums
        nop
m_word: dwbe $1357
        align 4
m_video: long VIDEO
m_saves: long $02000100
m_four: long $04050607
m_low:  long $01006000
m_wide: long $09006000
m_twice: long $5757
m_text: long t_saves

; ---- sums: products, sums of products, a division bit by bit, carries ----
sums:   mov #-1,r2
        mulu.w r2,r2
        sts macl,r0
        mov.l @(u_most,pc),r1
        bsr check
        nop
        mov #-3,r2
        mov #100,r3
        muls.w r2,r3
        sts macl,r0
        mov.l @(u_minus,pc),r1
        bsr check
        nop
        clrmac
        mov.l @(u_list,pc),r2
        mov r2,r3
        add #6,r3
        mac.w @r2+,@r3+
        mac.w @r2+,@r3+
        mac.w @r2+,@r3+
        sts macl,r0
        mov.l @(u_products,pc),r1
        bsr check
        nop
; 01234567h by 1234h, without signs
        mov.l @(u_whole,pc),r3
        mov.l @(u_part,pc),r2
        shll16 r2
        mov #16,r4
        div0u
.bit:   div1 r2,r3
        movt r6                         ; the division needs T again
        add #-1,r4
        tst r4,r4
        bt .last
        shlr r6
        bra .bit
        nop
.last:  shlr r6
        rotcl r3
        extu.w r3,r0
        mov.l @(u_result,pc),r1
        bsr check
        nop
        clrt
        mov #-1,r2
        mov #1,r3
        addc r2,r3
        movt r0
        mov #1,r1
        bsr check
        nop
        mov.l @(u_text,pc),r4
        bsr report
        nop
; what came with the SH-2, and a trap
        dwbe $4110                      ; dt r1
        dwbe $0127                      ; mul.l r2,r1
        trapa #40
        trapa #40
        trapa #40
        mov.l @(u_unknown,pc),r2
        mov.l @r2,r0
        mov #2,r1
        bsr check
        nop
        mov.l @(u_traps,pc),r2
        mov.l @r2,r0
        mov #3,r1
        bsr check
        nop
        mov.l @(u_first,pc),r4
        bsr report
        nop
        bra picture
        nop
        align 4
u_most: long $FFFE0001
u_minus: long -300
u_list: long u_words
u_products: long 30000*30001+10-1000000
u_whole: long $01234567
u_part: long $1234
u_result: long $1000
u_text: long t_sums
u_unknown: long UNKNOWN
u_traps: long TRAPS
u_first: long t_first
u_words: dwbe 30000,-2,1000,30001,-5,-1000

; ---- the picture's interrupts, and the time of a frame by a timer that counts every eighth clock ----
        align 4
picture: mov #2,r4
        bsr wait
        nop
        mov.l @(i_matches,pc),r2
        mov.l @r2,r8
        mov #10,r4
        bsr wait
        nop
        mov.l @(i_matches,pc),r2
        mov.l @r2,r0
        sub r8,r0
        mov #10,r1
        bsr check
        nop
        mov.l @(i_text,pc),r4
        bsr report
        nop
        mov.l @(i_timer,pc),r8
        mov #3,r0
        mov.b r0,@(4,r8)
        mov #1,r0
        mov.b r0,@(0,r8)
        bsr wait
        mov #1,r4
        mov.w @(8,r8),r0
        mov r0,r10
        bsr wait
        mov #1,r4
        mov.w @(8,r8),r0
        sub r10,r0
        extu.w r0,r0
        mov.l @(i_least,pc),r1
        sub r1,r0                       ; 0 to 15, for what the loop that waits adds
        shlr2 r0
        shlr2 r0
        mov #0,r1
        bsr check
        nop
        mov.l @(i_time,pc),r4
        bsr report
        nop
        bra moving
        nop
        align 4
i_matches: long MATCHES
i_text: long t_matches
i_timer: long CHIP+$100
i_least: long 33488
i_time: long t_time

; ---- DMA in one go: 4K of colours to the bitmap's lower lines ----
moving: mov.l @(d_block,pc),r2
        mov #0,r3
        mov.w @(d_size,pc),r4
.fill:  mov r3,r0
        and #$F0,r0
        or #$10,r0
        mov.b r0,@r2
        add #1,r2
        add #1,r3
        cmp/eq r4,r3
        bf .fill
        mov.l @(d_dma,pc),r1
        mov.l @(d_block,pc),r0
        mov.l r0,@(0,r1)
        mov.l @(d_place,pc),r0
        mov.l r0,@(4,r1)
        mov.w @(d_words,pc),r0
        mov.w r0,@(10,r1)
        mov #1,r0
        mov.w r0,@(8,r1)
        mov.w @(d_how,pc),r0
        mov.w r0,@(14,r1)
.wait:  mov.w @(14,r1),r0
        tst #2,r0
        bt .wait
        mov #0,r0
        mov.w r0,@(14,r1)
        mov.l @(d_last,pc),r2
        mov.l @r2,r0
        mov.l @(d_f0,pc),r1
        bsr check
        nop
        mov.l @(d_text,pc),r4
        bsr report
        nop

; ---- the converter, which can interrupt ----
        mov.l @(d_board,pc),r2
        mov #0,r0
        mov.w r0,@r2
        mov.l @(d_video,pc),r3
        mov.l @(d_compare,pc),r1
        mov.w @(d_all,pc),r0
        mov.w r0,@r1
        mov #2,r0
        mov.w r0,@(6,r3)
        mov #100,r4
.rest:  add #-1,r4
        tst r4,r4
        bf .rest
        mov.w @(d_a6,pc),r0
        mov.w r0,@r1
        mov.w @r2,r0
        mov.l @(d_warm,pc),r1
        bsr check
        nop
        mov.l @(d_thirds,pc),r2
        mov.l @r2,r0
        mov #1,r1
        bsr check
        nop
        mov.l @(d_adc,pc),r4
        bsr report
        nop
        bra cartridge
        nop
d_size: dwbe $1000
d_words: dwbe $0800
d_how:  dwbe $5C19                      ; both places go on, words, at once and in one go
d_all:  dwbe $00FF
d_a6:   dwbe $00A6
        align 4
d_block: long BLOCK
d_dma:  long CHIP+$140
d_place: long BITMAP+$C800
d_last: long BITMAP+$D7FC
d_f0:   long $F0F0F0F0
d_text: long t_dma
d_board: long VIDEO+$5000
d_video: long VIDEO
d_compare: long VIDEO+$4000
d_warm: long $5280
d_thirds: long THIRDS
d_adc:  long t_adc

; ---- the cartridge ----
cartridge: mov.l @(g_begin,pc),r1
        mov.l @r1,r1
        jsr @r1
        nop
        mov.l @(g_sum,pc),r1
        bsr check
        nop
        mov.l @(g_text,pc),r4
        bsr report
        nop

; ---- screen B: a map with a row of tiles, and an object. Where they lie over screen A, the colours add up ----
        mov.l @(g_tiles,pc),r2
        mov.w @(g_4k,pc),r3
        mov #0,r0
.clear: mov.w r0,@r2
        add #2,r2
        add #-1,r3
        tst r3,r3
        bf .clear
        mov #16,r3                      ; character 1: stripes, and character 2 the same, lying
        mov.w @(g_stripes,pc),r0
.shape: mov.w r0,@r2
        add #2,r2
        add #-1,r3
        tst r3,r3
        bf .shape
        mov.l @(g_lying,pc),r3
        mov #8,r4
.lying: mov.l r3,@r2
        add #4,r2
        mov.l @(g_other,pc),r0
        xor r0,r3
        add #-1,r4
        tst r4,r4
        bf .lying
        mov.l @(g_row,pc),r2
        mov.w @(g_entry,pc),r0
        mov #12,r3
.row:   mov.w r0,@r2
        add #2,r2
        add #-1,r3
        tst r3,r3
        bf .row
        mov.l @(g_objects,pc),r2
        mov.l @(g_object,pc),r0
        mov.l r0,@r2
        bra sound
        nop
g_4k:   dwbe $1010                      ; the map's 4096 entries and the first character
g_stripes: dwbe $2323
g_entry: dwbe $0801
        align 4
g_begin: long $0E000000
g_sum:  long $56495458
g_text: long t_cartridge
g_tiles: long TILES
g_lying: long $22222222
g_other: long $11111111
g_row:  long TILES+23*128+36
g_objects: long OBJECTS
g_object: long $02B400F0

; ---- the sound: the keys of its panel, and then three notes over the serial line ----
sound:  mov.l @(n_panel,pc),r8
        mov.l @(n_keys,pc),r10
        mov #4,r11
.key:   mov.w @r10+,r0
        mov.w r0,@r8
        bsr wait
        mov #4,r4
        add #-1,r11
        tst r11,r11
        bf .key
        mov.l @(n_line,pc),r8
        mov #0,r0
        mov.b r0,@(0,r8)
        mov #15,r0                      ; 31250 a second
        mov.b r0,@(1,r8)
        mov #$20,r0
        mov.b r0,@(2,r8)
        mov.l @(n_notes,pc),r10
.next:  mov.b @r10+,r0
        cmp/eq #-1,r0
        bt .rest
        tst r0,r0
        bt .done
        bsr send
        mov r0,r4
        bra .next
        nop
.rest:  bsr wait
        mov #20,r4
        bra .next
        nop
.done:  mov.l @(n_text,pc),r4
        bsr report
        nop
        bra keys
        nop
        align 4
n_panel: long $0C080000
n_keys: long n_presses
n_line: long CHIP+$C8
n_notes: long n_tune
n_text: long t_notes
n_presses: dwbe $0010,0,$0020,0
n_tune: db $C0,1,$90,60,100,$FF,64,100,$FF,67,100,$FF,$80,60,64,64,64,67,64,0
        align 2

; one byte, r4, once the last one is on its way
send:   mov.b @(4,r8),r0
        tst #$80,r0
        bt send
        mov r4,r0
        mov.b r0,@(3,r8)
        mov.b @(4,r8),r0
        and #$7F,r0
        rts
        mov.b r0,@(4,r8)

; ---- the pad: until every key has been down ----
        align 4
keys:   mov.l @(k_pad,pc),r8
        mov #0,r10
.look:  bsr wait
        mov #1,r4
        mov.w @(2,r8),r0
        shll8 r0
        shll2 r0
        shll2 r0
        or r0,r10
        mov.w @(0,r8),r0
        or r0,r10
        extu.w r10,r0
        mov.l @(k_all,pc),r1
        cmp/eq r1,r0
        bf .look
        mov.l @(k_text,pc),r4
        bsr report
        nop

; ---- a sticker of 256 by 16 dots, as the console's own programs ask for it ----
        mov.l @(k_job,pc),r8
        mov.l @(k_block,pc),r0
        mov.l r0,@(0,r8)
        mov.l @(k_colours,pc),r0
        mov.l r0,@(4,r8)
        mov.l @(k_size,pc),r0
        mov.l r0,@(8,r8)
        mov #3,r0
        mov.b r0,@(12,r8)
        mov r8,r4
        mov r8,r5
        add #4,r5
        mov r8,r6
        add #8,r6
        mov r8,r1
        add #12,r1
        mov.l r1,@-sp
        mov #$71,r1
        mov.l r1,@-sp
        mov.l @(k_print,pc),r1
        jsr @r1
        mov #1,r0
        add #8,sp
        mov #0,r1
        bsr check
        nop
        mov.l @(k_done,pc),r4
        bsr report
        nop
.stay:  bsr wait
        mov #1,r4
        bra .stay
        nop
        align 4
k_pad:  long VIDEO+$5010
k_all:  long $FF0F
k_text: long t_keys
k_job:  long JOB
k_block: long BLOCK
k_colours: long COLOURS
k_size: long $00100100
k_print: long print_seal
k_done: long t_seal

; ---- what they all use ----
; r9 collects what differs between r0 and r1
check:  xor r1,r0
        rts
        or r0,r9

; r4 frames
wait:   mov.l @(w_frames,pc),r1
        mov.l @r1,r2
.same:  mov.l @r1,r3
        cmp/eq r2,r3
        bt .same
        add #-1,r4
        tst r4,r4
        bf wait
        rts
        nop
        align 4
w_frames: long FRAMES

; the text at r4 if r9 is 0, or first that it isn't so
report: sts.l pr,@-sp
        tst r9,r9
        bt .good
        mov.l r4,@-sp
        mov.l @(r_fault,pc),r4
        bsr print
        nop
        mov.l @sp+,r4
.good:  bsr print
        nop
        lds.l @sp+,pr
        rts
        mov #0,r9
        align 4
r_fault: long t_fault

; the text at r4 on the next line: into the bitmap, and into the memory for who reads it there
print:  mov.l r8,@-sp
        mov.l @(p_line,pc),r5
        mov.l @r5,r6
        mov r6,r0
        add #1,r0
        mov.l r0,@r5
        mov r6,r7
        shll2 r7
        shll r7
        mov r7,r0
        shll2 r0
        add r0,r7
        mov.l @(p_log,pc),r0
        add r0,r7
        shll8 r6
        shll2 r6
        shll r6
        mov.l @(p_bits,pc),r0
        add r0,r6
.next:  mov.b @r4+,r0
        tst r0,r0
        bt .done
        mov.b r0,@r7
        add #1,r7
        add #-32,r0
        shll2 r0
        shll r0
        mov.l @(p_font,pc),r1
        add r0,r1
        mov #8,r2
        mov r6,r3
.row:   mov.b @r1+,r0
        shll8 r0
        shll16 r0
        mov #8,r5
.dot:   shll r0
        movt r8
        mov.b r8,@r3
        add #1,r3
        add #-1,r5
        tst r5,r5
        bf .dot
        add #124,r3
        add #124,r3
        add #-1,r2
        tst r2,r2
        bf .row
        bra .next
        add #8,r6
.done:  rts
        mov.l @sp+,r8
        align 4
p_line: long LINE
p_log:  long LOG
p_bits: long BITMAP
p_font: long font

t_title: db "VITRINE LOOPY TEST",0
t_fault: db "FAULT, IT IS NOT:",0
t_ram:  db "RAM GOOD",0
t_saves: db "CARTRIDGE RAM, NARROW BUS GOOD",0
t_sums: db "SUMS GOOD",0
t_first: db "AN SH-1, TRAPS GOOD",0
t_matches: db "TEN FRAMES, TEN MATCHES",0
t_time: db "FRAME TIME GOOD",0
t_dma:  db "DMA GOOD",0
t_adc:  db "CONVERTER GOOD",0
t_cartridge: db "CARTRIDGE RUNS",0
t_notes: db "THREE NOTES",0
t_keys: db "ALL KEYS SEEN",0
t_seal: db "STICKER PRINTED",0
        include "../common/font.asm"
