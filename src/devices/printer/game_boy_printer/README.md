<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Game Boy Printer

Nintendo's Game Boy Printer of 1998, made by Seiko: a thermal printer on the Game Boy's link cable, 160 dots wide in four
greys.

| File | What it is |
|---|---|
| `game_boy_printer.*` | the packets, the memory and the paper |
| `tests/` | a picture sent plain and packed, its answers, a wrong sum, pictures without a feed between them, a state |

Vitrine's own code, from the Pan Docs' page on it (CC0); nothing is ported. That page doesn't say how data is packed. Here it
is as commonly described: a byte below 80h and so many plus one as they are, or one from 80h on and a byte that comes so many
plus two times (less the 80h). No program that packs has been tried.

*Super Mario Bros. Deluxe* prints its records with it.

- **A packet** is 88 33, a command, whether it is packed, a length, the data and the sum of it all. Two more bytes bring the
  answer: 81 and the status. The commands are 1 (start afresh), 2 (print), 4 (data, up to 280h bytes of tiles), 8 (stop) and F
  (only the status).
- **Printing** needs an empty data packet first. The command says how many copies, how far the paper is fed before and after,
  and which grey each colour is.
- **A picture** is what lies between two feeds: programs print what is longer than a screen in pieces without one. What hangs
  out for ten seconds with nothing coming is taken off too.

Not as on the real one:

- It takes half a second for sixteen rows, a time of our own.
- After 100 milliseconds without a clock the packet is given up, as there, but what had come before it is kept; the Pan Docs say
  that the real one forgets that as well.
- The heat, which makes the print a quarter lighter or darker, does nothing. The paper and the batteries never run out.
