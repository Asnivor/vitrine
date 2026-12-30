#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Writes the K-2-8 test's data: the TMS1400's output array (a column of keys for each number, and nothing with the status latch
at 1), and a word each for the machine's speech ROM and a module's."""
from pathlib import Path

HERE = Path(__file__).parent
WIDTHS = (5, 5, 4, 4, 4, 4, 4, 3, 3, 3)


class Word:
    """Frames for a TMS5110A: every number has its highest bit first, and fills the bytes from their lowest bit."""

    def __init__(self):
        self.bits = []

    def put(self, value, width):
        self.bits += [value >> bit & 1 for bit in reversed(range(width))]

    def frame(self, energy, pitch=None, k=(), repeat=False):
        self.put(energy, 4)
        if pitch is None:  # silence, or the end
            return
        self.put(int(repeat), 1)
        self.put(pitch, 5)
        for value, width in zip(k, WIDTHS):
            self.put(value, width)

    def bytes(self, size):
        out = bytearray(size)
        for at, bit in enumerate(self.bits):
            out[at >> 3] |= bit << (at & 7)
        return bytes(out)


def word(pitches, k):
    it = Word()
    for pitch in pitches:
        it.frame(11, pitch, k)
        it.frame(12, pitch, repeat=True)
    it.frame(0)
    it.frame(9, 0, k[:4])  # a noise
    it.frame(9, 0, repeat=True)
    it.frame(15)
    return it.bytes(64)


(HERE / "outputs.bin").write_bytes(bytes(1 << number if number < 8 else 0 for number in range(32)))
(HERE / "speech.bin").write_bytes(word((10, 14, 18), (20, 14, 6, 8, 7, 9, 7, 4, 3, 4)))
(HERE / "module.bin").write_bytes(word((24, 20, 16), (12, 22, 9, 5, 9, 6, 8, 3, 5, 3)))
