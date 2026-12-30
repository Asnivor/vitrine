; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; python tools/testrom/asm.py tests/roms/psx/psx.asm tests/roms/psx/psx.bin --size 0x80000
; Run entirely from uncached ROM, including the bootstrap exception vector.
        cpu r3000
        org $bfc00000
        beq r0,r0,start
        nop

        org $bfc00180
        mfc0 r26,13
        mfc0 r27,14
        sw r26,0(r0)
        addiu r27,r27,8
        jr r27
        rfe

        org $bfc00200
start:
        li r16,$1f801000
        li r17,$1f801810
        li r1,$40400000
        mtc0 r1,12
        nop
        nop
; A syscall in a branch slot records BD and ExcCode=8 at RAM 0.
        beq r0,r0,delay
        syscall
delay:
        addiu r3,r0,7
        addiu r2,r0,42
        sw r2,4(r0)
        lw r3,4(r0)
        sw r3,8(r0)
        sw r3,12(r0)
; Isolate the cache. The tag write must leave the RAM witness unchanged.
        li r4,$fffe0130
        addiu r5,r0,$904
        sw r5,0(r4)
        li r5,$40410000
        mtc0 r5,12
        sw r0,4(r0)
        mtc0 r1,12
; Square three components. The last saturates and sets IR3 but not the summary bit.
        addiu r2,r0,-12
        mtc2 r2,9
        mtc2 r3,10
        addiu r2,r0,300
        mtc2 r2,11
        nop
        nop
        gte $28
        mfc2 r4,9
        mfc2 r5,10
        mfc2 r6,11
        cfc2 r7,31
        sw r4,16(r0)
        sw r5,20(r0)
        sw r6,24(r0)
        sw r7,28(r0)
; NCLIP on (0,0), (12,0), (0,9).
        mtc2 r0,12
        addiu r2,r0,12
        mtc2 r2,13
        lui r3,9
        mtc2 r3,14
        nop
        nop
        gte 6
        mfc2 r4,24
        nop
        sw r4,32(r0)
; Run timer 2 to comparison with an interrupt latched in I_STAT.
        addiu r2,r0,40
        sh r2,$128(r16)
        addiu r2,r0,$18
        sh r2,$124(r16)
        nop
        nop
        lhu r4,$124(r16)
        lhu r5,$70(r16)
        sw r4,36(r0)
        sw r5,40(r0)
; Display 320 dots, 240 lines, 15-bit. Initialise the ordering table backwards.
        li r1,$08000001
        sw r1,4(r17)
        li r1,$03000000
        sw r1,4(r17)
        li r1,$04000002
        sw r1,4(r17)
        li r1,$0f654b21
        sw r1,$f0(r16)
        addiu r1,r0,$4c
        sw r1,$e0(r16)
        addiu r1,r0,4
        sw r1,$e4(r16)
        li r1,$11000002
        sw r1,$e8(r16)
; Copy the two command packets into main RAM. Send the environment as a
; GPU block, then a linked-list node with the drawing commands.
        li r8,commands
        li r9,end_commands
        addiu r10,r0,$100
copy:
        lw r11,0(r8)
        addiu r8,r8,4
        sw r11,0(r10)
        bne r8,r9,copy
        addiu r10,r10,4

        addiu r1,r0,$100
        sw r1,$a0(r16)
        li r1,$10004
        sw r1,$a4(r16)
        li r1,$01000201
        sw r1,$a8(r16)
        addiu r1,r0,$110
        sw r1,$a0(r16)
        li r1,$01000401
        sw r1,$a8(r16)
wait_dma:
        lw r1,$a8(r16)
        lui r2,$100
        and r1,r1,r2
        bne r1,r0,wait_dma
        nop
        lw r1,$a0(r16)
        nop
        sw r1,44(r0)

; Draw our own lettering with GP0 single-pixel rectangles.
        li r8,message
        li r9,glyphs-256
        li r10,$00140018
        li r11,$68fff6e5
        lui r12,1
letter:
        lbu r2,0(r8)
        addiu r8,r8,1
        beq r2,r0,done
        sll r2,r2,3
        addu r3,r9,r2
        addiu r4,r0,8
        addu r5,r10,r0
row:
        lbu r6,0(r3)
        addiu r3,r3,1
        addiu r7,r0,8
dot:
        andi r13,r6,128
        beq r13,r0,skip
        sll r6,r6,1
        sw r11,0(r17)
        sw r5,0(r17)
skip:
        addiu r7,r7,-1
        bne r7,r0,dot
        addiu r5,r5,1
        addiu r5,r5,-8
        addiu r4,r4,-1
        bne r4,r0,row
        addu r5,r5,r12
        beq r0,r0,letter
        addiu r10,r10,8
done:
; Load a DC-only scale matrix. One unquantised block with DC 100
; produces the same luminance in all 64 pixels.
        lui r1,$8000
        sw r1,$824(r16)
        lui r1,$6000
        sw r1,$820(r16)
        li r1,$40004000
        addiu r2,r0,4
scale_dc:
        sw r1,$820(r16)
        addiu r2,r2,-1
        bne r2,r0,scale_dc
        nop
        addiu r2,r0,28
scale_ac:
        sw r0,$820(r16)
        addiu r2,r2,-1
        bne r2,r0,scale_ac
        nop
        li r1,$28000001
        sw r1,$820(r16)
        li r1,$fe000064
        sw r1,$820(r16)
wait_block:
        lw r1,$824(r16)
        nop
        srl r1,r1,31
        bne r1,r0,wait_block
        nop
        addiu r2,r0,16
        addiu r3,r0,$80
read_block:
        lw r1,$820(r16)
        addiu r2,r2,-1
        sw r1,0(r3)
        bne r2,r0,read_block
        addiu r3,r3,4
