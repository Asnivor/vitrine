# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Makes the Z80NE test ROM's own data: a short tape in the LX385's tones (uart.wav), a ten-sector FM test disk
(test.imd) and the LX529's two character generators (font.bin). Kept here so that our test data has a source."""
import math
import wave

RATE = 44100


def make_tape(path):
    def tone(bit, t):
        return int(round(100 * math.sin(2 * math.pi * (9600 if bit else 4800) * t)))

    bits = [1] * 480  # a leader
    for byte in b"Z80!":
        frame = [0] + [(byte >> k) & 1 for k in range(8)]
        parity = 0
        for k in range(8):
            parity ^= (byte >> k) & 1
        bits += frame + [parity, 1]
    bits += [1] * 400
    samples = []
    for bit in bits:
        for i in range(int(round(RATE / 1200))):
            samples.append(max(-127, min(127, tone(bit, i / RATE))))
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(1)
        w.setframerate(RATE)
        w.writeframes(bytes(v + 128 for v in samples))


def make_disk(path):
    def track(mode, cyl, head, size_code, sectors):
        # The numbers of all the sectors come first, then each sector's kind (1: ordinary data) and its bytes.
        out = bytes([mode, cyl, head, len(sectors), size_code])
        out += bytes(number for number, _mark, _data in sectors)
        for _number, mark, data in sectors:
            out += bytes([mark]) + bytes(data)
        return out

    sectors = []
    for number in range(10):
        if number == 0:
            text = b"Z80NE TEST DISK "
            data = text + bytes(ord("a") + (j % 26) for j in range(256 - len(text)))
        else:
            data = bytes((j * 7 + number) & 0xFF for j in range(256))
        sectors.append((number, 1, data))
    imd = b"IMD 1.18: 01/01/1980 00:00:00\r\nVitrine's own Z80NE test disk\r\n\x1A"
    imd += track(2, 0, 0, 1, sectors)
    with open(path, "wb") as f:
        f.write(imd)


def make_font(path):
    font = []
    for c in range(256):
        for r in range(16):
            if r >= 12:
                b = 0
            elif r == 0 or r == 11:
                b = 0xFF if (c & 1) else 0x81
            else:
                b = (0x81 | ((c << (r % 5)) & 0x7E) | ((c >> (r & 3)) & 0x18)) & 0xFF
            font.append(b)
    with open(path, "wb") as f:
        f.write(bytes(font))


if __name__ == "__main__":
    import os

    here = os.path.dirname(os.path.abspath(__file__))
    make_tape(os.path.join(here, "uart.wav"))
    make_disk(os.path.join(here, "test.imd"))
    make_font(os.path.join(here, "font.bin"))
