// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/tests/test_machine.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>

namespace vitrine::cores::zx::testing {

// Types a script as the shelf and `run --type` do, and runs for `frames` after it.
inline void play(cores::testing::TestMachine& machine, std::string_view script, int frames) {
  host::Typist typist(machine.session().core(), "zxspectrum");
  typist.type(script);
  while (typist.busy()) {
    auto input = machine.session().make_input();
    typist.fill(input);
    machine.session().run_frame(input);
  }
  machine.run(frames);
}

// Whether BASIC's 8x8 letters (its ROM's, from &3D00) spell `text` anywhere on the screen at &4000. `rom` and `ram` are
// the memory domains of the two.
inline bool shows(cores::testing::TestMachine& machine, std::string_view text, const std::string& rom = "ROM - BASIC",
                  const std::string& ram = "RAM - 4000-7FFF (Screen)") {
  constexpr int kColumns = 32;
  std::string screen;
  for (int row = 0; row < 24; ++row) {
    for (int column = 0; column < kColumns; ++column) {
      const auto cell = static_cast<std::uint16_t>(0x4000 | (row & 0x18) << 8 | (row & 7) << 5 | column);
      char found = '?';
      for (int glyph = 0; glyph < 96 && found == '?'; ++glyph) {
        bool same = true;
        for (int y = 0; y < 8 && same; ++y) {
          const auto letter = static_cast<std::uint16_t>(0x3D00 + glyph * 8 + y);
          same = machine.peek(letter, rom) ==
                 machine.peek(static_cast<std::uint16_t>((cell | y << 8) - 0x4000), ram);
        }
        if (same) {
          found = static_cast<char>(' ' + glyph);
        }
      }
      screen += found;
    }
  }
  INFO(screen);
  CHECK(screen.find(text) != std::string::npos);
  return screen.find(text) != std::string::npos;
}

} // namespace vitrine::cores::zx::testing
