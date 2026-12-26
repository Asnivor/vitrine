// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:F. Ulivi
// Derived from: MAME src/lib/formats/hti_tape.cpp (the file's layout, the lengths of the bits, the places of the
// holes, and how words are written over others)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew for Vitrine: see hti_tape.h.

#include "devices/storage/tape/formats/hti/hti_tape.h"

#include <array>
#include <bit>
#include <cstddef>
#include <iterator>
#include <utility>

namespace vitrine::devices {

namespace {

constexpr std::uint32_t kMagic = 0x48544930;    // "HTI0"
constexpr std::uint32_t kOldMagic = 0x5441434F; // "TACO"
constexpr std::uint32_t kTrackEnd = 0xFFFFFFFF;

constexpr HtiTape::Position thousandths(int inches_by_1000) {
  return static_cast<HtiTape::Position>(static_cast<std::int64_t>(inches_by_1000) * HtiTape::kInch / 1000);
}

// The holes: pairs 0.218 inch apart at 24, 36 and 48 inches, one at 72 where the tape to use begins; and at the far
// end single holes at 72, 48, 36 and 24 inches from it.
constexpr std::array<HtiTape::Position, 11> kHoles{
    thousandths(23891),      thousandths(24109),      thousandths(35891),      thousandths(36109),
    thousandths(47891),      thousandths(48109),      72 * HtiTape::kInch,     1752 * HtiTape::kInch,
    1776 * HtiTape::kInch,   1788 * HtiTape::kInch,   1800 * HtiTape::kInch,
};

class Reader {
public:
  explicit Reader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}
  [[nodiscard]] bool has(std::size_t count) const { return bytes_.size() - at_ >= count; }
  [[nodiscard]] std::uint32_t u32() {
    const std::uint32_t value = static_cast<std::uint32_t>(bytes_[at_]) | static_cast<std::uint32_t>(bytes_[at_ + 1]) << 8 |
                                static_cast<std::uint32_t>(bytes_[at_ + 2]) << 16 |
                                static_cast<std::uint32_t>(bytes_[at_ + 3]) << 24;
    at_ += 4;
    return value;
  }
  [[nodiscard]] std::uint16_t u16() {
    const auto value = static_cast<std::uint16_t>(bytes_[at_] | bytes_[at_ + 1] << 8);
    at_ += 2;
    return value;
  }

private:
  std::span<const std::uint8_t> bytes_;
  std::size_t at_ = 0;
};

constexpr std::uint32_t byte_swapped(std::uint32_t value) {
  return value >> 24 | (value >> 8 & 0x0000FF00) | (value << 8 & 0x00FF0000) | value << 24;
}

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
  for (int shift = 0; shift < 32; shift += 8) {
    out.push_back(static_cast<std::uint8_t>(value >> shift));
  }
}

} // namespace

HtiTape::Position HtiTape::word_length(Word word) {
  const int ones = std::popcount(word);
  return (kWordBits - ones) * kZeroBit + ones * kOneBit;
}

std::optional<HtiTape::Position> HtiTape::next_hole(Position position, bool forward) {
  if (forward) {
    for (const Position hole : kHoles) {
      if (hole > position) {
        return hole;
      }
    }
    return std::nullopt;
  }
  for (std::size_t index = kHoles.size(); index-- > 0;) {
    if (kHoles[index] < position) {
      return kHoles[index];
    }
  }
  return std::nullopt;
}

