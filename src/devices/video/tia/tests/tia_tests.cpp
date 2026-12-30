// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TIA: where on the line writes arrive, the objects' places, HMOVE, collisions, the inputs and the voices.

#include "devices/video/tia/tia.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace {

using vitrine::devices::Tia;

enum Register : std::uint8_t {
  kVblank = 0x01,
  kWsync = 0x02,
  kNusiz0 = 0x04,
  kColup0 = 0x06,
  kColupf = 0x08,
  kColubk = 0x09,
  kCtrlpf = 0x0A,
  kPf0 = 0x0D,
  kPf1 = 0x0E,
  kPf2 = 0x0F,
  kResp0 = 0x10,
  kAudc0 = 0x15,
  kAudf0 = 0x17,
  kAudv0 = 0x19,
  kGrp0 = 0x1B,
  kHmp0 = 0x20,
  kHmove = 0x2A,
  kCxclr = 0x2C,
};
constexpr std::uint8_t kCxp0fb = 0x02;
constexpr std::uint8_t kInpt0 = 0x08;
constexpr std::uint8_t kInpt4 = 0x0C;

struct Bench {
  Tia tia;
  Bench() { tia.reset(); }
  void run(int clocks) {
    for (int i = 0; i < clocks; ++i) {
      tia.tick();
    }
  }
  std::vector<std::uint8_t> finish_line() {
    while (!tia.tick()) {
    }
    return {tia.line().begin(), tia.line().end()};
  }
  // The dots of a colour in the next whole line.
  std::vector<int> dots(std::uint8_t colour) {
    const auto line = finish_line();
    std::vector<int> found;
    for (std::size_t x = 0; x < line.size(); ++x) {
      if (line[x] == colour) {
        found.push_back(static_cast<int>(x));
      }
    }
    return found;
  }
};

} // namespace

TEST_CASE("TIA: a line has 228 clocks, and 68 of them come before the picture", "[tia]") {
  Bench bench;
  bench.tia.write(kColubk, 0x1E);
  int clocks = 1;
  while (!bench.tia.tick()) {
    ++clocks;
  }
  CHECK(clocks == Tia::kLineClocks);
  CHECK(bench.dots(0x1E).size() == Tia::kDots);
  bench.run(Tia::kBlankClocks + 40);
  bench.tia.write(kColubk, 0x46);
  const auto line = bench.finish_line();
  CHECK(line[39] == 0x1E);
  CHECK(line[40] == 0x46);
  CHECK(line[159] == 0x46);
}

TEST_CASE("TIA: the playfield's bits, repeated or mirrored", "[tia]") {
  Bench bench;
  bench.tia.write(kColupf, 0x0E);
  bench.tia.write(kPf0, 0x10); // the first of the line
  bench.tia.write(kPf1, 0x01); // the last of its eight
  bench.tia.write(kPf2, 0x01); // the first
  bench.finish_line();
  const auto places = [&] {
    std::vector<int> blocks;
    for (const int dot : bench.dots(0x0E)) {
      if (dot % 4 == 0) {
        blocks.push_back(dot / 4);
      }
    }
    return blocks;
  };
  CHECK(places() == std::vector<int>{0, 11, 12, 20, 31, 32});
  bench.tia.write(kCtrlpf, 0x01);
  bench.finish_line();
  CHECK(places() == std::vector<int>{0, 11, 12, 27, 28, 39});
}

TEST_CASE("TIA: RESP0 puts a player where the beam is, and its copies follow", "[tia]") {
  Bench bench;
  bench.tia.write(kColup0, 0x88);
  bench.tia.write(kGrp0, 0x80);
  bench.run(30);
  bench.tia.write(kResp0, 0); // in the blanking, it always comes to the same place
  bench.finish_line();
  CHECK(bench.dots(0x88) == std::vector<int>{3});
  bench.run(Tia::kBlankClocks + 50);
  bench.tia.write(kResp0, 0);
  bench.finish_line();
  const auto place = bench.dots(0x88);
  REQUIRE(place.size() == 1);
  CHECK(place[0] >= 54);
  CHECK(place[0] <= 56);
  bench.tia.write(kNusiz0, 0x03); // three, close
  bench.finish_line();
  CHECK(bench.dots(0x88) == std::vector<int>{place[0], place[0] + 16, place[0] + 32});
  bench.tia.write(kNusiz0, 0x07); // one, four times as wide, and a dot later
  bench.finish_line();
  const auto wide = bench.dots(0x88);
  REQUIRE(wide.size() == 4);
  CHECK(wide[0] == place[0] + 1);
}

