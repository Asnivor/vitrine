<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The Currah MicroSpeech

Currah's MicroSpeech (1983) plugged into the Spectrum's expansion port and gave it a voice: a General Instrument
SP0256-AL2 speech chip, which speaks English from 64 allophones, and a 2K ROM. The sound came out through the TV.
- Games written for it spoke through it.
- From BASIC, `LET s$="..."` spoke the text in s$, written with the unit's spelling of the allophones.

Built 2026-11-03 (`src/cores/zxspectrum/hardware/currah.*`), ported from MAME's `bus/spectrum/uspeech.cpp`
(BSD-3-Clause; see THIRD-PARTY-NOTICES). The chip is the shared SP0256 (`devices/sound/sp0256`) used by the CPC's
SSA-1 and Dk'tronics units and the SAM's VoiceBox.

## Using it

- **Setting:** the sync setting "Currah MicroSpeech" (off by default). It fits the 16K, 48K, 128 and +2, and is
  ignored on other models.
- **Firmware:** `zx.currah` (TOSEC's "MicroSpeech (19xx)(Currah)") and `zx.sp0256al2` (the speech chip's ROM, the
  same dump as the CPC's and the SAM's). Both are local only.
- The speech is mixed with the machine's other sound.

## The hardware, as built (MAME's model)

- **Its ROM** is 2K, seen twice over &0000-&0FFF. A flip-flop pages it in and out. Every opcode fetch from &0038
  toggles the flip-flop, and so does every IN from port &0038.
  - So the 50 Hz interrupt pages it in and its own handler runs. That handler speaks s$, and then jumps back to
    &0038, which pages the ROM out and runs the Spectrum's own handler.
  - A program can page the ROM itself with `IN A,(&38)` (A = 0). The ULA answers that read, since the port is even.
- **While the ROM is paged in:**
  - A read of &1000-&1FFF gives the chip's state on bit 0: 1 busy, 0 ready for another allophone. The ROM tests it
    the same way, with `BIT 0`.
  - A write to &1000-&1FFF gives the chip an allophone (its low six bits).
  - A write to &3000-&3FFF sets the intonation. An even address is low (the chip clocked at 3.05 MHz) and an odd
    one is high (3.26 MHz); these are MAME's measured frequencies. The ROM chooses one from bit 6 of each allophone.
  - &2000-&2FFF reads &FF.
  - While the ROM is paged out, these addresses are the Spectrum's ROM.
- The chip starts at 3.5 MHz (MAME's 14 MHz / 4) until an intonation is chosen. A reset pages the ROM out and
  silences the chip.
- **State:** the paging, the chip's clock and the chip.

## Not modelled

- The unit's through-connector (nothing to pass through) and its separate audio lead (the speech is simply mixed).
- Snapshots don't carry it. The ROM is paged only inside its interrupt handler, and snapshots are taken in RAM.

## Tests (`src/cores/zxspectrum/tests/currah_tests.cpp`)

- **The paging and addresses:** the fetch and IN toggles, the ROM's mirror, and the ready bit.
- **BASIC speaks:** `LET s$="hello"` on a 48K. With the unit fitted, the next two seconds' sound is hundreds of times
  as strong as without it.
- **Determinism** with the unit fitted.

The ROMs are local, in `tests/data/local/firmware/zxspectrum/currah`.
