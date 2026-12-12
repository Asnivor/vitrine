// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// C64 TAP images (the format as documented with the C64 tape tools and VICE: a 20-byte header, then a byte
// a pulse), and pulses as a deck's blocks.

#include "devices/storage/tape/formats/c64tap/cbm_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <cmath>
#include <cstring>

namespace vitrine::devices {

namespace {

constexpr std::size_t kHeaderSize = 20;

// The clock a TAP's pulses were counted at, by its header's machine and video standard: a VIC-20's (machine 1) at
// its own clocks, else the C64's.
std::uint32_t tap_clock(std::uint8_t machine, std::uint8_t standard) {
  if (machine == 1) {
    return standard == 0 ? 1'108'405 : 1'022'727;  // the VIC-20: PAL, NTSC
  }
  switch (standard) {
    case 1:
    case 2: return 1'022'727;  // NTSC, old NTSC
    case 3: return 1'023'440;  // PAL-N (the Drean)
    default: return 985'248;   // PAL
  }
}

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

bool is_c64_tap(std::span<const std::uint8_t> data) {
  return data.size() >= kHeaderSize && std::memcmp(data.data(), "C64-TAPE-RAW", 12) == 0;
}

std::vector<std::uint32_t> read_c64_tap_pulses(std::span<const std::uint8_t> data, std::uint32_t cpu_hz) {
  if (!is_c64_tap(data)) {
    throw TapeFormatError("Not a C64 TAP image (no C64-TAPE-RAW signature).");
  }
  const int version = data[12];
  if (version > 2) {
    throw TapeFormatError("C64 TAP version " + std::to_string(version) + " is not known.");
  }
  const std::uint32_t clock = tap_clock(data[13], data[14]);
  const std::size_t size = static_cast<std::uint32_t>(data[16] | data[17] << 8 | data[18] << 16) |
                           static_cast<std::uint32_t>(data[19]) << 24;
  const std::size_t end = std::min(data.size(), kHeaderSize + size);
  // scaled by time when it was recorded at another clock
  const auto scale = [&](std::uint64_t c) -> std::uint32_t {
    return clock == cpu_hz ? static_cast<std::uint32_t>(c)
                           : static_cast<std::uint32_t>((c * cpu_hz + clock / 2) / clock);
  };
  std::vector<std::uint32_t> pulses;
  pulses.reserve(end - kHeaderSize);
  bool half = false;  // version 2: the half pulse waiting for its other half
  std::uint64_t first_half = 0;
  for (std::size_t i = kHeaderSize; i < end;) {
    std::uint64_t cycles;
    const std::uint8_t b = data[i++];
    if (b != 0) {
      cycles = static_cast<std::uint64_t>(b) * 8;
    } else if (version == 0) {
      cycles = 256 * 8;  // an overflow: longer than a byte can say
    } else {
      if (i + 3 > end) {
        break;
      }
      cycles = static_cast<std::uint64_t>(data[i] | data[i + 1] << 8 | data[i + 2] << 16);
      i += 3;
    }
    if (version == 2) {
      if (!half) {
        first_half = cycles;
        half = true;
        continue;
      }
      half = false;
      cycles += first_half;
    }
    pulses.push_back(scale(cycles));
  }
  return pulses;
}

std::vector<TapeBlock> c64_tape_blocks(std::span<const std::uint32_t> pulses, std::uint32_t cpu_hz) {
  const double factor = static_cast<double>(cpu_hz) / 3'500'000.0;  // as the deck scales
  const std::uint32_t gap = cpu_hz / 10;
  std::vector<TapeBlock> blocks;
  const auto add_pulse = [&](TapeBlock& b, std::uint32_t c) {
    const std::uint32_t high = c / 2;
    b.add_period(tstates_for(c - high, factor), false);
    b.add_period(tstates_for(high, factor), true);
  };
  const auto finish = [&](TapeBlock& b, std::span<const std::uint32_t> run) {
    if (b.periods.empty()) {
      return;
    }
    b.initial_level = true;
    const auto records = cbm_tape::decode(run);
    if (records.empty()) {
      b.type = TapeBlockType::C64TurboData;
      b.add_info(TapeInfo::PulseCount, std::to_string(run.size()));
    } else {
      b.type = TapeBlockType::C64RomData;
      // the first good record's payload (a header's, or a program's)
      const cbm_tape::Record* best = &records.front();
      for (const auto& r : records) {
        if (r.checksum_ok) {
          best = &r;
          break;
        }
      }
      b.data = best->payload;
      if (const auto h = cbm_tape::header(best->payload)) {
        b.add_info(TapeInfo::Program, h->name);
      } else {
        b.add_info(TapeInfo::DataBytes, std::to_string(best->payload.size()));
      }
    }
    blocks.push_back(std::move(b));
  };
  TapeBlock current;
  std::size_t run_start = 0;
  for (std::size_t i = 0; i < pulses.size(); ++i) {
    const auto c = pulses[i];
    if (c >= gap) {
      finish(current, pulses.subspan(run_start, i - run_start));
      current = TapeBlock{};
      TapeBlock pause;
      pause.type = TapeBlockType::Pause;
      pause.initial_level = true;
      add_pulse(pause, c);
      pause.pause_ms = static_cast<int>(static_cast<std::uint64_t>(c) * 1000 / cpu_hz);
      pause.add_info(TapeInfo::PauseAfterData, std::to_string(pause.pause_ms) + " ms");
      blocks.push_back(std::move(pause));
      run_start = i + 1;
      continue;
    }
    add_pulse(current, c);
  }
  finish(current, pulses.subspan(run_start));
  return blocks;
}

std::vector<TapeBlock> read_c64_tap(std::span<const std::uint8_t> data, std::uint32_t cpu_hz) {
  return c64_tape_blocks(read_c64_tap_pulses(data, cpu_hz), cpu_hz);
}

} // namespace vitrine::devices
