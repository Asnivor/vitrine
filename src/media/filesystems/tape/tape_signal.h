// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/formats/tape_formats.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

// The bytes in a tape's signal, found from its pulses alone: a long tone, two pulses of sync and two pulses for each
// bit, as the ZX Spectrum's and the Amstrad CPC's ROMs and most of their games' loaders record. This is how a sound
// recording of a tape gives its files.

namespace vitrine::media {

struct SignalPart {
  std::size_t first = 0, last = 0; // its runs, the last one not included
  std::vector<std::uint8_t> bytes; // empty: pulses that aren't this kind of data
  int pilot = 0, pilot_count = 0;  // in T-states of 3.5 MHz; none: the block follows another without a tone
  int sync1 = 0, sync2 = 0;
  int zero = 0, one = 0;                   // half a bit
  int bits_in_last = 8;                    // of the last byte
  std::int64_t pause = 0;                  // the silence after it
  [[nodiscard]] bool is_rom_speed() const; // the Spectrum ROM's timing
};

// The whole signal in parts, in order. `exact`: every pulse is as an image gives it, so only what is exactly regular is
// data; otherwise it is a recording, and each pulse is a little out.
[[nodiscard]] std::vector<SignalPart> find_parts(std::span<const devices::SignalRun> runs, bool exact);

// A tape image's blocks, by the id of its format (registry/): empty if Vitrine can't play it as a signal.
[[nodiscard]] std::vector<devices::TapeBlock> tape_blocks(std::string_view format, std::span<const std::uint8_t> data);
[[nodiscard]] bool tape_blocks_known(std::string_view format); // whether it can
[[nodiscard]] bool is_sound(std::string_view format);          // a recording: WAV, CSW, WavPack

} // namespace vitrine::media
