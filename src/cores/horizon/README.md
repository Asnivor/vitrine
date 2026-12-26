<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# North Star Horizon

The `horizon` core, in `horizon.cpp`: the shared Z80, Heath's H19 as its terminal (`cores/shared/h19_console.h`) and
North Star's disk controller (`devices/storage/floppy/controllers/northstar_mdsad`) with two `SectorDiskSlot`s for
`.nsi` images. The motherboard's part is small: the jump to the controller's PROM at a reset and the terminal's serial
port. See `docs/horizon.md`.
