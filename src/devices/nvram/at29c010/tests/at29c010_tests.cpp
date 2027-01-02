// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/nvram/at29c010/at29c010.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

using vitrine::devices::At29c010;
using vitrine::emu::StateArchive;

namespace {
constexpr std::int64_t kHz = 1'000'000; // so that a clock is a microsecond
constexpr std::int64_t kWritten = 10'200;

void unlock(At29c010& chip, std::uint8_t command, std::int64_t time) {
  chip.write(0x5555, 0xAA, time);
  chip.write(0x2AAA, 0x55, time);
  chip.write(0x5555, command, time);
}
} // namespace

TEST_CASE("AT29C010: a page is loaded, written and polled", "[at29c010]") {
  At29c010 chip(kHz);
  CHECK(chip.read(0x180, 0) == 0xFF);
  unlock(chip, 0xA0, 0);
  chip.write(0x180, 0x12, 10);
  chip.write(0x1FF, 0x34, 100);
  const auto first = chip.read(0x1FF, 200);
  const auto second = chip.read(0x1FF, 210);
  CHECK((first & 0x80) == 0x80); // not yet: the top bit turned over
  CHECK(((first ^ second) & 0x40) == 0x40);
  CHECK(chip.read(0x1FF, 100 + kWritten) == 0x34);
  CHECK(chip.read(0x180, 100 + kWritten) == 0x12);
  CHECK(chip.read(0x181, 100 + kWritten) == 0xFF);
  CHECK(chip.charges()[0x180] == 0xED);
}

TEST_CASE("AT29C010: a byte that comes too late isn't taken", "[at29c010]") {
  At29c010 chip(kHz);
  unlock(chip, 0xA0, 0);
  chip.write(0, 0x11, 10);
  chip.write(1, 0x22, 300);
  CHECK(chip.read(0, 400 + kWritten) == 0x11);
  CHECK(chip.read(1, 400 + kWritten) == 0xFF);
}

TEST_CASE("AT29C010: its IDs, and its protection", "[at29c010]") {
  At29c010 chip(kHz);
  unlock(chip, 0x90, 0);
  CHECK(chip.read(0, 1) == At29c010::kManufacturer);
  CHECK(chip.read(1, 1) == At29c010::kDevice);
  unlock(chip, 0xF0, 2);
  CHECK(chip.read(0, 3) == 0xFF);
  chip.write(5, 0x55, 10); // a new chip takes it without A0
  CHECK(chip.read(5, 10 + kWritten) == 0x55);
  unlock(chip, 0xA0, 20'000);
  chip.write(5, 0x66, 20'010);
  chip.write(5, 0x77, 50'000);
  CHECK(chip.read(5, 90'000) == 0x66);
}

TEST_CASE("AT29C010: everything erased, and a state within a page", "[at29c010]") {
  At29c010 chip(kHz);
  unlock(chip, 0xA0, 0);
  chip.write(7, 0x42, 10);
  std::vector<std::byte> bytes;
  auto out = StateArchive::writer(bytes);
  chip.sync_state(out);
  At29c010 other(kHz);
  auto in = StateArchive::reader(bytes);
  other.sync_state(in);
  CHECK(other.read(7, 10 + kWritten) == 0x42);
  unlock(other, 0x80, 20'000);
  unlock(other, 0x10, 20'010);
  CHECK(other.read(7, 20'020) != 0xFF);
  CHECK(other.read(7, 60'000) == 0xFF);
}
