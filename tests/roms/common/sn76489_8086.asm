; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; For any 8086: an SN76489 at 2 MHz on the port sound_port. Three tones, one after another and then together, and noise.
play_tones:
        mov si,sound_steps
.step:
        mov al,[cs:si]
        inc si
        cmp al,0
        je .wait
        cmp al,1
        je .end
        out sound_port,al
        jmp short .step
.wait:
        mov ax,6
        call wait_ticks
        jmp short .step
.end:
        ret
sound_steps:                    ; 0 waits, 1 ends
        db $9F,$BF,$DF,$FF
        db $8E,$08,$90,0,$9F    ; 440 Hz
        db $A3,$07,$B2,0,$BF
        db $CF,$05,$D4,0
        db $90,$B2,0
        db $9F,$BF,$DF
        db $E4,$F0,0,$E1,$F4,0,$FF,1
