// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/cuts/cuts_interface.h"
#include "devices/storage/tape/formats/cuts_tape/cuts_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

namespace {

using namespace vitrine::devices;

std::vector<std::uint8_t> bytes_of(const std::string& text) { return {text.begin(), text.end()}; }

std::vector<std::uint8_t> program(std::size_t size) {
  std::vector<std::uint8_t> bytes(size);
  for (std::size_t index = 0; index < size; ++index) {
    bytes[index] = static_cast<std::uint8_t>(index * 7 + 3);
  }
  return bytes;
}

// A tape of one file of 300 bytes.
std::string tape(int baud) {
  std::string text = std::format("SVT1: a test\nL a label\nB {}\nS 1\nC 5\nH TEST 43 012C 0100 0102\n", baud);
  const auto data = program(300);
  const std::span<const std::uint8_t> all(data);
  for (const auto block : {all.first(256), all.subspan(256)}) {
    text += "D ";
    for (const std::uint8_t byte : block) {
      text += std::format("{:02X}", byte);
    }
    text += std::format("\nD {:02X}\n", cuts_tape_check(block));
  }
  return text + "C 5\n";
}

// What the interface makes of the signal.
std::vector<std::uint8_t> heard(const std::vector<TapeBlock>& blocks, bool slow) {
  CutsInterface interface;
  interface.set_slow(slow);
  std::vector<std::uint8_t> out;
  std::int64_t end = 0;
  std::int64_t tick = 0;
  for (const TapeBlock& block : blocks) {
    for (std::size_t index = 0; index < block.periods.size(); ++index) {
      end += block.periods[index];
      for (; tick * 3'500'000 < end * CutsInterface::kTicksPerSecond; ++tick) {
        interface.tick(block.levels[index] != 0);
        if (interface.data_ready()) {
          CHECK_FALSE(interface.framing_error());
          out.push_back(interface.read_data());
        }
      }
    }
  }
  return out;
}

} // namespace

TEST_CASE("CUTS tape: an SVT image's files", "[cuts][tape]") {
  const auto image = bytes_of(tape(1200));
  REQUIRE(is_svt(image));
  const auto files = svt_files(image);
  REQUIRE(files.size() == 1);
  CHECK(files[0].name == "TEST");
  CHECK(files[0].type == 0x43);
  CHECK(files[0].load == 0x0100);
  CHECK(files[0].start == 0x0102);
  CHECK(files[0].data == program(300));
  CHECK(files[0].bad_blocks == 0);
  CHECK_FALSE(files[0].cut_short);
}

TEST_CASE("CUTS tape: an SVT image's signal is what the interface reads, at both speeds", "[cuts][tape]") {
  for (const int baud : {1200, 300}) {
    INFO(baud);
    const auto blocks = read_svt(bytes_of(tape(baud)));
    REQUIRE(blocks.size() == 1);
    const auto bytes = heard(blocks, baud == 300);
    constexpr std::size_t kLeader = 51;
    constexpr std::size_t kHeader = 17;
    REQUIRE(bytes.size() == kLeader + kHeader + 302);
    CHECK(bytes[kLeader - 1] == 1);
    const std::span<const std::uint8_t> header(bytes.data() + kLeader, kHeader);
    CHECK(header[0] == 'T');
    CHECK(header[6] == 0x43);
    CHECK(cuts_tape_check(header.first(16)) == header[16]);
    CHECK(std::vector<std::uint8_t>(bytes.begin() + kLeader + kHeader, bytes.begin() + kLeader + kHeader + 256) ==
          [] {
            auto first = program(300);
            first.resize(256);
            return first;
          }());
  }
}

TEST_CASE("CUTS tape: what isn't SVT is refused, and a file cut short is said to be", "[cuts][tape]") {
  CHECK_FALSE(is_svt(bytes_of("RIFF")));
  CHECK_THROWS_AS(read_svt(bytes_of("H TEST 43 0001 0000 0000\n")), TapeFormatError);
  CHECK_THROWS_AS(read_svt(bytes_of("SVT1: empty\n")), TapeFormatError);
  CHECK_THROWS_AS(read_svt(bytes_of("SVT1:\nH TEST 43\n")), TapeFormatError);
  const auto files = svt_files(bytes_of("SVT1:\nH TEST 43 0010 0000 0000\nD 0102\n"));
  REQUIRE(files.size() == 1);
  CHECK(files[0].cut_short);
}

TEST_CASE("CUTS tape: the file check is the repeated inverse subtraction", "[cuts][tape]") {
  constexpr std::array<std::uint8_t, 1> kOne = {0x01};
  constexpr std::array<std::uint8_t, 2> kOneTwo = {0x01, 0x02};
  constexpr std::array<std::uint8_t, 3> kOneTwoThree = {0x01, 0x02, 0x03};
  // 1 -> 0xFE, 2 -> 0xFB, and 3 -> 0xF7.
  CHECK(cuts_tape_check(kOne) == 0xFE);
  CHECK(cuts_tape_check(kOneTwo) == 0xFB);
  CHECK(cuts_tape_check(kOneTwoThree) == 0xF7);
}

