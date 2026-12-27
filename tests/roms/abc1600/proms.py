# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Makes the ABC 1600 mover's five PROMs for the test ROM, from what each of them is for.

A word of the video memory is 16 dots, the leftmost in bit 15. The mover copies a rectangle a word at a time, to the
right (the address's "up" bit set) or to the left.

  shinf      addressed by up, the destination's dot in its word (4 bits) and the source's (4 bits): how far the source
             is rotated left to line up with the destination, and bit 5 when a word must be read before the first is
             written, because the first destination word needs dots of two source words.
  drmsk      addressed by up and the rotation: the dots of the rotated word that belong to this destination word, the
             rest coming from the word before.
  wrmsk      addressed by "more words follow", "one was written", their NOR, up, the size's low four bits and the
             destination's dot: the dots that are written (stored inverted): from the first dot to the word's end in a
             first word, everything in the middle, up to the last dot in a last word, and only the dots between in a
             rectangle of one word.

Run it in this folder: python proms.py
"""
import pathlib


def dots(first, last):
    """The dots first..last of a word, 0 the leftmost."""
    if first > last:
        return 0
    return ((1 << (last - first + 1)) - 1) << (15 - last)


def shift_info(up, to, source):
    rotate = (source - to) & 15
    ahead = source > to if up else source < to
    return rotate | (0x20 if ahead else 0)


def join_mask(up, rotate):
    if rotate == 0:
        return 0xFFFF
    return (1 << rotate) - 1 if up else (0xFFFF << rotate) & 0xFFFF


def write_mask(more, written, up, size, to):
    end = (to + size) & 15
    if more and written:
        return 0xFFFF
    if more:  # the first word of several
        return dots(to, 15) if up else dots(0, to)
    if written:  # the last
        return dots(0, end) if up else dots(end, 15)
    if up:
        return dots(to, to + size) if to + size <= 15 else 0
    return dots(end, to)


def main():
    here = pathlib.Path(__file__).parent
    shift = bytes(shift_info(a >> 8, (a >> 4) & 15, a & 15) for a in range(0x200))
    join = [join_mask(a >> 4, a & 15) for a in range(0x20)]
    write = [write_mask(bool(a & 0x800), bool(a & 0x400), (a >> 8) & 1, (a >> 4) & 15, a & 15) ^ 0xFFFF
             for a in range(0x1000)]
    (here / "shinf.bin").write_bytes(shift)
    (here / "drmsk_low.bin").write_bytes(bytes(v & 0xFF for v in join))
    (here / "drmsk_high.bin").write_bytes(bytes(v >> 8 for v in join))
    (here / "wrmsk_low.bin").write_bytes(bytes(v & 0xFF for v in write))
    (here / "wrmsk_high.bin").write_bytes(bytes(v >> 8 for v in write))


if __name__ == "__main__":
    main()
