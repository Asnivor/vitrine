// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:F. Ulivi
// Derived from: MAME @ db241df3f0
//               src/lib/formats/hti_tape.cpp and hti_tape.h (the file's layout, the lengths of the bits, the
// places of the holes, and how words are written over others)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew for Vitrine: only the
// two-track format of 16-bit words that the HP-85 uses, read from and written to memory.

#pragma once

#include <cstddef>
#include <cstdint>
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
//
// A track has room for as many words as a tape can hold from the start (1.5 MB), and the words are kept in order with
// the free room at the place last written to: the machine writes to its tape while it runs, where nothing may be
// allocated, and writes one word after another.
class HtiTape {
public:
  using Position = std::int32_t;
  using Word = std::uint16_t;

  static constexpr Position kInch = 968 * 1024;
  static constexpr Position kLength = (140 * 12 + 72 * 2) * kInch; // 140 feet, and 72 inches at each end
  static constexpr Position kZeroBit = 619;
  static constexpr Position kOneBit = 1083;
  static constexpr unsigned kTracks = 2;
  static constexpr int kWordBits = 16;
  static constexpr std::size_t kNone = static_cast<std::size_t>(-1);

  struct WordAt {
    Position position = 0; // where it begins
    Word bits = 0;         // the high bit is the first on the tape
    friend bool operator==(const WordAt&, const WordAt&) = default;
  };

  // nullopt for what isn't such a file.
  [[nodiscard]] static std::optional<HtiTape> read(std::span<const std::uint8_t> image);
  [[nodiscard]] std::vector<std::uint8_t> write() const;

  [[nodiscard]] static Position bit_length(bool bit) { return bit ? kOneBit : kZeroBit; }
  [[nodiscard]] static Position word_length(Word word);
  [[nodiscard]] static Position word_end(const WordAt& word) { return word.position + word_length(word.bits); }
  // The next hole that the lamp shines through, going forwards or backwards from `position`.
  [[nodiscard]] static std::optional<Position> next_hole(Position position, bool forward);

  // A track's words, in the order they lie on the tape.
  [[nodiscard]] std::size_t words(unsigned track) const { return tracks_[track].size(); }
  [[nodiscard]] WordAt word(unsigned track, std::size_t index) const { return tracks_[track].at(index); }
  // The word that begins exactly at `position`, or kNone.
  [[nodiscard]] std::size_t find(unsigned track, Position position) const;
  // The word to read next from `position`: forwards, the first that begins there or later; backwards, the last
  // that ends there or earlier. kNone if there is none.
  [[nodiscard]] std::size_t next_word(unsigned track, Position position, bool forward) const;

  // Puts a word at `start` over whatever was there. A word written forwards is followed by a word of zeros if there
  // is room before the next one, so that a record written again with other bits leaves no gap in its slack.
  void write_word(unsigned track, Position start, Word word, bool forward);
  // Erases from one position to another.
  void write_gap(unsigned track, Position from, Position to);
  // Nothing but gap between the two?
  [[nodiscard]] bool just_gap(unsigned track, Position from, Position to) const;

  [[nodiscard]] bool empty() const { return tracks_[0].size() == 0 && tracks_[1].size() == 0; }
  [[nodiscard]] bool same_words(const HtiTape& other) const;

private:
  // Words in order, in one block of memory with its free room in the middle (a gap buffer).
  class Track {
  public:
    Track();
    [[nodiscard]] std::size_t size() const { return before_ + (store_.size() - after_); }
    [[nodiscard]] const WordAt& at(std::size_t index) const {
      return store_[index < before_ ? index : index + (after_ - before_)];
    }
    // The first word that begins at `position` or later; size() if none does.
    [[nodiscard]] std::size_t lower_bound(Position position) const;
    // The word that covers `position`, or else the first after it.
    [[nodiscard]] std::size_t at_or_after(Position position) const;
    void erase(std::size_t first, std::size_t last);
    // False when the track is full, which no tape's worth of words makes it.
    bool insert(std::size_t index, WordAt word);
    // A word at its place by position, instead of one that begins there.
    bool put(WordAt word);

  private:
    void open_at(std::size_t index); // moves the free room to before that word

    std::vector<WordAt> store_;
    std::size_t before_ = 0; // words before the free room
    std::size_t after_ = 0;  // where the words after it begin
  };

  Track tracks_[kTracks];
};

} // namespace vitrine::devices
