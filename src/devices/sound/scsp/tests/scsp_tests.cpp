// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/scsp/scsp.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <memory>

using vitrine::devices::Scsp;

namespace {

std::unique_ptr<Scsp> chip() {
  auto made = std::make_unique<Scsp>();
  made->reset();
  return made;
}
void sample(Scsp& scsp) {
  while (!scsp.step()) {
  }
}

} // namespace

TEST_CASE("SCSP: a timer asks for the 68000's attention", "[scsp]") {
  const auto scsp = chip();
  scsp->write(0x424, 0x40, 0xFFFF); // timer A has level 1
  scsp->write(0x41E, 0x40, 0xFFFF);
  scsp->write(0x418, 0xF0, 0xFFFF);
  CHECK(scsp->interrupt_level() == 0);
  int samples = 0;
  while (scsp->interrupt_level() == 0 && samples < 100) {
    sample(*scsp);
    ++samples;
  }
  CHECK(samples >= 14);
  CHECK(samples <= 18);
  CHECK(scsp->interrupt_level() == 1);
}

TEST_CASE("SCSP: its DMA finds nothing past its 512K", "[scsp]") {
  const auto scsp = chip();
  const auto memory = scsp->memory();
  memory[0] = 0x12;
  memory[1] = 0x34;
  const auto move = [&](std::uint32_t place, bool to_memory) {
    scsp->write(0x412, static_cast<std::uint16_t>(place), 0xFFFF);
    scsp->write(0x414, static_cast<std::uint16_t>(place >> 16 << 12 | 0x004), 0xFFFF); // a slot's loop start
    scsp->write(0x416, static_cast<std::uint16_t>(0x1000 | (to_memory ? 0x2000 : 0) | 2), 0xFFFF);
  };
  move(0, false);
  CHECK(scsp->read(4) == 0x1234);
  move(0x80000, true);
  CHECK(memory[0] == 0x12);
  move(0x80000, false);
  CHECK(scsp->read(4) == 0);
}

TEST_CASE("SCSP: a slot plays a loop of samples", "[scsp]") {
  const auto scsp = chip();
  const auto memory = scsp->memory();
  for (std::size_t at = 0; at < 64; ++at) {
    const std::uint16_t value = at < 32 ? 0x4000 : 0xC000;
    memory[0x1000 + at * 2] = static_cast<std::uint8_t>(value >> 8);
    memory[0x1001 + at * 2] = static_cast<std::uint8_t>(value);
  }
  const auto loudest = [&] {
    int most = 0;
    for (int count = 0; count < 500; ++count) {
      sample(*scsp);
      most = std::max(most, std::abs(int{scsp->left()}));
    }
    return most;
  };
  scsp->write(0x400, 0x20F, 0xFFFF); // the whole volume
  CHECK(loudest() == 0);
  scsp->write(0x02, 0x1000, 0xFFFF);
  scsp->write(0x04, 0, 0xFFFF);
  scsp->write(0x06, 64, 0xFFFF);
  scsp->write(0x08, 0x1F, 0xFFFF);
  scsp->write(0x0A, 0x1F, 0xFFFF);
  scsp->write(0x16, 0xE000, 0xFFFF);
  scsp->write(0x00, 0x1820, 0xFFFF); // on, with a loop
  CHECK(loudest() > 1000);
  scsp->write(0x00, 0x1020, 0xFFFF); // off
  loudest();
  CHECK(loudest() < 16);
}
