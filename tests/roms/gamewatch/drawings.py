# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Writes the two drawings of a display and the melody that our programs for the Game & Watch use: `python drawings.py`.
Every group of segments has another kind of shape, so that the reader of drawings is tried as well."""
from pathlib import Path

HEAD = """<?xml version="1.0" encoding="UTF-8"?>
<!-- SPDX-License-Identifier: GPL-3.0-or-later. Copyright (C) 2026 Vitrine contributors. Made by drawings.py -->
<svg xmlns="http://www.w3.org/2000/svg" viewBox="-10 -10 1000 {height}">
  <defs><style type="text/css"><![CDATA[ .paper {{fill:#ffffff}} .ink {{fill:black; fill-opacity:0.85}} ]]></style>
    <rect x="0" y="0" width="999" height="999"/></defs>
  <rect class="paper" x="-20" y="-20" width="1040" height="{height}"/>
"""
WIDE, HIGH = 60, 40


def square(x, y):
    return f'<path d="M {x} {y} h 40 v 24 h -40 z m 8 6 v 12 h 24 v -12 z"/>'  # with a hole


def disc(x, y):
    return f'<circle cx="{x + 20}" cy="{y + 12}" r="12"/>'


def drop(x, y):
    return f'<path d="M{x},{y + 12}c0-6.5 5-12 12-12s24 12 28 12-20 12-28 12S{x} {y + 18} {x} {y + 12}"/>'


def flag(x, y):
    return f'<g transform="translate({x} {y}) rotate(10)"><polygon points="0,0 36,6 0,18"/></g>'


def group(number, shape, y, segments, planes):
    lines = []
    for plane in range(planes):
        for segment in range(segments):
            place = shape(segment * WIDE, y + plane * HIGH)
            lines.append(f'  <g class="ink"><title>{number}.{segment}.{plane}</title>{place}</g>')
    return lines


def write(name, height, lines):
    border = f'  <path d="M0 {height - 30}H980" style="fill:none;stroke:#000;stroke-width:3"/>'
    text = HEAD.format(height=height) + "\n".join([*lines, border, "</svg>", ""])
    Path(__file__).with_name(name).write_text(text, encoding="utf-8", newline="\n")


write("upper.svg", 540, [*group(0, square, 0, 16, 4), *group(1, disc, 170, 16, 4), *group(2, drop, 340, 2, 4)])
write("lower.svg", 220, group(3, flag, 0, 16, 4))
small = []
for output in range(9):
    for plane in range(2):
        for segment in range(4):
            shape = (square, disc, drop)[output % 3]
            x, y = (output % 3) * 330 + segment * WIDE, output // 3 * 110 + plane * HIGH
            small.append(f'  <g class="ink"><title>{output}.{segment}.{plane}</title>{shape(x, y)}</g>')
write("small.svg", 360, small)
# notes in both octaves and lengths, a rest, and the stop
Path(__file__).with_name("melody.bin").write_bytes(bytes([0x12, 0x14, 0x16, 0x37, 0x00, 0x09, 0x2B, 0x0D, 0x01]).ljust(256, b"\0"))
