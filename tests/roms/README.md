<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Our own test ROMs

Small programs of ours that take the place of a machine's firmware, so that every core is tested where nobody's ROMs may be
(`docs/ci.md`, "Tests without firmware"). **A change that adds or updates a core brings its test ROM up to date.** Nothing here is
cut from a real ROM.

| File | What it is |
|---|---|
| `<core>/<core>.asm`, `.bin` | the source, and the ROM made from it, which is committed so that the tests need no assembler |
| `<core>/test.json` | which file stands for which firmware, and the cases: settings, frames, keys, media (`"media": {"<slot>": "<file>"}`, files of ours too), the text that must be there, the digests |
| `common/` | what several ROMs include: our letters (`font.asm`; `font16.asm` for text from a ROM of 16 lines a character), for Z80 machines a RAM test without a stack, the printing of text and a screen of characters in the RAM (`z80_cells.asm`, `z80_text.asm`), letters on a picture made of dots (`z80_dots.asm`), waits by an interrupt or by the picture (`z80_tick.asm`, `z80_wait.asm`, `z80_loops.asm`, `z80_field.asm`), Yamaha's FM chips (`z80_fm.asm`), an AY-3-8910, an SN76489A, a TMS9918A, a uPD765 and Western Digital's disk controllers (`z80_ay.asm`, `z80_sn76489.asm`, `z80_vdp.asm` with `z80_vdp_ports.asm`, `z80_upd765.asm`, `z80_wd.asm`), a CTC with the picture's interrupt on it (`z80_ctc_vdp.asm`), a keyboard's matrix shown for ever (`z80_matrix.asm`), memory that lies in the ROM's place or behind ports (`z80_far.asm`, `z80_port_test.asm`), and NEC's disk unit with a ROM for its own processor (`z80_unit.asm`, `pc80s31.asm`), the same for an 8086 (`ram8086.asm`, `text8086.asm`; `dots8086.asm` and `cells8086.asm` put the letters on two kinds of display, `ticks8086.asm` measures by an interrupt, `wd8086.asm` and `sn76489_8086.asm` try those chips), for an 8080 the RAM test, one for any piece of memory, text that follows its call, letters on a picture made of dots (a page of memory for each eight dots across in `columns8080.asm`) and a keyboard shown for ever (`ram8080.asm`, `region8080.asm`, `say8080.asm`, `screen8080.asm`, `keys8080.asm`), what a keyboard's 8021 or 8041 does to find the keys (`keys_mcs48.asm`), and an 80186's own timers, DMA and interrupts (`i80186.asm`); for a 6502 the RAM test, one for any pages, text and a matrix of keys (`ram6502.asm`, `region6502.asm`, `say6502.asm`, `keys6502.asm`), and Commodore's drives, letters and chips (`drive_cbm.asm` and `drive15*.asm`, `cbm_characters.asm`, `sid6502.asm`, `vic6569.asm`); for a PDP-11, a 6801 and a 68000 the RAM test or the text (`ram_pdp11.asm`, `say_pdp11.asm`, `names6801.asm`, `text6801.asm`, `ram68000.asm`, `text68000.asm`), and what the Atari STs share (`atari68000.asm`, `atari68030.asm`); and for a CDP1802 the RAM test, text and its displays (`ram1802.asm`, `say1802.asm`, `pixie1802.asm`, `tiles1802.asm`, `cosmac512.asm`, `vis1802*.asm`, with smaller letters in `letters3x5.asm`, `tiles3x5.asm` and `letters_narrow.asm`); and the General Instrument SP0256's own ROM with three sounds of ours (`speech0256.asm`) |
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
that starts with $CB or $ED. The machines with a serial terminal have a ROM for the terminal too (`heathkit/h19.asm`, `p2000c/terminal.asm`), which
`altair/test.json` takes from there.

`--halves` adds the bytes' high halves after the ROM, for a machine with a PROM for each half (`apple1/apple1.asm` and `tape.asm`).

`--lanes` puts the even bytes first and then the odd ones, for a 68000's two ROMs (`lisa/lisa.asm`) or an 80186's
(`nimbus/nimbus.asm`). `--lanes 4` is for four ROMs of a byte each and `--lanes 2,2` for two of sixteen bits.

`--crossed` is for a socket with crossed address or data lines, and `--hex` writes the ROM as Intel HEX, for a machine whose
firmware is a text.

`aquariusplus/pack.py` packs the Aquarius+'s test program as its coprocessor wants it, after the assembler.

`tools/testrom/asm.py` has a file for each processor (`tools/testrom/cpu_*.py`: the 8086's has the 80186's instructions too, the
MCS-48's the UPI-41's); add one for a new processor. A source without a `cpu` line is a table, such as a PROM's
(`lisa/proms.asm`). The `font` directive puts our letters into a character ROM, whichever way round its dots are (`laser500/laser500.asm`).

The one-chip processors of the handheld games count their addresses with a shift register. `--scattered` puts each page's instructions
where that counter finds them, and `--fill` says what the unused places hold (`tms1000/tms1000.asm`). Two of them have words that are
not bytes: the TMS0980's nine bits come out of `tms1000/arrays.py`, and the HMCS40's ten out of the assembler, two bytes each
(`vfdgames/hmcs40.inc`).
