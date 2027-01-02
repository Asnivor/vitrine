<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# vAmiga's emulation (vendored)

The Amiga core's emulation: the `Core/` folder of **vAmiga** by Dirk W. Hoffmann
(github.com/dirkwhoffmann/vAmiga), commit `6691bdd` (2026-12-02), under the **Mozilla Public License 2.0**
(`licenses/vAmiga-MPL-2.0.txt`). MPL-2.0 is compatible with Vitrine's GPL-3.0-or-later through its "Secondary
Licenses" clause; none of these files is marked "Incompatible With Secondary Licenses". MPL's copyleft is per file:
these files stay under MPL-2.0, Vitrine's edits to them included. vAmiga's application around this folder is
GPL-3.0-or-later and is not used. Why vAmiga and not WinUAE: decision 46 in `docs/README.md`, and `docs/amiga.md`.

This is third-party code, not Vitrine-owned source: it keeps upstream's style and is built at the compiler's default
warning level (`vamiga.cmake`, the `vitrine_vamiga` library). **Do not edit it by hand.** Every file here is
written by `tools/vamiga/vendor_vamiga.py` from a vAmiga checkout:

```
python tools/vamiga/vendor_vamiga.py <path to vAmiga> <commit>
```

The script copies `Core/`, prepends to each source file an SPDX line and a `Derived from:` line naming the commit,
applies Vitrine's edits (its `PATCHES` list) and writes `vamiga.cmake`. To change something here, change the script.

## What is left out

- `RetroShell/` (vAmiga's command console) and `RemoteServers/` (its GDB, RSH, RPC, Prometheus and serial servers,
  with their sockets): only their `*Types.h` headers are kept, because the option and message enums name them.
- `Headless.cpp` (vAmiga's command-line app), `VAmiga.cpp`/`VAmiga.h` (its public facade for the GUI), `ThirdParty/`
  at the top level (`httplib.h`, the JSON headers for the servers) and `utlib/thirdparty/httplib.h`.

## Vitrine's edits (each marked `Vitrine:` in the code)

- `Components/Amiga.h`, `Amiga.cpp`, `Agnus/Agnus.cpp`, `Agnus/AgnusEvents.cpp`, `Paula/UART/UART.cpp`,
  `Ports/SerialPort.cpp`, `Infrastructure/SubComponent.*`, `Infrastructure/Defaults.cpp`: RetroShell and the remote
  servers are removed from the machine (members, event slots, commands); the headers RetroShell's `Console.h` used to
  bring in are included directly; workspaces (set up by RetroShell scripts) throw.
- `Infrastructure/Emulator.h`: the main `Amiga` instance is public, so Vitrine's core drives it directly.
- `Infrastructure/Thread.cpp`, `Thread.h`: Vitrine never launches vAmiga's emulator thread. State changes (power on,
  run, reset) happen in the caller's thread, and with no thread launched the caller counts as both the emulator and
  the user thread in vAmiga's checks.
