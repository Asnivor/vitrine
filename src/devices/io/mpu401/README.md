<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Roland MPU-401

`Mpu401` is the MIDI interface in the MPU-401, MPU-IPC and MPU-PC98, seen through its data and status ports.

- **UART mode**: each byte written goes out.
- **Intelligent mode**: commands with their acknowledgement, eight tracks and the conductor (the interface asks for each
  event, counts its time and sends it), the clock to the host, tempo and time base, and direct sending (D0 to D7, DF).

Written from Roland's *MPU-401 Technical Reference Manual* (1984); no code was ported. Commands are carried out at once,
where the chip takes some time, and MIDI bytes are stamped with the time they are given, not spaced at 31,250 baud.

**Not there:** MIDI IN, so also recording and MIDI THRU; the metronome; synchronising to tape; the send-to-host
filters. Their commands are acknowledged and have no effect.

Used by `cores/pc98` and `cores/ibmpc`. Tests: `tests/mpu401_tests.cpp`.
