// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/atari_dos/atari_program.h"

#include <catch2/catch_test_macros.hpp>

#include <span>
#include <vector>

namespace vitrine::devices {

TEST_CASE("Atari DOS XEX segments, RUNAD and INITAD", "[atari_dos]") {
  std::vector<std::uint8_t> file = {0xff, 0xff, 0x00, 0x20, 0x03, 0x20, 0x11, 0x22, 0x33, 0x44,
                                    0xff, 0xff, 0xe0, 0x02, 0xe3, 0x02, 0x78, 0x56, 0x34, 0x12};
  REQUIRE(is_atari_program(file));
  const auto program = read_atari_program(file);
  REQUIRE(program.segments.size() == 2);
  CHECK(program.segments[0].start == 0x2000);
  CHECK(std::vector(program.segments[0].data.begin(), program.segments[0].data.end()) ==
        std::vector<std::uint8_t>({0x11, 0x22, 0x33, 0x44}));
  CHECK(program.segments[1].start == 0x02e0);
  REQUIRE(program.run.has_value());
  CHECK(*program.run == 0x5678);
  REQUIRE(program.inits.size() == 1);
  CHECK(program.inits.front() == 0x1234);
  CHECK_FALSE(program.cut_short);
}

TEST_CASE("Atari DOS repeated FFFF marker and truncated segment", "[atari_dos]") {
  const std::vector<std::uint8_t> file = {0xff, 0xff, 0x00, 0x30, 0x02, 0x30, 0xaa};
  const auto program = read_atari_program(file);
  REQUIRE(program.segments.size() == 1);
  CHECK(program.segments.front().start == 0x3000);
  REQUIRE(program.segments.front().data.size() == 1);
  CHECK(program.segments.front().data.front() == 0xaa);
  CHECK(program.cut_short);
}

TEST_CASE("Atari DOS rejects bad signatures and reversed ranges", "[atari_dos]") {
  CHECK_FALSE(is_atari_program({}));
  CHECK_FALSE(is_atari_program(std::vector<std::uint8_t>{0xff}));
  CHECK_FALSE(is_atari_program(std::vector<std::uint8_t>{0xfe, 0xff, 0x00, 0x20, 0x00, 0x20}));

  std::vector<std::uint8_t> file = {0xff, 0xff, 0x10, 0x20, 0x0f, 0x20};
  const auto program = read_atari_program(file);
  CHECK(program.segments.empty());
  CHECK(program.cut_short);
  CHECK_FALSE(is_atari_program(std::span<const std::uint8_t>(file).first(5)));
}

TEST_CASE("Atari DOS cuts after every leading byte return a bounded program", "[atari_dos][damage]") {
  const std::vector<std::uint8_t> file = {0xff, 0xff, 0x00, 0x20, 0x03, 0x20, 0x11, 0x22, 0x33, 0x44};
  for (std::size_t length = 0; length <= file.size(); ++length) {
    const std::vector<std::uint8_t> cut(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(length));
    INFO("file length " << length);
    const bool recognised = is_atari_program(cut);
    const auto program = read_atari_program(cut);
    CHECK(program.segments.size() <= 1);
    if (length < 6) {
      CHECK_FALSE(recognised);
    }
  }
}

TEST_CASE("Atari DOS zero, FF and empty input have no infinite parse", "[atari_dos][damage]") {
  CHECK_FALSE(is_atari_program({}));
  CHECK_FALSE(is_atari_program(std::vector<std::uint8_t>(128, 0)));

  const std::vector<std::uint8_t> ff(128, 0xFF);
  CHECK(is_atari_program(ff));
  const auto program = read_atari_program(ff);
  CHECK(program.segments.empty());
  CHECK_FALSE(program.cut_short);
}

TEST_CASE("Atari DOS repeated FFFF markers and reversed ranges end cleanly", "[atari_dos][damage]") {
  std::vector<std::uint8_t> repeated(300, 0xFF);
  repeated[0] = 0xFF;
  repeated[1] = 0xFF;
  const auto repeated_program = read_atari_program(repeated);
  CHECK(repeated_program.segments.empty());
  CHECK_FALSE(repeated_program.cut_short);

  const std::vector<std::uint8_t> reversed = {0xff, 0xff, 0x10, 0x20, 0x0f, 0x20};
  const auto reversed_program = read_atari_program(reversed);
  CHECK(reversed_program.segments.empty());
  CHECK(reversed_program.cut_short);
}

} // namespace vitrine::devices
