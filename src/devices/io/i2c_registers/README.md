<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Registers on an I2C bus

A chip that is a set of byte registers on an I2C bus, at the level of its two lines: it answers to its address, the first
byte written picks a register, and reading and writing go on from there. What the registers do is up to the machine. The
Pippin has two: Apple's clock generator Athens Prime and the television's encoder.

The code is ours, from the bus's published description.

**Tests:** `tests/i2c_registers_tests.cpp`.
