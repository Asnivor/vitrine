# Husky and Husky Hunters

The core `husky` (`src/cores/husky`): DVW Microelectronics' Husky of 1981 and Husky Computers' Hunter (1983) and Hunter 2
(1984), computers in sealed metal cases for surveyors, armies and gas boards.

## Status

Works. Hunter BASIC programs and CP/M's come in and start by themselves on both Hunters; for the first Husky no software
has been found.

## The machines

| Model | Processor | RAM | Display | System |
|---|---|---|---|---|
| Husky (`HUSKY`) | NSC800, 1 MHz | 16K to 144K (48K) | 4 lines of 32 characters | HC19JUL, HS19JUL, HC03JUN |
| Hunter (`HUNTER`) | NSC800, 4 MHz | 80K to 496K (208K) | 240 x 64, HD61830 | DEMOS 2.2: 9G06h, 9G+ |
| Hunter 2 (`HUNTER2`) | NSC800, 4 MHz | 80K to 496K (352K) | 240 x 64, HD61830 | DEMOS 2.21: 9G08h V4 |

- **Processor:** the NSC800 is a Z80 with three more interrupts, each with its own vector and a mask at port &BB. Vitrine
  uses its Z80 and gives it the vector. Timer 1 is RSTA, 61 times a second; the serial line's start bit is RSTB; Clear To
  Send is RSTC. Timer 0 is the NMI, which times each bit sent.
- **Memory:** the first Husky has four windows of 4K on its ROMs and banks of 32K of RAM; the Hunters 48K of ROM or of a bank
  of RAM under 16K that is always there. While a Hunter takes an NMI, its ROM answers at the vector whatever the bank: CP/M
  programs have a file's name there.
- **Displays:** the first Husky shows the start of its RAM. The Hunters' HD61830 has a character generator that nobody has
  dumped: the system's own copy of the characters, in its ROM, stands in for it.
- **Clock:** an MM58174A, set at first switching on from the setting *Clock set to*, never from the PC. A Hunter doesn't
  believe it then: it says 1 January 1900 until the time is set with `CLCK`.
- **V08C**, a third version for the Hunter that MAME lists, isn't offered: it was made for one customer's program, jumps to it
  at C233h in the RAM as soon as it is on, and crashes, for no dump has that program.

## Power

**PWR** (End) turns it on and off. The memory and its files stay alive, and Vitrine keeps the whole machine between sessions
(`userdata/saveram`), one for each model, version and size. **Power** takes the batteries out: everything is lost.

The Hunter's memory is also its disk: a new machine wants `FORMAT` first, answered with `Y`. The first Husky's BASIC wants
`NEW` first.

## Files over the serial port

There was no other way in, so a file in the serial slot belongs to another computer at the end of an RS-232 cable. It sends
the file, as it is, when its user presses a key: the control **Send File** (Page Down). On a Hunter:

1. `COMS`: set the receiving rate to 4800, or the setting *The other computer's speed* to the machine's own, with no
   protocol, and the parity to `8bit`: with `none` the top bit of every byte is lost.
2. `INP 999 NAME.HBA`, and Send File when it waits.
3. Shift and ESC (BRK) once it is all in. The file is then in the memory's disk. A `.COM` file starts by its name, a
   BASIC one with `BAS`, `LOAD "NAME"` and `RUN`.

The shelf types all this, `FORMAT` too, on a machine without a memory of its own yet.

`.HBA` files are Hunter BASIC programs; `.COM` files are CP/M's. What the machine sends goes to the printer's file.

## Left out

- **The Hunter 16, Hunter 2/16 and 16/80:** their ROMs are dumped, but they have an NEC V25, whose timers, serial ports and
  interrupts are on the chip, and which no part of Vitrine has. MAME's driver is a skeleton too.
- **The Hawk** (1987): its three ROMs of 32K are dumped (DEMOS 2.21 V1.01, with Locomotive Software's BASIC). Its processor
  has instructions for ports on its own chip (at &80 to &BF), so it is one like Hitachi's 64180, which would need its timers,
  serial ports and memory mapping. No description of the machine was found.
- **Other dumps of the Hunters' systems** hold nothing new: one of 1983 is 9G06h on six chips of 8K; one of 1984 is the
  same with a byte changed, and one of the Hunter 2's is 9G08h with five changed.
- The auxiliary supply, the display's contrast, a modem's transmit clock, an alarm from the clock chip, the bar code reader,
  and the first Husky's parallel ports and converter. The first Husky's beep is a guess, 3200 Hz, as MAME's.

## Sources

The ROMs themselves; MAME's `husky.cpp` (Nigel Barnes) and `hunter2.cpp` (Barry Rodewald), BSD-3-Clause; John Elliott's page on
the Hunter 2; and Kayto's Husky Hunter project (BSD-3-Clause), whose notes say what MAME's driver gets wrong.
