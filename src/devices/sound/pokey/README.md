<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# POKEY (C012294)

Atari's POKEY: four audio channels and their timers, the polynomial noise counters and RANDOM, the serial port,
the keyboard scan, the eight pot (paddle) counters and the IRQs for them all. The Atari 8-bit computers have one;
the 5200, the 7800's cartridges and many Atari arcade boards have it too.

**Written from:** the Altirra Hardware Reference Manual's chapter on POKEY (Avery Lee): the timer periods (AUDF+1
ticks of the 64/15 kHz clocks, AUDF+4 cycles at 1.79 MHz, AUDF+7 linked), the clocks' offsets after initialization
mode, the distortion selection, the high-pass flip-flops, the serial port's clocking modes and shift timing,
asynchronous receive, two-tone mode, the keyboard's four-state debounce machine and the pot scan. Vitrine's own
code, with two pieces from Altirra (GPL-2.0-or-later): the polynomial counters' XNOR generators
(`src/ATAudio/source/pokeytables.cpp`), so RANDOM gives the real sequence, and the measured mixing curve
(`src/ATAudio/source/pokey.cpp`'s `UpdateMixTable`), generated once into an integer table so the mix is the same
everywhere.

## What it does

- **Stepping:** `tick()` is one machine cycle. Level changes go to the machine's `StereoSynth` as band-limited steps.
- **Timers:** channels 1 and 3 at 1.79 MHz or the shared 64/15 kHz clock; 2 and 4 linked to them as 16-bit timers.
  Underflows assert IRQ bits 0, 1 and 2 (timers 1, 2 and 4).
- **Audio:** each underflow clocks the channel's output, gated by the 5-bit counter unless AUDC bit 7; a square
  wave toggles, noise samples the 4- or 9/17-bit counter one cycle later per channel. The high-pass flip-flops of
  channels 1 and 2 are clocked by 3 and 4 (and forced to 1, inverting, when off). Volume-only mode forces the
  output on. The mix uses the chip's measured saturating curve (`set_nonlinear(false)`: a plain sum).
- **Serial port:** SKCTL bits 4-6 pick the clocks; the output shifter loads SEROUT on the clock's rising edge
  (IRQ bit 4, "output needed"), sends start, data and stop bits and offers the byte (`take_sent_byte`) as the stop
  bit ends; bit 3 ("transmission done") is the shifter's idle state. The input shifter samples `set_serial_in`'s
  line: in asynchronous mode timers 3 and 4 are held until a start bit's edge, then sampled every two timer 4
  periods from the first; at the stop bit SERIN loads, IRQ bit 5 asserts, and overrun and framing errors set.
  Two-tone mode's FSK output (`serial_out`) toggles on timer 1 for a 1 bit and timer 2 always, resynchronising
  both.
- **Keyboard:** one key code each 15 kHz tick; Control and Shift latch at codes $00 and $10, Break at $30 (IRQ bit
  7). A debounced key loads KBCODE with the Shift and Control bits and asserts IRQ bit 6 (with an overrun if the
  last wasn't acknowledged); SKSTAT bit 2 shows a key held.
- **Pots:** POTGO starts the count (each 15 kHz tick, or each cycle with SKCTL bit 2); each pot's register stops
  where `set_pot` puts it; everything stops at 228.
- **Pipeline delays** (Acid800's timer, IRQ, init and async receive tests): STIMER's reset lands three cycles after
  the write (a timer due before then still fires); a linked high channel's borrow comes three cycles after the low
  channel's underflow (the 16-bit N+7); the reloads see AUDF a cycle late; two-tone mode's reset comes two cycles on;
  timers 3 and 4 are held in reset in asynchronous receive mode until a start bit; the 15 and 64 kHz clocks' first
  pulses 84 and 25 cycles after initialization mode ends; RANDOM shifts ones in for a few cycles into it. The IRQ
  line itself is the owner's to delay (the Atari's CPU sees it a cycle after IRQST).
- **Not modelled:** when SEROUT's byte reaches the shift register (Acid800's serial timing), the pots' transitional
  reads, the keyboard matrix's phantom keys.

## Tests

`tests/pokey_tests.cpp`: the timer periods at each clock, linked timers, RANDOM's sequence after initialization
mode, the keyboard scan's debounce and KBCODE, the pot scan, the serial port sending and receiving a byte.
