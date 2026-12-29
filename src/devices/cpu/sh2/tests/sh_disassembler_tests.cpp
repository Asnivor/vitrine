// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/sh2/sh_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using vitrine::devices::sh_disassemble;

TEST_CASE("SH: a listing", "[sh1][sh2]") {
  struct Line {
    std::uint32_t code;
    const char* text;
  };
  constexpr std::uint32_t kPlace = 0x1002;
  constexpr Line kLines[] = {{0x0009, "nop"},
                             {0x6EF6, "mov.l @r15+, r14"},
                             {0x0126, "mov.l r2, @(r0,r1)"},
                             {0x1F42, "mov.l r4, @(8,r15)"},
                             {0x8512, "mov.w @(4,r1), r0"},
                             {0x81F7, "mov.w r0, @(14,r15)"},
                             {0xC41B, "mov.b @(01Bh,gbr), r0"},
                             {0xC601, "mov.l @(004h,gbr), r0"},
                             {0x7FF4, "add #-12, r15"},
                             {0xC9F0, "and #F0h, r0"},
                             {0x9051, "mov.w @000010A8h, r0"},
                             {0xD101, "mov.l @00001008h, r1"},
                             {0x8BFD, "bf 00001000h"},
                             {0xAFFE, "bra 00001002h"},
                             {0xB7FF, "bsr 00002004h"},
                             {0x432B, "jmp @r3"},
                             {0x432F, "mac.w @r2+, @r3+"},
                             {0xFFFF, "???"}};
  for (const Line& line : kLines) {
    CHECK(sh_disassemble(kPlace, line.code, false) == line.text);
  }
  CHECK(sh_disassemble(kPlace, 0x4110, false) == "???");
  CHECK(sh_disassemble(kPlace, 0x4110, true) == "dt r1");
}
