<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# UM6619's sampler

UMC's UM6619, the Super A'Can's larger chip, holds its sound processor, its timers and transfers, and a sampler of sixteen
voices. This is the sampler and its timer; the rest is in `cores/supracan`.

- `um6619_sampler.h`, `um6619_sampler.cpp`: the class `Um6619Sampler`. A voice is worked out every five clocks, a sample
  of all sixteen takes 80: 44744 a second.
- `tests/um6619_sampler_tests.cpp`: pitch, loops, streams, envelopes and the timer, tag `[um6619]`.

## Origin

Ported from Funacan (github.com/grgoruzicanin/funacan-libretro) at commit 7517ca0727, `src/sound/apu*.{h,cpp}`,
GPL-3.0-or-later. Its authors compared the note at the console's start and the music of The Son of Evil with recordings
of consoles: the rate, the pitch and the timer agree. The envelope's speeds and the order of the voices within a sample
aren't measured.
