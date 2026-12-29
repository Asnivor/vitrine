# Nuova Elettronica Z80NE

The Z80NE (1979) is an Italian computer that readers of the magazine Nuova Elettronica built from kits, one card at a
time. Vitrine has it at five stages.

## Which model

- **Z80NETF** (the default) has the video card, the keyboard, the floppy controller and 56K. It is the one for NE-DOS 1.5
  disks.
- **Z80NEG** has the later graphics card, with 80 columns and 320 by 144 dots. It is the one for the graphics version of
  NE-DOS and its BASIC. Set **Boot EPROM (Z80NEG)** to EP683 to start SONE, which runs CP/M programs.
- **Z80NET** has the video card and keyboard but no floppy drives. Use it for tapes.
- **Z80NETB** starts straight into the 16K BASIC, which doesn't load the magazine's tapes.
- **Z80NE** is the first machine: a hexadecimal keypad and eight digits, with no screen.

A disk opened from your games folder picks the right model by itself.

## Loading a disk

Put the disk in drive 0. On the Z80NETF, press Space when the machine asks for it. On the Z80NEG, press Ctrl and `[` at the
first message and then Space. SONE starts by itself.

The 5.5K floppy BASIC needs **Boot EPROM (Z80NETF)** set to EP390. Press `B` to start the disk, then `2` and Return.

## Loading a tape

Set **Cassette speed (LX385)** to the tape's: 300, 600 or 1200 baud.

1. On the Z80NET, press CTRL and `6` on the hexadecimal keypad, then `A`, then Play on the tape deck.
2. When the tape has ended, press any key of the keypad, type `1000` on it, and press CTRL and `4`.

The 5.5K BASIC comes on two tapes. Load the first that way, then put the second in and press Play.

This BASIC understands Italian and English, and a program runs only in the language it was written in. It starts in
Italian: `CARICA` loads a program and `ESEGUI` runs it. For a program in English type `ENG` first, then `CLOAD` and `RUN`.
If a program stops at once with `COSA`, load it again in the other language.

## Keys

The PC's keyboard is the machine's own, and the numeric keypad is the hexadecimal one, with Right Alt as its CTRL key. End
is BREAK. On the first model the hexadecimal keypad is the PC's digits and the letters `A` to `F`.
