#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Puts the output array after our TMS1670 cartridge's program: the number, and above it the number with its bits turned over.
With the status latch at 1 every line would be high."""
from pathlib import Path

CARTRIDGE = Path(__file__).parent / "tms1670.bin"
OUTPUTS = bytes([number | (~number & 15) << 4 for number in range(16)] + [255] * 16)

CARTRIDGE.write_bytes(CARTRIDGE.read_bytes()[:0x1000] + OUTPUTS)
