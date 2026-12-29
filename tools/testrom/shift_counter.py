# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""For processors that count through a page with a shift register. A source is written in the order that it runs in, and
its addresses are of that order; `--scattered` then puts each byte where the chip looks for it."""


class Pages:
    def __init__(self, size, following, first=0):
        self.size, self.places, place = size, [], first
        for _ in range(size):
            self.places.append(place)
            place = following(place)

    def place(self, asm, text):
        """What a jump to a label in the same page has in its lower bits."""
        to = asm.value(text)
        if asm.passno == 2 and to // self.size != asm.pc // self.size:
            raise ValueError(f"{text} is in another page")
        return self.places[to % self.size]

    def scatter(self, rom):
        out = bytearray(len(rom))
        for at, byte in enumerate(rom):
            out[at // self.size * self.size + self.places[at % self.size]] = byte
        return bytes(out)
