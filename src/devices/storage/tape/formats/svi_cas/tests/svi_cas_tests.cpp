// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SVI CAS format: the &55/&7F block markers, the payloads, the file names and the pulse train's bits.

#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

using namespace vitrine;

namespace {

constexpr std::array<std::uint8_t, 17> kMarker = {0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55,
                                                  0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x7F};

std::vector<std::uint8_t> make_cas(const std::vector<std::vector<std::uint8_t>>& blocks) {
  std::vector<std::uint8_t> out;
  for (const auto& b : blocks) {
    out.insert(out.end(), kMarker.begin(), kMarker.end());
    out.insert(out.end(), b.begin(), b.end());
  }
  return out;
}

// The payload's bits off a block's pulse train: the last payload*18 periods are the bytes (a start pulse and
// eight data pulses each), a long high being a zero and a short one a one.
std::vector<std::uint8_t> decode_tail(const devices::TapeBlock& block, std::size_t bytes) {
  std::vector<std::uint8_t> out;
  const auto periods_per_byte = std::size_t{18};
  REQUIRE(block.periods.size() >= bytes * periods_per_byte);
  const auto first = block.periods.size() - bytes * periods_per_byte;
  for (std::size_t i = 0; i < bytes; ++i) {
    const auto at = first + i * periods_per_byte;
    std::uint8_t value = 0;
    for (int bit = 0; bit < 8; ++bit) {
      // (the high pulse of each bit: periods at even offsets within a byte after the start)
      const auto high = block.periods[at + 2 + static_cast<std::size_t>(bit) * 2];
      value = static_cast<std::uint8_t>((value << 1) | (high < 1000 ? 1 : 0));
    }
    out.push_back(value);
  }
  return out;
}

} // namespace

TEST_CASE("SVI CAS: identifies, splits and names its blocks", "[svi_cas]") {
  std::vector<std::uint8_t> name_block(18, 0xD3);
  const std::string name = "ALIEN8";
  std::copy(name.begin(), name.end(), name_block.begin() + 10);
  std::vector<std::uint8_t> data = {0x00, 0x80, 0x0A, 0x00, 0x92, 0x2C};
  const auto cas = make_cas({name_block, data});
  CHECK(devices::is_svi_cas(cas));
  const auto blocks = devices::read_svi_cas(cas);
  REQUIRE(blocks.size() == 2);
  CHECK(blocks[0].type == devices::TapeBlockType::SviCasData);
  CHECK(blocks[0].data == name_block);
  CHECK(blocks[1].data == data);
  // the name from the ten &D3 and six characters names the data block after it
  std::string first_title, second_title;
  for (const auto& [k, v] : blocks[0].info) {
    if (k == devices::TapeInfo::Title) {
      first_title = v;
    }
  }
  for (const auto& [k, v] : blocks[1].info) {
    if (k == devices::TapeInfo::Title) {
      second_title = v;
    }
  }
  CHECK(first_title.find("ALIEN8") != std::string::npos);
  CHECK(second_title.find("ALIEN8") != std::string::npos);
}

TEST_CASE("SVI CAS: the pulse train carries the bytes", "[svi_cas]") {
  const std::vector<std::uint8_t> data = {0x12, 0x34, 0xA5, 0x5A, 0xFF, 0x00, 0x81};
  const auto cas = make_cas({data});
  const auto blocks = devices::read_svi_cas(cas);
  REQUIRE(blocks.size() == 1);
  CHECK(decode_tail(blocks[0], data.size()) == data);
}

TEST_CASE("SVI CAS: a short or foreign file is refused", "[svi_cas]") {
  CHECK_FALSE(devices::is_svi_cas(std::vector<std::uint8_t>{0x55, 0x55}));
  const std::vector<std::uint8_t> not_cas(64, 0x00);
  CHECK_THROWS_AS(devices::read_svi_cas(not_cas), devices::TapeFormatError);
}
