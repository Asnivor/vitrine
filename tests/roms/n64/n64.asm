; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Our cartridge runs entirely from DMEM. Results at physical $1000.
cpu vr4300
org 0
word $80371240, 0, $a4000040, 0
ds 16
db "VITRINE N64 TEST    "
ds 7
db "NVTE", 0

org $40
boot:
    lui r8, $a000
    addiu r8, r8, $1000
    dsll32 r9, r22, 0
    daddu r9, r9, r22
    sd r9, 0(r8)                 ; $0000003f0000003f

    ; Halfway cases round to even. Compare with round toward zero.
    li r10, $40600000
    mtc1 r10, f0
    round.w.s f2, f0
    trunc.w.s f4, f0
    mfc1 r11, f2
    mfc1 r12, f4
    sw r11, 8(r8)                ; 4
    sw r12, 12(r8)               ; 3

    ; Write through a cached alias and force a writeback before inspecting RAM.
    lui r13, $8000
    li r14, $12345678
    sw r14, $1100(r13)
    cache $15, $1100(r13)
    sync
    lw r15, $100(r8)
    sw r15, 16(r8)

    ; A pair of global, valid, dirty and uncached 4 KiB pages at VA $400000.
    mtc0 r0, 0
    mtc0 r0, 5
    lui r10, $40
    mtc0 r10, 10
    addiu r11, r0, $57
    mtc0 r11, 2
    addiu r11, r0, $97
    mtc0 r11, 3
    nop
    tlbwi
    nop
    lw r12, $100(r10)
    sw r12, 20(r8)               ; $12345678

    ; Install the general exception vector from the cartridge's own code.
    lui r11, $a400
    addiu r11, r11, handler
    lui r12, $a000
    addiu r12, r12, $180
    addiu r13, r0, handler_end-handler
copy:
    lw r14, 0(r11)
    sw r14, 0(r12)
    addiu r11, r11, 4
    addiu r13, r13, -4
    bne r13, r0, copy
    addiu r12, r12, 4
    syscall
    li r9, $4e363421
    sw r9, 28(r8)                ; 'N64!' after return

    ; Eight vertical bars at 320 x 240. Each store draws two RGBA5551 pixels.
    lui r9, $a010
    addiu r10, r0, 240
row:
    lui r11, $a400
    addiu r11, r11, colours
    addiu r12, r0, 8
bar:
    lw r13, 0(r11)
    addiu r14, r0, 20
pair:
    sw r13, 0(r9)
    addiu r14, r14, -1
    bne r14, r0, pair
    addiu r9, r9, 4
    addiu r12, r12, -1
    bne r12, r0, bar
    addiu r11, r11, 4
    addiu r10, r10, -1
    bne r10, r0, row
    nop

    ; Set the VI timing before enabling output.
    lui r9, $a440
    lui r10, $10
    sw r10, 4(r9)
    addiu r10, r0, 320
    sw r10, 8(r9)
    li r10, $03e52239
    sw r10, $14(r9)
    addiu r10, r0, 525
    sw r10, $18(r9)
    addiu r10, r0, $c15
    sw r10, $1c(r9)
    li r10, $0c150c15
    sw r10, $20(r9)
    li r10, $006c02ec
    sw r10, $24(r9)
    li r10, $00230203
    sw r10, $28(r9)
    li r10, $000e0204
    sw r10, $2c(r9)
    addiu r10, r0, $200
    sw r10, $30(r9)
    addiu r10, r0, $400
    sw r10, $34(r9)
    addiu r10, r0, $202
    sw r10, 0(r9)
    ; Copy our microcode into IMEM and start the RSP at zero.
    lui r9, $a400
    addiu r10, r9, microcode
    addiu r11, r9, $1000
    addiu r12, r0, microcode_end-microcode
copy_rsp:
    lw r13, 0(r10)
    sw r13, 0(r11)
    addiu r10, r10, 4
    addiu r12, r12, -4
    bne r12, r0, copy_rsp
    addiu r11, r11, 4
    lui r10, $a408
    sw r0, 0(r10)
    lui r10, $a404
    addiu r11, r0, 5
    sw r11, 16(r10)
wait_rsp:
    lw r11, 16(r10)
    andi r11, r11, 2
    beq r11, r0, wait_rsp
    nop
    lw r12, $f00(r9)
    sw r12, 32(r8)

    ; A 4x4 RGBA5551 source in RAM. Fetch the command list from DMEM.
    addiu r10, r9, texture
    li r11, $a0006000
    addiu r12, r0, 8
