# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Writes src/cores/nes/colours.h: what the picture chip's 64 colours look like, with every emphasis.

The 2C02 puts out a composite signal: a square wave between two levels, whose phase is the hue. The levels are those
that nesdev.org gives, measured at a terminated output. A television makes Y, U and V of it; here that is worked out for
one whole cycle of the colour's carrier, which has twelve steps. The matrix is the usual one of an NTSC set, and the
result is taken as sRGB's own numbers.

python tools/generators/nes_colours.py
"""

import math
from pathlib import Path

LOW = [0.228, 0.312, 0.552, 0.880]
HIGH = [0.616, 0.840, 1.100, 1.100]
BLACK, WHITE = 0.312, 1.100
DIMMED = 0.746
STEPS = 12
BURST = -5.5  # the step on which the wave of hue 8 has its middle: the burst's, which is 180 degrees
SATURATION = 1.0

# The 2C03's three bits each of red, green and blue
RGB = (
    "333 014 006 326 403 503 510 420 320 120 031 040 022 000 000 000 "
    "555 036 027 407 507 704 700 630 430 140 040 053 044 000 000 000 "
    "777 357 447 637 707 737 740 750 660 360 070 276 077 000 000 000 "
    "777 567 657 757 747 755 764 772 773 572 473 276 467 000 000 000"
).split()


def in_phase(hue: int, step: int) -> bool:
    return (hue + step) % STEPS < 6


def composite(index: int) -> int:
    hue, row, emphasis = index & 15, index >> 4 & 3, index >> 6
    if hue >= 14:
        row = 1
    low, high = LOW[row], HIGH[row]
    if hue == 0:
        low = high
    if hue > 12:
        high = low
    y = u = v = 0.0
    for step in range(STEPS):
        level = high if in_phase(hue, step) else low
        if hue < 14 and any(emphasis >> bit & 1 and in_phase(which, step) for bit, which in enumerate((0, 4, 8))):
            level = level * DIMMED
        level = (level - BLACK) / (WHITE - BLACK)
        angle = math.pi - 2 * math.pi * (step - BURST) / STEPS
        y += level / STEPS
        u += level * math.cos(angle) * 2 / STEPS
        v += level * math.sin(angle) * 2 / STEPS
    u, v = u * SATURATION, v * SATURATION
    parts = (y + 1.140 * v, y - 0.395 * u - 0.581 * v, y + 2.032 * u)
    return pack([round(255 * min(max(part, 0.0), 1.0)) for part in parts])


def rgb(index: int) -> int:
    parts = [round(int(digit) * 255 / 7) for digit in RGB[index & 63]]
    return pack([255 if index >> (6 + bit) & 1 else part for bit, part in enumerate(parts)])


def pack(parts: list[int]) -> int:
    red, green, blue = parts
    return 0xFF000000 | red << 16 | green << 8 | blue


def table(name: str, make) -> str:
    rows = []
    for start in range(0, 512, 8):
        rows.append("    " + ", ".join(f"0x{make(index):08X}" for index in range(start, start + 8)))
    return f"inline constexpr std::array<std::uint32_t, 512> {name} = {{\n" + ",\n".join(rows) + "};\n"


def main() -> None:
    text = """// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Made by tools/generators/nes_colours.py: change that. By bits 0 to 5 the colour, 6 to 8 the emphasis.

#pragma once

#include <array>
#include <cstdint>

namespace vitrine::cores::nes {

// clang-format off
"""
    text += table("kComposite", composite) + "\n" + table("kRgb", rgb)
    text += "// clang-format on\n\n} // namespace vitrine::cores::nes\n"
    (Path(__file__).parents[2] / "src/cores/nes/colours.h").write_text(text, encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
