// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/bk_tape/bk_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine::devices;

// Takes the signal apart as a loader does: a wave longer than one and a half short ones is a 1, one longer than three
// is a marker, and after each bit a synchronising wave is passed over.
class SignalReader {
public:
  explicit SignalReader(const TapeBlock& block) {
    for (std::size_t index = 0; index + 1 < block.periods.size(); index += 2) {
      waves_.push_back(block.periods[index] + block.periods[index + 1]);
    }
  }
  void find_marker() {
    while (at_ < waves_.size() && waves_[at_] < 3 * kShort) {
      ++at_;
    }
    at_ += 3; // the marker, the 1 after it and its synchronising wave
  }
  int bit() {
    const bool one = at_ < waves_.size() && waves_[at_] > kShort * 3 / 2;
    at_ += 2;
    return one ? 1 : 0;
  }
  int byte() {
    int value = 0;
    for (int number = 0; number < 8; ++number) {
      value |= bit() << number;
    }
    return value;
  }
  int word() {
    const int low = byte();
    return low | (byte() << 8);
  }
  void skip_wave() { ++at_; }

private:
  static constexpr int kShort = 2 * 906 * 7 / 12;
  std::vector<int> waves_;
  std::size_t at_ = 0;
};

} // namespace

TEST_CASE("BK .bin files", "[bk_tape]") {
  const std::vector<std::uint8_t> image = {0x00, 0x02, 0x03, 0x00, 1, 2, 3, 99};
  const BkFile file = read_bk_bin(image);
  CHECK(file.address == 01000);
  CHECK(file.data == std::vector<std::uint8_t>{1, 2, 3});
  CHECK_THROWS_AS(read_bk_bin(std::vector<std::uint8_t>{0, 2, 9, 0, 1}), TapeFormatError);
  CHECK_THROWS_AS(read_bk_bin(std::vector<std::uint8_t>{0, 2, 0}), TapeFormatError);
  CHECK(bk_tape_name("D:\\games/Arkanoid.v2.bin") == "ARKANOID.V2");
  CHECK(bk_tape_name("a name that is too long.bin") == "A NAME THAT IS T");
}

TEST_CASE("BK tape signal", "[bk_tape]") {
  // the sum passes 16 bits, and its carry comes back
  const BkFile file{040000, std::vector<std::uint8_t>(300, 0xFF)};
  const auto blocks = bk_tape_blocks(file, "TEST");
  REQUIRE(blocks.size() == 1);
  SignalReader signal(blocks[0]);
  signal.skip_wave(); // the long first wave
  signal.find_marker();
  signal.find_marker();
  CHECK(signal.word() == 040000);
  CHECK(signal.word() == 300);
  std::string name;
  for (int index = 0; index < 16; ++index) {
    name += static_cast<char>(signal.byte());
  }
  CHECK(name == "TEST            ");
  signal.find_marker();
  for (std::size_t index = 0; index < file.data.size(); ++index) {
    REQUIRE(signal.byte() == 0xFF);
  }
  CHECK(signal.word() == 300 * 0xFF - 0xFFFF);
}
