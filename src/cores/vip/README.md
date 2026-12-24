# COSMAC VIP

RCA's kit of 1977 around the CDP1802, in its case (VP-711) or as a bare board (VP-111), with its colour and sound boards, BASIC board and keyboards. What it does, how it was checked and what is open is in
[`docs/vip.md`](../../../docs/vip.md).

| File | Contents |
|---|---|
| `vip.h/.cpp` | The machine: memory, ports, picture, sound, media, settings and the factory |
| `tests/` | `[vip]`; most need the firmware |

The wiring follows MAME's driver (BSD-3-Clause, Curt Coder). No code was taken from it. The parts the CDP1802 machines
share are in [`src/cores/shared`](../shared/README.md) and `src/devices`.
