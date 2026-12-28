// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Fabio Priuli
// Derived from: MAME @ db241df3f0 src/lib/formats/pc88_t88.cpp (T88 tags and serial framing)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/pc88_tape/pc88_tape.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::devices {
namespace {
constexpr int kTicks = 4800;
constexpr int kReference = 3'500'000;
constexpr std::string_view kSignature = "PC-8801 Tape Image(T88)";
enum Tag { kBlank = 0x100, kData, kSpace, kMark };

// One tick is a 2400 Hz half wave. Round only at edges, so long runs
// have the same duration as the original carrier.
class Signal {
public:
  void tone(bool mark, int ticks) {
    const int half = mark ? 1 : 2;
    while (ticks > 0) {
      const int duration = std::min(half, ticks);
      advance(duration);
      level_ = !level_;
      ticks -= duration;
    }
  }

  void advance(int ticks) {
    if (block_.periods.size() >= 8'000'000 || ticks < 0 || ticks > 300 * kTicks) {
      throw std::runtime_error("NEC cassette recording exceeds the supported length.");
    }
    const auto start = ticks_ * kReference / kTicks;
    ticks_ += ticks;
    if (ticks != 0) {
      block_.add_period(static_cast<int>(ticks_ * kReference / kTicks - start), level_);
    }
  }

  void bytes(std::span<const std::uint8_t> data, int mode) {
    const int ticks = (mode & 256) != 0 ? 4 : 8;
    const int bits = 5 + ((mode >> 2) & 3);
    const int stop = (mode & 192) == 64 ? ticks : (mode & 192) == 128 ? ticks * 3 / 2 : ticks * 2;
    for (auto value : data) {
      tone(false, ticks);
      bool parity = (mode & 32) == 0;
      for (int bit = 0; bit < bits; ++bit) {
        const bool mark = (value & (1 << bit)) != 0;
        parity ^= mark;
        tone(mark, ticks);
      }
      if ((mode & 16) != 0) {
        tone(parity, ticks);
      }
      tone(true, stop);
    }
  }

  TapeBlock block_;

private:
  bool level_ = false;
  std::int64_t ticks_ = 0;
};

// Where the monitor's file that `image` starts with ends, or its whole size: 3A, the address and its checksum, then
// blocks of 3A, a count, the bytes and theirs, to one of no bytes. The machine stops the tape after it.
std::size_t monitor_file_end(std::span<const std::uint8_t> image) {
  constexpr std::uint8_t kMark = 0x3A;
  if (image.size() < 8 || image[0] != kMark || static_cast<std::uint8_t>(image[1] + image[2] + image[3]) != 0) {
    return image.size();
  }
  std::size_t at = 4;
  while (at + 2 < image.size() && image[at] == kMark) {
    const std::size_t count = image[at + 1];
    at += count + 3;
    if (count == 0) {
      return at;
    }
  }
  return image.size();
}

int word(std::span<const std::uint8_t> bytes, int offset) { return bytes[offset] | (bytes[offset + 1] << 8); }
} // namespace

std::vector<TapeBlock> read_pc88_tape(std::span<const std::uint8_t> image, std::string_view name, bool fast) {
  Signal signal;
  signal.block_.type = TapeBlockType::DirectRecording;
  signal.block_.initial_level = false;
  if (image.size() >= 24 && std::equal(kSignature.begin(), kSignature.end(), image.begin())) {
    image = image.subspan(24);
    while (image.size() >= 4) {
      const int tag = word(image, 0);
      const auto size = static_cast<std::size_t>(word(image, 2));
      image = image.subspan(4);
      if (size > image.size()) {
        throw std::runtime_error("Truncated T88 record.");
      }
      const auto record = image.first(size);
      image = image.subspan(size);
      if (tag == 0) {
        break;
      }
      if (tag < kBlank || tag > kMark) {
        continue;
      }
      if (size < 8 || (tag == kData && size < 12) || word(record, 6) > 21) {
        throw std::runtime_error("Invalid T88 timing record.");
      }
      const int ticks = word(record, 4) + word(record, 6) * 65536;
      if (tag == kData) {
        signal.bytes(record.subspan(12), word(record, 10));
      } else if (tag == kBlank) {
        signal.advance(ticks);
      } else {
        signal.tone(tag == kMark, ticks);
      }
    }
  } else if (name.ends_with(".cmt") || name.ends_with(".CMT") || name.ends_with(".cas") || name.ends_with(".CAS")) {
    // The TOSEC Inufuto CMTs start with a colon and a load address.
    // Micom BASIC CAS has ten D3 bytes and a six-character name.
    const int mode = fast ? 0x1CC : 0xCC;
    signal.tone(false, kTicks);
    signal.tone(true, kTicks * 2);
    if (image.size() >= 16 && image.front() == 0xD3) {
      signal.bytes(image.first(16), mode);
      signal.tone(true, kTicks);
      image = image.subspan(16);
    }
    for (auto end = monitor_file_end(image); end < image.size(); end = monitor_file_end(image)) {
      signal.bytes(image.first(end), mode);
      signal.tone(true, kTicks * 2);
      image = image.subspan(end);
    }
    signal.bytes(image, mode);
    signal.tone(true, kTicks);
  } else {
    return read_tape(image);
  }
  if (signal.block_.periods.empty()) {
    throw std::runtime_error("The NEC tape contains no signal.");
  }
  std::vector<TapeBlock> result;
  result.push_back(std::move(signal.block_));
  return result;
}
} // namespace vitrine::devices
