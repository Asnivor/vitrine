// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/kc_cas/kc_cas_format.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <numeric>
#include <vector>

using namespace vitrine::devices;

namespace {

std::vector<std::uint8_t> blob(std::size_t size, std::uint8_t first) {
  std::vector<std::uint8_t> out(size);
  for (std::size_t i = 0; i < size; ++i) {
    out[i] = static_cast<std::uint8_t>(first + i);
  }
  return out;
}

} // namespace

TEST_CASE("KC cassette: raw KCC records carry counted ids and a computed checksum", "[kc_cas]") {
  // Two full records and a partial last one.
  const auto data = blob(128 * 2 + 30, 1);
  REQUIRE(is_kc_cas(data, "game.kcc"));
  const auto blocks = read_kc_cas(data, "game.kcc");
  REQUIRE(blocks.size() == 3);
  CHECK(blocks[0].data == std::vector<std::uint8_t>(data.begin(), data.begin() + 128));
  CHECK(blocks[2].data.front() == data[256]);
  CHECK(blocks[2].data.back() == 0);
  for (std::size_t i = 0; i < blocks.size(); ++i) {
    CHECK_FALSE(blocks[i].periods.empty());
    CHECK(blocks[i].periods.size() == blocks[i].levels.size());
  }
  // The record ids are 1, 2 and the last 0xFF (the id byte is sent right after the separator).
  // Count the bit periods of a record's id byte: each bit is two periods (high then low). The first
  // block starts with the second of silence (one period), the 8000 pilot cycles, the 200-cycle block
  // pilot and the separator.
  auto bit_periods = [&](const TapeBlock& block, int bit) {
    // Only the first block carries the second of silence and the 8000 pilot cycles before its
    // 200-cycle block pilot and separator.
    const int pilot_periods = (&block == &blocks[0] ? 1 + 8000 * 2 : 0) + 200 * 2 + 2;
    const auto at = static_cast<std::size_t>(pilot_periods + bit * 2); // id byte bit `bit`
    return block.periods[at] + block.periods[at + 1];
  };
  // A 1 bit is a 3412-tstate full cycle, a 0 bit 1826 T-states.
  CHECK(bit_periods(blocks[0], 0) > 2500); // id 1: bit 0 set
  CHECK(bit_periods(blocks[0], 1) < 2500); // bit 1 clear
  CHECK(bit_periods(blocks[2], 0) > 2500); // 0xFF: every bit set
  CHECK(bit_periods(blocks[2], 7) > 2500);
}

TEST_CASE("KC cassette: TAP, TP2, KCM and SSS layouts are recognised", "[kc_cas]") {
  const auto payload = blob(128, 0x20);
  // TAP: 16-byte header ("KC-TAPE by AF" from byte 1), then id + data.
  std::vector<std::uint8_t> tap(16, 0);
  tap[0] = 0xC3;
  const char* sig = "KC-TAPE by AF";
  for (int i = 0; sig[i] != 0; ++i) {
    tap[static_cast<std::size_t>(1 + i)] = static_cast<std::uint8_t>(sig[i]);
  }
  tap.push_back(0x00);
  tap.insert(tap.end(), payload.begin(), payload.end());
  REQUIRE(is_kc_cas(tap, "game.tap"));
  auto blocks = read_kc_cas(tap, "game.tap");
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].data == payload);

  // TP2: "KC85" header, then id, data and a stored checksum byte.
  std::vector<std::uint8_t> tp2(16, 0);
  tp2[0] = 'K';
  tp2[1] = 'C';
  tp2[2] = '8';
  tp2[3] = '5';
  tp2.push_back(0x02);
  tp2.insert(tp2.end(), payload.begin(), payload.end());
  tp2.push_back(0x5A);
  blocks = read_kc_cas(tp2, "game.tp2");
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].data == payload);
  // Its id byte is 2: bit 1 set, bit 0 clear.
  const int pilot = 1 + 8000 * 2 + 200 * 2 + 2;
  CHECK(blocks[0].periods[static_cast<std::size_t>(pilot + 2)] +
            blocks[0].periods[static_cast<std::size_t>(pilot + 3)] >
        2500);
  CHECK(blocks[0].periods[static_cast<std::size_t>(pilot)] + blocks[0].periods[static_cast<std::size_t>(pilot + 1)] <
        2500);

  // KCM: no header, starts with the id byte 0x01.
  std::vector<std::uint8_t> kcm{0x01};
  kcm.insert(kcm.end(), payload.begin(), payload.end());
  kcm.push_back(0x00);
  blocks = read_kc_cas(kcm, "game.kcm");
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].data == payload);

  // SSS: the rebuilt 11-byte header shifts the data; the first KCC record starts with it.
  const auto sss = blob(200, 0x10);
  blocks = read_kc_cas(sss, "game.sss");
  REQUIRE(blocks.size() == 2);
  CHECK(blocks[0].data[0] == 0xD3);
  CHECK(blocks[0].data[3] == 'A');
  CHECK(blocks[0].data[11] == sss[0]);

  const std::array<std::uint8_t, 2> unknown{0x00, 0x01};
  CHECK_FALSE(is_kc_cas(unknown, "game.tap"));
  CHECK_THROWS_AS(read_kc_cas({}, "game.kcc"), TapeFormatError);
}
