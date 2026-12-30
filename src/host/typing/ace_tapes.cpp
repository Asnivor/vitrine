// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/typing/ace_tapes.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <exception>
#include <format>
#include <string_view>

namespace vitrine::host {
namespace {

using Bytes = std::span<const std::uint8_t>;

constexpr std::int64_t kTapeClock = 3'500'000; // the ticks that tapes are kept in
constexpr std::size_t kHeaderSize = 25;        // without its checksum
constexpr std::size_t kLinkSize = 2, kSizeSize = 2;

struct Block {
  std::vector<std::uint8_t> data; // with the checksum
  std::int64_t ends = 0;          // in ticks
};

std::uint16_t word_at(Bytes b, std::size_t at) { return static_cast<std::uint16_t>(b[at] | b[at + 1] << 8); }

std::string lower(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
  return out;
}

// A .tap: each block's length, then the block. Its times are those of the core's reader (cores/jupace/jupace_tape.cpp).
std::vector<Block> tap_blocks(Bytes image) {
  constexpr std::int64_t kSample = 44'100; // the signal is made of samples at this rate
  constexpr std::int64_t kSilence = 2 * kSample, kSilenceAfter = 3 * kSample;
  constexpr std::int64_t kPilotCycle = 54, kHeaderPilot = 4096, kDataPilot = 512;
  constexpr std::int64_t kSync = 19, kZero = 21, kOne = 43, kEnd = 69;
  std::vector<Block> out;
  std::int64_t time = 0;
  for (std::size_t at = 0; at + 2 <= image.size();) {
    const std::size_t size = std::min<std::size_t>(word_at(image, at), image.size() - at - 2);
    const auto data = image.subspan(at + 2, size);
    const bool header = size == kHeaderSize + 1;
    time += kSilence + kPilotCycle * (header ? kHeaderPilot : kDataPilot) + kSync + 8 * (header ? kZero : kOne);
    for (const auto byte : data) {
      for (int bit = 0; bit < 8; ++bit) {
        time += (byte >> bit & 1) != 0 ? kOne : kZero;
      }
    }
    time += kEnd;
    out.push_back({{data.begin(), data.end()}, time * kTapeClock / kSample});
    time += kSilenceAfter;
    at += 2 + size;
  }
  return out;
}

// A recording: a block is a pilot of half waves of 618 us, two short ones, the block's type (0 or FF) and its bytes,
// each bit a whole wave of 476 us or 975 us.
std::vector<Block> recorded_blocks(Bytes image) {
  constexpr int kPilotLeast = 1'900, kPilotMost = 2'600; // of a half wave
  constexpr int kPilotWaves = 200;
  constexpr int kBetweenBits = 2'500, kNoBit = 4'500; // of a whole wave
  const auto tape = devices::is_wav(image) ? devices::read_wav(image) : devices::read_csw(image);
  std::vector<Block> out;
  std::int64_t time = 0;
  for (const auto& part : tape) {
    const auto& waves = part.periods;
    int pilot = 0;
    for (std::size_t at = 0; at < waves.size();) {
      if (waves[at] >= kPilotLeast && waves[at] <= kPilotMost) {
        ++pilot;
        time += waves[at++];
        continue;
      }
      if (pilot < kPilotWaves || at + 2 >= waves.size()) {
        pilot = 0;
        time += waves[at++];
        continue;
      }
      pilot = 0;
      time += waves[at] + waves[at + 1];
      at += 2;
      Block block;
      unsigned byte = 0;
      for (int bits = 0; at + 1 < waves.size(); at += 2) {
        const int wave = waves[at] + waves[at + 1];
        if (wave > kNoBit) {
          break;
        }
        time += wave;
        byte = byte << 1 | (wave > kBetweenBits ? 1U : 0U);
        if (++bits % 8 == 0) {
          block.data.push_back(static_cast<std::uint8_t>(byte));
        }
      }
      if (!block.data.empty()) {
        block.data.erase(block.data.begin()); // its type, which a .tap leaves out
      }
      block.ends = time;
      out.push_back(std::move(block));
    }
  }
  return out;
}

struct Word {
  std::string name;
  std::size_t size = 0;
  bool used = false; // by another word of the file
};

// A dictionary's words defined with ":", the last first.
std::vector<Word> words_of(const AceTapeFile& file) {
  constexpr std::uint16_t kColonWord = 0x0EC3; // the ROM's code for one
  constexpr std::uint8_t kLengthBits = 0x3F, kCharacterBits = 0x7F;
  const Bytes data = file.data;
  std::vector<Word> words;
  for (std::size_t at = static_cast<std::size_t>(file.last_word) - file.start; at + 2 < data.size();) {
    const std::size_t length = data[at] & kLengthBits;
    if (at < length + kLinkSize + kSizeSize) {
      break;
    }
    if (word_at(data, at + 1) == kColonWord) {
      Word word;
      for (const auto c : data.subspan(at - kLinkSize - kSizeSize - length, length)) {
        word.name += static_cast<char>(c & kCharacterBits);
      }
      word.size = word_at(data, at - kLinkSize - kSizeSize);
      // the words that use it have the address of its code in them
      const auto code = static_cast<std::uint16_t>(file.start + at + 1);
      const std::array<std::uint8_t, 2> bytes{static_cast<std::uint8_t>(code & 0xFF),
                                              static_cast<std::uint8_t>(code >> 8)};
      word.used = !std::ranges::search(data, bytes).empty();
      words.push_back(std::move(word));
    }
    const std::size_t before = static_cast<std::size_t>(word_at(data, at - kLinkSize)) - file.start;
    if (before >= at) {
      break;
    }
    at = before;
  }
  return words;
}

// The word that starts it. `goes_on`: the tape has more for it to load, which is the longest word's work.
std::string starting_word(const AceTapeFile& file, bool goes_on) {
  auto words = words_of(file);
  if (words.empty()) {
    return {};
  }
  const auto last = words.front().name;
  std::erase_if(words, [](const Word& word) { return word.used; });
  const auto name = lower(file.name);
  for (const std::string_view likely : {std::string_view(name), std::string_view("go"), std::string_view("run"),
                                        std::string_view("start"), std::string_view("play")}) {
    const auto found = std::ranges::find(words, likely, [](const Word& word) { return lower(word.name); });
    if (found != words.end()) {
      return found->name;
    }
  }
  if (words.empty()) {
    return last;
  }
  return goes_on ? std::ranges::max_element(words, {}, &Word::size)->name : words.front().name;
}

// Whether a file of this name has a game's characters alone, by what the software houses called them.
bool holds_characters(std::string_view file) {
  const auto name = lower(file);
  return name == "gr" || name.starts_with("graph") || name.starts_with("char");
}

// A name's letters as the header has them, since the ROM compares them so.
std::string typed(std::string_view name) {
  std::string out;
  for (const char c : name) {
    out += c >= 'A' && c <= 'Z' ? std::string("{Shift+") + c + "}" : std::string(1, c);
  }
  return out;
}

} // namespace

std::vector<AceTapeFile> ace_tape_files(std::span<const std::uint8_t> image) {
  constexpr std::size_t kNameSize = 10, kLength = 11, kStart = 13, kLastWord = 15;
  std::vector<Block> blocks;
  try {
    const bool tap = image.size() > 2 && image[0] == kHeaderSize + 1 && image[1] == 0;
    blocks = tap ? tap_blocks(image) : recorded_blocks(image);
  } catch (const std::exception&) {
    return {};
  }
  std::vector<AceTapeFile> files;
  for (std::size_t n = 0; n < blocks.size(); ++n) {
    const auto& header = blocks[n].data;
    if (header.size() != kHeaderSize + 1) {
      continue;
    }
    AceTapeFile file;
    file.dictionary = header[0] == 0;
    file.name.assign(header.begin() + 1, header.begin() + 1 + kNameSize);
    file.name.erase(file.name.find_last_not_of(' ') + 1);
    file.start = word_at(header, kStart);
    file.last_word = word_at(header, kLastWord);
    file.ends = static_cast<int>(blocks[n].ends / kTapeClock) + 1;
    if (n + 1 < blocks.size() && blocks[n + 1].data.size() != kHeaderSize + 1) {
      file.data = std::move(blocks[++n].data);
      file.data.resize(std::min<std::size_t>(file.data.size(), word_at(header, kLength)));
      file.ends = static_cast<int>(blocks[n].ends / kTapeClock) + 1;
    }
    files.push_back(std::move(file));
  }
  return files;
}

std::string ace_tape_script(std::span<const AceTapeFile> files) {
  if (files.empty()) {
    return {};
  }
  const auto& first = files.front();
  if (!first.dictionary) {
    return std::format("~120{{}}0 0 BLOAD {}\n{{Play}}{{Tape}}~30{{}}{} CALL\n", typed(first.name), first.start);
  }
  // A tape doesn't stop by itself after a file, and what follows would go by.
  const auto load = [](const AceTapeFile& file, bool more) {
    return "LOAD " + typed(file.name) + "\n{Play}" +
           (more ? std::format("{{Tape@{}}}{{Stop Tape}}", file.ends) : "{Tape}");
  };
  const auto next = std::ranges::find_if(files, [&](const auto& f) { return !f.dictionary || f.name != first.name; });
  const bool more = next != files.end();
  const bool bytes = more && !next->dictionary;
  const auto word = starting_word(first, bytes);
  std::string script = "~120" + load(first, files.size() > 1);
  if (word.empty()) {
    return script;
  }
  script += "~30{}" + word + "\n";
  if (bytes) {
    return script + "{Play}";
  }
  if (more && holds_characters(first.name)) {
    if (const auto start = starting_word(*next, false); !start.empty()) {
      script += "~100" + load(*next, next + 1 != files.end()) + "~30{}" + start + "\n";
    }
  }
  return script;
}

} // namespace vitrine::host
