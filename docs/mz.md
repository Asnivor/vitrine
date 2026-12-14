# Sharp MZ

The `mz` core runs the original MZ-700, MZ-80K and MZ-80A monitors. Both MZ-700 ROM sets boot.
Sharp S-BASIC 1Z-013B runs from cassette. Man-Hunt starts from the monitor and Ace Racer runs
under BASIC. The two joystick connections are provisional. See [work log](mz-progress.md) for the
build history and the limits of testing.

## Starting a tape

The computer starts at a star prompt. BASIC is a cassette program.

1. Select the machine with the `model` sync setting. The choices are `MZ-700` (default, Europe),
   `MZ-700J` (Japan), `MZ-80K` and `MZ-80A`.
2. Insert an MZF or M12 file, or a WAV or CSW recording. Type `L` and press CR. The MZ-80K
   SP-1002 monitor takes the full word `LOAD`, as its table at &0196 shows.
3. Press **Play Tape** when the monitor asks. The machine stops and restarts the motor between
   header and data. A machine-code cassette such as Man-Hunt supplies its own entry address.
4. For a BASIC game, first load Sharp's BASIC Interpreter 1Z-013B on the MZ-700. At Ready,
   insert the game, enter `LOAD`, press **Play Tape** and wait for Ready again. Enter `RUN`.

Return operates CR. Escape is BREAK, Tab is ALPHA and Left Alt is GRAPH. Use Shift with the colon
key (PC apostrophe) to type the multiplication sign in `PRINT 6*7`. The on-screen keyboard uses
the MZ-700 layout from the Owner's Manual p.117, the K's graphics grid or the A's numeric pad.
Power and Reset are separate controls.

## Hardware

| Address | MZ-700 at reset | MZ-80K and MZ-80A |
|---|---|---|
| 0000–0FFF | Monitor reads, writes reach underlying RAM | Monitor ROM |
| 1000–CFFF | RAM | 48 KiB RAM |
| D000–D7FF | Display codes | Monochrome display codes |
| D800–DFFF | Attributes | Unmapped |
| E000–E003 | 8255 PPI | Same |
| E004–E007 | 8253 timer | Same |
| E008–E00B | Tempo, horizontal blank and joystick inputs, sound gate output | Tempo and sound gate |

On the 700 the peripheral decode repeats every 16 bytes through FFFF. OUT E0 selects low RAM,
E2 restores the monitor, E1 selects upper RAM from D000 and E3 restores the display and peripherals.
E4 restores reset mapping. E5 inhibits upper accesses until E6 restores the previous mapping.
The service manual gives the bank table on p.7.

The colour system clocks the Z80 at 17,734,470 / 5 Hz. The CRT takes 568 dots per line and
312 lines per field at half the crystal frequency. The resulting 50.036 Hz gives 11.9913 seconds
for 600 frames. The CPU waits on a display memory request during the active picture. The K and A
use 2 MHz and a 60 Hz field. All models display 40 × 25 cells of 8 × 8 dots on a bordered 4:3
screen. The CRT buffer has two rows per scanline. The 700 shifts CG bit 0 first, the K and A
bit 7 first. The 700 uses attribute bits 6–4 and 2–0 for foreground and background in GRB order.
Bit 7 selects the other half of the character ROM. The A wraps a two KiB display at the origin
SA-1510 keeps in &117D–117E.

PA0–3 strobe a keyboard row, PB reads active-low contacts. PA7 releases the 556 cursor oscillator.
PC7–4 report vertical blank, cursor, cassette data and motor. PC3 pulses the motor flip-flop,
PC2 enables the 700 clock interrupt, PC1 writes tape data. The 8253 cascades OUT1 into CLK2,
with OUT2 driving the interrupt. Counter 0 drives the band-limited speaker through the gate
controlled by E008 bit 0. The K and A divide OUT0 by two. The 700 uses PAL LOAD (crystal / 16,
service manual pp.5 and 31), consistent with BASIC's &04EC divisor for 880 Hz. The 895 kHz
figure on p.14 differs.

## Cassettes and states

Each 128-byte header and its payload become separate pulse blocks. Each has a leader, tape mark,
two copies and a big-endian count of one bits. The ROM samples PC5. The `accelerate` sync setting
defaults on. For MZF and M12 it intercepts the mark search after the motor check at &04EC
(&04E3 on SA-1510) and rejoins the monitor's success path. BASIC copies a reader into low RAM.
Its two conditional calls at &0A8C are checked before accelerating them. WAV and CSW always use
the original reader. The shared deck also offers rewind, block selection and CSW recording.

The state includes CPU, timer byte phases, PPI, oscillator phases, banks, RAM, video, CRT, synth,
media identity and deck position. Debug services expose RAM, VRAM, monitor ROM and the System Bus,
Z80 registers, disassembly, tracing and execution, step, I/O write and memory watchpoints.

## Firmware

Supply the appropriate monitor and character ROM from a local dump. The names below identify
the test set under `tests/data/local/firmware/mz`. Resolution uses SHA-1. The Japanese K font,
alternative K monitors and floppy ROM are catalogued for identification only.

