# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Writes the drawing of a display that our programs for the fluorescent games use: `python drawing.py`. A block for each
of sixteen grids, with a shape for each of 32 plates in four rows, and a bar that lights up with the grid alone."""
from pathlib import Path

COLOURS = ["#64ffe0", "#ff5040", "#80ff50", "#ffd040"]


def shape(kind, x, y):
    return [f'<rect x="{x}" y="{y}" width="18" height="18"/>', f'<circle cx="{x + 9}" cy="{y + 9}" r="9"/>',
            f'<path d="M{x} {y + 18}l9-18 9 18z"/>', f'<polygon points="{x + 9},{y} {x + 18},{y + 9} {x + 9},{y + 18} {x},{y + 9}"/>'
            ][kind]


lines = []
for grid in range(16):
    left, top = 20 + grid % 4 * 240, 20 + grid // 4 * 120
    colour = COLOURS[grid % 4]
    for plate in range(32):
        where = shape(plate // 8, left + plate % 8 * 26, top + plate // 8 * 24)
        lines.append(f'  <g fill="{colour}"><title>{grid}.{plate}</title>{where}</g>')
    lines.append(f'  <rect x="{left}" y="{top + 98}" width="200" height="4" fill="{colour}"><title>{grid}.a</title></rect>')
text = f"""<?xml version="1.0" encoding="UTF-8"?>
<!-- SPDX-License-Identifier: GPL-3.0-or-later. Copyright (C) 2026 Vitrine contributors. Made by drawing.py -->
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 980 500">
""" + "\n".join(lines) + "\n</svg>\n"
Path(__file__).with_name("display.svg").write_text(text, encoding="utf-8", newline="\n")
