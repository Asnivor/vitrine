// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/sp0256/sp0256.h"
#include "devices/sound/sp0256/sp0256_clocked.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

namespace vitrine::devices {

namespace {

const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::vector<std::uint8_t> read_rom() {
  const auto path = kLocal / "firmware/jupace/jupace_sp0256-al2.ic1";
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    return {};
  }
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

bool is_silent(std::vector<int>& samples) {
  for (const int sample : samples) {
    if (sample != 0) {
      return false;
    }
  }
  return true;
}

} // namespace

TEST_CASE("SP0256 starts in standby and accepts an allophone", "[sp0256]") {
  Sp0256 chip(std::vector<std::uint8_t>(2048, 0));

  REQUIRE(chip.standby());
  REQUIRE(chip.load_request());
  REQUIRE(chip.idle());

  chip.write(1);
  CHECK_FALSE(chip.load_request());
  CHECK_FALSE(chip.standby());

  chip.take_allophone();
  CHECK(chip.load_request());

  chip.write(2);
  CHECK_FALSE(chip.load_request());
  for (int i = 0; i < 16; ++i) {
    (void)chip.sample();
  }
  CHECK(chip.load_request());
}

TEST_CASE("SP0256 ignores a queued allophone while busy", "[sp0256]") {
  Sp0256 chip(std::vector<std::uint8_t>(2048, 0));

  chip.write(1);
  chip.write(2);
  CHECK_FALSE(chip.load_request());

  chip.take_allophone(); // picks allophone 1 up: the load request is raised for the next
  CHECK(chip.load_request());
  chip.write(3);
  CHECK_FALSE(chip.load_request());

  chip.reset();
  CHECK(chip.standby());
  CHECK(chip.load_request());
  CHECK(chip.idle());
}

TEST_CASE("SP0256 real AL2 ROM speaks and is deterministic", "[sp0256][local]") {
  const auto rom = read_rom();
  if (rom.size() != 2048) {
    SKIP("no local SP0256-AL2 ROM");
  }

  Sp0256 pause(rom);
  pause.write(1); // PA1
  pause.take_allophone();
  bool pause_silent = true;
  for (int i = 0; i < 100000; ++i) {
    const int sample = pause.sample();
    if (sample != 0) {
      pause_silent = false;
    }
  }
  CHECK(pause_silent);
  CHECK(pause.standby());

  std::uint8_t voiced = 0;
  for (std::uint8_t allophone = 2; allophone < 64; ++allophone) {
    Sp0256 probe(rom);
    probe.write(allophone);
    probe.take_allophone();
    for (int i = 0; i < 100000; ++i) {
      if (probe.sample() != 0) {
        voiced = allophone;
        break;
      }
    }
    if (voiced != 0) {
      break;
    }
  }
  REQUIRE(voiced != 0);

  Sp0256 first(rom);
  Sp0256 second(rom);
  std::vector<int> samples;
  first.write(voiced);
  first.take_allophone();
  second.write(voiced);
  second.take_allophone();
  for (int i = 0; i < 100000; ++i) {
    const int a = first.sample();
    const int b = second.sample();
    REQUIRE(a == b);
    samples.push_back(a);
  }
  CHECK_FALSE(is_silent(samples));
  CHECK(first.standby());
  CHECK(second.standby());
}

TEST_CASE("SP0256 savestate resumes the same allophone", "[sp0256][local]") {
  const auto rom = read_rom();
  if (rom.size() != 2048) {
    SKIP("no local SP0256-AL2 ROM");
  }

  Sp0256 first(rom);
  first.write(63);
  first.take_allophone();
  for (int i = 0; i < 5000; ++i) {
    (void)first.sample();
  }

  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  first.sync_state(writer);

  Sp0256 second(rom);
  auto reader = emu::StateArchive::reader(state);
  second.sync_state(reader);

  for (int i = 0; i < 10000; ++i) {
    REQUIRE(first.sample() == second.sample());
  }
  CHECK(first.standby() == second.standby());
}

TEST_CASE("SP0256 reset clears a running operation", "[sp0256]") {
  Sp0256 chip(std::vector<std::uint8_t>(2048, 0));

  chip.write(63);
  CHECK_FALSE(chip.load_request());
  CHECK_FALSE(chip.standby());
  CHECK(chip.idle());

  chip.take_allophone();
  CHECK(chip.load_request());
  CHECK_FALSE(chip.standby());
  CHECK_FALSE(chip.idle());

  (void)chip.sample();
  chip.reset();
  CHECK(chip.load_request());
  CHECK(chip.standby());
  CHECK(chip.idle());
  CHECK(chip.sample() == 0);
}

TEST_CASE("SP0256 savestate restores an operation before pickup", "[sp0256]") {
  Sp0256 first(std::vector<std::uint8_t>(2048, 0));
  first.write(63);

  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  first.sync_state(writer);

  Sp0256 second(std::vector<std::uint8_t>(2048, 0));
  auto reader = emu::StateArchive::reader(state);
  second.sync_state(reader);

  CHECK_FALSE(first.load_request());
  CHECK_FALSE(second.load_request());
  CHECK(first.standby() == false);
  CHECK(second.standby() == false);

  first.take_allophone();
  second.take_allophone();
  for (int i = 0; i < 100; ++i) {
    REQUIRE(first.sample() == second.sample());
  }
  CHECK(first.load_request());
  CHECK(second.load_request());
  CHECK(first.standby());
  CHECK(second.standby());
  CHECK(first.idle());
  CHECK(second.idle());
}

TEST_CASE("SP0256 masks allophone numbers to six bits", "[sp0256][local]") {
  const auto rom = read_rom();
  if (rom.size() != 2048) {
    SKIP("no local SP0256-AL2 ROM");
  }

  Sp0256 sixty_three(rom);
  Sp0256 two_hundred_fifty_five(rom);
  sixty_three.write(63);
  two_hundred_fifty_five.write(255);
  sixty_three.take_allophone();
  two_hundred_fifty_five.take_allophone();

  for (int i = 0; i < 10000; ++i) {
    REQUIRE(sixty_three.sample() == two_hundred_fifty_five.sample());
  }
  CHECK(sixty_three.standby());
  CHECK(two_hundred_fifty_five.standby());
}

TEST_CASE("SP0256 with an SPB640 reads its program from the buffer", "[sp0256]") {
  // The first program jumps to 1800h. A word of zeros there is the end.
  std::vector<std::uint8_t> rom(2048);
  rom[0] = 0xE1;
  Sp0256 chip(rom, Sp0256::Wiring{0x1000, 0xFF, true});
  for (int word = 0; word < 64; ++word) {
    CHECK_FALSE(chip.buffer_full());
    chip.write_buffer(0);
  }
  CHECK(chip.buffer_full());

  const auto speak = [&chip] {
    chip.write(0);
    chip.take_allophone();
    CHECK_FALSE(chip.standby());
    for (int i = 0; i < 4; ++i) {
      CHECK(chip.sample() == 0);
    }
    CHECK(chip.standby());
  };
  speak();
  CHECK(chip.buffer_full()); // eight bits of the first word are read
  speak();
  CHECK_FALSE(chip.buffer_full()); // and the rest of it is left out

  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  chip.sync_state(writer);
  Sp0256 other(rom, Sp0256::Wiring{0x1000, 0xFF, true});
  auto reader = emu::StateArchive::reader(state);
  other.sync_state(reader);
  other.write_buffer(0);
  CHECK(other.buffer_full());
}

} // namespace vitrine::devices
