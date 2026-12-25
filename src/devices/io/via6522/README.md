# 6522 VIA

The 6522 Versatile Interface Adapter, clocked a half-cycle at a time (`phi2_leading`, `phi2_trailing`).
The BBC Micro has two (system and user). The VIC-20 and the 1541 drive have them too.

## Origin

b2 by Tom Seddon (github.com/tom-seddon/b2), `src/beeb/src/6522.cpp`, GPL-3.0. b2's model is
measured on the BBC: the timers' N + 1.5 first period, then N + 2; T1L-H clearing the T1 flag; IRB
showing T1's PB7.

**One change:** reading or writing ORA clears CA2's flag except in the independent interrupt modes,
as the datasheet says, as b2 does for port B and as beebjit (`via.c`) does. b2's port-A code tests
this condition the other way round.

**`pb7()` (2026-12-11, the Oric):** PB7's level as driven, T1's output when ACR bit 7 gives it the pin. The
Oric's ROM writes its tape signal with T1 on PB7.

**The shift register and PB7 (2026-12-12, the VIC-20), opt-in:** `set_shift_register(true)` turns on the shift
register's shifting after VICE's `src/core/viacore.c` (GPL-2.0-or-later): its eight modes, T2's low byte an 8-bit
counter in the T2 modes (reloading from the latch a cycle after it runs out, the shift a cycle after that, T2's
interrupt as the counter reaches 0000), the phi2 modes a half-bit a cycle from the cycle after the access, the bits
out on CB2, the SR flag after eight (not in the free-running mode); a read or write of SR starts a byte.
`set_pb7_high_on_acr(true)` sets T1's PB7 output high as ACR bit 7 is set. Both are off by default, so the BBC
Micro, the 1541 and the Oric keep b2's model exactly; the VIC-20 turns both on, and with them passes all of VICE's
VIC-20 VIA tests (`via_sr` 32, `via_pb7` 2, `viavarious` 15, `via_wrap` 4 and the rest: docs/vic20.md §8.1).

**Shifting under CB1 (2026-12-22, the Macintosh), opt-in:** `set_external_shift_clock(true)`, with the shifting on, gives
the two modes whose clock comes in on CB1 (011 and 111): a bit in from CB2 as CB1 rises, or out as it falls, the SR
flag as the eighth clock rises (a fast Mac turns the register round at once), the count started again by an access to SR
(Rockwell's R6522 data sheet). In mode 111 CB2
keeps the last bit shifted out, by whichever mode did it: the Macintosh's ROM pulls the keyboard's data line low with
a zero shifted out under phi2, then lets the keyboard clock the command. Off by default, so no other machine changes.

**The handshake's end (2026-12-24, the Lisa), opt-in:** `set_edge_handshake(true)` has Cx1's active edge, rising or
falling as the PCR chooses, let the handshake output on Cx2 go high again (Rockwell's R6522 data sheet). b2's model
does it whenever Cx1 is low, which is the same for a line that falls to signal. The Lisa's COP421 signals with a
rising edge on a line that rests low, and counts CA2's falling edges to know that its byte was read. Off by default, so
no other machine changes.

**Quiet cycles (2026-12-24, the Commander X16):** `quiet_cycles()` says for how many cycles only the timers will count, and
`skip()` passes them at once. At 8 MHz, two 6522s run cycle by cycle took most of that machine's time. The other machines
don't use it. `held_cycles()` (the Victor 9000) is for a machine that also holds lines low, and allows the shift register
when it is off or waits for CB1; the machine has to run the 6522 in full in the first cycle in which one of the four lines
is another.

## Not modelled

- With the shift register off (b2's model), it holds what is written and doesn't shift.
- CB1 as the shift register's clock output.
- Shifting with the register "disabled" (mode 000), which a real 6522 does on CB1's edges too.
- The PB6 pulse counting is there (T2 in pulse mode).
