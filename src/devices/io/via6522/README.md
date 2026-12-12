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

## Not modelled

- The shift register's shifting: it holds what is written, as b2's does. beebjit's `via.c` has an
  implementation to port if a program needs it.
- The PB6 pulse counting is there (T2 in pulse mode).