; Ask the drive to identify the empty tray. Read the two interrupts
; separately, then leave the no-disc flags at RAM 52 and 56.
        sb r0,$800(r16)
        addiu r1,r0,$1a
        sb r1,$801(r16)
        addiu r1,r0,1
        sb r1,$800(r16)
wait_ack:
        lbu r1,$803(r16)
        nop
        andi r1,r1,7
        beq r1,r0,wait_ack
        nop
        lbu r2,$801(r16)
        addiu r3,r0,31
        sb r3,$803(r16)
wait_id:
        lbu r1,$803(r16)
        nop
        andi r1,r1,7
        beq r1,r0,wait_id
        nop
        lbu r2,$801(r16)
        lbu r4,$801(r16)
        sw r2,52(r0)
        sw r4,56(r0)
        sb r3,$803(r16)
; A repeating 28-sample diagnostic wave on the left and quieter noise on
; the right. Load the block via the manual port and use two separate voices.
        addiu r1,r0,4
        sh r1,$dac(r16)
        addiu r1,r0,$200
        sh r1,$da6(r16)
        sh r1,$c06(r16)
        sh r1,$c16(r16)
        li r8,wave
        addiu r9,r8,16
upload:
        lhu r1,0(r8)
        addiu r8,r8,2
        sh r1,$da8(r16)
        bne r8,r9,upload
        nop
        li r1,$c010
        sh r1,$daa(r16)
wait_sound:
        lhu r1,$dae(r16)
        nop
        andi r1,r1,$400
        bne r1,r0,wait_sound
        nop
        addiu r1,r0,$3000
        sh r1,$d80(r16)
        sh r1,$d82(r16)
        sh r1,$c00(r16)
        addiu r1,r0,$400
        sh r1,$c12(r16)
        addiu r1,r0,$800
        sh r1,$c04(r16)
        sh r1,$c14(r16)
        li r1,$1fc0000f
        sw r1,$c08(r16)
        sw r1,$c18(r16)
        addiu r1,r0,2
        sh r1,$d94(r16)
        li r1,$fc00
        sh r1,$daa(r16)
        addiu r1,r0,3
        sh r1,$d88(r16)
        li r1,$50535821
        sw r1,48(r0)
        addiu r1,r0,136
        sh r1,$4e(r16)
        addiu r1,r0,13
        sh r1,$48(r16)
idle:
        lhu r1,$d9c(r16)
        nop
        sw r1,60(r0)
; Read port 1 at 250 kbit/s. Save the five replies at C0h..C4h.
        addiu r1,r0,3
        sh r1,$4a(r16)
        li r2,$4201
        addiu r3,r0,$c0
        addiu r4,r0,$c5
send_pad:
        sb r2,$40(r16)
        srl r2,r2,8
wait_pad:
        lhu r1,$44(r16)
        nop
        andi r1,r1,2
        beq r1,r0,wait_pad
        nop
        lbu r1,$40(r16)
        addiu r3,r3,1
        sb r1,-1(r3)
        addiu r5,r0,32
pad_delay:
        addiu r5,r5,-1
        bne r5,r0,pad_delay
        nop
        bne r3,r4,send_pad
        nop
        sh r0,$4a(r16)
; Each column shows one byte in wire order, pressed buttons in gold.
        lbu r1,$c3(r0)
        lbu r2,$c4(r0)
        li r3,$003c001c
        sll r2,r2,8
        or r1,r1,r2
        lui r4,16
        addiu r5,r0,16
        addiu r6,r0,8
pad_bits:
        andi r7,r1,1
        bne r7,r0,released
        srl r1,r1,1
        li r8,$7842ccff
        beq r0,r0,draw_bit
        nop
released:
        li r8,$78594934
draw_bit:
        sw r8,$810(r16)
        sw r3,$810(r16)
        addu r3,r3,r4
        addiu r5,r5,-1
        bne r5,r6,next_bit
        nop
        li r3,$003c011c
next_bit:
        bne r5,r0,pad_bits
        nop
        beq r0,r0,idle
        nop

wave:
        word $32100701,$56777654,$def01234,$edcba9ab

commands:
        word $e1000308,$e3000000,$e403bd3f,$e5000000
        word $00ffffff+((end_commands-payload)>>2)*$1000000
payload:
; Ink background and two horizontal rules.
        word $02261910,0,$00f00140
        word $40594934,$00260018,$00260127
        word $40594934,$00c80018,$00c80127
; Two shaded triangles forming a faceted kite.
        word $30ffe54d,$003400a0,$006fd934,$0078003c,$00ff865a,$00bc00a0
        word $30ffe54d,$003400a0,$00c351ed,$00780104,$00ff865a,$00bc00a0
; A closed polyline, then a translucent overlay.
        word $48fff8bb,$003400a0,$0078003c,$00bc00a0,$00780104,$003400a0,$50005000
        word $62996742,$006c0070,$00180060
; Upload 2 by 2 texels outside the visible area and sample through a raw
; textured quad. The page begins at x=512 and uses direct colour.
        word $a0000000,$00000200,$00020002,$7fff03ff,$7c1f7fe0
        word $2d808080,$006c0094,$00000000,$006c00ac,$01080001
        word $00840094,$00000100,$008400ac,$00000101
; Four pairs of bars test each blend mode against the same grey.
        word $60808080,$00d60018,$00080110
        word $e1000000,$6200b8ff,$00d60018,$00080040
        word $e1000020,$6200b8ff,$00d6005c,$00080040
        word $e1000040,$6200b8ff,$00d600a0,$00080040
        word $e1000060,$6200b8ff,$00d600e4,$00080044
end_commands:
message:
        db "VITRINE  /  PSX    R3000  GTE  GPU",0
glyphs:
        font 8
