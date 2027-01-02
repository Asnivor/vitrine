// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/printer/game_boy_printer/game_boy_printer.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

using vitrine::devices::GameBoyPrinter;
using vitrine::emu::StateArchive;

namespace {
constexpr std::int64_t kHz = 1000; // a clock is a millisecond
constexpr std::size_t kStrip = 0x280;

struct Cable {
  GameBoyPrinter printer{kHz};

  std::uint8_t send(std::uint8_t value) {
    unsigned answer = 0;
    for (int bit = 7; bit >= 0; --bit) {
      answer = answer << 1 | (printer.exchange((value >> bit & 1) != 0) ? 1U : 0U);
    }
    return static_cast<std::uint8_t>(answer);
  }
  // Its two bytes of answer.
  std::pair<int, int> packet(std::uint8_t command, const std::vector<std::uint8_t>& data = {}, bool packed = false,
                             int wrong = 0) {
    send(0x88);
    send(0x33);
    unsigned sum = static_cast<unsigned>(wrong);
    const auto summed = [&](unsigned value) {
      sum += value & 0xFF;
      send(static_cast<std::uint8_t>(value & 0xFF));
    };
    summed(command);
    summed(packed ? 1 : 0);
    summed(static_cast<unsigned>(data.size()));
    summed(static_cast<unsigned>(data.size() >> 8));
    for (const std::uint8_t value : data) {
      summed(value);
    }
    send(static_cast<std::uint8_t>(sum & 0xFF));
    send(static_cast<std::uint8_t>(sum >> 8 & 0xFF));
    const int here = send(0);
    return {here, send(0)};
  }
  void print(std::uint8_t feeds, std::uint8_t sheets = 1) {
    packet(4);
    packet(2, {sheets, feeds, 0xE4, 0x40});
  }
};

// Its first row is black, then light grey, and the rest is paper.
std::vector<std::uint8_t> strip() {
  std::vector<std::uint8_t> tiles(kStrip, 0);
  for (std::size_t tile = 0; tile < 20; ++tile) {
    tiles[tile * 16] = tiles[tile * 16 + 1] = tiles[tile * 16 + 2] = 0xFF;
  }
  return tiles;
}
} // namespace

TEST_CASE("Game Boy Printer: a picture, and what it answers", "[gbprinter]") {
  Cable cable;
  CHECK(cable.packet(0x0F) == std::pair{0x81, 0});
  CHECK(cable.packet(1) == std::pair{0x81, 0});
  CHECK(cable.packet(4, strip()) == std::pair{0x81, 0});
  CHECK(cable.packet(0x0F) == std::pair{0x81, 8});
  cable.print(0x13);
  CHECK(cable.packet(0x0F) == std::pair{0x81, 6});
  CHECK(cable.printer.picture().empty());
  cable.printer.run(500);
  CHECK(cable.packet(0x0F) == std::pair{0x81, 4});
  const auto picture = cable.printer.picture();
  REQUIRE(picture.size() == 160U * 16);
  CHECK(picture[0] == 3);
  CHECK(picture[159] == 3);
  CHECK(picture[160] == 1);
  CHECK(picture[320] == 0);
  cable.printer.begin_frame();
  CHECK(cable.printer.picture().empty());
}

TEST_CASE("Game Boy Printer: packed data is the same picture", "[gbprinter]") {
  Cable cable;
  std::vector<std::uint8_t> packed;
  for (int tile = 0; tile < 20; ++tile) {
    packed.insert(packed.end(), {0x81, 0xFF, 0x00, 0x00, 0x8A, 0x00}); // three, one as it is, twelve
  }
  for (int part = 0; part < 2; ++part) {
    packed.insert(packed.end(), {0xFF, 0x00}); // 129
  }
  packed.insert(packed.end(), {0xBC, 0x00}); // and 62
  cable.packet(4, packed, true);
  cable.print(0x03);
  cable.printer.run(500);
  const auto picture = cable.printer.picture();
  REQUIRE(picture.size() == 160U * 16);
  CHECK(picture[0] == 3);
  CHECK(picture[160 + 80] == 1);
  CHECK(picture[320] == 0);
}

TEST_CASE("Game Boy Printer: a wrong sum is told, and nothing is done", "[gbprinter]") {
  Cable cable;
  CHECK(cable.packet(4, strip(), false, 1) == std::pair{0x81, 1});
  CHECK((cable.packet(0x0F).second & 1) == 0);
}

TEST_CASE("Game Boy Printer: pieces without a feed are one picture, copies with one are several", "[gbprinter]") {
  Cable cable;
  cable.packet(4, strip());
  cable.print(0x00);
  cable.printer.run(500);
  CHECK(cable.printer.picture().empty());
  cable.packet(1);
  cable.packet(4, strip());
  cable.print(0x01, 2);
  cable.printer.run(500);
  CHECK(cable.printer.picture().size() == 160U * 32);
  CHECK(cable.packet(0x0F).second == 6);
  cable.printer.run(500);
  CHECK(cable.printer.picture().size() == 160U * 16);
  CHECK(cable.packet(0x0F).second == 4);
}

TEST_CASE("Game Boy Printer: a state within a packet", "[gbprinter]") {
  Cable cable;
  cable.packet(4, strip());
  cable.packet(4);
  for (const int value : {0x88, 0x33, 2, 0, 4, 0, 1}) {
    cable.send(static_cast<std::uint8_t>(value));
  }
  std::vector<std::byte> bytes;
  auto out = StateArchive::writer(bytes);
  cable.printer.sync_state(out);
  Cable other;
  auto in = StateArchive::reader(bytes);
  other.printer.sync_state(in);
  for (const int value : {0x03, 0xE4, 0x40, 0x2E, 0x01}) {
    other.send(static_cast<std::uint8_t>(value));
  }
  CHECK(other.send(0) == 0x81);
  CHECK(other.send(0) == 8);
  other.printer.run(500);
  CHECK(other.printer.picture().size() == 160U * 16);
}