TEST_CASE("CUTS tape: a header keeps the last four fields and truncates the name", "[cuts][tape]") {
  const auto files = svt_files(bytes_of("SVT1:\nH ABCDEFG 4A 0003 0200 0202\nD 010203F7\n"));
  REQUIRE(files.size() == 1);
  // The name is the words before the type, size, load and start fields.
  CHECK(files[0].name == "ABCDE");
  CHECK(files[0].type == 0x4A);
  CHECK(files[0].size == 0x0003);
  CHECK(files[0].load == 0x0200);
  CHECK(files[0].start == 0x0202);
  CHECK(files[0].data.size() == 3);
  CHECK(files[0].data == std::vector<std::uint8_t>{0x01, 0x02, 0x03});
  CHECK_FALSE(files[0].cut_short);
}

TEST_CASE("CUTS tape: a full block counts one wrong check", "[cuts][tape]") {
  std::string text = "SVT1:\nH ZERO 41 0100 1000 1000\nD ";
  for (int index = 0; index < 256; ++index) {
    text += "00";
  }
  text += "FF\n";
  const auto files = svt_files(bytes_of(text));
  REQUIRE(files.size() == 1);
  // Two hundred and fifty-six zero bytes cycle from 0xFF to 0, so 0 is the check.
  CHECK(files[0].data.size() == 256);
  CHECK(files[0].bad_blocks == 1);
  CHECK_FALSE(files[0].cut_short);
}

TEST_CASE("CUTS tape: missing a block check leaves a complete partial block cut short", "[cuts][tape]") {
  const auto files = svt_files(bytes_of("SVT1:\nH HALF 41 0003 1000 1000\nD 010203\n"));
  REQUIRE(files.size() == 1);
  CHECK(files[0].data == std::vector<std::uint8_t>{0x01, 0x02, 0x03});
  CHECK(files[0].bad_blocks == 0);
  CHECK(files[0].cut_short);
}

namespace vitrine::devices {

TEST_CASE("CUTS tape: damaged headers and hex lines are refused or reported", "[cuts][tape][damage]") {
  CHECK_FALSE(is_svt(bytes_of("")));
  CHECK_THROWS_AS(read_svt(bytes_of("")), TapeFormatError);
  CHECK_THROWS_AS(read_svt(bytes_of("SVT1:\nH TEST\n")), TapeFormatError);
  CHECK_THROWS_AS(read_svt(bytes_of("SVT1:\nH TEST GG 0001 0000 0000\n")), TapeFormatError);
  CHECK_THROWS_AS(read_svt(bytes_of("SVT1:\nH TEST 41 0001 0000 0000\nD XY\n")), TapeFormatError);

  const auto odd = svt_files(bytes_of("SVT1:\nH ODD 41 0002 0000 0000\nD 010\n"));
  REQUIRE(odd.size() == 1);
  CHECK(odd[0].data == std::vector<std::uint8_t>{0x01});
  CHECK(odd[0].cut_short);
}

TEST_CASE("CUTS tape: zero and FF only inputs are not SVT", "[cuts][tape][damage]") {
  const std::vector<std::uint8_t> zeros(400, 0);
  const std::vector<std::uint8_t> ff(400, 0xFF);
  CHECK_FALSE(is_svt(zeros));
  CHECK_FALSE(is_svt(ff));
  CHECK_THROWS_AS(read_svt(zeros), TapeFormatError);
  CHECK_THROWS_AS(read_svt(ff), TapeFormatError);
  CHECK(svt_files(zeros).empty());
  CHECK(svt_files(ff).empty());
}

TEST_CASE("CUTS tape: extreme and zero header fields stay bounded", "[cuts][tape][damage]") {
  const auto maximum = svt_files(bytes_of("SVT1:\nH ABCDEFG 4A FFFF FFFF FFFF\nD FFFFFFFFFFFFFFFFFFFF\n"));
  REQUIRE(maximum.size() == 1);
  CHECK(maximum[0].name == "ABCDE");
  CHECK(maximum[0].type == 0x4A);
  CHECK(maximum[0].size == 0xFFFF);
  CHECK(maximum[0].load == 0xFFFF);
  CHECK(maximum[0].start == 0xFFFF);
  CHECK(maximum[0].cut_short);

  const auto zero = svt_files(bytes_of("SVT1:\nH ZERO 00 0000 0000 0000\nD 0000\n"));
  REQUIRE(zero.size() == 1);
  CHECK(zero[0].name == "ZERO");
  CHECK(zero[0].type == 0);
  CHECK(zero[0].size == 0);
  CHECK(zero[0].load == 0);
  CHECK(zero[0].start == 0);
  CHECK(zero[0].data.empty());
  CHECK_FALSE(zero[0].cut_short);
}

TEST_CASE("CUTS tape: repeated checks and missing data do not loop", "[cuts][tape][damage]") {
  std::string text = "SVT1:\nH BLOCK 41 0100 1000 1000\nD ";
  for (std::size_t index = 0; index < 256; ++index) {
    text += "FF";
  }
  text += "\nD 00\n";
  const auto files = svt_files(bytes_of(text));
  REQUIRE(files.size() == 1);
  CHECK(files[0].data.size() == 256);
  CHECK(files[0].bad_blocks == 0);
  CHECK_FALSE(files[0].cut_short);

  const auto partial = svt_files(bytes_of("SVT1:\nH BLOCK 41 0101 1000 1000\nD FF\n"));
  REQUIRE(partial.size() == 1);
  CHECK(partial[0].data == std::vector<std::uint8_t>{0xFF});
  CHECK(partial[0].cut_short);
}

} // namespace vitrine::devices
