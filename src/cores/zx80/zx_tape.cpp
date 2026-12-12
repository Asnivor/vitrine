// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zx80/zx_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace vitrine::cores::zx80 {

namespace {

using devices::TapeBlock;
using devices::TapeBlockType;

// Many of the ROM's own tape routines are read with a loop that counts in ~43-51 T-state steps, so the
// periods below are chosen on that scale: the loader takes a high pulse shorter than about 24 counts as a 0
// and a longer one as a 1, and needs the gap between bits to last at least 26 counts.
constexpr int kQuiet = 2'000'000;  // the lead-in before the data: about half a second, in 3.5 MHz T-states
constexpr int kZeroHigh = 855;     // a 0's high pulse
constexpr int kOneHigh = 1'710;    // a 1's high pulse
constexpr int kGap = 2'000;        // the low gap after each bit

} // namespace

bool is_rom_tape_name(std::string_view name) {
  std::string lower(name);
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return lower.ends_with(".o") || lower.ends_with(".p");
}

std::vector<TapeBlock> rom_tape(std::span<const std::uint8_t> data, bool zx81, const std::string& title) {
  if (data.empty()) {
    throw devices::TapeFormatError("the tape file is empty");
  }
  TapeBlock block;
  block.type = TapeBlockType::PureData;
  block.data.assign(data.begin(), data.end());
  block.add_info(devices::TapeInfo::Title, title);
  block.add_info(devices::TapeInfo::DataBytes, std::to_string(data.size()));
  // the lead-in: low, with no edge for the loader's quiet-period count
  block.add_period(kQuiet, false);
  for (const auto byte : data) {
    for (int bit = 7; bit >= 0; --bit) {
      const bool one = ((byte >> bit) & 1) != 0;
      block.add_period(one ? kOneHigh : kZeroHigh, true);
      block.add_period(kGap, false);
    }
  }
  // (the ROM's loader stops by the loaded display-file cursor, so no trailer is needed; a last quiet period
  // keeps the deck sounding finished)
  block.add_period(kQuiet, false);
  (void)zx81;
  return {block};
}

} // namespace vitrine::cores::zx80
