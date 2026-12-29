# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Makes phonemes.bin and speech.bin, which stand in for the ROMs of the K-2-8 of 1981: 64 sounds of our own, in the
SC-01-A's order of the bits, and 32K of speech memory, in which each byte is its address's halves and 5Ah, exclusively.
    python tests/roms/k28o/data.py tests/roms/k28o"""
import os
import sys

FIELDS = {"first": 0, "voice": 1, "second": 2, "path": 3, "width": 4, "third": 5, "noise": 6}


def spread(value, places):
    """The value's highest bit goes to the first place."""
    return sum((value >> len(places) - 1 - at & 1) << place for at, place in enumerate(places))


def phoneme(code, duration, voice_delay=0, noise_delay=0, closure=0, **levels):
    word = code << 56 | closure << 36
    for name, value in levels.items():
        first = FIELDS[name]
        word |= spread(value, [first, first + 7, first + 14, first + 21])
    word |= spread(voice_delay, [34, 32, 30, 28]) | spread(noise_delay, [35, 33, 31, 29])
    word |= spread(duration ^ 0x7F, range(37, 44))
    return word.to_bytes(8, "little")


def sound(code):
    if code == 0x3F:
        return phoneme(code, 8)
    if code & 1:  # a hiss, some of which ends in silence
        return phoneme(code, 12 + code // 8, noise=8 + code % 8, path=code // 4, third=code % 16, second=code // 5,
                       closure=code >> 1 & 1, voice_delay=2, noise_delay=1)
    return phoneme(code, 16 + code // 8, voice=12, first=code % 16, second=15 - code // 5, width=code // 7,
                   third=code // 4, voice_delay=1, noise_delay=1)


folder = sys.argv[1]
with open(os.path.join(folder, "phonemes.bin"), "wb") as f:
    f.write(b"".join(sound(code) for code in range(64)))
with open(os.path.join(folder, "speech.bin"), "wb") as f:
    f.write(bytes(at & 0xFF ^ at >> 8 ^ 0x5A for at in range(0x8000)))
