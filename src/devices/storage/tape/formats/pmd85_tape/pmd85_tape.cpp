// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The files' layout and the signals' times are documented by GPMD85Emulator (IifTape.h, IifTapePMD85.cpp,
// IifTapeMato.cpp and TapeBrowser.cpp, MIT, Copyright (c) Roman Bórik and Martin Bórik).

#include "devices/storage/tape/formats/pmd85_tape/pmd85_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <utility>

namespace vitrine::devices {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kFill = 16; // a header's &FFs, its 0s and its &55s
constexpr std::size_t kHeaderSize = 63;
constexpr std::size_t kFields = 3 * kFill; // the number, the type, the start, the length less one, the name, the sum
constexpr std::size_t kLengthField = kFields + 4;
constexpr std::size_t kNameField = kFields + 6;
constexpr std::size_t kNameLength = 8;

constexpr std::int64_t kTapeHz = 3'500'000;

// The PMD 85's phase encoding.
constexpr int kBaud = 1200;
constexpr int kHalvesHz = 2 * kBaud;
constexpr int kLeaderBits = kBaud * 28 / 10;
constexpr int kBodyLeaderBits = kBaud / 2;
constexpr int kTailBits = kBaud / 5;

// The MAŤO's pulses, in clocks of its 2.048 MHz.
constexpr int kMatoHz = 2'048'000;
constexpr int kShortPulse = 619;
constexpr int kLongPulse = 1211;
constexpr int kMatoLeaderBits = 510;
constexpr int kMatoBodyLeaderBits = 128;
constexpr std::uint8_t kMatoSync = 0x55;

constexpr int kGapMilliseconds = 1500;

// The length of a header at the start of `bytes`, or 0. It may have lost some of its &FFs.
std::size_t header_length(std::span<const std::uint8_t> bytes) {
  const auto run = [&](std::size_t from, std::uint8_t value) {
    std::size_t count = 0;
    while (count < kFill && from + count < bytes.size() && bytes[from + count] == value) {
      ++count;
    }
    return count;
  };
  const std::size_t marks = run(0, 0xFF);
  if (run(marks, 0) != kFill || run(marks + kFill, 0x55) != kFill) {
    return 0;
  }
  const std::size_t length = marks + kHeaderSize - kFill;
  return length <= bytes.size() ? length : 0;
}

Pmd85TapeBlock whole_header(std::span<const std::uint8_t> bytes) {
  Pmd85TapeBlock block;
  block.header = true;
  block.data.assign(kHeaderSize - bytes.size(), 0xFF);
  block.data.insert(block.data.end(), bytes.begin(), bytes.end());
  return block;
}

Pmd85TapeBlock plain_block(std::span<const std::uint8_t> bytes) { return {Bytes(bytes.begin(), bytes.end()), false}; }

// The bytes of a header's body, with its checksum.
std::size_t body_length(const Bytes& header) {
  return static_cast<std::size_t>(header[kLengthField] | (header[kLengthField + 1] << 8)) + 2;
}

// The blocks of a .ptp; empty if it isn't one.
std::vector<Pmd85TapeBlock> read_blocks(std::span<const std::uint8_t> image) {
  std::vector<Pmd85TapeBlock> blocks;
  std::size_t at = 0;
  while (at + 2 <= image.size()) {
    const std::size_t length = static_cast<std::size_t>(image[at] | (image[at + 1] << 8));
    at += 2;
    if (length == 0 || at + length > image.size()) {
      return {};
    }
    const auto bytes = image.subspan(at, length);
    blocks.push_back(header_length(bytes) == length ? whole_header(bytes) : plain_block(bytes));
    at += length;
  }
  return blocks;
}

// The bytes alone: only a header says how long a block is.
std::vector<Pmd85TapeBlock> read_stream(std::span<const std::uint8_t> image) {
  std::vector<Pmd85TapeBlock> blocks;
  std::size_t at = 0;
  while (const std::size_t length = header_length(image.subspan(at))) {
    blocks.push_back(whole_header(image.subspan(at, length)));
    at += length;
    const std::size_t body = std::min(body_length(blocks.back().data), image.size() - at);
    if (body > 0) {
      blocks.push_back(plain_block(image.subspan(at, body)));
      at += body;
    }
    // what the program's own loader reads, up to the next header
    const std::size_t further = at;
    while (at < image.size() && header_length(image.subspan(at)) == 0) {
      ++at;
    }
    if (at > further) {
      blocks.push_back(plain_block(image.subspan(further, at - further)));
    }
  }
  return blocks;
}

// "03 FRED": the number a program is loaded by, and its name.
std::string title_of(const Bytes& header) {
  constexpr std::array<char, 17> kDigits = {"0123456789ABCDEF"};
  std::string title = {kDigits[header[kFields] >> 4], kDigits[header[kFields] & 0x0F], ' '};
  for (std::size_t index = 0; index < kNameLength; ++index) {
    const std::uint8_t character = header[kNameField + index];
    title += character >= 0x20 && character < 0x7F ? static_cast<char>(character) : '?';
  }
  title.erase(title.find_last_not_of(' ') + 1);
  return title;
}

// Levels of a length in some machine's clocks, as the tape's periods, without drift.
class Signal {
public:
  explicit Signal(std::int64_t clock_hz) : clock_hz_(clock_hz) { block_.type = TapeBlockType::DirectRecording; }

