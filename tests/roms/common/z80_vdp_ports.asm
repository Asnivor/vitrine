; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A TMS9918A at two ports, VIDEO and VIDEOC, for z80_vdp.asm. A call takes as long as the chip needs between two bytes.
vdp_write:
        out (VIDEO),a
        ret
vdp_read:
        in a,(VIDEO)
        ret
vdp_command:
        out (VIDEOC),a
        ret
vdp_status:
        in a,(VIDEOC)
        ret
