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

// Sinclair's tape code, the same on the ZX80 and the ZX81: each bit is a burst of pulses (about 150 us high and
// 150 us low each), 4 for a 0 and 9 for a 1, then a quiet gap of about 1300 us; bytes most significant bit first.
// Periods in 3.5 MHz T-states.
constexpr int kQuiet = 3'500'000;  // the silence before and after the data: a second
constexpr int kPulse = 525;        // 150 us, a pulse's high and its low half each
constexpr int kGap = 4'550;        // 1300 us after each bit's burst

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
  // the 8K ROM (a .P) reads a name first: one character with bit 7 set ends it, and LOAD "" takes any name. The
  // 4K ROM's .O has none: its bytes go from &4000 up.
  std::vector<std::uint8_t> bytes;
  if (zx81) {
    bytes.push_back(0xB5);  // "P", the last of the name
  }
  bytes.insert(bytes.end(), data.begin(), data.end());
  block.add_period(kQuiet, false);
  for (const auto byte : bytes) {
    for (int bit = 7; bit >= 0; --bit) {
      const int pulses = ((byte >> bit) & 1) != 0 ? 9 : 4;
      for (int p = 0; p < pulses; ++p) {
        block.add_period(kPulse, true);
        block.add_period(p + 1 == pulses ? kGap : kPulse, false);
      }
    }
  }
  block.add_period(kQuiet, false);
  return {block};
}

} // namespace vitrine::cores::zx80