| Dump | Description | SHA-1 |
|---|---|---|
| mz700_1z-013a.rom | MZ-700 monitor ROM (1Z-013A) | `ef8f7399e86c1dc638a5cb83efdb73369c2b5735` |
| mz700_mz700fon.int | MZ-700 character ROM (Europe) | `5128ad179a702f8e0bd9910a58bad8fbe4c20167` |
| mz700j_1z-009b.rom | MZ-700 monitor ROM (1Z-009B) | `7b10d7965c541393e33a265bcf71a00314d2db7a` |
| mz700j_mz700fon.jpn | MZ-700 character ROM (Japan) | `bd2cc750f2d2f63e50a59786668509e81a276e32` |
| mz80kj_sp1002.rom | MZ-80K monitor ROM (SP-1002) | `518ffbe2333582ab36e6d76d1e03879a246ffa1c` |
| mz80k_80kcg.rom | MZ-80K character ROM (Europe) | `6d4d120bd0e3a8c781c581e3c379a39db610a4d2` |
| mz80kj_mz80k.jpn | MZ-80K character ROM (Japan) | `7058e565f338f5ec2bba85c19c9671e5c4fe258e` |
| mz80a_sa1510.rom | MZ-80A monitor ROM (SA-1510) | `3c2180c52fc470131ba668a6c16e77656adeccf8` |
| mz80a_mz80acg.rom | MZ-80A character ROM | `e8aefbdb48a63e5f96692af868c353ca7e1bfcd2` |
| mz80k_80ktc.rom | MZ-80K monitor ROM (TC) | `2bbeff916c2fa8991e718070ca4195beb45e0848` |
| mz80k_80kv44.rom | MZ-80K monitor ROM (V4.4) | `718904c011dfcfcfabbb7dbdaaa35b9f3ac41baf` |
| mz80kj_mz80kfdif.rom | MZ-80K floppy interface ROM | `1f60027e8739313962a37edbf98172df7062df49` |

## References and licences

* Sharp MZ-700 Service Manual, pp.5–7, 11–14 and 31. MZ-700 Owner's Manual, pp.117–118.
  MZ-80K Service Manual, pp.6–8. The manuals and local ROMs are reference material.
* Intel 8253 programmable interval timer mode diagrams. The [timer](../src/devices/io/i8253/README.md)
  is a Vitrine implementation.
* MAME Sharp drivers `mz700.cpp` and `mz700_m.cpp` (GPL-2.0-or-later), `mz80.cpp`, `mz80_m.cpp`,
  `mz80_v.cpp` and cassette format `mz_cas.cpp` (BSD-3-Clause). See
  [third-party notices](../THIRD-PARTY-NOTICES.md).

## Checks and limits

The Windows debug build passed 9 cases tagged `[mz]` and 10 tagged `[i8253]`. Local cases skip
without their dumps. Checks include all monitor commands and state replay, a Z80 bank program,
matrix strobes, glyph orientation, scrolling, speaker frequency and gating, a real-time versus
accelerated payload comparison, BASIC arithmetic and both game paths. CLI screenshots showed
all four prompts, BASIC Ready, the Man-Hunt instructions and Ace Racer's chequered road. The WAV
contained 575,581 stereo frames at 48 kHz for 600 PAL fields. CTest reported 1,270 passed,
one skipped (the ffmpeg x264 writer) and no failures.

* The supplied MAME MZ-700 driver maps four direction bits on E008. Both sets of player controls
  currently feed those bits. Fire controls use spare row 9 contacts as an approximation. Independent
  MZ-1X03 signalling and trigger wiring remain unverified.
* Both colour ROM sets currently use the PAL raster. The active line is fetched as a unit. The WAIT
  window approximates BLNK with the active picture. The A's origin follows the monitor work area.
* The local Games directory contained 84 MZF files. Header sizes matched all 84. Only the two games
  above were run. Sampled cassette playback and recording still need hardware capture comparisons.
* The MZ-800, floppy controllers and printer are outside this implementation. **No disk drive yet:** the
  MZ-80K's floppy interface (MZ-80FD with the MZ-80FI/O card: 70 tracks of 16 sectors of 128 bytes, FM, on a
  Shugart-style interface; its ROM `mz80kj_mz80kfdif.rom` declared but unused), the MZ-700's MZ-1E05 floppy
  interface (MFM, minifloppy), its MZ-1E14 Quick Disk interface and the MZ-800/1500's Quick Disk are all unbuilt.
  Found for them (2026-12-14, all local, never committed):
  - **ROMs**: the MZ-1E05's 4K (`tests/data/local/firmware/mz/mz1e05_disk_interface.rom`, SHA-1
    8e9ba9ae25b1e527857862656f626fcf2d015401) and the MZ-1E14's Quick Disk ROM 9Z-503M (`mz1e14_quick_disk.rom`,
    480abdb2c36def1c9ae50ae95e70a6b8d91b2575), from Ideal Line's MZ-700 ROM page, each with Bernd Krueger-Knauber's
    documented disassembly in `G:\Repos\vitrine-wt\tools\newcores\ref\mz\docs\idealine\`.
  - **Disks**: the Unicard SD samples from Sharpwiki (`tests/data/local/mz/unicard/`): four Extended CPC DSK images
    for the MZ-800 (Disk BASIC 2Z046 with a demo, CP/M 4.1, CP/M Lemmings, a 1.44M disk), `.mzq` Quick Disk images
    and `.mzf` tapes; TOSEC 2025 adds MZ-800 `.qdf` Quick Disk images. No MZ-80K or MZ-700 floppy images are known
    to survive publicly; the MZ-800's disks share Sharp's disk format.
  - **Formats**: michalhucik's `mzdisk` (GPL-3.0, so its code is usable) handles Sharp's FSMZ, CP/M and MRS disk
    formats for the MZ-700/800/1500. The Quick Disk drive and FlashFloppy's `.qd` format are shared with the
    Aquarius (see [aquarius.md](aquarius.md)).
