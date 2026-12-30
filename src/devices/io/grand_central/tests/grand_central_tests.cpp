// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/grand_central/grand_central.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::GrandCentralInterrupts;

TEST_CASE("Grand Central: a line, a DMA channel's edge, and the 68K emulator's mode", "[grandcentral]") {
  constexpr std::uint32_t kEvents = 0x20, kMask = 0x24, kClear = 0x28, kLevels = 0x2C;
  constexpr std::uint32_t kVia = 1U << 18, kMeshDma = 1U << 10, kEmulator = 0x8000'0000;
  GrandCentralInterrupts chip;
  chip.set_line(GrandCentralInterrupts::kVia, true);
  CHECK_FALSE(chip.interrupt()); // masked
  chip.write(kMask, kVia | kMeshDma);
  CHECK(chip.interrupt());
  chip.write(kClear, kVia);
  CHECK_FALSE(chip.interrupt());
  CHECK(chip.read(kLevels) == kVia); // still up
  chip.raise(GrandCentralInterrupts::kMeshDma);
  CHECK(chip.read(kEvents) == kMeshDma);
  chip.write(kClear, kMeshDma);
  CHECK(chip.read(kLevels) == kVia);
  // the end of a request is an event as well
  chip.write(kMask, kEmulator | kVia);
  chip.set_line(GrandCentralInterrupts::kVia, false);
  CHECK(chip.interrupt());
  chip.write(kClear, kEmulator);
  CHECK_FALSE(chip.interrupt());
}
