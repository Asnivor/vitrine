<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Gigatron

The `gigatron` core, in `gigatron.cpp`: the TTL processor (`devices/cpu/gigatron`), the picture taken from its output
register by the two sync bits, the second register's lamps and four-bit sound, the controller's buttons with an
`AsciiKeyboard` in the place of the kit's keyboard adapter, and `.gt1` programs put into memory. See `docs/gigatron.md`.

The core exposes PC, A, X, Y and OUT to the debugger and traces the TTL instruction words.
