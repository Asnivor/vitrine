<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The ZX Interface 1 and Microdrives

Sinclair's ZX Interface 1 (1983) added the Microdrives, an RS232 port and the ZX Net to the 16K, 48K
and later the 128 and +2. Its 8K ROM extends BASIC with the Microdrive commands: `CAT 1`,
`LOAD *"m";1;"name"`, `SAVE *`, `FORMAT "m";1;"name"`, `ERASE`, `MOVE` and the streams and channels.
`RUN` with no program in memory loads `run` from Microdrive 1.

Built 2026-11-02 (`src/cores/zxspectrum/hardware/interface1.*`), ported from Fuse's
`peripherals/if1.c` (GPL-2.0-or-later; see THIRD-PARTY-NOTICES).

## Using it

- **Setting:** the sync setting "Interface 1": None, ROM edition 2 (the common one) or ROM edition 1.
  It fits the 16K, 48K, 128 and +2. The +2A's and +3's expansion port and ROMs don't take it.
- **Firmware:** `zx.if1` (edition 2) and `zx.if1.ed1` (edition 1), TOSEC's dumps. Local only, like
  the other interface ROMs.
- **Not with a disk interface.** The +D and DISCiPLE also page in at RST 8, so the core refuses the
  pair.
- **Media:** a slot for each Microdrive, "Microdrive 1" onwards, each taking MDR cartridges with a
  queue like a disk drive's. The sync setting "Microdrives" chains one to eight of them (two by
  default, as most owners had); `CAT 8`, `LOAD *"m";8;...` reach the eighth.
- **Write-back** (decision 20): a cartridge written to comes back as an MDR. Savestates carry a
  written cartridge's bytes.
- **The disk panel and `vitrine-cli disk-info`** read a cartridge's catalogue
  (`media/mdr_catalogue.*`) as CAT 1 lists it: the cartridge's name, each file with its header
  (BASIC and its line, CODE with its address and length, the arrays, PRINT files), and the free
  space.
  - A record whose descriptor or data checksum is wrong is passed over, as CAT passes over it.
  - So is a block FORMAT marked bad.
  - The Microdrives come after the disk drives in the panel. The DiskInfo service's
    `drive_slot_id` tells the GUI which slot each one is. The drive light says "Microdrive" while a
    motor runs.
  - Checked on TOSEC's cartridges: Booty lists `run`, `-Z80onMDR-`, `0` and `M`; Daley Thompson's
    Decathlon lists its two days' loaders and data.

- **Snapshots:** a .z80 or SZX from a machine with the Interface 1 says whether its ROM was paged in,
  and loading one brings that back.
  - A .z80 uses hardware "48K + If.1" or "128K + If.1", with byte 36 &FF when paged.
  - SZX uses its IF1 block: bit 0 means fitted, bit 2 means paged.
  - The Microdrives' contents aren't in snapshots, as in other emulators.

## The hardware, as built

- **Paging:** an opcode fetch from &0008 (RST 8, the error restart) or &1708 (CLOSE # on an unknown
  stream) pages the ROM in, and that fetch reads from it. A fetch from &0700 (its UNPAGE, a RET)
  pages it out after the fetch. The 8K shows twice over &0000-&3FFF, and writes there go nowhere.
- **Ports:** A3 and A4 are decoded, as in Fuse.
  - &E7: Microdrive data.
  - &EF out (control): COMMS DATA, COMMS CLK, R/W, ERASE, CTS, WAIT.
  - &EF in (status): write protect, SYNC, GAP, DTR, BUSY.
  - &F7: the network and RS232 lines.
  - With A0 low, the Spectrum's ULA answers as well.
- **Motor selection:** each falling edge of COMMS CLK shifts the motor control a drive along, and
  drive 1 takes COMMS DATA (low means its motor is on).
- **The tape (Fuse's model):** the tape moves only as the interface reads or writes it, not at the
  tape's own speed. The ROM's routines read a block as the hardware's WAIT line paces them.
  - Each &E7 byte is the next one on the tape.
  - A control or network port access brings the head to the next header or record.
  - The status port counts the gap down, then the sync, while a formatted block is under the head.
  - An inserted cartridge counts as formatted. FORMAT writes the preambles.
- **MDR:** 10 to 254 blocks of 543 bytes, then a write-protect byte. Each block holds:
  - a header (flag, number, two spare bytes, the name, a checksum);
  - a record descriptor (flag, number, length, name, checksum);
  - 512 bytes of data and their checksum.
- **The RS232 port with a printer:** the Printer sync setting puts a printer on the Interface 1's
  RS232 port, on every model that takes the interface. Without the interface, a 16K or 48K has no
  printer port.
  - DTR then reads high (ready).
  - While COMMS DATA is high, the ROM puts out one OUT per bit on &F7. The bits are framed into bytes
    as Fuse's decoder does it: the line low, the start bit, eight inverted data bits, then the stop
    bits.
  - A badly framed byte is dropped. The bytes go to the session's printer sink.
- **Not modelled:** the RS232's input and the ZX Net. With no printer, DTR reads low, and the lines
  are idle as with nothing plugged in.

## Tests (`src/cores/zxspectrum/tests/interface1_tests.cpp`)

- **FORMAT, SAVE, LOAD and CAT** on a blank cartridge (every byte &FF), from a BASIC program loaded
  off tape: `FORMAT "m";1;"TEST"`, `SAVE *"m";1;"pic" CODE 16384,6912`, `CLS`,
  `LOAD *"m";1;"pic" CODE`, `CAT 1`.
  - The screen lists "TEST", "pic" and the free space (119), then "0 OK, 50:1".
  - The cartridge comes back as a written MDR with a record named "pic".
  - Its catalogue reads "TEST", with "pic" as CODE 16384,6912, and the disk panel's drive for
    Microdrive 1 shows it.
- **RUN loads a Microdrive game:** TOSEC's Booty (Firebird) and Exolon (Hewson) MDRs start from
  `RUN`. The cartridges are local, in `tests/data/local/zx/mdr`.
- **RS232 printing:** `OPEN #4;"t": PRINT #4;"HI"` prints "HI" and a line end to the session's
  printer sink.
- **Determinism** with the interface fitted.
- **MDR images:** the length rules, the write-protect byte, and writes coming back.
- **Snapshots:** the paging round-trips through .z80 and SZX; a snapshot without the interface says
  nothing.

## Later

- Microdrive sounds (the motor and tape).
- Slots for drives 3-8.
- The tape's real speed and the WAIT line, if any software depends on Microdrive timing.
