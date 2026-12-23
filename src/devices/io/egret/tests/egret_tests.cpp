// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/egret/egret.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

namespace {
using vitrine::devices::Dfac;
using vitrine::devices::Egret;

constexpr std::uint64_t kClock = 15667200;

std::vector<std::uint8_t> program() {
  const auto path =
      std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware/mac/341s0850.bin";
  std::ifstream file(path, std::ios::binary);
  std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
  if (bytes.size() != Egret::kRomSize) {
    SKIP("The Egret's program (341s0850.bin) is not in tests/data/local/firmware/mac");
  }
  return bytes;
}

} // namespace

TEST_CASE("The Egret starts, and lets the processor go with its clock and parameter RAM kept", "[egret]") {
  Dfac dfac;
  Egret egret(kClock, program(), dfac);
  std::array<std::uint8_t, Egret::kParameterBytes> parameters{};
  parameters[0x10] = 0xa8;
  parameters[0xff] = 0x5a;
  egret.set_parameter_ram(parameters);
  egret.set_seconds(2'600'000'000u);
  egret.power_on(0);
  CHECK(egret.holds_reset());
  std::uint64_t now = 0;
  while (egret.holds_reset()) {
    now += 1000;
    egret.run_to(now);
    REQUIRE(now < 3 * kClock);
  }
  CHECK(egret.parameter_ram() == parameters);
  CHECK(egret.seconds() == 2'600'000'000u);
  egret.run_to(now + 5 * kClock + kClock / 2);
  CHECK(egret.seconds() >= 2'600'000'005u);
  CHECK(egret.seconds() <= 2'600'000'006u);
  CHECK(egret.parameter_ram() == parameters);
}

TEST_CASE("The Egret's state replays", "[egret]") {
  Dfac dfac;
  Egret egret(kClock, program(), dfac);
  egret.power_on(0);
  egret.run_to(kClock);
  std::vector<std::uint8_t> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  egret.sync_state(writer);
  egret.run_to(2 * kClock);
  const auto pc = egret.processor().pc();
  const auto ram = std::vector<std::uint8_t>(egret.processor().ram().begin(), egret.processor().ram().end());

  auto reader = vitrine::emu::StateArchive::reader(state);
  egret.sync_state(reader);
  egret.run_to(2 * kClock);
  CHECK(egret.processor().pc() == pc);
  CHECK(std::vector<std::uint8_t>(egret.processor().ram().begin(), egret.processor().ram().end()) == ram);
}
