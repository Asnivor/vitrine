; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; text6801.asm's variables, and the processor's own registers.
DIR1    equ $00                 ; the ports' directions, and their levels
DIR2    equ $01
PORT1   equ $02
PORT2   equ $03
DIR3    equ $04
DIR4    equ $05
PORT3   equ $06
PORT4   equ $07
TIMER   equ $08                 ; its control, and then
COUNTER equ $09
COMPARE equ $0B
RATE    equ $10                 ; the serial line's speed, control and two data registers
SERIAL  equ $11
RECEIVED equ $12
SEND    equ $13
CURSOR  equ $80
LIMIT   equ $82
