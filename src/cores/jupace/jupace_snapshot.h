// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::jupace {

// A .ace snapshot: the Ace's memory from &2000 to &7FFF, run-length compressed, followed by an end marker.
// Most of TOSEC's Ace software is in this form. It needs a 16K machine or larger (the image covers the RAM
// packs' address range).
//
// The bytes at &2080 and &2100-&2140 are a CPU state area some programs wrote: the original machine's memory
// size at &2080 (0000, 4000, 8000 or C000), the register pairs below it (AF at &2100, BC at &2104, ...), the
// interrupt mode at &2130, the flip-flops at &2134 and &2138, I at &213C and R at &2140. Programs that
// ignore the convention leave rubbish there; the loader uses the registers only when the memory size looks
// like one, as MAME does.
struct AceSnapshot {
  std::array<std::uint8_t, 0x10000> memory{};  // &2000-&7FFF filled from the image
  bool registers = false;                      // the CPU area looks like one; the fields below are valid
  std::uint16_t af = 0, bc = 0, de = 0, hl = 0, ix = 0, iy = 0, pc = 0, sp = 0;
  std::uint16_t af2 = 0, bc2 = 0, de2 = 0, hl2 = 0;
  std::uint8_t interrupt_mode = 0, iff1 = 0, iff2 = 0, i = 0, r = 0;
  bool stack_pointer = false;  // the image's stack pointer is usable
};

// Decodes a .ace image. Throws std::runtime_error with a message for the user.
[[nodiscard]] AceSnapshot read_ace_snapshot(std::span<const std::uint8_t> data);

// Whether the image looks like a .ace (its first byte is not a tape signature; the format has none) - decided
// by the extension, as MAME does.
[[nodiscard]] bool is_ace_snapshot(std::span<const std::uint8_t> data);

} // namespace vitrine::cores::jupace