- `Components/Amiga.h`, `Memory/Memory.cpp`, `CIA/CIARegs.cpp`: the Amiga counts the reads of its controls (JOY0DAT,
  JOY1DAT, POT0DAT, POT1DAT, POTGOR, CIA-A's port A and serial register) in `inputPolls`, for Vitrine's lag frames.
  The count is not part of vAmiga's snapshot; Vitrine compares it before and after each frame.
- `Ports/AudioPort.h`: the audio pipeline's running state (the sample position, the master volumes, the filters and
  the four samplers' pending samples) is in the snapshot, so a restored state sounds as the original went on to.
- `Peripherals/Keyboard/Keyboard.h`, `Peripherals/Mouse/Mouse.h`, `Peripherals/Joystick/Joystick.h` and `.cpp`,
  `utlib/.../wrappers/Sticky.h`: the keys held, the mouse (position and buttons) and the joystick are in the snapshot,
  and the joystick is no longer cleared after a load.
- `Components/RTC/RTC.h`, `RTC.cpp`: the clock counts emulated time from `vitrineStart` (Vitrine's "Clock start"
  setting) and converts it in UTC, never reading the computer's clock or time zone.
- `Peripherals/Drive/HardDrive.cpp`: an empty hard drive starts with the description a restored empty one gets, so the
  same machine gives the same snapshot before and after a restore.
- `rvlib/FileSystems/Amiga/FSBlock.cpp`: new blocks are dated 1990-01-01, not by the computer's clock, so a disk Vitrine
  builds (a WHDLoad pack's) is the same bytes every time.
- `Peripherals/Drive/FloppyDrive.h`, `.cpp`: `vitrineSteps` counts every head step, for the GUI's drive sounds (the
  empty drive's polling clicks included); it is not in the snapshot.
- `Components/Memory/Memory.h`, `.cpp`, `Components/Agnus/Agnus.h`, `.cpp`: the CD32's Akiko on the CIA mirror's
  0xB8 page (`vitrineAkiko`, plain function pointers), and a hook at the end of every line (`vitrineLineHook`).
- `Peripherals/Joystick/Joystick.h`, `.cpp`, `Components/Paula/PaulaRegs.cpp`, `Components/CIA/CIA.cpp`: the CD32 pad
  (`vitrineCd32`), after the Minimig's `userio.v` (GPL-3.0-or-later), its register in the snapshot.
- `Ports/MidiManager.h`, `.cpp`: no CoreMIDI on macOS: the stand-in the other systems use, so the Amiga never reads the
  computer's MIDI ports.
- `Infrastructure/CoreComponent.cpp`: snapshots are saved without vAmiga's per-component FNV checksum (it hashed every
  byte, a byte at a time, and made rewind's captures slower than a frame); one saved without it loads unchecked, an
  older one with it is still checked.
- `utlib/src/storage/BackedBuffer.cpp`, `utlib/include/utl/storage/BackedBuffer.h`, `rvlib/Images/BinaryImage.h`,
  `Peripherals/Drive/HardDrive.h`: on Windows the lazy buffer reserves address space and commits each page as it is
  read (`malloc` committed the whole of a multi-gigabyte image up front); the pages written are listed
  (`vitrineForEachDirtyPage`) and the writes counted (`vitrineWrites`), and an image can be made read-only (`vitrineSetReadOnly`), reached through
  `HardDrive::vitrineImage`, so Vitrine keeps a file-backed disk's writes in its own state.
  A disk in memory keeps what its pages held before their first write (`vitrineKeepOriginals`, `vitrineRevert`), and
  `HardDrive.cpp` leaves it out of snapshots: its writes are in Vitrine's state as well.
- `Components/Denise/{Denise.cpp,DeniseDebugger.*}`: the display window over the last frame's lines that showed
  bitplanes (`vitrineViewPort`), for cropping the borders.
- `Components/Memory/Memory.h`, `.cpp`, `Components/CPU/CPU.cpp`, `Components/Paula/Paula.h`, `.cpp`, `PaulaEvents.cpp`: a
  cartridge on the CPU's bus (`vitrineCartridge`, plain function pointers), for the Action Replay: asked before every
  access of the CPU's, told of level 7 interrupts and custom register writes, and able to hold the CPU's interrupt lines
  at level 7 (`vitrineIpl`).
- `utlib/src/io/Files.cpp`: file sizes through `std::filesystem` (Windows' `stat` fails on files of 2 GB and more).
- `rvlib/Devices/DeviceTypes.h`: up to 255 heads, as RDBs give large drives (the controller addresses blocks).
- `Components/Zorro/HdController.cpp`, `HdControllerTypes.h`: `HD_SCSICMD`, direct SCSI (READ/WRITE 6/10/16, READ
  CAPACITY, INQUIRY, TEST UNIT READY, REQUEST SENSE and the no-ops), listed among the NSD commands; PFS3's `PDS\3`
  uses nothing else.
- `Components/Zorro/HdController.cpp`, `DiagBoard.cpp`, `RamExpansion.cpp`, `Z3RamExpansion.cpp` (and the CDTV's
  `VitrineBoard`): every autoconfig board unconfigures on a soft reset too (the RESET instruction and the keyboard's
  reset pull the reset line), so a reboot, as LoadModule's, finds them again. `Components/Paula/Paula.cpp`: a reset
  clears the CPU's interrupt lines (a soft reset could come while one was asserted, and a debug assertion fired).
- `Components/CPU/Moira/Moira.h`, `Moira.cpp`: `vitrineStepHook`, called with each instruction's address, the stack
  pointer and whether an interrupt has just been taken (`vitrineInterrupted`, set where `checkForIrq` takes one) before
  it runs, on the fast path and the slow one (a null check while unset), for the core's exec and step hooks and trace
  logger. It is not one of Moira's flags, so it never reaches a snapshot.
- For the A3000 (`A3000_PATCHES`; it acts on the other models only where they would have stopped with an
  exception that nothing caught): `Components/CPU/CPU.h`, `CPU.cpp`:
  `vitrineHz`, a processor clock of its own (16 or 25 MHz) in place of the overclocking factor, and `vitrineStall()`,
  wait states. `Components/CPU/Moira/MoiraInterface.h`, `Cache/Cache.cpp`: whether the memory acknowledges a cache
  burst, and a burst's start and end. `Components/Memory/Memory.h`, `Memory.cpp`: Ramsey's and the ROMs' wait states,
  Fat Gary's timeout (or a bus error) where nothing answers, and the bank at 0xDD0000 given to Vitrine's Super DMAC
  (`vitrineSdmac`, `vitrineSdmacReset`). `Components/Motherboard/`: Fat Gary's ID and COLDSTART, Ramsey's power-on
  value and BURST bit, the Super DMAC's reset line. `Memory.cpp` also ends cycles to an empty Zorro II space as Buster
  does, without a bus error. `Cache/Cache.cpp`: with write allocation on, a byte, word or misaligned write that misses
  clears the data cache entry's valid bit (MC68030 User's Manual, 6.1.2.1). `Moira.h`, `Moira.cpp`: the 68882's time
  (`vitrineFpuTiming`, `vitrineFpuTime()`, from the MC68881/MC68882 User's Manual's tables 8-1 to 8-7, with the overlap
  of one instruction's tail and the next one's head), and a trace exception's own fault handled like any other.
  `MoiraExceptions_cpp.h`: any fault on the way to a fault's handler halts the processor (it was only a bus or address
  error's). `Components/RTC/RTC.*`: the RP5C01 as its battery keeps it, in 24-hour mode (`vitrineBatteryKept`;
  Kickstart sets a clock in 12-hour mode back to 1978), its mode bit from the alarm bank and the day of the week.

## Third-party code inside vAmiga

| Code | Licence |
|---|---|
| `rvlib/ThirdParty/xdms/` (xDMS 1.3, Andre Rodrigues de la Rocha: DMS archives) | public domain |
| `utlib/thirdparty/lz4.*` (Yann Collet) | BSD-2-Clause |
| `utlib/thirdparty/miniz.h` (Rich Geldreich and others) | Unlicense |
| `utlib/thirdparty/zip.*` (kuba--/zip) | Unlicense |
| `utlib/thirdparty/json*.h` (Niels Lohmann) | MIT |

## How Vitrine uses it

`src/cores/amiga/machine.cpp` is the only Vitrine file that includes these headers. It creates a `vamiga::Emulator`,
configures it (the model preset, PAL or NTSC, the RAM, the drives; no warp, no adaptive sample rate, vAmiga's RGB
palette), loads the Kickstart, powers it on and calls `Amiga::computeFrame()` once a frame. The picture is vAmiga's
texture, the sound its audio stream at 48 kHz, the savestate its snapshot.

Vitrine's own files in the folder above are named `amiga_core.*` and `amiga_keyboard.*`, not `amiga.*` and
`keyboard.*`: Windows file names ignore case, and vAmiga's `#include "Amiga.h"` and `"Keyboard.h"` would otherwise
find Vitrine's headers first.
- `Components/CIA/CIA.h`, `.cpp`: the parallel port's lines as a device drives them (`vitrineParallelData`,
  `vitrineParallelStatus`), for the four-player adapter.
