; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Visual Memory's registers, as Sanyo calls them, and what both programs share in the RAM.

ACC equ $100
PSW equ $101
B equ $102
C equ $103
TRL equ $104
TRH equ $105
PCON equ $107
IE equ $108
EXT equ $10D
OCR equ $10E
T0CNT equ $110
T0PRR equ $111
T0L equ $112
T0LR equ $113
T1CNT equ $118
T1LC equ $11A
T1LR equ $11B
MCR equ $120
STAD equ $122
XBNK equ $125
VCCR equ $127
P1DDR equ $145
P1FCR equ $146
P3 equ $14C
P3INT equ $14E
FPR equ $154
VSEL equ $163
VRMAD1 equ $164
VRMAD2 equ $165
VTRBF equ $166
BTCR equ $17F

ROW equ $10                             ; the next line of text, 0 to 3
LEFT equ $11                            ; letters still to come
LINE equ $12                            ; of a letter
TEXTL equ $13                           ; the letter
TEXTH equ $14
FONTL equ $15
FONTH equ $16
TICKS equ $17                           ; the base timer's interrupts
FAULT equ $18
SEEN equ $19                            ; keys
COUNT equ $1A
LOGGED equ $1B                          ; the end of the text's copy in the work RAM
