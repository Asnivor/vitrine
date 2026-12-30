// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/bus/apple2/videoterm/videoterm.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <memory>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::uint32_t kWhite = 0xFFFFFFFF;

std::unique_ptr<Videoterm> card() {
  std::vector<std::uint8_t> rom(Videoterm::kRomBytes);
  for (std::size_t i = 0; i < rom.size(); ++i) {
    rom[i] = static_cast<std::uint8_t>(i >> 8 ^ i);
  }
  std::vector<std::uint8_t> font(Videoterm::kFontBytes);
  font['A' * 16 + 0] = 0x81; // the ninth dot is the eighth's
  auto result = std::make_unique<Videoterm>(rom, font);
  const auto set = [&](int reg, int value) {
    result->write_port(0, static_cast<std::uint8_t>(reg));
    result->write_port(1, static_cast<std::uint8_t>(value));
  };
  set(1, 80);
  set(6, 24);
  set(9, 8);
  set(10, 0x20); // no cursor
  set(11, 8);
  return result;
}

int lit(const Videoterm& card, int line) {
  const auto row = card.view().row(line);
  return static_cast<int>(std::ranges::count(row, kWhite));
}

} // namespace

TEST_CASE("The Videoterm's window shows each quarter of its text", "[devices][videoterm]") {
  const auto card = devices::card();
  CHECK(card->peek_expansion(0x400) == -1);
  card->write_expansion(0x400, 0x55); // not there yet
  card->open();
  CHECK(card->peek_expansion(0x400) == 0);
  CHECK(card->peek_expansion(0x123) == (0x01 ^ 0x23));
  CHECK(card->page(0x45) == (0x03 ^ 0x45));
  for (unsigned bank = 0; bank < 4; ++bank) {
    card->read_port(bank * 4);
    card->write_expansion(0x410, static_cast<std::uint8_t>(bank + 1));
  }
  for (unsigned bank = 0; bank < 4; ++bank) {
    card->write_port(bank * 4, 0);
    CHECK(card->peek_expansion(0x410) == static_cast<int>(bank + 1));
  }
  CHECK(card->peek_expansion(0x600) == -1);
  card->close();
  CHECK(card->peek_expansion(0) == -1);
}

TEST_CASE("The Videoterm draws characters, inverse and its cursor", "[devices][videoterm]") {
  const auto card = devices::card();
  constexpr int kTop = (Videoterm::kHeight - 24 * 9) / 2;
  card->open();
  card->write_port(0, 0);
  card->write_expansion(0x400, 'A');
  card->write_expansion(0x400 + 80, 'A' | 0x80);
  card->end_frame(true, kWhite);
  CHECK(lit(*card, kTop) == 3);
  CHECK(lit(*card, kTop + 1) == 0);
  CHECK(lit(*card, kTop + 9) == 6);
  CHECK(lit(*card, kTop + 10) == 9);
  // The cursor's place can be read back; the rest can't.
  card->write_port(0, 15);
  card->write_port(1, 2);
  CHECK(card->read_port(1) == 2);
  CHECK(card->read_port(0) == -1);
  card->write_port(0, 10);
  CHECK(card->read_port(1) == -1);
  card->write_port(1, 0x07); // steady, its last two lines
  card->end_frame(true, kWhite);
  CHECK(lit(*card, kTop + 6) == 0);
  CHECK(lit(*card, kTop + 7) == 9);
  // Scrolled by a row.
  card->write_port(0, 13);
  card->write_port(1, 80);
  card->end_frame(true, kWhite);
  CHECK(lit(*card, kTop) == 6);
}

} // namespace vitrine::devices
