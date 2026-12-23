// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/cuts_tape/cuts_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <format>
#include <optional>
#include <string_view>

namespace vitrine::devices {
namespace {

using View = std::span<const std::uint8_t>;

constexpr std::string_view kSignature = "SVT";
constexpr std::size_t kNameSize = 5;
constexpr std::size_t kBlockSize = 256;

// ---- the text ----

std::vector<std::string_view> words_of(std::string_view line) {
  constexpr std::string_view kSpace = " \t\r";
  std::vector<std::string_view> words;
  while (true) {
    const std::size_t begin = line.find_first_not_of(kSpace);
    if (begin == std::string_view::npos) {
      return words;
    }
    line.remove_prefix(begin);
    const std::size_t end = line.find_first_of(kSpace);
    words.push_back(line.substr(0, end));
    if (end == std::string_view::npos) {
      return words;
    }
    line.remove_prefix(end);
  }
}

std::optional<unsigned> number(std::string_view word, int base) {
  unsigned value = 0;
  const char* end = word.data() + word.size();
  const auto result = std::from_chars(word.data(), end, value, base);
  if (word.empty() || result.ec != std::errc{} || result.ptr != end) {
    return std::nullopt;
  }
  return value;
}

struct Line {
  char command = 0;
  std::vector<std::string_view> words; // after the command
};

// Calls `use` with each line that is a command: a letter by itself, then its words.
template <class Use>
void for_each_line(View image, const Use& use) {
  std::string_view text(reinterpret_cast<const char*>(image.data()), image.size());
  while (!text.empty()) {
    const std::size_t end = text.find('\n');
    auto words = words_of(text.substr(0, end));
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    if (!words.empty() && words.front().size() == 1) {
      const char command = words.front().front();
      words.erase(words.begin());
      use(Line{command, std::move(words)});
    }
  }
}

std::vector<std::uint8_t> bytes_of(const Line& line) {
  std::vector<std::uint8_t> bytes;
  for (const std::string_view word : line.words) {
    for (std::size_t at = 0; at + 1 < word.size(); at += 2) {
      const auto value = number(word.substr(at, 2), 16);
      if (!value) {
        throw TapeFormatError("Not an SVT tape: a line of data isn't hexadecimal");
      }
      bytes.push_back(static_cast<std::uint8_t>(*value));
    }
  }
  return bytes;
}

// H name type size address start: a name with spaces in it is all the words before the last four.
CutsTapeFile header_of(const Line& line) {
  constexpr std::size_t kNumbers = 4;
  CutsTapeFile file;
  if (line.words.size() < kNumbers) {
    throw TapeFormatError("Not an SVT tape: a header is cut short");
  }
  const std::size_t first = line.words.size() - kNumbers;
  for (std::size_t index = 0; index < first; ++index) {
    if (index > 0) {
      file.name += ' ';
    }
    file.name += line.words[index];
  }
  file.name.resize(std::min(file.name.size(), kNameSize));
  const auto field = [&](std::size_t index) {
    const auto value = number(line.words[first + index], 16);
    if (!value) {
      throw TapeFormatError("Not an SVT tape: a header isn't hexadecimal");
    }
    return *value;
  };
  file.type = static_cast<std::uint8_t>(field(0));
  file.size = static_cast<std::uint16_t>(field(1));
  file.load = static_cast<std::uint16_t>(field(2));
  file.start = static_cast<std::uint16_t>(field(3));
  return file;
}

std::vector<std::uint8_t> header_bytes(const CutsTapeFile& file) {
  constexpr std::size_t kHeaderSize = 16;
  std::vector<std::uint8_t> bytes(file.name.begin(), file.name.end());
  bytes.resize(kNameSize + 1, 0);
  bytes.push_back(file.type);
  for (const std::uint16_t word : {file.size, file.load, file.start}) {
    bytes.push_back(static_cast<std::uint8_t>(word & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>(word >> 8));
  }
  bytes.resize(kHeaderSize, 0);
  return bytes;
}

// Takes the checks out of a file's bytes as they are on the tape.
void take_blocks(View bytes, CutsTapeFile& file) {
  std::size_t left = file.size;
  std::size_t at = 0;
  while (left > 0) {
    const std::size_t count = std::min({left, kBlockSize, bytes.size() - at});
    const View block = bytes.subspan(at, count);
    file.data.insert(file.data.end(), block.begin(), block.end());
    at += count;
    left -= count;
    if (at == bytes.size()) {
      file.cut_short = true;
      return;
    }
    if (cuts_tape_check(block) != bytes[at]) {
      ++file.bad_blocks;
    }
    ++at;
  }
}

// ---- the signal, in ticks of 19,200 Hz ----

class Signal {
public:
  void start(TapeBlock& block) {
    block_ = &block;
    ticks_ = 0;
    last_ = 0;
    block.initial_level = level_;
  }
  void set_slow(bool slow) { slow_ = slow; }

  void tone(int tenths) {
    constexpr int kFastBits = 120; // in a tenth of a second
    constexpr int kSlowBits = 30;
    const int bits = tenths * (slow_ ? kSlowBits : kFastBits);
    for (int index = 0; index < bits; ++index) {
      bit(true);
    }
  }
  void silence(int tenths) {
    constexpr std::int64_t kTicks = 1920;
    ticks_ += tenths * kTicks;
  }
  void byte(std::uint8_t value) {
    bit(false);
    for (int index = 0; index < 8; ++index) {
      bit(((value >> index) & 1) != 0);
    }
    bit(true);
    bit(true);
  }
  // The last change's level, held to the block's end.
  void finish() {
    if (ticks_ > last_) {
      change();
    }
  }

private:
  void bit(bool one) {
    constexpr int kFastCell = 16;
    constexpr int kSlowCell = 64;
    const int cell = slow_ ? kSlowCell : kFastCell;
    int half = 0;
    if (slow_) {
      half = one ? 4 : 8;
    } else {
      half = one ? 8 : 16;
    }
    for (int at = 0; at < cell; at += half) {
      change();
      ticks_ += half;
    }
  }
  void change() {
    if (ticks_ > last_) {
      block_->add_period(static_cast<int>(time(ticks_) - time(last_)), level_);
    }
    last_ = ticks_;
    level_ = !level_;
  }
  [[nodiscard]] static std::int64_t time(std::int64_t ticks) {
    constexpr std::int64_t kTapeClock = 3'500'000;
    constexpr std::int64_t kTicksPerSecond = 19'200;
    return ticks * kTapeClock / kTicksPerSecond;
  }

  TapeBlock* block_ = nullptr;
  std::int64_t ticks_ = 0;
  std::int64_t last_ = 0;
  bool level_ = false;
  bool slow_ = false;
};

} // namespace

std::uint8_t cuts_tape_check(View bytes) {
  std::uint8_t check = 0;
  for (const std::uint8_t byte : bytes) {
    check = static_cast<std::uint8_t>(~(byte - check));
  }
  return check;
}

bool is_svt(View image) {
  if (image.size() < kSignature.size() || !std::equal(kSignature.begin(), kSignature.end(), image.begin())) {
    return false;
  }
  return std::none_of(image.begin(), image.end(), [](std::uint8_t byte) { return byte == 0; });
}

std::vector<CutsTapeFile> svt_files(View image) {
  std::vector<CutsTapeFile> files;
  std::vector<std::uint8_t> bytes;
  const auto finish = [&] {
    if (!files.empty()) {
      take_blocks(bytes, files.back());
    }
    bytes.clear();
  };
  for_each_line(image, [&](const Line& line) {
    if (line.command == 'H') {
      finish();
      files.push_back(header_of(line));
    } else if (line.command == 'D' && !files.empty()) {
      const auto more = bytes_of(line);
      bytes.insert(bytes.end(), more.begin(), more.end());
    }
  });
  finish();
  return files;
}

std::vector<TapeBlock> read_svt(View image) {
  constexpr int kLeaderZeros = 50;
  constexpr std::uint8_t kLeaderEnd = 0x01;
  constexpr unsigned kLongest = 6000; // ten minutes of tone or silence
  if (!is_svt(image)) {
    throw TapeFormatError("Not an SVT tape");
  }
  std::vector<TapeBlock> blocks;
  Signal signal;
  int silence = 0; // tenths of a second, waiting for the block they come before
  int tone = 0;
  const auto new_block = [&](const std::string& title) {
    if (!blocks.empty()) {
      signal.finish();
    }
    TapeBlock& block = blocks.emplace_back();
    block.type = TapeBlockType::CasData;
    block.add_info(TapeInfo::Title, title);
    signal.start(block);
    signal.silence(silence);
    signal.tone(tone);
    silence = 0;
    tone = 0;
  };
  for_each_line(image, [&](const Line& line) {
    const auto value = line.words.empty() ? std::nullopt : number(line.words.front(), 10);
    switch (line.command) {
    case 'B':
      signal.set_slow(value == 300u);
      break;
    case 'C':
      tone += static_cast<int>(std::min(value.value_or(0), kLongest));
      break;
    case 'S':
      silence += static_cast<int>(std::min(value.value_or(0), kLongest));
      break;
    case 'H': {
      const CutsTapeFile file = header_of(line);
      new_block(std::format("\"{}\", {} bytes", file.name, file.size));
      for (int index = 0; index < kLeaderZeros; ++index) {
        signal.byte(0);
      }
      signal.byte(kLeaderEnd);
      const auto header = header_bytes(file);
      for (const std::uint8_t byte : header) {
        signal.byte(byte);
      }
      signal.byte(cuts_tape_check(header));
      break;
    }
    case 'D': {
      if (blocks.empty() || tone > 0 || silence > 0) {
        new_block("Data");
      }
      for (const std::uint8_t byte : bytes_of(line)) {
        signal.byte(byte);
        blocks.back().data.push_back(byte);
      }
      break;
    }
    default:
      break;
    }
  });
  if (blocks.empty()) {
    throw TapeFormatError("There is nothing on this SVT tape");
  }
  signal.tone(tone);
  signal.finish();
  return blocks;
}

} // namespace vitrine::devices
