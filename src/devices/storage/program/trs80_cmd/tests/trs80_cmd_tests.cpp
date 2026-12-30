// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/trs80_cmd/trs80_cmd.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <vector>

namespace vitrine {

TEST_CASE("TRS-80 /CMD: a block's length counts its address, and 0, 1 and 2 are the longest", "[trs80][media]") {
  struct Case {
    std::uint8_t length;
    std::size_t bytes;
  };
  for (const auto c : {Case{0, 254}, Case{1, 255}, Case{2, 256}, Case{3, 1}, Case{255, 253}}) {
    INFO(int{c.length});
    std::vector<std::uint8_t> body(c.bytes);
    std::iota(body.begin(), body.end(), std::uint8_t{7});
    std::vector<std::uint8_t> file{1, c.length, 0x00, 0x52};
    file.insert(file.end(), body.begin(), body.end());
    const auto block_end = file.size();
    file.insert(file.end(), {2, 2, 0x34, 0x52});

    const auto program = devices::read_trs80_cmd(file);
    REQUIRE(program.has_value());
    REQUIRE(program->blocks.size() == 1);
    CHECK(program->blocks[0].address == 0x5200);
    CHECK(std::ranges::equal(program->blocks[0].data, body));
    CHECK(program->start == 0x5234);

    file.resize(block_end - 1);
    CHECK_FALSE(devices::read_trs80_cmd(file).has_value());
  }
}

TEST_CASE("TRS-80 /CMD: a transfer address may have a length of 0, but not of 1", "[trs80][media]") {
  std::vector<std::uint8_t> file{1, 3, 0x00, 0x52, 0xC9, 2, 0, 0x00, 0x52};
  const auto program = devices::read_trs80_cmd(file);
  REQUIRE(program.has_value());
  CHECK(program->start == 0x5200);
  file[6] = 1;
  CHECK_FALSE(devices::read_trs80_cmd(file).has_value());
  file[6] = 0;
  file.pop_back(); // half an address
  CHECK_FALSE(devices::read_trs80_cmd(file).has_value());
}

TEST_CASE("TRS-80 /CMD: block lengths zero, one and two mean 256, 257 and 258 bytes", "[trs80][media][damage]") {
  for (const auto length : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}}) {
    INFO(static_cast<unsigned>(length));
    const std::size_t whole = static_cast<std::size_t>(length) + 256;
    std::vector<std::uint8_t> file{1, length, 0x00, 0x00};
    file.insert(file.end(), whole - 2, static_cast<std::uint8_t>(0xA5));
    file.insert(file.end(), {2, 2, 0x34, 0x52});

    const auto program = devices::read_trs80_cmd(file);
    REQUIRE(program.has_value());
    REQUIRE(program->blocks.size() == 1);
    CHECK(program->blocks[0].address == 0x0000);
    REQUIRE(program->blocks[0].data.size() == whole - 2);
    CHECK(program->blocks[0].data.front() == 0xA5);
    CHECK(program->start == 0x5234);
  }
}

TEST_CASE("TRS-80 /CMD: address zero and maximum are preserved", "[trs80][media][damage]") {
  std::vector<std::uint8_t> zero_address{1, 3, 0x00, 0x00, 0xC9, 2, 0, 0x00, 0x00};
  const auto zero = devices::read_trs80_cmd(zero_address);
  REQUIRE(zero.has_value());
  CHECK(zero->blocks[0].address == 0x0000);
  CHECK(zero->start == 0x0000);

  std::vector<std::uint8_t> maximum_address{1, 3, 0xFF, 0xFF, 0xC9, 2, 0, 0xFF, 0xFF};
  const auto maximum = devices::read_trs80_cmd(maximum_address);
  REQUIRE(maximum.has_value());
  CHECK(maximum->blocks[0].address == 0xFFFF);
  CHECK(maximum->start == 0xFFFF);

  maximum_address[6] = 1;
  CHECK_FALSE(devices::read_trs80_cmd(maximum_address).has_value());
}

TEST_CASE("TRS-80 /CMD: cut block and name records are refused", "[trs80][media][damage]") {
  std::vector<std::uint8_t> cut_block{1, 255, 0x00, 0x52};
  cut_block.insert(cut_block.end(), 200, 0xA5);
  CHECK_FALSE(devices::read_trs80_cmd(cut_block).has_value());

  std::vector<std::uint8_t> cut_name{5, 255};
  cut_name.insert(cut_name.end(), 254, 'X');
  CHECK_FALSE(devices::read_trs80_cmd(cut_name).has_value());

  std::vector<std::uint8_t> no_length{1};
  CHECK_FALSE(devices::read_trs80_cmd(no_length).has_value());
}

TEST_CASE("TRS-80 /CMD: zero, FF and empty input is refused", "[trs80][media][damage]") {
  CHECK_FALSE(devices::read_trs80_cmd(std::vector<std::uint8_t>{}).has_value());
  CHECK_FALSE(devices::read_trs80_cmd(std::vector<std::uint8_t>(300, 0)).has_value());
  CHECK_FALSE(devices::read_trs80_cmd(std::vector<std::uint8_t>(300, 0xFF)).has_value());
}

} // namespace vitrine
