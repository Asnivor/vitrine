// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::microvision {

// The processor, which every cartridge brings with its program inside.
enum class Chip : std::uint8_t { Tms1100, I8021 };
inline constexpr std::size_t kTms1100Size = 0x800;
inline constexpr std::size_t kI8021Size = 0x400;
inline constexpr int kTms1100Clock = 500'000;
inline constexpr int kI8021Clock = 3'000'000;

// What else is different from one cartridge to the next.
struct Cartridge {
  Chip chip = Chip::Tms1100;
  int clock_hz = kTms1100Clock;
  bool straight = false;    // the TMS1100's outputs have the accumulator's bits as they are; else the other way round
  bool knob = false;        // it has the parts that read the knob
  unsigned buttons = 0xFFF; // those that its front lets a finger through to: bit 0 is the last, bit 11 the first
};

// Of a program of either size. An unknown one is taken for an ordinary TMS1100 or 8021 without the knob.
[[nodiscard]] Cartridge read_cartridge(std::span<const std::uint8_t> image);

} // namespace vitrine::cores::microvision
