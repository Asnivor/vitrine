// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/segaai/tape_layout.h"

#include "cores/segaai/tape_receiver.h"
#include "devices/io/i8251/i8251.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <initializer_list>
#include <optional>

namespace vitrine::cores::segaai {
namespace {

constexpr int kKumonStretch = 106;
constexpr int kEnglishStretch = 100;

// A count is this long, and each is longer than the one before: fitted to the six English tapes, whose positions it
// gives to within a second.
constexpr std::int64_t kCountMicroseconds = 929'500;
constexpr std::int64_t kGrowthMicroseconds = 465;

// Kumon's: a record begins with FF, CA and 35. The directory's follows with its name, and the first file's with "ｇ".
constexpr int kRecordBits = 50;
constexpr std::uint64_t record_bits(std::initializer_list<int> bytes) {
  std::uint64_t bits = 0;
  for (const int byte : bytes) {
    bits <<= 1; // the start bit
    for (int bit = 0; bit < 8; ++bit) {
      bits = bits << 1 | static_cast<std::uint64_t>(byte >> bit & 1);
    }
    bits = bits << 1 | 1;
  }
  return bits;
}
constexpr std::uint64_t kDirectory = record_bits({0xFF, 0xCA, 0x35, 'D', 'I'});
constexpr std::uint64_t kFirstFile = record_bits({0xFF, 0xCA, 0x35, 0x82, 0x87});
constexpr std::int64_t kDirectoryCount = 66;
constexpr std::int64_t kFirstFileCount = 96;
// How long after the count the record starts: the directory's as the ROM plays it, the file's as on the tapes whose
// directory was read.
constexpr std::int64_t kDirectoryDelay = 1'380;
constexpr std::int64_t kFirstFileDelay = 6'700;
constexpr std::int64_t kUsualStart = 2'000;

std::int64_t milliseconds(std::int64_t time, int rate) { return time * rate / 1000; }

// The last bytes of an English tape's data: at least four zeros, the tape's number, a file and a count, and two sums.
class EnglishFrames {
public:
  EnglishFrames() {
    constexpr std::uint8_t kEightBitsOddParity = 0x5D;
    serial_.reset();
    serial_.write_control(kEightBitsOddParity);
    serial_.write_control(devices::I8251::kReceiveEnable);
  }
  // The count that the bits up to here give, if they end a frame.
  std::optional<int> feed(bool bit) {
    serial_.receive_clock(bit);
    if (!serial_.receive_ready()) {
      return std::nullopt;
    }
    std::ranges::copy(last_.begin() + 1, last_.end(), last_.begin());
    last_.back() = serial_.read_data();
    const bool zeros = std::all_of(last_.begin(), last_.begin() + 4, [](std::uint8_t byte) { return byte == 0; });
    const std::uint8_t id = last_[4];
    const std::uint8_t file = last_[5];
    const std::uint8_t count = last_[6];
    const auto sum = static_cast<std::uint8_t>(~(id + file + count));
    const auto turned = static_cast<std::uint8_t>(~(id + std::rotl(file, 1) + std::rotl(count, 2) + std::rotl(sum, 3)));
    if (!zeros || id == 0 || last_[7] != sum || last_[8] != turned) {
      return std::nullopt;
    }
    return (file & 3) << 8 | count;
  }

private:
  devices::I8251 serial_;
  std::array<std::uint8_t, 9> last_{};
};

} // namespace

std::int64_t TapeLayout::sample_at(std::int64_t count, int rate) const {
  const std::int64_t time = kCountMicroseconds * count + kGrowthMicroseconds * count * count;
  return start + time * stretch / 100 * rate / 1'000'000;
}

TapeLayout find_layout(devices::TapeRecording& recording) {
  constexpr std::int64_t kSeconds = 130;
  constexpr std::uint64_t kRecordMask = (std::uint64_t{1} << kRecordBits) - 1;
  const int rate = recording.rate();
  const std::int64_t end = std::min(recording.length(), kSeconds * rate);
  TapeLayout layout;
  TapeReceiver receiver(rate);
  EnglishFrames english;
  std::uint64_t bits = 0;
  const auto kumon = [&](std::int64_t now, std::int64_t count, std::int64_t delay) {
    const std::int64_t record = kRecordBits * 2 * receiver.half_cell() / TapeReceiver::kUnit;
    layout.stretch = kKumonStretch;
    layout.start = now - record - milliseconds(delay, rate) - layout.sample_at(count, rate);
    layout.certain = true;
  };
  for (std::int64_t now = 0; now < end; ++now) {
    const auto bit = receiver.feed(recording.at(now).right);
    if (!bit) {
      continue;
    }
    bits = (bits << 1 | (*bit ? 1U : 0U)) & kRecordMask;
    if (bits == kDirectory) {
      kumon(now, kDirectoryCount, kDirectoryDelay);
      return layout;
    }
    if (bits == kFirstFile) {
      kumon(now, kFirstFileCount, kFirstFileDelay);
      return layout;
    }
    if (const auto count = english.feed(*bit)) {
      layout.stretch = kEnglishStretch;
      // Half way through the count.
      layout.start = now - (layout.sample_at(*count, rate) + layout.sample_at(*count + 1, rate)) / 2;
      layout.certain = true;
      return layout;
    }
  }
  layout.stretch = kKumonStretch;
  layout.start = milliseconds(kUsualStart, rate);
  return layout;
}

} // namespace vitrine::cores::segaai
