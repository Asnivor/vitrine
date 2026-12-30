; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The end of laser.asm and laserdisc.asm.
give:   move.w d0,(a2)+
        addq.w #1,SANSWER
        rts

t_done: db 10,10,"ALL SEEN",0
t_never: db 10,10,"NO ANSWER",0
t_good: db "GOOD",0
t_bad:  db "BAD",0
        align 2

text_mode:
        dwbe $8004,$8174,$8230,$8300,$8407,$8554,$8700,$8AFF,$8B00,$8C81,$8D2B,$8F02,$9001,$9100,$9200,0
colours:
        dwbe $000,$EEE,$00E,$0E0,$E00,$0EE,$EE0,$E0E,$888,$444,$26A,$A62,$6A2,$2A6,$A26,$62A
font:   font 8