std::optional<HtiTape> HtiTape::read(std::span<const std::uint8_t> image) {
  Reader reader(image);
  if (!reader.has(4)) {
    return std::nullopt;
  }
  const std::uint32_t magic = byte_swapped(reader.u32()); // the magic alone is big-endian
  if (magic != kMagic && magic != kOldMagic) {
    return std::nullopt;
  }
  const bool old = magic == kOldMagic;
  HtiTape tape;
  for (Track& track : tape.tracks_) {
    // The older files left out a 1 that followed each word's sixteen bits: every word read moves what follows it
    // back by that bit.
    Position shift = 0;
    Position last_end = 0;
    for (;;) {
      if (!reader.has(4)) {
        return std::nullopt;
      }
      const std::uint32_t count = reader.u32();
      if (count == kTrackEnd) {
        break;
      }
      if (!reader.has(4) || !reader.has(4 + static_cast<std::size_t>(count) * 2)) {
        return std::nullopt;
      }
      Position position = static_cast<Position>(reader.u32()) + shift;
      for (std::uint32_t index = 0; index < count; ++index) {
        Word word = reader.u16();
        if (old) {
          constexpr Position kNewRecord = 16384; // far enough from the last word to be another record
          if (index == 0 && word == 0 && position - last_end > kNewRecord) {
            word = 1; // the record's preamble ends in the 1 that its reader waits for
          }
          shift -= kOneBit;
        }
        if (position < 0 || position > kLength) {
          return std::nullopt;
        }
        track.insert_or_assign(position, word);
        position += word_length(word);
        last_end = position;
      }
    }
  }
  return tape;
}

std::vector<std::uint8_t> HtiTape::write() const {
  std::vector<std::uint8_t> out;
  put_u32(out, byte_swapped(kMagic));
  for (const Track& track : tracks_) {
    auto word = track.begin();
    while (word != track.end()) {
      // a run of words that touch
      auto run_end = word;
      std::uint32_t count = 0;
      Position next = word->first;
      while (run_end != track.end() && run_end->first == next) {
        next = word_end(run_end);
        ++run_end;
        ++count;
      }
      put_u32(out, count);
      put_u32(out, static_cast<std::uint32_t>(word->first));
      for (; word != run_end; ++word) {
        out.push_back(static_cast<std::uint8_t>(word->second));
        out.push_back(static_cast<std::uint8_t>(word->second >> 8));
      }
    }
    put_u32(out, kTrackEnd);
  }
  return out;
}

HtiTape::Track::iterator HtiTape::word_at_or_after(Track& track, Position position) {
  auto word = track.lower_bound(position);
  if (word != track.begin()) {
    const auto before = std::prev(word);
    if (word_end(before) > position) {
      return before;
    }
  }
  return word;
}

HtiTape::Track::const_iterator HtiTape::word_at_or_after(const Track& track, Position position) {
  auto word = track.lower_bound(position);
  if (word != track.begin()) {
    const auto before = std::prev(word);
    if (word_end(before) > position) {
      return before;
    }
  }
  return word;
}

void HtiTape::write_word(unsigned track_number, Position start, Word word, bool forward) {
  Track& track = tracks_[track_number];
  const auto first = word_at_or_after(track, start);
  const Position end = start + word_length(word);
  auto after = track.lower_bound(end);
  track.erase(first, after);
  after = track.lower_bound(end);
  if (forward && after != track.end() && after->first - end >= kZeroBit * kWordBits) {
    track.insert_or_assign(end, Word{0});
  }
  track.insert_or_assign(start, word);
}

void HtiTape::write_gap(unsigned track_number, Position from, Position to) {
  if (from > to) {
    std::swap(from, to);
  }
  Track& track = tracks_[track_number];
  track.erase(word_at_or_after(track, from), track.lower_bound(to));
}

bool HtiTape::just_gap(unsigned track_number, Position from, Position to) const {
  if (from > to) {
    std::swap(from, to);
  }
  const Track& track = tracks_[track_number];
  return word_at_or_after(track, from) == track.lower_bound(to);
}

HtiTape::Track::const_iterator HtiTape::next_word(unsigned track_number, Position position, bool forward) const {
  const Track& track = tracks_[track_number];
  auto word = track.lower_bound(position);
  if (forward) {
    return word;
  }
  while (word != track.begin()) {
    --word;
    if (word_end(word) <= position) {
      return word;
    }
  }
  return track.end();
}

} // namespace vitrine::devices
