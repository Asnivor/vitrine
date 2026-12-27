<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# RCA Studio II, Toshiba Visicom COM-100, MPT-02

The consoles with a CDP1802. What they do, how it was checked and what is open is in
[`docs/studio2.md`](../../../docs/studio2.md).

| File | Contents |
|---|---|
| `studio2.h/.cpp` | The consoles: memory, ports, keypads, models and the factory |
| `cartridge.h/.cpp` | What a cartridge answers to, and the ST2 file |
| `buzzer.h` | The Studio II's sound circuit |
| `tests/` | `[studio2]` |

The processor is `src/devices/cpu/cdp1802/`, the video chips `src/devices/video/cdp1861/` and the MPT-02's tone
`src/devices/sound/cdp1863/`.
