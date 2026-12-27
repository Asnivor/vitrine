; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Stands in for the SCSI ROMs, which only our own IPL ROM looks at.
        cpu 68000
        org 0
        db "OUR SCSI ROM",0
