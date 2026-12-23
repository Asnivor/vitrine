// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/medium/medium.h"

#include <atomic>
#include <bitset>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Looking for text or bytes on a disk or in a file.
namespace vitrine::media {

// What is looked for. Text, in any case, is found in the machines' own characters too: with the top bit set as an Apple
// has it, in a Commodore's or an Atari's screen codes, and in a ZX81's. Bytes are written in hex, "A9 00 ?? 8D" or
// "&A9", where ?? is any. Text that looks like bytes goes in quotes.
class SearchPattern {
public:
  explicit SearchPattern(std::string_view text); // throws std::runtime_error if there is nothing to look for

  struct Match {
    std::string_view characters; // which it was found in: "" for plain ones and bytes, "Commodore screen codes"
  };
  [[nodiscard]] std::optional<Match> matches(std::span<const std::uint8_t> bytes) const; // at the start of them
  [[nodiscard]] std::size_t size() const { return ways_.front().bytes.size(); }

private:
  struct Way {
    std::string_view characters;
    std::vector<std::bitset<256>> bytes; // the values that will do, for each
  };
  std::vector<Way> ways_; // all as long as each other
};

struct SearchHit {
  std::uint64_t at = 0;
  std::string_view characters;
};

// The first place from `from` on, or the last one before it. `stop` ends it early, with nothing found.
[[nodiscard]] std::optional<SearchHit> find_bytes(const Source& source, const SearchPattern& pattern,
                                                  std::uint64_t from, bool backwards = false,
                                                  const std::atomic<bool>* stop = nullptr);

struct FileHit {
  std::size_t volume = 0;
  std::string path;
  SearchHit hit;
};
// Every place in every file, the first `most` of them; files over 64 MB are passed by.
[[nodiscard]] std::vector<FileHit> find_in_files(const Medium& medium, const SearchPattern& pattern, std::size_t most,
                                                 const std::atomic<bool>* stop = nullptr);

// Bytes as text for people: what isn't a plain character is a dot.
[[nodiscard]] std::string shown_text(std::span<const std::uint8_t> bytes);
// Hex digits, with spaces between the bytes or not; nullopt if it is anything else.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> parse_hex(std::string_view text);
// Hex, or text, as SearchPattern takes them but with no ??. Throws std::runtime_error.
[[nodiscard]] std::vector<std::uint8_t> parse_bytes(std::string_view text);

} // namespace vitrine::media
