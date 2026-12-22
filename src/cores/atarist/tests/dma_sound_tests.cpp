// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atarist/dma_sound.h"

#include <catch2/catch_test_macros.hpp>

namespace vitrine::cores::atarist {
TEST_CASE("STE sample counter, Timer A end pulse and rotating Microwire mask", "[atarist]") {
  DmaSound sound(8000000);
  devices::Mc68901 mfp;
  std::array<std::uint8_t, 4> ram{0x40, 0xc0, 0x20, 0xe0};
  sound.access(0x24, true, 7);
  sound.access(0x25, true, 0xff);
  sound.access(0x22, true, 4);
  sound.access(0x23, true, 1);
  sound.advance(8, 8, ram, mfp);
  CHECK(sound.access(0x24, false, 0) == 15);
  sound.advance(120, 128, ram, mfp);
  CHECK(sound.access(0x24, false, 0) == 7);
  mfp.write(devices::Mc68901::kTadr, 2);
  mfp.write(devices::Mc68901::kTacr, 8);
  sound.access(0x13, true, 4);
  sound.access(0x21, true, 3);
  sound.access(1, true, 1);
  mfp.set_timer_input(0, true);
  sound.advance(160, 288, ram, mfp);
  CHECK(sound.access(0x0d, false, 0) == 2);
  CHECK(sound.playing());
  sound.advance(160, 448, ram, mfp);
  CHECK_FALSE(sound.playing());
  CHECK(mfp.read(devices::Mc68901::kTadr) == 1);
  sound.access(1, true, 3);
  mfp.set_timer_input(0, true);
  CHECK_FALSE(sound.advance(160, 608, ram, mfp));
  CHECK(sound.advance(160, 768, ram, mfp));
  CHECK(sound.playing());
  CHECK(sound.access(0x0d, false, 0) == 0);
}
} // namespace vitrine::cores::atarist
