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

} // namespace vitrine
