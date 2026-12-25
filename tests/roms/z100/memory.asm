; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Zenith Z-100's memory decoder PROM: for each 4K of the first 256K and each of four maps, a low bit for the bank that is
; there. The first map has the banks in their order, and each other one changes two of them.
first equ 6
second equ 5
third equ 3
none equ 7
        org 0
        ds 16,first
        ds 16,second
        ds 16,third
        ds 16,none

        ds 16,second
        ds 16,first
        ds 16,third
        ds 16,none

        ds 16,third
        ds 16,second
        ds 16,first
        ds 16,none

        ds 16,first
        ds 16,third
        ds 16,second
        ds 16,none
