// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robbbert, Nigel Barnes
// Derived from: MAME @ db241df3f0 src/lib/formats/camplynx_cas.cpp (the .tap signal)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The signal of a Lynx .tap, made as MAME's camplynx_cas.cpp makes it (BSD-3-Clause, Robert and Nigel Barnes):
// 555 zero bytes then &A5 before every file, and again before its data when the file has a name; each bit is
// a high half and a low half, four samples of each for a 1 and two for a 0. The periods here are in 3.5 MHz
// T-states, the tape deck's reference, so the same file plays at both tape speeds with only the half-periods
// changing (a 48K tape at its own speed loads on a 128K after TAPE 0).

#include "cores/lynx/tap.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <string>

namespace vitrine::cores::lynx {

namespace {

using devices::TapeBlock;
using devices::TapeBlockType;
using devices::TapeInfo;

// The lead-in before every file and its data: 555 zero bytes and the &A5 sync.
constexpr int kLeadInBytes = 555;

std::uint16_t word_at(std::span<const std::uint8_t> data, std::size_t at) {
  return static_cast<std::uint16_t>(data[at] | (data[at + 1] << 8));
}

// The emitter: a half-period at `tstates` (3.5 MHz T-states), carrying the fraction so a long run keeps its
// exact rate, and the level of each half (high first, as MAME's put_samples writes a bit).
struct Emitter {
  TapeBlock& block;
  double carry = 0.0;
  bool high = true;

  explicit Emitter(TapeBlock& b) : block(b) {}

  void half(double tstates) {
    carry += tstates;
    const auto whole = static_cast<int>(carry);
    carry -= whole;
    block.periods.push_back(whole);
    block.levels.push_back(high ? 1 : 0);
    high = !high;
  }
  // A bit: its high half then its low half.
  void bit(bool one) {
    const double half_tstates = one ? 4.0 * 3'500'000.0 / sample_rate : 2.0 * 3'500'000.0 / sample_rate;
    half(half_tstates);
    half(half_tstates);
  }
  void byte(std::uint8_t value) {
    for (int bit_index = 7; bit_index >= 0; --bit_index) {
      bit(((value >> bit_index) & 1) != 0);
    }
  }
  int sample_rate = 4000;
};

} // namespace

bool is_lynx_tap(std::span<const std::uint8_t> data) {
  // No signature, like the Spectrum's .tap: a .tap with no other reader's marker is the Lynx's.
  if (data.size() < 2) {
    return false;
  }
  for (const auto b : data) {
    if (b != 0x00 && b != 0xA5 && b != 0x22) {
      return true;  // a byte that is not lead-in or a marker: a named file's first letter
    }
  }
  return false;
}

std::vector<TapeBlock> read_lynx_tap(std::span<const std::uint8_t> data, int sample_rate) {
  if (sample_rate != 4000 && sample_rate != 8000) {
    sample_rate = 4000;
  }
  std::vector<TapeBlock> out;
  std::size_t at = 0;

  // A lead-in and sync, then (for a named file) the name and a second lead-in and sync.
  const auto lead_in = [&](Emitter& e) {
    for (int i = 0; i < kLeadInBytes; ++i) {
      e.byte(0x00);
    }
    e.byte(0xA5);
  };

  while (at < data.size()) {
    TapeBlock block;
    block.type = TapeBlockType::PureData;
    Emitter e{block};
    e.sample_rate = sample_rate;

    lead_in(e);
    // (some tapes have a stray &A5 at the start of a file: ignored)
    while (at < data.size() && data[at] == 0xA5) {
      ++at;
    }
    if (at >= data.size()) {
      break;
    }

    std::string name;
    if (data[at] == 0x22) {
      // The name, as the machine reads it: the opening quote, the characters, the closing quote. It is on the
      // tape between the two lead-ins, so it goes into the signal before the second one.
      const auto name_start = at + 1;
      std::size_t name_end = name_start;
      while (name_end < data.size() && data[name_end] != 0x22) {
        ++name_end;
      }
      name.assign(data.begin() + static_cast<std::ptrdiff_t>(name_start),
                  data.begin() + static_cast<std::ptrdiff_t>(name_end));
      for (std::size_t i = at; i <= name_end && i < data.size(); ++i) {
        e.byte(data[i]);
      }
      // the second lead-in and sync, then the data (beginning with the file's type letter)
      lead_in(e);
      at = name_end < data.size() ? name_end + 1 : name_end;
      const auto type = at < data.size() ? data[at] : 0;
      const std::string type_name = type == 'M' ? "machine code" : type == 'B' ? "BASIC" : "data";
      block.add_info(TapeInfo::Title, "\"" + name + "\" " + type_name + " file");
      block.add_info(TapeInfo::Program, name);
    } else {
      block.add_info(TapeInfo::Title, "unnamed file");
    }

    // The data: its type letter and the rest, whose length the letter gives.
    const auto type = at < data.size() ? data[at] : 0;
    std::size_t size = 0;
    if (type == 'A' && at + 4 < data.size()) {
      size = 5 + word_at(data, at + 3) + 12;
    } else if (type == 'B' && at + 2 < data.size()) {
      size = 3 + word_at(data, at + 1) + 3;
    } else if (type == 'M' && at + 2 < data.size()) {
      size = 3 + word_at(data, at + 1) + 7;
    } else {
      size = data.size() - at;  // a damaged or unknown file: the rest of the image
    }
    if (size > data.size() - at) {
      size = data.size() - at;
    }
    block.data.assign(data.begin() + static_cast<std::ptrdiff_t>(at),
                      data.begin() + static_cast<std::ptrdiff_t>(at + size));
    for (const auto byte : std::span(data.data() + at, size)) {
      e.byte(byte);
    }
    at += size;
    // (some tapes pad the end with zero bytes)
    while (at < data.size() && data[at] == 0x00) {
      ++at;
    }

    if (!block.periods.empty()) {
      block.initial_level = false;
      out.push_back(std::move(block));
    }
  }
  return out;
}

} // namespace vitrine::cores::lynx
