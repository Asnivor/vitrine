# Z80 CTC

The Zilog Z80 CTC (Z8430): four counter/timer channels with one interrupt vector, for a Z80 interrupt
daisy chain. Also in the CoBra's floppy board, where it counts the disk's bytes. First used by the Memotech MTX (`src/cores/mtx`), where it is the machine's only interrupt
source: channel 0 counts the video chip's frame interrupt, channels 1 and 2 time the serial ports and the
cassette's output from a 4 MHz / 13 clock, and channel 3 counts the cassette's edges.

## Where it comes from

Vitrine's own, written from Zilog's *Z80 CTC Product Specification* and the *Z80 Family CPU Peripherals User
Manual* (UM0081). MAME's `src/devices/machine/z80ctc.cpp` (BSD-3-Clause, Aaron Giles) was read to settle the
corner cases the manuals leave open: a control word that switches a counting channel between timer and counter
mode without a reset (counter to timer starts the timer again from its constant; timer to counter counts on), a
channel's interrupt request withdrawn when a control word turns its interrupt off, and a software reset leaving a
request already made. No code was taken.

## The model

- **Lazy, in CPU cycles.** Time is the CPU clock as an absolute, increasing cycle count. The machine calls
  `run_to(cycle)` when the cycle reaches `next_event()` (the next zero count) and before it samples the interrupt
  line; every read, write and trigger carries its cycle and catches the device up first. A running timer is a
  grid (the prescaler's steps from its start), so a zero count costs one event, not 16 or 256 steps.
- **Timer mode.** Prescaler 16 or 256; started "on the rising edge of T2 of the machine cycle following" the time
  constant's write, or after a trigger edge (modelled as `kStartDelay` = 2 clocks later). At zero the channel
  reloads its constant, pulses ZC/TO and asks for an interrupt if enabled. A constant written while counting is
  loaded at the next zero count. Reads give the down counter.
- **Counter mode.** Each active edge (falling, or rising with bit 4) of CLK/TRG counts. CLK/TRG is either a level
  (`set_trigger`, `pulse_trigger`: a video interrupt, a tape's edges) or a free-running clock (`set_trigger_clock`:
  the MTX's 4 MHz / 13 baud clock), which counts on a grid like a timer's prescaler without an event per edge.
  `switch_trigger_clock` changes between the two while the channel counts (the LINK 480Z's tape and timing clock).
- **The vector** is written to channel 0 (bit 0 clear); a channel's vector is the base with its number in bits 1-2.
- **The daisy chain.** Channel 0 has the highest priority. `interrupt_request()` is /INT: a channel asks and no
  channel above it is in service. `acknowledge()` puts the highest such channel in service and returns its vector;
  `reti()` (the machine calls it when the CPU fetches ED 4D with IEI high) ends the highest channel's service.
  `ieo(iei)` chains devices: low while a channel is in service.
- **ZC/TO** (channels 0-2) can drive anything through a function pointer, called as the pulse happens (a channel
  cascaded onto another's trigger, a serial chip's clock).

## Tests (`tests/`)

`z80ctc_tests.cpp`: timer periods with each prescaler, the start delay, a constant changed while counting,
counter mode on rising and falling edges, the trigger-started timer, a clocked trigger, software reset and an
interrupt turned off, the daisy chain's priority, nesting and RETI, a cascade through ZC/TO, and a state
round-trip.
