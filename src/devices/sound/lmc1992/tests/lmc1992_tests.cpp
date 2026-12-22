// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/lmc1992/lmc1992.h"

#include <catch2/catch_test_macros.hpp>

namespace vitrine::devices {
TEST_CASE("LMC1992 selects the auxiliary input and attenuates each channel", "[lmc1992][atarist]") {
  Lmc1992 mixer;
  mixer.command(0);
  CHECK(mixer.mix(0, 1000, 2000) == 3000);
  mixer.command(0x400);
  CHECK(mixer.mix(0, 1000, 2000) == 1000);
  mixer.command(0x400 | (Lmc1992::kFrontRight << 6) | 10);
  CHECK(mixer.mix(1, 1000, 0) == 99);
  CHECK(mixer.mix(0, 1000, 0) == 1000);
}
} // namespace vitrine::devices
