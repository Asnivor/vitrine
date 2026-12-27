<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# AVR8

The enhanced AVR in the ATmega644, used in the Uzebox. The CPU template runs a whole
instruction or one interrupt entry. Its return value and the times sent to the link are in
oscillator clocks. The PC counts 16-bit words internally. Flash, LPM and the debugger use byte
addresses. The immutable decode table is indexed by opcode, so even a self-programmed instruction
and a restored flash image use the right operands immediately.

The link supplies external inputs through `pins`, exchanges completed bytes through `spi`,
receives timed I/O writes through `output` and observes SRAM through `ram`. The CPU owns the
registers, stack, EEPROM, watchdog and timer deadlines. Call `timers()` to materialise the
counters for inspection without an I/O read.

The instruction encodings follow the AVR instruction set. Timing, including EEPROM stalls,
watchdog phase and the Uzebox kernel's timer accesses, follows uzem's MIT-licensed
`tools/uzem/avr8.cpp`. See [the machine notes](../../../../docs/uzebox.md) for differences.
The supported peripheral subset covers internal clocks, normal counting, CTC and the fast PWM
used here. External clocks, input capture, asynchronous and phase-correct modes, flash
lock bits, electrical ADC conversion, serial transmission and in-circuit debugging aren't modelled.
BREAK runs as a one-clock no-op without an attached hardware debugger.

`tests/avr8_tests.cpp` covers the instruction groups, all byte pairs and carry inputs for ADD,
ADC, SUB, SBC, CP and CPC, skips over long instructions, stack and return timing, interrupt
deferral, wake-up, timer flags, SPI, EEPROM and the watchdog.
