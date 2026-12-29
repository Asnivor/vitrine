# Nuova Elettronica Z80NE

Nuova Elettronica's Z80NE (1979) is an Italian kit computer that was built from kits published in the magazine, card by
card. Vitrine has five models of it.

## Which model

- **Z80NETF** (the default) is the complete machine: the video card, the alphanumeric keyboard, the floppy controller
  and 56K of RAM. Use it for NE-DOS disks and SONE disks. Its **Boot EPROM** setting picks what starts the machine:
  - **EP1390 NE-DOS 1.5** (the default): put a NE-DOS disk in drive 0 and press Space at the message.
  - **EP2390 NE-DOS G.1**: the same, for NE-DOS G disks.
  - **EP390 5.5K floppy BASIC**: the monitor of the 5.5K floppy BASIC; press `B` to boot a BASIC disk.
  - **EP382 hex monitor** and **EP548 16K BASIC**: the monitor and the BASIC, for tapes and typing.
- **Z80NET** has the video card and the keyboard and no floppy: the machine to load cassette tapes with.
- **Z80NETB** is the 16K BASIC in ROM: it starts straight into BASIC (this BASIC does not load the magazine's tapes).
- **Z80NE** is the first machine, the hexadecimal keypad and its eight digits, with no screen: its picture is the
  keypad and digits themselves.
- **Z80NEG** is the later machine with the LX529 graphics card (40 or 80 columns) for NE-DOS G and SONE.

## Loading by hand

**Tapes** (1200 baud unless the tape says otherwise; set the cassette speed to match):

1. On Z80NET (or Z80NETF with EP382 or EP390), press CTRL and `6` on the hexadecimal keypad (the on-screen keypad,
   or the numeric keypad of your PC).
2. Press `A` to choose cassette A, then the Play button of the tape deck (or in the machine's keypad, then on the
   tape panel).
3. Press any hex key when the load has finished, key in `1000`, and press CTRL and `4` to run what was loaded.

The 5.5K BASIC comes on two tapes: load "basic 1' parte" this way; when its title appears, put "basic 2' parte" in and
press Play. Once the BASIC's prompt appears, type `ENG` or `ITA` for the language, then `CLOAD` to load a program
tape and `RUN`.

**Disks**: put an IMD or DMK in drive 0 and press Space at the NE-DOS message (or Escape on Z80NEG, or `B` in the
EP390 monitor). The disks from z80ne.com are single density.

## Keys

The PC keyboard drives the LX387 keyboard (Z80NET and later). On the first model the hex keys are the PC's digits and
letters `A` to `F`, CTRL is the right Alt key; on the models with the LX387 the hex keypad is the PC's numeric keypad.
The BREAK keys are the End key. The on-screen keyboard shows the Italian keyboard in its real rows.
