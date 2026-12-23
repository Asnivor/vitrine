// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/look/byte_search.h"

#include <algorithm>
#include <functional>
#include <stdexcept>

namespace vitrine::media {
namespace {

constexpr std::size_t kPiece = 1u << 20; // read at a time
constexpr std::uint64_t kLargestFile = 64u << 20;
constexpr std::size_t kLeastForOddCharacters = 4; // shorter text would be found everywhere in them
constexpr std::size_t kLongest = 256;
constexpr int kDeepest = 32;

int hex_digit(char c) {
  return c >= '0' && c <= '9'   ? c - '0'
         : c >= 'a' && c <= 'f' ? c - 'a' + 10
         : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                : -1;
}

std::string_view trimmed(std::string_view text) {
  while (!text.empty() && text.front() == ' ') {
    text.remove_prefix(1);
  }
  while (!text.empty() && text.back() == ' ') {
    text.remove_suffix(1);
  }
  return text;
}

// "A9 00 ??" (at least two, or it is text), or "&A900", "$A9", "0xA9"; -1 for any byte. nullopt: it isn't hex.
std::optional<std::vector<int>> hex_or_any(std::string_view text) {
  bool marked = false;
  for (const std::string_view mark : {"&", "$", "0x", "0X"}) {
    if (!marked && text.starts_with(mark) && text.size() > mark.size()) {
      text.remove_prefix(mark.size());
      marked = true;
    }
  }
  std::vector<int> out;
  bool spaced = false;
  for (std::size_t i = 0; i < text.size();) {
    if (text[i] == ' ') {
      spaced = true;
      ++i;
      continue;
    }
    if (i + 1 >= text.size()) {
      return std::nullopt;
    }
    if (text[i] == '?' && text[i + 1] == '?') {
      out.push_back(-1);
    } else {
      const int high = hex_digit(text[i]), low = hex_digit(text[i + 1]);
      if (high < 0 || low < 0) {
        return std::nullopt;
      }
      out.push_back(high * 16 + low);
    }
    i += 2;
    if (!marked && i < text.size() && text[i] != ' ') {
      return std::nullopt; // "FACADE" is a word
    }
  }
  if (out.empty() || (!marked && !spaced)) {
    return std::nullopt;
  }
  return out;
}

std::string_view unquoted(std::string_view text) {
  return text.size() > 2 && text.front() == '"' && text.back() == '"' ? text.substr(1, text.size() - 2) : text;
}

unsigned char capital(char c) { return static_cast<unsigned char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c); }

// The codes of a character in capitals, by each machine's table; -1: it has none.
int commodore_screen(unsigned char c) { return c >= 0x40 && c < 0x60 ? c - 0x40 : c >= 0x20 && c < 0x40 ? c : -1; }
int atari_screen(unsigned char c) { return c >= 0x20 && c < 0x60 ? c - 0x20 : -1; }
int zx81(unsigned char c) {
  constexpr std::string_view kSigns = "\"#$:?()><=+-*/;,."; // from 11; '#' stands for the pound
  if (c == ' ') {
    return 0;
  }
  if (c >= '0' && c <= '9') {
    return c - '0' + 28;
  }
  if (c >= 'A' && c <= 'Z') {
    return c - 'A' + 38;
  }
  const auto n = kSigns.find(static_cast<char>(c));
  return n != std::string_view::npos && c != '#' ? static_cast<int>(n) + 11 : -1;
}

} // namespace

SearchPattern::SearchPattern(std::string_view text) {
  if (const auto hex = hex_or_any(trimmed(text))) {
    Way way;
    for (const int value : *hex) {
      std::bitset<256> will_do;
      if (value < 0) {
        will_do.set();
      } else {
        will_do.set(static_cast<std::size_t>(value));
      }
      way.bytes.push_back(will_do);
    }
    if (std::ranges::all_of(way.bytes, [](const auto& b) { return b.all(); })) {
      throw std::runtime_error("say at least one of the bytes");
    }
    ways_.push_back(std::move(way));
  } else {
    text = unquoted(text);
    if (text.empty()) {
      throw std::runtime_error("say what to look for");
    }
    Way plain;
    for (const char c : text) {
      std::bitset<256> will_do;
      const auto big = capital(c);
      const auto small = static_cast<unsigned char>(big >= 'A' && big <= 'Z' ? big + 32 : big);
      for (const auto value : {big, small}) {
        will_do.set(value);
        will_do.set(static_cast<unsigned char>(value | 0x80)); // an Apple's, the end of a word, a Commodore's capital
      }
      plain.bytes.push_back(will_do);
    }
    ways_.push_back(std::move(plain));
    if (text.size() >= kLeastForOddCharacters) {
      const auto add = [&](std::string_view name, int (*code)(unsigned char)) {
        Way way{name, {}};
        for (const char c : text) {
          const int value = code(capital(c));
          if (value < 0) {
            return;
          }
          std::bitset<256> will_do;
          will_do.set(static_cast<std::size_t>(value));
          will_do.set(static_cast<std::size_t>(value | 0x80)); // light on dark
          way.bytes.push_back(will_do);
        }
        ways_.push_back(std::move(way));
      };
      add("Commodore screen codes", commodore_screen);
      add("Atari screen codes", atari_screen);
      add("ZX81 characters", zx81);
    }
  }
  if (size() > kLongest) {
    throw std::runtime_error("that is too long to look for");
  }
}

