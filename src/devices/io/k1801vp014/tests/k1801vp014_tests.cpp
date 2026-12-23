// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/k1801vp014/k1801vp014.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::K1801Vp014;

TEST_CASE("1801VP1-014: codes and vectors of the matrix", "[k1801vp014]") {
  const auto code = [](int line, int column, K1801Vp014::Shifts shifts = {}) {
    return K1801Vp014::code_of(line, column, shifts);
  };
  const K1801Vp014::Shifts shift = {.shift = true};
  const K1801Vp014::Shifts capitals = {.capitals = true};
  const K1801Vp014::Shifts control = {.control = true, .capitals = true};
  const K1801Vp014::Shifts alternate = {.alternate = true, .capitals = true};
  CHECK(code(4, 1).value == '1');
  CHECK(code(4, 1, shift).value == '!');
  CHECK(code(5, 1).value == '9');
  CHECK(code(5, 2).value == ':');
  CHECK(code(5, 2, shift).value == '*');
  CHECK(code(5, 4).value == ',');
  CHECK(code(5, 4, shift).value == '<');
  CHECK(code(5, 7).value == '/');
  CHECK(code(6, 1).value == 'a');
  CHECK(code(6, 1, capitals).value == 'A');
  CHECK(code(6, 1, shift).value == 'A');
  CHECK(code(6, 3, control).value == 3);
  CHECK(code(4, 0, shift).value == ' '); // how the BK wires its space bar

  CHECK(code(6, 1, capitals).vector == 0060);
  CHECK(code(6, 1, alternate).vector == 0274);
  CHECK(code(6, 1, control).vector == 0060);
  CHECK(code(0, 1).vector == 0274); // repeat
  CHECK(code(0, 3).vector == 0060); // KT
  CHECK(code(1, 1).vector == 0274); // tabulation
  CHECK(code(1, 2).vector == 0060); // enter
  CHECK(code(1, 3).vector == 0274);
  CHECK(code(2, 1).vector == 0274);
  CHECK(code(2, 3).vector == 0060);
}

TEST_CASE("1801VP1-014: a key's way to an interrupt", "[k1801vp014]") {
  K1801Vp014 chip;
  chip.set_bounce(100);
  chip.power_on();
  constexpr int kLetterA = 6 * 8 + 1;
  chip.set_key(kLetterA, {.capitals = true}, 1000);
  CHECK_FALSE(chip.interrupt(1099));
  CHECK(chip.status(1099) == 0);
  CHECK(chip.interrupt(1100));
  CHECK(chip.status(1100) == K1801Vp014::kReady);
  CHECK(chip.acknowledge() == 0060);
  CHECK_FALSE(chip.interrupt(1101));
  CHECK(chip.read_data(1102) == 'A');
  CHECK(chip.status(1103) == 0);
  CHECK_FALSE(chip.interrupt(5000)); // still down, already taken in

  // Masked, and read without an interrupt.
  chip.write_status(K1801Vp014::kDisabled);
  chip.set_key(K1801Vp014::kNoKey, {}, 6000);
  chip.set_key(kLetterA + 1, {.capitals = true}, 6001);
  CHECK_FALSE(chip.interrupt(6200));
  CHECK(chip.status(6200) == (K1801Vp014::kReady | K1801Vp014::kDisabled));
  chip.write_status(0);
  CHECK(chip.interrupt(6201));
  CHECK(chip.read_data(6202) == 'B');
  CHECK_FALSE(chip.interrupt(6203));

  // INIT takes a held key in again.
  chip.bus_reset(7000);
  CHECK(chip.status(7050) == 0);
  CHECK(chip.status(7100) == K1801Vp014::kReady);
}
