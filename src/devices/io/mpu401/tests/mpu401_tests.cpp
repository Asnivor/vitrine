// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mpu401/mpu401.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::int64_t kHz = 1'000'000;

struct Bench {
  Mpu401 mpu{kHz};
  std::int64_t clock = 0;

  Bench() { mpu.reset(0); }
  void command(int value) {
    mpu.write_command(static_cast<std::uint8_t>(value), clock);
    REQUIRE(mpu.read_data() == 0xFE);
  }
  void data(std::initializer_list<int> values) {
    for (const int value : values) {
      mpu.write_data(static_cast<std::uint8_t>(value), clock);
    }
  }
  std::vector<int> sent() {
    std::vector<int> result;
    for (const auto& byte : mpu.sent()) {
      result.push_back(byte.value);
    }
    mpu.sent().clear();
    return result;
  }
};

} // namespace

TEST_CASE("The MPU-401's UART mode sends what it is given", "[devices][mpu401]") {
  Bench bench;
  CHECK(bench.mpu.status() == 0xBF);
  bench.mpu.write_command(0x3F, 0);
  CHECK(bench.mpu.interrupt());
  CHECK(bench.mpu.status() == 0x3F);
  CHECK(bench.mpu.read_data() == 0xFE);
  CHECK_FALSE(bench.mpu.interrupt());
  bench.data({0x90, 60, 100});
  CHECK(bench.sent() == std::vector{0x90, 60, 100});
  // Only a reset is a command here, and it isn't answered.
  bench.mpu.write_command(0xFF, 0);
  CHECK_FALSE(bench.mpu.interrupt());
  bench.command(0xAC);
  CHECK(bench.mpu.read_data() == 0x15);
}

TEST_CASE("The MPU-401 plays a track in its time", "[devices][mpu401]") {
  Bench bench;
  bench.command(0xE0);
  bench.data({125}); // with 120 ticks to the beat: 4 ms a tick
  bench.command(0xEC);
  bench.data({0x01});
  bench.command(0xB8);
  bench.command(0x0A);
  REQUIRE(bench.mpu.read_data() == 0xF0);
  bench.data({10, 0x90, 60, 100});
  CHECK(bench.sent().empty());
  bench.mpu.run_to(39'999);
  CHECK(bench.sent().empty());
  bench.mpu.run_to(40'000);
  CHECK(bench.sent() == std::vector{0x90, 60, 100});
  REQUIRE(bench.mpu.read_data() == 0xF0);
  // Running status, then the end.
  bench.clock = 40'000;
  bench.data({1, 60, 0});
  bench.mpu.run_to(44'000);
  CHECK(bench.sent() == std::vector{0x90, 60, 0});
  REQUIRE(bench.mpu.read_data() == 0xF0);
  bench.clock = 44'000;
  bench.data({0, 0xFC});
  CHECK(bench.mpu.read_data() == 0xFC);
  CHECK(bench.mpu.next_event() == INT64_MAX);
}

TEST_CASE("The MPU-401 gives the host its clock", "[devices][mpu401]") {
  Bench bench;
  bench.command(0xE7);
  bench.data({4 * 12});
  bench.command(0x95);
  int clocks = 0;
  for (int i = 1; i <= 100; ++i) {
    bench.mpu.run_to(i * 10'000);
    while (bench.mpu.interrupt()) {
      CHECK(bench.mpu.read_data() == 0xFD);
      ++clocks;
    }
  }
  // A second at 100 beats of 120 ticks a minute, one in twelve.
  CHECK(clocks >= 16);
  CHECK(clocks <= 17);
}

TEST_CASE("The MPU-401 rings its response queue at 64 entries", "[devices][mpu401]") {
  Bench bench;
  for (int i = 0; i < 64; ++i) {
    bench.mpu.write_command(0xD0, bench.clock);
  }

  CHECK(bench.mpu.interrupt());
  for (int i = 0; i < 64; ++i) {
    // 64 acknowledgements fill the queue, while one reply per command would need 128 bytes.
    CHECK(bench.mpu.read_data() == 0xFE);
  }
  CHECK_FALSE(bench.mpu.interrupt());
  bench.mpu.write_command(0xD0, bench.clock);
  CHECK(bench.mpu.read_data() == 0xFE);
}

TEST_CASE("The MPU-401 clamps tempo and host clock parameters", "[devices][mpu401]") {
  Bench bench;
  bench.command(0xE0);
  bench.data({3});
  bench.command(0xAF);
  CHECK(bench.mpu.read_data() == 8);

  bench.command(0xE0);
  bench.data({100});
  bench.command(0xE7);
  bench.data({1});
  bench.command(0x95);
  bench.mpu.run_to(20'000);
  int clocks = 0;
  while (bench.mpu.interrupt()) {
    CHECK(bench.mpu.read_data() == 0xFD);
    ++clocks;
  }
  // The host rate is clamped to 4 quarters, so there is one clock for each 4 ms tick.
  CHECK(clocks == 4);
}

TEST_CASE("The MPU-401 direct sends complete D0 to D7 messages", "[devices][mpu401]") {
  Bench bench;
  bench.command(0xD0);
  bench.data({0x90, 60, 100});
  CHECK(bench.sent() == std::vector{0x90, 60, 100});

  bench.command(0xD7);
  bench.data({0xC0, 7});
  CHECK(bench.sent() == std::vector{0xC0, 7});
}

} // namespace vitrine::devices