copy_texels:
    lw r13, 0(r10)
    sw r13, 0(r11)
    addiu r10, r10, 4
    addiu r12, r12, -1
    bne r12, r0, copy_texels
    addiu r11, r11, 4
    lui r9, $a410
    addiu r10, r0, 2
    sw r10, 12(r9)
    addiu r10, r0, display
    sw r10, 0(r9)
    addiu r10, r0, display_end
    sw r10, 4(r9)
    lui r9, $a430
wait_dp:
    lw r10, 8(r9)
    andi r10, r10, $20
    beq r10, r0, wait_dp
    nop
    sw r10, 36(r8)
    addiu r10, r0, $800
    sw r10, 0(r9)

    ; A 64-sample square wave in opposite phase on the two channels.
    ; The 4 KiB buffer ends halfway through an AI page.
    lui r9, $a000
    addiu r9, r9, $4000
    li r10, $2000e000
    li r11, $e0002000
    addiu r12, r0, 16
period:
    addiu r13, r0, 32
half_period:
    sw r10, 0(r9)
    sw r11, 128(r9)
    addiu r13, r13, -1
    bne r13, r0, half_period
    addiu r9, r9, 4
    addiu r12, r12, -1
    bne r12, r0, period
    addiu r9, r9, 128
    lui r9, $a450
    addiu r10, r0, 1520
    sw r10, 16(r9)
    addiu r10, r0, 15
    sw r10, 20(r9)
    addiu r10, r0, 1
    sw r10, 8(r9)
    addiu r10, r0, $4000
    addiu r11, r0, $1000
idle:
    lw r12, 12(r9)
    andi r12, r12, 1
    bne r12, r0, idle
    nop
    sw r10, 0(r9)
    sw r11, 4(r9)
    beq r0, r0, idle
    nop
colours:
    word $ffffffff, $ffc1ffc1, $07ff07ff, $07c107c1
    word $f83ff83f, $f801f801, $003f003f, $00010001

handler:
    mfc0 r26, 13
    andi r26, r26, $7c
    sw r26, 24(r8)               ; SYSCALL = 8 << 2
    mfc0 r27, 14
    addiu r27, r27, 4
    mtc0 r27, 14
    nop
    nop
    eret
    nop
handler_end:
cpu rsp
microcode:
    ori r1, r0, $8000
    mtc2 r1, v1, 0
    vmulf v2, v1, v1, 8
    vsar v3, v0, v0, 10
    ssv v2, 0, $20(r0)
    ssv v3, 0, $22(r0)
    lw r2, $20(r0)
    sw r2, $f00(r0)
    break
microcode_end:
cpu vr4300
org $800
texture:
    word $f801ffc1, $07c107ff
    word $ffc1f801, $07ff07c1
    word $07c107ff, $f801ffc1
    word $07ff07c1, $ffc1f801
display:
    word $ed000000, $005003c0    ; scissor 320 x 240
    word $ef300000, 0
    word $ff10013f, $00200000
    word $f7000000, $ffffffff
    word $f647c29c, $00080120    ; clear depth under the centre panel
    word $e7000000, 0
    word $ff10013f, $00100000
    word $fe000000, $00200000
    word $f7000000, $00010001
    word $f647c29c, $00080120    ; black background
    word $e7000000, 0
    word $fd100003, $00006000
    word $f5100200, $00080200
    word $f4000000, $0000c00c
    word $e8000000, 0
    word $ef000c00, $00000034    ; one cycle, RGBA point sample, primitive depth compare and write
    word $ee000000, $01000000
    word $fc000000, $00000041
    word $e41c0260, $000c0160    ; point sampled
    word 0, $00400040
    word $e7000000, 0
    word $fc000000, $00000104
    word $cc800260, $02600160    ; left-major shaded triangle
    word $00800000, 0
    word $00800000, 0
    word $00c00000, $ffff0000
    word $000000ff, $00ff00ff
    word $0004fffc, 0
    word 0, 0, 0, 0
    word 0, 0, 0, 0
    word 0, 0, 0, 0
    word $e7000000, 0
    word $ef102c00, $00000034    ; two cycles, three-point filter
    word $fc000000, $00008200
    word $e4440260, $00340160
    word 0, $00400040
    word $e9000000, 0
display_end:
    ds $1000-$
