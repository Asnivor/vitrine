# SAM Coupé core

Vitrine's own SAM Coupé, built from the plan in `docs/samcoupe.md`. Other emulators were read as
references, not ported:
- **SimCoupe** (GPL-2.0-or-later): the timing model, the contention tables, the raster mapping and
  the power-on RAM pattern;
- **the MiSTer core** (GPL-2.0-or-later): the mode 3 colour index and the palette's bit order;
- **MAME** (GPL-2.0+): the ports and the keyboard matrix;
- **the SAM Coupé Technical Manual v3.0:** the registers.

The SAA 1099 is a shared device, `devices/sound/saa1099`.

## In this stage (S2)

- **The machine:**
  - the 6 MHz Z80B, through `Z80<Link>`;
  - 256K or 512K internal RAM, plus 0–4 MB external;
  - the 32K ROM (`sam.rom`; v3.1 ships in `firmware/samcoupe`).
- **The ASIC:**
  - LMPR, HMPR and VMPR paging, LEPR/HEPR for external memory, ROM0/ROM1 and write protection;
  - the frame and line interrupts (STATUS);
  - MIDI out (&FD, 2026-11-02): TXFMST (LPEN bit 1) and the MIDI-out interrupt (STATUS bit 4), on SimCoupe's
    timings; the bytes go out through `emu::MidiOut` to a Standard MIDI File (`vitrine-cli run --midi`, or the
    setting "Record MIDI out" in the GUI);
  - contention: memory slots 1 in 8 or 1 in 4 by mode and raster, and I/O to &F8–&FF 1 in 8;
  - the power-on delay.
- **Video:**
  - modes 1–4, drawn cell by cell as the raster passes, so CLUT, mode, border and screen writes
    show mid-line;
  - mode 3 at 512 pixels;
  - flash, SOFF, ATTR, HPEN and LPEN.
- **Sound:** the SAA 1099 (&FF data, &1FF address) and the beeper.
- **Input:** the nine-row keyboard (rows 0–7 by A8–A15; bits 5–7 through STATUS; the ninth at &FFFE),
  and the Reset and Power buttons.

## Not yet

The plan's phases S0-S5, S7 and S8 are built (docs/samcoupe.md has the status). Still open:
- MIDI in (the network): VMPR bit 7 reads it idle;
- Blue Alpha's sampler (an input);
- a light pen or gun;
- the accuracy pass (S6): mid-line demos and timing tests, compared with SimCoupe's traces.

The debug services (`Debuggable`, `Disassembler`, `Tracer`, `ExecHooks`) are there, as on the other cores.

## Control names

The keys are named from the SAM's own keycaps:
- letters and digits: "Key A", "Key 1";
- F-keys: "Key F0" to "Key F9";
- the rest: "Key Shift", "Key Symbol", "Key Cntrl", "Key Edit", "Key Inv", "Key Escape", "Key Tab",
  "Key Caps", "Key Minus", "Key Plus", "Key Equals", "Key Quote", "Key Semicolon", "Key Colon",
  "Key Comma", "Key Period", "Key Delete", "Key Return", "Key Space", and the cursor keys.

BizHawk has no SAM core, so there is no input log to stay exchangeable with. The default bindings
put the SAM's F-keys on the keypad, as SimCoupe and MAME do, since Vitrine's hotkeys use the PC's.
