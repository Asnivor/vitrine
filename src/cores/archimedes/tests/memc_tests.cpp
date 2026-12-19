// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/archimedes/memc.h"

#include <catch2/catch_test_macros.hpp>

namespace {
using vitrine::cores::archimedes::Memc;
using vitrine::devices::ArmCycle;
constexpr auto kControl = Memc::kRegisters + (7 << 17);

TEST_CASE("MEMC reset and ROM access speeds", "[archimedes]") {
  Memc memory(1 << 20);
  memory.select(Memc::kTranslator);
  CHECK(memory.overlay());
  memory.select(0);
  CHECK(memory.clocks(ArmCycle::N, 0) == 4);
  memory.select(Memc::kTranslator);
  CHECK_FALSE(memory.overlay());
  memory.program(kControl | (2 << 6) | (1 << 4));
  CHECK(memory.clocks(ArmCycle::S, Memc::kTranslator) == 2);
  CHECK(memory.clocks(ArmCycle::N, Memc::kVidc) == 3);
}

TEST_CASE("MEMC physical page wiring and replacement, VLSI figure 7", "[archimedes]") {
  constexpr unsigned kPage[] = {5, 66, 33, 48};
  for (unsigned code = 0; code < 4; ++code) {
    CAPTURE(code);
    Memc memory(0x80000u << code);
    memory.program(kControl | (code << 2));
    memory.program(Memc::kTranslator | 0x805);
    const unsigned offset = (kPage[code] << (12 + code)) + 39;
    CHECK(memory.translate(0x1000027, true, false) == offset);
    memory.program(Memc::kTranslator | 5);
    CHECK(memory.translate(0x1000027, false, false) == Memc::kAbort);
    CHECK(memory.translate(39, true, true) == offset);
    CHECK(memory.translate(Memc::kPhysical + (0x80000u << code) + 39, false, true) == 39);
    CHECK(memory.translate(Memc::kPhysical, true, false) == Memc::kAbort);
  }
}

TEST_CASE("MEMC protection levels, VLSI table 3", "[archimedes]") {
  Memc memory(0x80000);
  for (unsigned level = 0; level < 4; ++level) {
    memory.program(Memc::kTranslator | (level << 8));
    memory.program(kControl);
    CHECK(memory.translate(0, false, true) == 0);
    CHECK((memory.translate(0, true, false) == 0) == (level < 2));
    CHECK((memory.translate(0, true, true) == 0) == (level == 0));
    memory.program(kControl | Memc::kOsMode);
    CHECK(memory.translate(0, true, false) == 0);
    CHECK((memory.translate(0, true, true) == 0) == (level < 2));
  }
}

TEST_CASE("MEMC video and cursor bursts defer until a row boundary", "[archimedes]") {
  Memc memory(0x80000);
  memory.select(0);
  memory.select(Memc::kPhysical);
  memory.program(Memc::kRegisters | 12);
  memory.program(Memc::kRegisters | (1 << 17) | 4);
  memory.program(Memc::kRegisters | (2 << 17) | 12);
  memory.program(Memc::kRegisters | (3 << 17) | 20);
  memory.begin_display();
  CHECK(memory.video_dma() == 48);
  CHECK(memory.video_dma() == 16);
  CHECK(memory.cursor_dma() == 80);
  CHECK(memory.clocks(ArmCycle::S, 4) == 1);
  CHECK(memory.clocks(ArmCycle::S, 8) == 1);
  CHECK(memory.clocks(ArmCycle::S, 12) == 1);
  CHECK(memory.clocks(ArmCycle::S, 16) == 17);
  CHECK(memory.cursor_dma() == 96);
  CHECK(memory.clocks(ArmCycle::I) == 1);
  CHECK(memory.clocks(ArmCycle::N, 4) == 6);
  CHECK(memory.clocks(ArmCycle::I) == 1);
  CHECK(memory.clocks(ArmCycle::S, 16) == 1);
  CHECK(memory.clocks(ArmCycle::I) == 1);
  CHECK(memory.clocks(ArmCycle::S, 12) == 2);
}

TEST_CASE("MEMC double buffered sound and underrun", "[archimedes]") {
  Memc memory(0x80000);
  CHECK(memory.sound_irq());
  memory.program(Memc::kRegisters | (5 << 17) | 12);
  memory.program(Memc::kRegisters | (4 << 17) | 8);
  CHECK_FALSE(memory.sound_irq());
  memory.program(Memc::kRegisters | (6 << 17));
  CHECK(memory.sound_irq());
  CHECK(memory.sound_dma() == 32);
  memory.program(Memc::kRegisters | (5 << 17) | 20);
  memory.program(Memc::kRegisters | (4 << 17) | 16);
  CHECK(memory.sound_dma() == 48);
  CHECK(memory.sound_irq());
  CHECK(memory.sound_dma() == 64);
  CHECK(memory.sound_dma() == 80);
  CHECK(memory.sound_dma() == 64);
}
} // namespace
