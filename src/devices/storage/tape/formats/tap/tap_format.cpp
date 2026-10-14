// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Media/Tape/TAP/TapConverter.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// .tap: each block is a 2-byte length then the bytes as the ROM saves them (flag, data, checksum),
// replayed with the ROM's timings.

#include "devices/storage/tape/formats/tape_formats.h"

namespace vitrine::devices {

namespace {

constexpr int kPilot = 2168;
constexpr int kSync1 = 667;
constexpr int kSync2 = 735;
constexpr int kBit0 = 855;
constexpr int kBit1 = 1710;

} // namespace

std::vector<TapeBlock> read_tap(std::span<const std::uint8_t> data) {
  using namespace tape_detail;
  std::vector<TapeBlock> blocks;
  std::size_t pos = 0;
  while (pos < data.size()) {
    if (pos + 2 > data.size()) {
      break;
    }
    const int size = word(data, pos);
    pos += 2;
    if (size == 0) {
      break;  // probably invalid (or an end-of-file marker)
    }
    const auto payload = bytes(data, pos, static_cast<std::size_t>(size));
    pos += static_cast<std::size_t>(size);

    TapeBlock t;
    t.type = TapeBlockType::StandardSpeedData;
    describe_tap_block(t, payload);

    bool level = false;
    auto pulse = [&](int period) {
      level = !level;
      t.add_period(period, level);
    };
    // 8063 pilot pulses before a header (flag < 128), 3223 before data.
    const int pilot = !payload.empty() && payload[0] < 128 ? 8063 : 3223;
    for (int i = 0; i < pilot; ++i) {
      pulse(kPilot);
    }
    pulse(kSync1);
    pulse(kSync2);
    t.data_from = static_cast<int>(t.periods.size());
    t.bit0 = kBit0;
    for (const auto b : payload) {
      for (int bit = 0x80; bit != 0; bit >>= 1) {
        const int p = (b & bit) != 0 ? kBit1 : kBit0;
        pulse(p);
        pulse(p);
      }
    }
    t.data_to = static_cast<int>(t.periods.size());
    // A short inversion, then the rest of the default one-second pause.
    t.pause_ms = 1000;
    t.pause_tstates = translate_pause(t.pause_ms);
    pulse(3476);
    pulse(t.pause_tstates - 3476);
    t.data = payload;
    blocks.push_back(std::move(t));
  }
  return blocks;
}

} // namespace vitrine::devices
