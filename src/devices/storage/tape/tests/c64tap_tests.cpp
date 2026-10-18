// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// C64 TAP and the KERNAL's tape format: a file encoded as the KERNAL saves it, written as a TAP and read back,
// gives the same pulses; its records decode to the header and program again; and the deck's periods scale
// back to the pulses' exact cycles.

#include "devices/storage/tape/formats/c64tap/cbm_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <numeric>

using namespace vitrine::devices;

namespace {

constexpr std::uint32_t kPalHz = 985'248;

// A version-1 TAP of `pulses` (cycles; multiples of 8 below 2048 as a byte, the rest in full).
std::vector<std::uint8_t> write_tap(std::span<const std::uint32_t> pulses) {
  std::vector<std::uint8_t> body;
  for (const auto c : pulses) {
    if (c % 8 == 0 && c / 8 >= 1 && c / 8 <= 255) {
      body.push_back(static_cast<std::uint8_t>(c / 8));
    } else {
      body.push_back(0);
      body.push_back(static_cast<std::uint8_t>(c & 0xFF));
      body.push_back(static_cast<std::uint8_t>((c >> 8) & 0xFF));
      body.push_back(static_cast<std::uint8_t>((c >> 16) & 0xFF));
    }
  }
  std::vector<std::uint8_t> tap(20, 0);
  std::memcpy(tap.data(), "C64-TAPE-RAW", 12);
  tap[12] = 1;  // version
  tap[13] = 0;  // C64
  tap[14] = 0;  // PAL
  const auto n = static_cast<std::uint32_t>(body.size());
  tap[16] = static_cast<std::uint8_t>(n);
  tap[17] = static_cast<std::uint8_t>(n >> 8);
  tap[18] = static_cast<std::uint8_t>(n >> 16);
  tap[19] = static_cast<std::uint8_t>(n >> 24);
  tap.insert(tap.end(), body.begin(), body.end());
  return tap;
}

std::vector<std::uint8_t> program() {
  std::vector<std::uint8_t> p(300);
  for (std::size_t i = 0; i < p.size(); ++i) {
    p[i] = static_cast<std::uint8_t>(i * 37 + 11);
  }
  return p;
}

} // namespace

TEST_CASE("C64 TAP: a KERNAL file round-trips through a TAP and decodes again", "[tape][c64tap]") {
  const auto prog = program();
  const auto pulses = cbm_tape::encode_file("HELLO", cbm_tape::FileType::Program, 0xC000, prog, kPalHz / 2);
  const auto tap = write_tap(pulses);
  REQUIRE(is_c64_tap(tap));
  CHECK(read_c64_tap_pulses(tap, kPalHz) == pulses);

  const auto records = cbm_tape::decode(pulses);
  REQUIRE(records.size() == 4);  // the header and the program, each twice
  CHECK_FALSE(records[0].repeat);
  CHECK(records[1].repeat);
  for (const auto& r : records) {
    CHECK(r.checksum_ok);
  }
  const auto h = cbm_tape::header(records[0].payload);
  REQUIRE(h.has_value());
  CHECK(h->name == "HELLO");
  CHECK(h->type == cbm_tape::FileType::Program);
  CHECK(h->start == 0xC000);
  CHECK(h->end == 0xC000 + prog.size());
  CHECK(records[2].payload == prog);
}

TEST_CASE("C64 TAP: the deck's periods scale back to each pulse's cycles", "[tape][c64tap]") {
  const auto pulses = cbm_tape::encode_file("X", cbm_tape::FileType::Relocatable, 0x0801, program(), kPalHz / 2);
  for (const std::uint32_t hz : {kPalHz, 1'022'727u}) {
    const auto blocks = c64_tape_blocks(pulses, hz);
    // a gap splits it: the header's block, the pause, the program's block
    REQUIRE(blocks.size() == 3);
    CHECK(blocks[0].type == TapeBlockType::C64RomData);
    CHECK(blocks[1].type == TapeBlockType::Pause);
    CHECK(blocks[2].type == TapeBlockType::C64RomData);
    const double factor = static_cast<double>(hz) / 3'500'000.0;
    std::vector<std::uint32_t> back;
    for (const auto& b : blocks) {
      for (std::size_t i = 0; i + 1 < b.periods.size(); i += 2) {
        const auto lo = static_cast<std::uint32_t>(b.periods[i] * factor);
        const auto hi = static_cast<std::uint32_t>(b.periods[i + 1] * factor);
        back.push_back(lo + hi);
        CHECK(b.levels[i] == 0);  // the falling edge first
        CHECK(b.levels[i + 1] == 1);
      }
    }
    CHECK(back == pulses);
  }
}

TEST_CASE("C64 TAP: a recording at another clock is scaled by time", "[tape][c64tap]") {
  const std::vector<std::uint32_t> pulses = {384, 528, 688, 100'000};
  auto tap = write_tap(pulses);
  const auto ntsc = read_c64_tap_pulses(tap, 1'022'727);
  REQUIRE(ntsc.size() == 4);
  // the same time at the faster clock: about 3.8% more cycles
  CHECK(ntsc[0] == 399);
  CHECK(ntsc[3] == 103'804);
}
