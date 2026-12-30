// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/cuda/cuda.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

namespace {
using vitrine::devices::Cuda;

constexpr std::uint64_t kClock = 66'000'000;

std::vector<std::uint8_t> program() {
  const auto path =
      std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware/pippin/unpacked/341s0060.bin";
  std::ifstream file(path, std::ios::binary);
  std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
  if (bytes.size() != Cuda::kRomSize) {
    SKIP("Cuda's program (341s0060.bin) is not in tests/data/local/firmware/pippin/unpacked");
  }
  return bytes;
}

} // namespace

TEST_CASE("Cuda lets the processor go with its clock and parameter RAM kept, and its state replays", "[cuda]") {
  Cuda cuda(kClock, program(), {});
  std::array<std::uint8_t, Cuda::kParameterBytes> parameters{};
  parameters[0x10] = 0xA8;
  parameters[0xFF] = 0x5A;
  cuda.set_parameter_ram(parameters);
  cuda.set_seconds(2'600'000'000U);
  cuda.power_on(0);
  CHECK(cuda.holds_reset());
  std::uint64_t now = 0;
  while (cuda.holds_reset()) {
    now += 1000;
    cuda.run_to(now);
    REQUIRE(now < 3 * kClock);
  }
  CHECK(cuda.parameter_ram() == parameters);
  CHECK(cuda.seconds() == 2'600'000'000U);
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  cuda.sync_state(writer);
  const auto later = [&] {
    cuda.run_to(now + 5 * kClock + kClock / 2);
    std::vector<std::byte> bytes;
    auto archive = vitrine::emu::StateArchive::writer(bytes);
    cuda.sync_state(archive);
    return bytes;
  };
  const auto once = later();
  CHECK(cuda.seconds() >= 2'600'000'005U);
  CHECK(cuda.seconds() <= 2'600'000'006U);
  auto reader = vitrine::emu::StateArchive::reader(state);
  cuda.sync_state(reader);
  CHECK((later() == once));
}
