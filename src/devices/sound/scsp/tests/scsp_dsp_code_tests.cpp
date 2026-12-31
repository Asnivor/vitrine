// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/recompiler/emitter.h"
#include "devices/sound/scsp/scsp_dsp.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

using namespace vitrine;

struct Dice {
  std::uint32_t seed;
  std::uint32_t operator()() {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
  }
};

struct Chip {
  devices::ScspDsp dsp;
  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x80000);
  int leaps = 0;

  void slot(bool may_leap) {
    const std::span<std::uint8_t, 0x80000> all(memory);
    if (may_leap && dsp.can_leap()) {
      dsp.leap(all);
      ++leaps;
      return;
    }
    for (int step = 0; step < 4; ++step) {
      dsp.step(all);
    }
  }
  std::vector<std::byte> state() {
    std::vector<std::byte> bytes;
    auto writer = emu::StateArchive::writer(bytes);
    dsp.sync_state(writer);
    return bytes;
  }
};

} // namespace

TEST_CASE("SCSP: the DSP's program as code of the host does the same", "[scsp]") {
  if (!devices::recompiler::Emitter::supported()) {
    SKIP("no code generator for this processor");
  }
  Dice dice{0x5EED};
  const auto plain = std::make_unique<Chip>(), quick = std::make_unique<Chip>();
  quick->dsp.use_recompiler(true);
  for (std::size_t at = 0; at < plain->memory.size(); ++at) {
    plain->memory[at] = quick->memory[at] = static_cast<std::uint8_t>(dice() >> 9);
  }
  const auto write = [&](std::uint32_t offset, std::uint32_t value) {
    plain->dsp.write(offset, static_cast<std::uint16_t>(value), 0xFFFF);
    quick->dsp.write(offset, static_cast<std::uint16_t>(value), 0xFFFF);
  };
  for (int program = 0; program < 60; ++program) {
    INFO("program " << program);
    plain->dsp.reset();
    quick->dsp.reset();
    const std::uint32_t length = program % 5 == 0 ? 128 : dice() % 128 + 1;
    for (std::uint32_t step = 0; step < length; ++step) {
      // Few write to the memory, and some do nothing.
      const bool nothing = dice() % 9 == 0, writes = dice() % 17 == 0;
      for (std::uint32_t part = 0; part < 4; ++part) {
        const std::uint32_t mask = nothing ? 0 : part == 2 && !writes ? 0xBFFF : 0xFFFF;
        write(0x800 + step * 8 + part * 2, dice() >> 7 & mask);
      }
    }
    for (std::uint32_t at = 0; at < 64; ++at) {
      write(0x700 + at * 2, dice() >> 5);
      write(0x780 + (at & 31) * 2, dice() >> 5);
    }
    const auto ring = static_cast<std::uint16_t>(dice() >> 11);
    plain->dsp.set_ring(ring);
    quick->dsp.set_ring(ring);
    for (int slot = 0; slot < 32 * 100; ++slot) {
      const unsigned way = dice() & 15;
      const auto level = static_cast<std::int32_t>(dice()) >> 12;
      const auto music = static_cast<std::int16_t>(dice() >> 3);
      for (Chip* const chip : {plain.get(), quick.get()}) {
        chip->dsp.mix(way, level);
        chip->dsp.set_input(way & 1, music);
      }
      plain->slot(false);
      quick->slot(true);
      if (slot > 32 * 60 && slot % 3 == 0) {
        REQUIRE((plain->state() == quick->state()));
      }
    }
    REQUIRE((plain->memory == quick->memory));
  }
  CHECK(quick->leaps > 60 * 32 * 20);
}