  void add(bool level, int clocks) {
    if (level != level_) {
      close();
      level_ = level;
    }
    run_ += clocks;
  }
  void append(const Bytes& bytes) { block_.data.insert(block_.data.end(), bytes.begin(), bytes.end()); }

  TapeBlock finish(std::string title) {
    close();
    block_.add_info(TapeInfo::Title, std::move(title));
    block_.add_info(TapeInfo::DataBytes, std::to_string(block_.data.size()) + " bytes");
    return std::move(block_);
  }

private:
  void close() {
    if (run_ > 0) {
      total_ += run_;
      const std::int64_t end = total_ * kTapeHz / clock_hz_;
      block_.add_period(static_cast<int>(end - written_), level_);
      written_ = end;
      run_ = 0;
    }
  }

  std::int64_t clock_hz_;
  TapeBlock block_;
  std::int64_t run_ = 0;
  std::int64_t total_ = 0;
  std::int64_t written_ = 0;
  bool level_ = false;
};

void phase_bit(Signal& signal, bool one) {
  signal.add(!one, 1);
  signal.add(one, 1);
}

void phase_block(Signal& signal, const Pmd85TapeBlock& block) {
  const auto ones = [&](int count) {
    for (int bit = 0; bit < count; ++bit) {
      phase_bit(signal, true);
    }
  };
  ones(block.header ? kLeaderBits : kBodyLeaderBits);
  for (const std::uint8_t byte : block.data) {
    phase_bit(signal, false);
    for (int bit = 0; bit < 8; ++bit) {
      phase_bit(signal, ((byte >> bit) & 1) != 0);
    }
    ones(2);
  }
}

void mato_bit(Signal& signal, bool one) {
  signal.add(true, one ? kShortPulse + kLongPulse : kShortPulse);
  signal.add(false, kLongPulse);
}

void mato_zeros(Signal& signal, int count) {
  for (int bit = 0; bit < count; ++bit) {
    mato_bit(signal, false);
  }
}

void mato_byte(Signal& signal, std::uint8_t byte) {
  mato_bit(signal, true);
  for (int bit = 0; bit < 8; ++bit) {
    mato_bit(signal, ((byte >> bit) & 1) != 0);
  }
}

void mato_block(Signal& signal, const Pmd85TapeBlock& block) {
  // the header has a leader and a synchronising byte of its own in place of the PMD 85's
  if (block.header) {
    mato_zeros(signal, kMatoLeaderBits);
    mato_byte(signal, kMatoSync);
  } else {
    mato_zeros(signal, kMatoBodyLeaderBits);
    mato_bit(signal, true);
  }
  for (std::size_t index = block.header ? kFields : 0; index < block.data.size(); ++index) {
    mato_byte(signal, block.data[index]);
  }
}

} // namespace

bool is_pmd85_tape(std::span<const std::uint8_t> image) {
  if (header_length(image) != 0) {
    return true;
  }
  const std::size_t length = image.size() > 2 ? static_cast<std::size_t>(image[0] | (image[1] << 8)) : 0;
  return length > 0 && length <= image.size() - 2 && header_length(image.subspan(2, length)) == length;
}

std::vector<Pmd85TapeBlock> read_pmd85_tape(std::span<const std::uint8_t> image) {
  auto blocks = header_length(image) != 0 ? read_stream(image) : read_blocks(image);
  if (blocks.empty() || !blocks.front().header) {
    throw TapeFormatError("Not a PMD 85 tape: it doesn't start with a program's header");
  }
  return blocks;
}

std::vector<TapeBlock> pmd85_tape(std::span<const std::uint8_t> image, Pmd85TapeKind kind) {
  const auto blocks = read_pmd85_tape(image);
  const bool mato = kind == Pmd85TapeKind::kMato;
  std::vector<TapeBlock> tape;
  for (std::size_t first = 0; first < blocks.size();) {
    Signal signal(mato ? kMatoHz : kHalvesHz);
    std::size_t next = first;
    do {
      if (mato) {
        mato_block(signal, blocks[next]);
      } else {
        phase_block(signal, blocks[next]);
      }
      signal.append(blocks[next].data);
      ++next;
    } while (next < blocks.size() && !blocks[next].header);
    if (mato) {
      mato_zeros(signal, kMatoBodyLeaderBits);
    } else {
      for (int bit = 0; bit < kTailBits; ++bit) {
        phase_bit(signal, true);
      }
    }
    signal.add(false, static_cast<int>(std::int64_t{mato ? kMatoHz : kHalvesHz} * kGapMilliseconds / 1000));
    tape.push_back(signal.finish(title_of(blocks[first].data)));
    first = next;
  }
  return tape;
}

} // namespace vitrine::devices
