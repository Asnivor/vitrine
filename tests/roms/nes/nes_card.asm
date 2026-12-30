; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The disk for nes_disk.asm, as a .fds file: two sides, of which the first has one file.
        cpu 6502
SIDE    equ 65500
        org 0
        db 1,"*NINTENDO-HVC*",0,"VIT",$20,0,0,0,0,0,15
        ds 56-26,0
        db 2,1
        db 3,0,0,"TESTFILE",0,$60
        db 21,0,0
        db 4,"A FILE FROM THE DISK."
        ds SIDE-56-2-16-22,0
        db 1,"*NINTENDO-HVC*",0,"VIT",$20,0,1,0,0,0,15
        ds 56-26,0
        db 2,0
        ds SIDE-56-2,0