- `Components/Zorro/ZorroBoard.*`, `ZorroManager.h`, `Amiga.*`, `Infrastructure/SubComponent.*`: `VitrineBoard`, a Zorro II
  board first in the chain that Vitrine's device answers (the CDTV's DMAC); `Components/Memory/Memory.*`: 0xDC8000-0xDCFFFF
  to Vitrine's device (`vitrineDc8`, the CDTV's battery RAM).
- `Ports/ControlPort.h`: the mouse position the port's counters last moved to is in the snapshot (the next movement
  after a load was measured from wherever the mouse had gone since); `Ports/AudioPort.cpp` and
  `Components/Paula/Paula.cpp`: loading a snapshot keeps the samplers and filters it restored.
- `Components/Memory/Memory.*`, `Components/CIA/CIA.*`: on the CD32 (`vitrineCiaOverlay` false), CIA-A's PA0 holds the ROM
  overlay only from reset until Kickstart makes it an output; after that it is the CD audio's mute.
- `Components/Agnus/Beam.*`, `Agnus.*`, `AgnusEvents.cpp`, `AgnusRegs.cpp`, `Sequencer/*`, `Infrastructure/Constants.h`,
  `Media/Snapshot.h`: ECS's programmable beam (BEAMCON0's VARBEAMEN with HTOTAL and VTOTAL), latched at a line's end,
  and frame buffers of 628 lines (VARBEAM_PATCHES).
