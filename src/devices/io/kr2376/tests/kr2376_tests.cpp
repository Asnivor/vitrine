// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/kr2376/kr2376.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <vector>

using vitrine::devices::Kr2376;

TEST_CASE("KR2376: the last key's code, and a strobe that falls between keys", "[kr2376]") {
  constexpr std::int64_t kGap = 100;
  Kr2376 encoder{Kr2376::Variant::Twelve};
  std::array<std::uint32_t, Kr2376::kLines> lines{};
  encoder.scan(lines, false, false, 0, kGap);
  CHECK_FALSE(encoder.strobe(1000));

  lines[5] = 1u << 10; // Q
  encoder.scan(lines, false, false, 1000, kGap);
  CHECK(encoder.code() == 'q');
  CHECK_FALSE(encoder.strobe(1050));
  CHECK(encoder.strobe(1100));

  lines[5] |= 1u << 9; // W too, with the shift
  encoder.scan(lines, true, false, 2000, kGap);
  CHECK(encoder.code() == 'W');
  CHECK_FALSE(encoder.strobe(2000));
  CHECK(encoder.strobe(2100));

  lines[5] = 1u << 10; // W up
  encoder.scan(lines, false, false, 3000, kGap);
  CHECK_FALSE(encoder.strobe(4000));

  lines[7] = 1u << 8;
  encoder.scan(lines, false, true, 5000, kGap);
  CHECK(encoder.code() == 3);
}

TEST_CASE("KR2376: reset clears held keys, code and strobe", "[kr2376]") {
  Kr2376 encoder{Kr2376::Variant::Twelve};
  std::array<std::uint32_t, Kr2376::kLines> lines{};
  lines[5] = 1u << 10; // Q
  encoder.scan(lines, false, false, 100, 25);
  CHECK(encoder.code() == 'q');
  CHECK(encoder.strobe(125));

  encoder.reset();
  CHECK(encoder.code() == 0);
  CHECK_FALSE(encoder.strobe(1000));
  encoder.scan(lines, false, false, 1000, 25);
  CHECK(encoder.code() == 'q');
  CHECK(encoder.strobe(1025));
}

TEST_CASE("KR2376: a key remains held until one scan reports it released", "[kr2376]") {
  constexpr std::int64_t kGap = 100;
  Kr2376 encoder{Kr2376::Variant::Twelve};
  std::array<std::uint32_t, Kr2376::kLines> lines{};

  lines[5] = 1u << 10; // Q
  encoder.scan(lines, false, false, 1000, kGap);
  CHECK(encoder.code() == 'q');
  CHECK(encoder.strobe(1100));

  encoder.scan(lines, false, false, 2000, kGap);
  CHECK(encoder.code() == 'q');
  CHECK(encoder.strobe(2100));

  lines[5] = 0;
  encoder.scan(lines, false, false, 3000, kGap);
  CHECK_FALSE(encoder.strobe(4000));
}

TEST_CASE("KR2376: pressing a second key replaces the code after the next scan", "[kr2376]") {
  constexpr std::int64_t kGap = 100;
  Kr2376 encoder{Kr2376::Variant::Twelve};
  std::array<std::uint32_t, Kr2376::kLines> lines{};

  lines[5] = 1u << 10; // Q
  encoder.scan(lines, false, false, 1000, kGap);
  CHECK(encoder.code() == 'q');

  lines[5] |= 1u << 9; // W
  encoder.scan(lines, true, false, 2000, kGap);
  CHECK(encoder.code() == 'W');
  CHECK_FALSE(encoder.strobe(2050));
  CHECK(encoder.strobe(2100));
}

TEST_CASE("KR2376: an unchanged scan does not retrigger ready time", "[kr2376]") {
  constexpr std::int64_t kGap = 40;
  Kr2376 encoder{Kr2376::Variant::Twelve};
  std::array<std::uint32_t, Kr2376::kLines> lines{};

  lines[6] = 1u << 5; // H
  encoder.scan(lines, false, false, 500, kGap);
  CHECK(encoder.code() == 'h');
  encoder.scan(lines, false, false, 900, kGap);
  CHECK_FALSE(encoder.strobe(539));
  CHECK(encoder.strobe(540));
}

TEST_CASE("KR2376: state restores a key between the strobe gap and release", "[kr2376]") {
  constexpr std::int64_t kGap = 100;
  Kr2376 first{Kr2376::Variant::Twelve};
  std::array<std::uint32_t, Kr2376::kLines> lines{};
  lines[5] = 1u << 10; // Q
  first.scan(lines, false, false, 1000, kGap);

  std::vector<std::byte> bytes;
  {
    auto writer = vitrine::emu::StateArchive::writer(bytes);
    first.sync_state(writer);
  }

  Kr2376 second{Kr2376::Variant::Twelve};
  {
    auto reader = vitrine::emu::StateArchive::reader(bytes);
    second.sync_state(reader);
  }

  CHECK_FALSE(first.strobe(1050));
  CHECK_FALSE(second.strobe(1050));
  CHECK(first.strobe(1100));
  CHECK(second.strobe(1100));

  lines[5] = 0;
  first.scan(lines, false, false, 1200, kGap);
  second.scan(lines, false, false, 1200, kGap);
  CHECK_FALSE(first.strobe(2000));
  CHECK_FALSE(second.strobe(2000));
}
