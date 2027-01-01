// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/z80_tape_skip.h"
#include "devices/cpu/z80/z80.h"

#include <array>
#include <cstdint>

namespace vitrine::cores {

// The waits of Sinclair's tape routine, for Z80TapeSkip: the ZX80's (&0222) and the ZX81's (&034C), which differ only
// in the registers that they use. A bit is a few pulses and a silence. The routine waits for the first pulse, then
// looks every 51 T-states until 26 looks in a row have found nothing; how long all that took is the bit.
namespace zx_tape_loops {

struct NoMachine {};
using Registers = devices::Z80<NoMachine>; // for its registers' numbers

// LD A,&7F; IN A,(&FE); RRA; JR NC,break; RLA; RLA; JR NC
inline constexpr std::array<std::uint8_t, 11> kFirstPulse80 = {0x3E, 0x7F, 0xDB, 0xFE, 0x1F, 0x30,
                                                              0x24, 0x17, 0x17, 0x30, 0xF5};
// The same with OUT (&FF),A, going on to the bit at a pulse, and giving up after 256 passes: DJNZ
inline constexpr std::array<std::uint8_t, 15> kFirstPulse81 = {0x3E, 0x7F, 0xDB, 0xFE, 0xD3, 0xFF, 0x1F, 0x30,
                                                              0x49, 0x17, 0x17, 0x38, 0x28, 0x10, 0xF1};
// LD B,26; DEC C; IN A,(&FE); RLA; BIT 7,C; LD A,C; JR C: round again while there is a pulse
inline constexpr std::array<std::uint8_t, 11> kPulse80 = {0x06, 0x1A, 0x0D, 0xDB, 0xFE, 0x17,
                                                         0xCB, 0x79, 0x79, 0x38, 0xF5};
inline constexpr std::array<std::uint8_t, 11> kPulse81 = {0x06, 0x1A, 0x1D, 0xDB, 0xFE, 0x17,
                                                         0xCB, 0x7B, 0x7B, 0x38, 0xF5};
// From the DEC on, with DJNZ: the 26 looks at the silence
inline constexpr std::array<std::uint8_t, 11> kSilence80 = {0x0D, 0xDB, 0xFE, 0x17, 0xCB, 0x79,
                                                           0x79, 0x38, 0xF5, 0x10, 0xF5};
inline constexpr std::array<std::uint8_t, 11> kSilence81 = {0x1D, 0xDB, 0xFE, 0x17, 0xCB, 0x7B,
                                                           0x7B, 0x38, 0xF5, 0x10, 0xF5};

inline constexpr std::array<Z80TapeSkip::PollLoop, 6> kLoops = {{
    {.code = kFirstPulse80, .cycles = 49, .fetches = 7, .look = 2},
    {.code = kFirstPulse81,
     .cycles = 68,
     .fetches = 9,
     .counter = Registers::B,
     .step = -1,
     .look = 2,
     .ends_at_zero = true},
    {.code = kPulse80, .cycles = 50, .fetches = 8, .counter = Registers::C, .step = -1, .look = 3},
    {.code = kPulse81, .cycles = 50, .fetches = 8, .counter = Registers::E, .step = -1, .look = 3},
    {.code = kSilence80,
     .cycles = 51,
     .fetches = 8,
     .counter = Registers::B,
     .step = -1,
     .look = 1,
     .ends_at_zero = true,
     .second = Registers::C},
    {.code = kSilence81,
     .cycles = 51,
     .fetches = 8,
     .counter = Registers::B,
     .step = -1,
     .look = 1,
     .ends_at_zero = true,
     .second = Registers::E},
}};

} // namespace zx_tape_loops

} // namespace vitrine::cores
