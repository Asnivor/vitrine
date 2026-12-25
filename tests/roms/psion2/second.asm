; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Organiser II's gate array: any access does it.
LCD     equ $0180
SWITCHOFF equ $01C0
BUZZER_ON equ $0280
BUZZER_OFF equ $02C0
KRESET  equ $0300
KCLOCK  equ $0340
SECONDS_ON equ $0380            ; to the processor, not to the counter
REPORT  equ $2000
