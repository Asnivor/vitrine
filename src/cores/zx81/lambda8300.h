// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// What the Lambda 8300 (Lambda Electronics, 1983, also sold as the Power 3000, the DEF 3000, the Marathon 32K,
// the Tonel PC and more) does differently from the ZX81: docs/zx81.md, "The Lambda 8300".
namespace vitrine::cores::zx81 {

inline constexpr std::size_t kLambdaFontBytes = 512;

// The addresses of the cassette routines in a BASIC ROM, for the deck's automatic start and stop, flash loading
// and the shortened leader.
struct TapeRoutines {
  std::uint16_t load;            // LOAD's entry
  std::uint16_t read_byte;       // reads one byte into C
  std::uint16_t wait_for_burst;  // the wait for the byte's first pulse
  std::uint16_t found_leader;    // where the wait for the leader's end goes on
  std::uint16_t return_byte;     // the byte reader's RET
  std::uint16_t leader_return;   // the return address of the call that waits out the leader
  std::uint16_t restore_display; // the program is in: the picture comes back
};
inline constexpr TapeRoutines kSinclairTape{0x0340, 0x034C, 0x0350, 0x035F, 0x03A1, 0x034A, 0x0207};
// From a disassembly of the Lambda's ROM, whose routines are the ZX81's moved about.
inline constexpr TapeRoutines kLambdaTape{0x19E8, 0x198C, 0x19AB, 0x19BC, 0x19AA, 0x19F2, 0x12A9};

// The colour module's memory: a byte for each of the display file's, found with the low ten bits of its address.
inline constexpr std::size_t kLambdaColorBytes = 1024;
// The eight colours. The module's own order is not recorded anywhere we know of; the ROM's defaults (INK 7 on
// PAPER 0, with the monochrome picture white on black) fix white and black, and the rest are taken to be the
// usual one bit each for blue, red and green.
inline constexpr std::array<std::uint32_t, 8> kLambdaColors{0xFF000000, 0xFF0000FF, 0xFFFF0000, 0xFFFF00FF,
                                                            0xFF00FF00, 0xFF00FFFF, 0xFFFFFF00, 0xFFFFFFFF};

std::vector<emu::KeyboardRow> lambda_keyboard_rows();

} // namespace vitrine::cores::zx81
