// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders: Juergen Buchmueller, Nigel Barnes
// Derived from: MAME @ db241df3f0 src/mame/tangerine/microtan_m.cpp (the .m65 and .dmp snapshots and the .hex files)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// A Microtan 65's memory as a .dmp has it: the first 8K, a bit for each character cell that shows blocks, and the
// registers (PC low and high, P, A, X, Y, S).
inline constexpr std::size_t kMicrotanRam = 8192;
inline constexpr std::size_t kMicrotanChunky = 64;
inline constexpr std::size_t kMicrotanRegisters = 7;
inline constexpr std::size_t kMicrotanDump = kMicrotanRam + kMicrotanChunky + kMicrotanRegisters;
using MicrotanDump = std::array<std::uint8_t, kMicrotanDump>;

// The parts of a snapshot, in the image it was read from. A .dmp has only the memory, the cells and the registers.
struct MicrotanSnapshot {
  bool whole = false; // a .m65, with what follows
  std::span<const std::uint8_t> memory, chunky, registers;
  std::span<const std::uint8_t> via0, via1, latches; // 16 bytes each, of which the latches are 4
  std::uint8_t sound_control = 0;
  bool chunky_on = false;
  std::span<const std::uint8_t> sound0, sound1; // the AY-3-8910s' 16 registers
};

[[nodiscard]] bool is_microtan_snapshot(std::span<const std::uint8_t> image); // by its size
// `image` must be one.
[[nodiscard]] MicrotanSnapshot read_microtan_snapshot(std::span<const std::uint8_t> image);

// A .hex, Intel's or the Zillion emulator's, as a dump: zeros where it says nothing.
[[nodiscard]] MicrotanDump read_microtan_hex(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
