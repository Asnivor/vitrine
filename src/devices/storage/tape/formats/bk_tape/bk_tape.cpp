// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The signal is described in L. Radchenko, "BK-0010 and the cassette recorder" (1990). The lengths are those that the
// monitor ROM's own routine (EMT 36, at 116076) writes at 3 MHz from the machine's memory.

#include "devices/storage/tape/formats/bk_tape/bk_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <cstddef>
#include <utility>

namespace vitrine::devices {

namespace {

constexpr std::size_t kHeaderSize = 4;
constexpr std::size_t kNameSize = 16;
constexpr int kPauseMs = 1000;
constexpr int kPause = 3'500'000; // the same in periods

// Half waves in the tape formats' clock of 3.5 MHz; the routine's are 7/12 of that at 6 MHz.
constexpr int half_wave(int half_clocks) { return half_clocks * 7 / 12; }
constexpr int kTuning = half_wave(872);
constexpr int kZero = half_wave(906);
constexpr int kOne = half_wave(1824);
constexpr int kMarker = half_wave(3630);
constexpr int kFirstMarker = half_wave(18484);
constexpr int kLastMarker = half_wave(9576);
constexpr int kLeaderWaves = 4095;
constexpr int kGapWaves = 8;
constexpr int kTrailerWaves = 255;

class SignalWriter {
public:
  explicit SignalWriter(TapeBlock& block) : block_(block) {}

  void wave(int high, int low) {
    block_.add_period(high, true);
    block_.add_period(low, false);
  }
  void wave(int half) { wave(half, half); }

  // A tuning run, the marker that ends it, and one 1.
  void tuning(int waves) {
    for (int count = 0; count < waves; ++count) {
      wave(kTuning);
    }
    wave(kMarker);
    bit(true);
  }
  void bit(bool one) {
    wave(one ? kOne : kZero);
    wave(kZero); // every bit is followed by a synchronising wave
  }
  void byte(std::uint8_t value) {
    for (int number = 0; number < 8; ++number) {
      bit(((value >> number) & 1) != 0);
    }
  }
  void word(std::uint16_t value) {
    byte(static_cast<std::uint8_t>(value & 0xFF));
    byte(static_cast<std::uint8_t>(value >> 8));
  }

private:
  TapeBlock& block_;
};

std::string octal(unsigned value) {
  std::string text;
  do {
    text.insert(text.begin(), static_cast<char>('0' + (value & 7)));
    value >>= 3;
  } while (value != 0);
  return text;
}

} // namespace

BkFile read_bk_bin(std::span<const std::uint8_t> image) {
  if (image.size() <= kHeaderSize) {
    throw TapeFormatError("Not a BK program (.bin): it is too short to have an address, a length and data");
  }
  const std::uint16_t address = tape_detail::word(image, 0);
  const std::uint16_t length = tape_detail::word(image, 2);
  if (length == 0 || length > image.size() - kHeaderSize) {
    throw TapeFormatError("Not a BK program (.bin): the length it gives doesn't fit the file");
  }
  const auto data = image.subspan(kHeaderSize, length);
  return {address, {data.begin(), data.end()}};
}

std::vector<TapeBlock> bk_tape_blocks(const BkFile& file, std::string_view name) {
  TapeBlock block;
  block.type = TapeBlockType::PureData;
  block.add_info(TapeInfo::Title, std::string(name) + ", " + octal(static_cast<unsigned>(file.data.size())) +
                                      " bytes at " + octal(file.address));
  SignalWriter signal(block);
  signal.wave(kFirstMarker, kTuning);
  signal.tuning(kLeaderWaves);
  signal.tuning(kGapWaves);
  signal.word(file.address);
  signal.word(static_cast<std::uint16_t>(file.data.size()));
  for (std::size_t index = 0; index < kNameSize; ++index) {
    signal.byte(index < name.size() ? static_cast<std::uint8_t>(name[index]) : std::uint8_t{' '});
  }
  signal.tuning(kGapWaves);
  std::uint32_t sum = 0;
  for (const std::uint8_t value : file.data) {
    signal.byte(value);
    sum += value;
    sum = (sum & 0xFFFF) + (sum >> 16); // each carry goes back in at the bottom
  }
  signal.word(static_cast<std::uint16_t>(sum));
  signal.wave(kLastMarker);
  signal.tuning(kTrailerWaves);
  block.add_period(kPause, false);
  block.data = file.data;
  block.pause_ms = kPauseMs;
  std::vector<TapeBlock> blocks;
  blocks.push_back(std::move(block));
  return blocks;
}

std::string bk_tape_name(std::string_view file_name) {
  const std::size_t slash = file_name.find_last_of("/\\");
  if (slash != std::string_view::npos) {
    file_name.remove_prefix(slash + 1);
  }
  const std::size_t dot = file_name.rfind('.');
  if (dot != std::string_view::npos && dot > 0) {
    file_name = file_name.substr(0, dot);
  }
  std::string name;
  for (const char character : file_name.substr(0, kNameSize)) {
    if (character >= 'a' && character <= 'z') {
      name += static_cast<char>(character - 'a' + 'A');
    } else {
      name += character >= ' ' && character < 0x7F ? character : '_';
    }
  }
  while (!name.empty() && name.back() == ' ') {
    name.pop_back();
  }
  return name;
}

} // namespace vitrine::devices