TEST_CASE("TIA: HMOVE moves a player, and blanks eight dots", "[tia]") {
  Bench bench;
  bench.tia.write(kColubk, 0x02);
  bench.tia.write(kColup0, 0x88);
  bench.tia.write(kGrp0, 0x80);
  bench.run(Tia::kBlankClocks + 80);
  bench.tia.write(kResp0, 0);
  bench.finish_line();
  const int from = bench.dots(0x88).at(0);
  for (const auto& [motion, change] : {std::pair{0x70, -7}, std::pair{0x10, -1}, std::pair{0x80, 8}}) {
    bench.tia.write(kHmp0, static_cast<std::uint8_t>(motion));
    const int before = bench.dots(0x88).at(0);
    bench.run(3);
    bench.tia.write(kHmove, 0);
    const auto line = bench.finish_line();
    CHECK(line[7] == 0);
    CHECK(line[8] == 0x02);
    CHECK(bench.dots(0x88).at(0) == before + change);
  }
  CHECK(from > 80);
}

TEST_CASE("TIA: a collision is kept until CXCLR", "[tia]") {
  Bench bench;
  bench.tia.write(kGrp0, 0xFF);
  bench.finish_line();
  CHECK((bench.tia.read(kCxp0fb) & 0x80) == 0);
  bench.tia.write(kPf0, 0xF0);
  bench.tia.write(kPf1, 0xFF);
  bench.tia.write(kPf2, 0xFF);
  bench.finish_line();
  bench.finish_line();
  CHECK((bench.tia.read(kCxp0fb) & 0x80) != 0);
  bench.tia.write(kPf0, 0);
  bench.tia.write(kPf1, 0);
  bench.tia.write(kPf2, 0);
  bench.finish_line();
  CHECK((bench.tia.peek(kCxp0fb) & 0x80) != 0);
  bench.tia.write(kCxclr, 0);
  bench.finish_line();
  CHECK((bench.tia.read(kCxp0fb) & 0x80) == 0);
}

TEST_CASE("TIA: WSYNC waits for the line's end, but not at it", "[tia]") {
  Bench bench;
  bench.run(10);
  bench.tia.write(kWsync, 0);
  CHECK(bench.tia.waiting());
  bench.finish_line();
  CHECK_FALSE(bench.tia.waiting());
  bench.tia.write(kWsync, 0);
  CHECK_FALSE(bench.tia.waiting());
}

TEST_CASE("TIA: a paddle charges its input by its resistance, and VBLANK empties it", "[tia]") {
  const auto lines = [](std::int32_t ohms) {
    Bench bench;
    bench.tia.set_pot(0, {Tia::Pot::Pull::Up, ohms});
    bench.tia.write(kVblank, 0x80);
    bench.finish_line();
    bench.tia.write(kVblank, 0);
    int count = 0;
    while ((bench.tia.read(kInpt0) & 0x80) == 0 && count < 2'000) {
      bench.finish_line();
      ++count;
    }
    return count;
  };
  const int half = lines(Tia::kPaddleOhms / 2);
  const int whole = lines(Tia::kPaddleOhms);
  CHECK(lines(0) <= 2);
  CHECK(half > 100); // the games look for some 200 lines
  CHECK(whole > 2 * half - 4);
  CHECK(whole < 2 * half + 4);
  CHECK(whole < 500);
}

TEST_CASE("TIA: a trigger reads low, and can be latched", "[tia]") {
  Bench bench;
  CHECK((bench.tia.read(kInpt4) & 0x80) != 0);
  bench.tia.set_trigger(0, true);
  CHECK((bench.tia.read(kInpt4) & 0x80) == 0);
  bench.tia.set_trigger(0, false);
  CHECK((bench.tia.read(kInpt4) & 0x80) != 0);
  bench.tia.write(kVblank, 0x40);
  bench.tia.set_trigger(0, true);
  CHECK((bench.tia.read(kInpt4) & 0x80) == 0);
  bench.tia.set_trigger(0, false);
  CHECK((bench.tia.read(kInpt4) & 0x80) == 0);
}

TEST_CASE("TIA: a pure tone is the line rate divided", "[tia]") {
  Bench bench;
  bench.tia.write(kAudc0, 4);
  bench.tia.write(kAudf0, 1);
  bench.tia.write(kAudv0, 15);
  bench.finish_line();
  int rises = 0;
  bool high = false;
  for (int clock = 0; clock < 400 * Tia::kLineClocks; ++clock) {
    bench.tia.tick();
    const bool now = bench.tia.sound() > 0;
    rises += now && !high ? 1 : 0;
    high = now;
  }
  CHECK(rises >= 199);
  CHECK(rises <= 201);
}
