// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/bus/apple2/parallel_card/parallel_card.h"

#include <catch2/catch_test_macros.hpp>

#include <initializer_list>
#include <vector>

using vitrine::devices::AppleTextPrinter;
using vitrine::devices::ParallelCard;

TEST_CASE("The parallel card strobes a byte once its firmware has been read", "[parallel_card]") {
  ParallelCard card(std::vector<std::uint8_t>(ParallelCard::kRomSize, 0xea));
  CHECK_FALSE(card.write_port(0, 0xc1, 100));
  CHECK(card.write_port(2, 0, 110) == 0x41);
  static_cast<void>(card.read_rom(0, 120));
  CHECK((card.peek_port(4, 0, 130) & 0x80) == 0);
  CHECK((card.peek_port(4, 0, 300) & 0x80) != 0);
  CHECK(card.write_port(8, 0xc2, 300) == 0x42);
  card.read_port(7);
  CHECK_FALSE(card.write_port(0, 0xc3, 500));
}

TEST_CASE("The parallel card's firmware moves while the printer is busy", "[parallel_card]") {
  std::vector<std::uint8_t> rom(ParallelCard::kRomSize);
  for (std::size_t i = 0; i < 0x100; ++i) {
    rom[0x100 + i] = static_cast<std::uint8_t>(i);
  }
  ParallelCard card(rom);
  CHECK(card.read_rom(0x00, 0) == 0x40);
  CHECK(card.read_rom(0x40, 0) == 0x00);
  CHECK(card.read_rom(0xc0, 0) == 0x80);
  CHECK(card.write_port(0, 0, 0));
  CHECK(card.read_rom(0xc0, 10) == 0xc0);
  CHECK(card.read_rom(0x40, 10) == 0x00);
  CHECK(card.read_rom(0xc0, 200) == 0x80);
}

TEST_CASE("The parallel card's printer keeps all of a graphics byte", "[parallel_card]") {
  AppleTextPrinter printer;
  std::vector<int> paper;
  for (const int byte : {0xc8, 0x9b, 0xcb, 0x02, 0x00, 0xff, 0x81, 0xc9}) {
    paper.push_back(printer.receive(static_cast<std::uint8_t>(byte)));
  }
  CHECK(paper == std::vector{0x48, 0x1b, 0x4b, 0x02, 0x00, 0xff, 0x81, 0x49});
}
