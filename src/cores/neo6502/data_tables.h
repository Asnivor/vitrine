// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
//
// Derived from: neo6502-firmware core/firmware/common/include/{data,interface}, v1.3.0's tables

#pragma once

#include <array>
#include <cstdint>

namespace vitrine::neo6502 {

// The letters from 0x20, eight rows each.
extern const std::array<std::uint8_t, 768> kFont;
// Red, green and blue.
extern const std::array<std::uint8_t, 48> kDefaultPalette;
// Bytes across, rows, then the bits.
extern const std::array<std::uint8_t, 514> kLogoPicture;
extern const std::array<std::uint8_t, 722> kLogoText;
extern const std::array<std::uint8_t, 314> kLogoOlimex;
// The turtle, sixteen rows for each degree.
extern const std::array<std::uint16_t, 5760> kTurtle;
// Mouse pointers of 16 by 16; 0xFF: clear.
extern const std::array<std::uint8_t, 9984> kPointers;
// The pixel that points, in each.
extern const std::array<std::uint8_t, 78> kPointerSpots;
extern const std::array<std::uint8_t, 1024> kNoisePattern;
// The sound effects: frequencies and times, to 0xFFFF.
extern const std::array<std::uint16_t, 330> kEffects;
extern const std::array<std::uint16_t, 24> kEffectStarts;
// Keyboards: length, two letters, then modifiers, key and character to 0xFF.
extern const std::array<std::uint8_t, 771> kLocales;

inline constexpr int kPointerCount = 39;

} // namespace vitrine::neo6502
