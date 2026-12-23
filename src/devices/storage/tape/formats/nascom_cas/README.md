<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Nascom .cas

The Nascom monitor's tape blocks, each with its address, number and sums, as TOSEC's `.cas` files hold them. Vitrine's own
code, from those files; it was in `src/cores/nascom/cassette.cpp`, which still makes the machine's signal of them. The tests
are the core's and `tests/unit/media/small_tape_tests.cpp`.
