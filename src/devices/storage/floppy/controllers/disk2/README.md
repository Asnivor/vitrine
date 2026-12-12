<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Disk II controller

Two 5.25-inch drives share Q6, Q7, the data latch and the motor enable. The
state machine clocks individual transition cells in the four modes described by
Jim Sather in *Understanding the Apple II*. The phase lines move the selected head
in half and quarter tracks. The motor remains active for one second after the off
switch. Drive position and registers are serialised separately from mounted media.

The 341-0028 sequencer dump was unavailable. The latch hold and read acknowledgement
approximate the sequencer. Sub-cell timing and state transitions require hardware
comparison, particularly for protection schemes. IIc compatibility mode adds IWM
mode, motor and write readiness bits. The 341-0027 boot firmware belongs to the
machine's slot bus.

This is original Vitrine code. Tests run with `[disk2]` and `[apple2]`.
