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
  std::vector<std::byte> state;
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

TEST_CASE("The Egret's reset and VIA lines have their powered-off values", "[egret]") {
  Dfac dfac;
  Egret egret(kClock, program(), dfac);
  egret.power_on(0);

  CHECK(egret.holds_reset());
  CHECK_FALSE(egret.transceiver_session());
  CHECK(egret.via_clock());
  CHECK(egret.via_data());

  egret.set_via_lines(false, false, false);
  CHECK(egret.mcu_port_in(1) == 0x41); // power good and DFAC data; VIA full, system session and VIA data are low
  egret.set_via_lines(true, true, true);
  CHECK(egret.mcu_port_in(1) == 0x6d); // add VIA full (0x04), system (0x08), and VIA data (0x20)
  CHECK(egret.mcu_port_in(0) == 0x40); // the ADB input is high when the line is not low
}

TEST_CASE("The Egret state saved during reset release continues alike in a second object", "[egret]") {
  Dfac first_dfac;
  Dfac second_dfac;
  Egret first(kClock, program(), first_dfac);
  Egret second(kClock, program(), second_dfac);
  first.power_on(0);
  second.power_on(0);
  first.set_seconds(0x12345678u);
  second.set_seconds(0x12345678u);
  first.mcu_port_out(2, 0x08, 0x08);

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  first.sync_state(writer);
  auto reader = vitrine::emu::StateArchive::reader(state);
  second.sync_state(reader);

  first.mcu_port_out(2, 0x00, 0x08);
  second.mcu_port_out(2, 0x00, 0x08);
  first.run_to(kClock);
  second.run_to(kClock);

  CHECK(second.holds_reset() == first.holds_reset());
  CHECK(second.processor().pc() == first.processor().pc());
  CHECK(second.seconds() == first.seconds());
  CHECK(std::vector<std::uint8_t>(second.processor().ram().begin(), second.processor().ram().end()) ==
        std::vector<std::uint8_t>(first.processor().ram().begin(), first.processor().ram().end()));
}
