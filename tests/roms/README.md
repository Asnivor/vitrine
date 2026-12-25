<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Our own test ROMs

Small programs of ours that take the place of a machine's firmware, so that every core is tested where nobody's ROMs may be
(`docs/ci.md`, "Tests without firmware"). **A change that adds or updates a core brings its test ROM up to date.** Nothing here is
cut from a real ROM.

| File | What it is |
|---|---|
| `<core>/<core>.asm`, `.bin` | the source, and the ROM made from it, which is committed so that the tests need no assembler |
| `<core>/test.json` | which file stands for which firmware, and the cases: settings, frames, keys, the text that must be there, the digests |
| `common/` | what several ROMs include: our letters (`font.asm`; `font16.asm` for text from a ROM of 16 lines a character), for Z80 machines a RAM test without a stack and the printing of text, the same for an 8086 (`ram8086.asm`, `text8086.asm`; `dots8086.asm` and `cells8086.asm` put the letters on two kinds of display, `ticks8086.asm` measures by an interrupt, `wd8086.asm` and `sn76489_8086.asm` try those chips), what a keyboard's 8021 or 8041 does to find the keys (`keys_mcs48.asm`), and an 80186's own timers, DMA and interrupts (`i80186.asm`) |
| `missing.txt` | the cores without one. It only gets shorter; a test compares it with the cores there are |

## What a ROM does

It tests RAM and banking, tries each video mode, plays a few tones on each sound part, counts loops between two interrupts (which pins
the processor's speed and the display's waits), shows the keyboard as it is pressed, and writes what it found on the screen in words, so
that a person can read what is wrong. It looks before there is a stack or a variable in the RAM under test. Anything a model has that
the others don't gets a case with that model's settings.

## Making one

```
python tools/testrom/asm.py tests/roms/<core>/<core>.asm tests/roms/<core>/<core>.bin --size 0x2000 [--list out.lst]
vitrine-cli test-rom tests/roms/<core> --pictures out      # look at the pictures before the next step
vitrine-cli test-rom tests/roms/<core> --update            # writes the digests
```

The digests are of every frame's picture and sound, and of the main memory at the end. They must be the same with every compiler. When
one platform alone differs, something platform-dependent is in the emulation: mend that, not the digest. `--update` is for a deliberate
change, and the pictures are looked at again.

An 8080's ROM is written in the Z80's names with only the 8080's instructions: no `jr`, `djnz`, `ex af`, `exx`, `ix`, `iy` and nothing
that starts with $CB or $ED. The machines with a serial terminal have a ROM for the terminal too (`heathkit/h19.asm`), which
`altair/test.json` takes from there.

`--halves` adds the bytes' high halves after the ROM, for a machine with a PROM for each half (`apple1/apple1.asm` and `tape.asm`).

`--lanes` puts the even bytes first and then the odd ones, for a 68000's two ROMs (`lisa/lisa.asm`) or an 80186's
(`nimbus/nimbus.asm`).

`tools/testrom/asm.py` has a file for each processor (`cpu_z80.py`, `cpu_6502.py`, `cpu_65c02.py`, `cpu_6800.py`, `cpu_6809.py`,
`cpu_8086.py`, which has the 80186's instructions too, `cpu_68000.py`, `cpu_mcs48.py` with the UPI-41's, `cpu_cop400.py`, `cpu_z8000.py`); add one for a new processor. A source without a `cpu` line is a table, such as a PROM's (`lisa/proms.asm`).
`tools/testrom/asm.py` has a file for each processor (`cpu_z80.py`, `cpu_6502.py`, `cpu_6809.py`,
`cpu_68000.py`, `cpu_mcs48.py`, `cpu_cop400.py`, `cpu_z8000.py`,
`cpu_6800.py`, `cpu_f8.py`); add one for a new processor. A source without a `cpu` line is a table, such as a PROM's (`lisa/proms.asm`).
The `font` directive puts our letters into a character ROM, whichever way round its dots are (`laser500/laser500.asm`).

`tools/testrom/asm.py` has a file for each processor (`cpu_z80.py`, `cpu_6502.py`, `cpu_6800.py`, `cpu_6809.py`,
`cpu_68000.py`, `cpu_mcs48.py`, `cpu_cop400.py`, `cpu_z8000.py`, `cpu_arm.py`); add one for a new processor. A source without a `cpu` line is a table, such as a PROM's (`lisa/proms.asm`).
`cpu_68000.py`, `cpu_mcs48.py`, `cpu_cop400.py`, `cpu_z8000.py`, `cpu_8080.py`,
`cpu_scmp.py`, `cpu_2650.py`); add one for a new processor. A source without a `cpu` line is a table, such as a PROM's (`lisa/proms.asm`).
`tools/testrom/asm.py` has a file for each processor (`cpu_z80.py`, `cpu_6502.py`, `cpu_65ce02.py`, `cpu_6800.py`, `cpu_6809.py`,
`cpu_68000.py`, `cpu_mcs48.py`, `cpu_cop400.py`, `cpu_z8000.py`); add one for a new processor. A source without a `cpu` line is a table, such as a PROM's (`lisa/proms.asm`).
