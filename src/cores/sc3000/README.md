# SC-3000 core

The Sega SC-3000, SC-3000H, SG-1000 and SG-1000 II (core id `sc3000`). The design, research and status are in
[`docs/sc3000.md`](../../../docs/sc3000.md).

- `sc3000.cpp`: the machine:
  - the Z80 at 3.58 MHz, the TMS9918A (NTSC) / TMS9929A (PAL) with its 16K of VRAM and the SN76489A;
  - the cartridge slot and its boards (plain ROM, SC-3000 BASIC Level III and the Music Editor with their 32K
    RAM at &8000, the 4K/8K/32K RAM carts, Othello's RAM and Terebi Oekaki's tablet registers);
  - the SC-3000's I/O decoding, the SG-1000's fixed ranges, the SK-1100's 8255 PPI (keyboard rows, joysticks,
    cassette data in and out), 1K or 2K of system RAM;
  - the SF-7000 Super Control Station (`sf7000.*`: 64K RAM, IPL ROM, PPI, Centronics printer, uPD765A and 3"
    `.sf7` disks);
  - the tape (`.bit`, WAV and CSW, with BASIC's timing loop accelerated, recording), the services.
- `keyboard.*`: the SK-1100's 8 x 8 matrix (MAME's wiring), its Japanese and export legends, the on-screen
  keyboard rows and the default bindings.
- `cartridge.*`: the cartridge boards' ROM and RAM maps and the automatic board guess.
- `tape.*`: the `.bit` text format's modulation, and the shared WAV/CSW readers.
- `sf7000.*`: the SF-7000 disk unit and the `.sf7` raw sector layout.
- `tests/sc3000_tests.cpp`: the models' timing, BASIC Level II and III typing, determinism and states, the video
  border/aspect and sound, both joysticks, the cartridge boards, Othello/Terebi Oekaki and the SG-1000 games, the
  on-screen keyboard, WAV/.bit loads with loader acceleration and the SAVE recording round trip.

Vitrine's own code, written from the machine's documentation and MAME's references (BSD-3-Clause, noted in the
files and `THIRD-PARTY-NOTICES.md`).