std::optional<SearchPattern::Match> SearchPattern::matches(std::span<const std::uint8_t> bytes) const {
  if (bytes.size() < size()) {
    return std::nullopt;
  }
  for (const auto& way : ways_) {
    std::size_t n = 0;
    while (n < way.bytes.size() && way.bytes[n][bytes[n]]) {
      ++n;
    }
    if (n == way.bytes.size()) {
      return Match{way.characters};
    }
  }
  return std::nullopt;
}

std::optional<SearchHit> find_bytes(const Source& source, const SearchPattern& pattern, std::uint64_t from,
                                    bool backwards, const std::atomic<bool>* stop) {
  const auto end = source.size();
  if (end < pattern.size()) {
    return std::nullopt;
  }
  const auto places = end - pattern.size() + 1; // where it could start
  std::uint64_t at = std::min(from, places);
  std::vector<std::uint8_t> piece;
  while (backwards ? at > 0 : at < places) {
    if (stop != nullptr && *stop) {
      return std::nullopt;
    }
    const auto count = std::min<std::uint64_t>(kPiece, backwards ? at : places - at);
    const auto start = backwards ? at - count : at;
    piece.resize(static_cast<std::size_t>(count) + pattern.size() - 1);
    (void)source.read(start, piece); // a damaged sector is looked at as it is
    for (std::size_t n = 0; n < count; ++n) {
      const auto i = backwards ? static_cast<std::size_t>(count) - 1 - n : n;
      if (const auto m = pattern.matches(std::span(piece).subspan(i))) {
        return SearchHit{start + i, m->characters};
      }
    }
    at = backwards ? start : at + count;
  }
  return std::nullopt;
}

std::vector<FileHit> find_in_files(const Medium& medium, const SearchPattern& pattern, std::size_t most,
                                   const std::atomic<bool>* stop) {
  std::vector<FileHit> out;
  for (std::size_t v = 0; v < medium.volumes.size(); ++v) {
    const auto* files = medium.volumes[v].files.get();
    if (files == nullptr) {
      continue;
    }
    const std::function<void(const FileEntry*, const std::string&, int)> look =
        [&](const FileEntry* folder, const std::string& path, int depth) {
          for (const auto& e : files->list(folder)) {
            if (out.size() >= most || (stop != nullptr && *stop)) {
              return;
            }
            if (e.folder) {
              if (depth < kDeepest) {
                look(&e, path + e.name + "/", depth + 1);
              }
              continue;
            }
            if (e.size > kLargestFile) {
              continue;
            }
            const MemorySource bytes(files->read(e).bytes);
            for (std::uint64_t from = 0; out.size() < most;) {
              const auto hit = find_bytes(bytes, pattern, from, false, stop);
              if (!hit) {
                break;
              }
              out.push_back({v, path + e.name, *hit});
              from = hit->at + pattern.size();
            }
          }
        };
    look(nullptr, "", 0);
  }
  return out;
}

std::string shown_text(std::span<const std::uint8_t> bytes) {
  std::string out;
  for (const auto b : bytes) {
    out += b >= 0x20 && b < 0x7F ? static_cast<char>(b) : '.';
  }
  return out;
}

std::optional<std::vector<std::uint8_t>> parse_hex(std::string_view text) {
  std::vector<std::uint8_t> out;
  int high = -1;
  for (const char c : text) {
    if (c == ' ' && high < 0) {
      continue;
    }
    const int digit = hex_digit(c);
    if (digit < 0) {
      return std::nullopt;
    }
    if (high < 0) {
      high = digit;
    } else {
      out.push_back(static_cast<std::uint8_t>(high * 16 + digit));
      high = -1;
    }
  }
  return high < 0 && !out.empty() ? std::optional(out) : std::nullopt;
}

std::vector<std::uint8_t> parse_bytes(std::string_view text) {
  if (const auto hex = hex_or_any(trimmed(text))) {
    std::vector<std::uint8_t> out;
    for (const int value : *hex) {
      if (value < 0) {
        throw std::runtime_error("?? stands for any byte, so it can't be written");
      }
      out.push_back(static_cast<std::uint8_t>(value));
    }
    return out;
  }
  text = unquoted(text);
  if (text.empty()) {
    throw std::runtime_error("say what to write: text, or bytes such as A9 00");
  }
  if (std::ranges::any_of(text, [](char c) { return static_cast<unsigned char>(c) >= 0x80; })) {
    throw std::runtime_error("only plain letters can be written as text: use hex for the others");
  }
  return {text.begin(), text.end()};
}

} // namespace vitrine::media
