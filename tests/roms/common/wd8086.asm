; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; For any 8086: a floppy disk controller of the WD1793's kind. The including file sets floppy_port and floppy_step, from
; one register's port to the next's.
; Z is set if its track and sector registers keep what they are given.
test_floppy:
        mov bl,$55
.pattern:
        mov al,bl
        out floppy_port+floppy_step,al
        not al
        out floppy_port+floppy_step*2,al
        in al,floppy_port+floppy_step
        cmp al,bl
        jne .end
        in al,floppy_port+floppy_step*2
        not al
        cmp al,bl
        jne .end
        not bl
        cmp bl,$55
        jne .pattern
.end:
        ret
