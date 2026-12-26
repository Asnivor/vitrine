// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:F. Ulivi
// Derived from: MAME src/lib/formats/hti_tape.cpp and hti_tape.h (the file's layout, the lengths of the bits, the
// places of the holes, and how words are written over others)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew for Vitrine: only the
// two-track format of 16-bit words that the HP-85 uses, read from and written to memory.

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::devices {

// A DC100 cartridge as MAME's "HTI" image keeps it: for each of the two tracks, the words of 16 bits that are on the
// tape and where each begins. A position is a distance from the tape's start, in units of 1/(968*1024) inch. A bit is
// a stretch of tape between two flux reversals, a long one for 1 and a short one for 0 (delta-distance modulation), so
// a word's length depends on its bits. Tape with no word on it is a gap: erased.
//
// The file: "HTI0", then for each track its runs of adjoining words (u32 count, u32 position, the words, all
// little-endian) and FFFFFFFF to end the track. Files of the older kind ("TACO", from before MAME 0.223) are read too.
class HtiTape {
public:
  using Position = std::int32_t;
  using Word = std::uint16_t;
  using Track = std::map<Position, Word>;

  static constexpr Position kInch = 968 * 1024;
  static constexpr Position kLength = (140 * 12 + 72 * 2) * kInch; // 140 feet, and 72 inches at each end
  static constexpr Position kZeroBit = 619;
  static constexpr Position kOneBit = 1083;
  static constexpr unsigned kTracks = 2;
  static constexpr int kWordBits = 16;

  // nullopt for what isn't such a file.
  [[nodiscard]] static std::optional<HtiTape> read(std::span<const std::uint8_t> image);
  [[nodiscard]] std::vector<std::uint8_t> write() const;

  [[nodiscard]] static Position bit_length(bool bit) { return bit ? kOneBit : kZeroBit; }
  [[nodiscard]] static Position word_length(Word word);
  // The next hole that the lamp shines through, going forwards or backwards from `position`.
  [[nodiscard]] static std::optional<Position> next_hole(Position position, bool forward);

  [[nodiscard]] const Track& track(unsigned number) const { return tracks_[number]; }
  [[nodiscard]] static Position word_end(Track::const_iterator word) { return word->first + word_length(word->second); }

  // Puts a word at `start` over whatever was there. A word written forwards is followed by a word of zeros if there
  // is room before the next one, so that a record written again with other bits leaves no gap in its slack.
  void write_word(unsigned track, Position start, Word word, bool forward);
  // Erases from one position to another.
  void write_gap(unsigned track, Position from, Position to);
  // Nothing but gap between the two?
  [[nodiscard]] bool just_gap(unsigned track, Position from, Position to) const;

  // The word to read next from `position`: forwards, the first that begins there or later; backwards, the last
  // that ends there or earlier. end() if there is none.
  [[nodiscard]] Track::const_iterator next_word(unsigned track, Position position, bool forward) const;

  [[nodiscard]] bool empty() const { return tracks_[0].empty() && tracks_[1].empty(); }

private:
  // The word that covers `position`, or else the first after it.
  [[nodiscard]] static Track::iterator word_at_or_after(Track& track, Position position);
  [[nodiscard]] static Track::const_iterator word_at_or_after(const Track& track, Position position);

  Track tracks_[kTracks];
};

} // namespace vitrine::devices
