// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// C16 TAP images (the format as documented with VICE and the tape tools: the C64 TAP's header with the signature
// "C16-TAPE-RAW", pulses counted in the TED's single clock; version 2 half waves).

#include "cores/c16/tape_media.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vitrine::cores::c16 {

namespace {

constexpr std::size_t kHeaderSize = 20;
// the TAP clock: the TED's single clock (VICE's tap.c)
constexpr double kPalTapHz = 17'734'475.0 / 20.0;
constexpr double kNtscTapHz = 14'318'180.0 / 16.0;

// T-states for `cycles` cycles: the fewest the deck's scaling (int(t * factor)) turns back into exactly them.
int tstates_for(std::uint32_t cycles, double factor) {
  auto t = static_cast<std::int64_t>(std::ceil(cycles / factor));
  while (t > 0 && static_cast<std::int64_t>(static_cast<double>(t - 1) * factor) >= cycles) {
    --t;
  }
  while (static_cast<std::int64_t>(static_cast<double>(t) * factor) < cycles) {
    ++t;
  }
  return static_cast<int>(t);
}

} // namespace

bool is_c16_tap(std::span<const std::uint8_t> image) {
  return image.size() >= kHeaderSize && std::memcmp(image.data(), "C16-TAPE-RAW", 12) == 0;
}

std::vector<std::uint32_t> c16_tap_half_waves(std::span<const std::uint8_t> image, double double_clock_hz) {
  if (!is_c16_tap(image)) {
    throw devices::TapeFormatError("Not a C16 TAP image (no C16-TAPE-RAW signature).");
  }
  const int version = image[12];
  if (version > 2) {
    throw devices::TapeFormatError("C16 TAP version " + std::to_string(version) + " is not known.");
  }
  const double tap_hz = image[14] == 1 ? kNtscTapHz : kPalTapHz;
  // a TAP cycle is two of the machine's (double-clock) cycles on its own standard; scaled by time on the other
  const double scale = 2.0 * double_clock_hz / (2.0 * tap_hz);
  const std::size_t size = static_cast<std::uint32_t>(image[16] | image[17] << 8 | image[18] << 16) |
                           static_cast<std::uint32_t>(image[19]) << 24;
  const std::size_t end = std::min(image.size(), kHeaderSize + size);
  std::vector<std::uint32_t> halves;
  halves.reserve((end - kHeaderSize) * (version == 2 ? 1 : 2));
  for (std::size_t i = kHeaderSize; i < end;) {
    std::uint64_t tap_cycles;
    const std::uint8_t b = image[i++];
    if (b != 0) {
      tap_cycles = static_cast<std::uint64_t>(b) * 8;
    } else if (version == 0) {
      tap_cycles = 256 * 8;
    } else {
      if (i + 3 > end) {
        break;
      }
      tap_cycles = static_cast<std::uint64_t>(image[i] | image[i + 1] << 8 | image[i + 2] << 16);
      i += 3;
    }
    const auto cycles = static_cast<std::uint32_t>(std::llround(static_cast<double>(tap_cycles) * scale));
    if (version == 2) {
      halves.push_back(cycles);
    } else {
      // a whole wave, two equal halves
      halves.push_back(cycles / 2);
      halves.push_back(cycles - cycles / 2);
    }
  }
  return halves;
}

std::vector<devices::TapeBlock> c16_tape_blocks(std::span<const std::uint32_t> half_waves, double double_clock_hz) {
  const double factor = double_clock_hz / 3'500'000.0;  // as the deck scales
  const auto gap = static_cast<std::uint32_t>(double_clock_hz / 10);
  std::vector<devices::TapeBlock> blocks;
  devices::TapeBlock current;
  current.type = devices::TapeBlockType::C64TurboData;
  // The KERNAL measures each wave's low half, from its falling edge, and takes the high half after it to be the
  // same length: a wave starts low. An image's first half wave (its leading pause included) is a low one.
  bool level = false;
  std::size_t pulses = 0;
  const auto finish = [&] {
    if (!current.periods.empty()) {
      current.add_info(devices::TapeInfo::PulseCount, std::to_string(pulses));
      blocks.push_back(std::move(current));
    }
    current = devices::TapeBlock{};
    current.type = devices::TapeBlockType::C64TurboData;
    current.initial_level = level;
    pulses = 0;
  };
  current.initial_level = level;
  for (const auto c : half_waves) {
    if (c >= gap) {
      finish();
      devices::TapeBlock pause;
      pause.type = devices::TapeBlockType::Pause;
      pause.initial_level = level;
      pause.add_period(tstates_for(c, factor), level);
      pause.pause_ms = static_cast<int>(static_cast<double>(c) * 1000.0 / double_clock_hz);
      pause.add_info(devices::TapeInfo::PauseAfterData, std::to_string(pause.pause_ms) + " ms");
      blocks.push_back(std::move(pause));
      level = !level;
      current.initial_level = level;
      continue;
    }
    current.add_period(tstates_for(c, factor), level);
    level = !level;
    ++pulses;
  }
  finish();
  return blocks;
}

std::vector<std::uint8_t> write_c16_tap(std::span<const devices::TapeBlock> blocks, double double_clock_hz, bool ntsc) {
  std::vector<std::uint8_t> out(kHeaderSize, 0);
  std::memcpy(out.data(), "C16-TAPE-RAW", 12);
  out[12] = 2;  // half waves
  out[13] = 2;  // the C16
  out[14] = ntsc ? 1 : 0;
  const double tap_hz = ntsc ? kNtscTapHz : kPalTapHz;
  for (const auto& b : blocks) {
    for (const int t : b.periods) {
      // T-states to TAP cycles
      const auto c = static_cast<std::uint64_t>(std::llround(static_cast<double>(t) * tap_hz / 3'500'000.0));
      if (c / 8 >= 1 && c / 8 <= 255) {
        out.push_back(static_cast<std::uint8_t>(c / 8));
      } else {
        const auto v = static_cast<std::uint32_t>(std::min<std::uint64_t>(c, 0xFFFFFF));
        out.push_back(0);
        out.push_back(static_cast<std::uint8_t>(v));
        out.push_back(static_cast<std::uint8_t>(v >> 8));
        out.push_back(static_cast<std::uint8_t>(v >> 16));
      }
    }
  }
  const auto size = static_cast<std::uint32_t>(out.size() - kHeaderSize);
  out[16] = static_cast<std::uint8_t>(size);
  out[17] = static_cast<std::uint8_t>(size >> 8);
  out[18] = static_cast<std::uint8_t>(size >> 16);
  out[19] = static_cast<std::uint8_t>(size >> 24);
  (void)double_clock_hz;
  return out;
}

} // namespace vitrine::cores::c16
