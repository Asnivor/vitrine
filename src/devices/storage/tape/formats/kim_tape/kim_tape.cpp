// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/kim_tape/kim_tape.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>

namespace vitrine::devices {
namespace {

constexpr std::array<std::uint8_t, 4> kSignature = {'K', 'I', 'M', '1'};
constexpr std::size_t kHeader = 9;

constexpr int kSyncBytes = 100;
constexpr std::uint8_t kSync = 0x16;
constexpr std::uint8_t kStart = '*';
constexpr std::uint8_t kEnd = '/';
constexpr std::uint8_t kEndOfTape = 0x04;

// A bit is three parts of 2484 us: nine waves of 3623 Hz, then the bit, then six of 2415 Hz.
constexpr std::int64_t kTapeHz = 3'500'000;
constexpr int kHighHalf = 138; // microseconds
constexpr int kLowHalf = 207;
constexpr int kHighWaves = 9;
constexpr int kLowWaves = 6;

class Signal {
public:
  Signal() { block_.type = TapeBlockType::DirectRecording; }

  void byte(std::uint8_t value) {
    for (int bit = 0; bit < 8; ++bit) {
      part(true);
      part(((value >> bit) & 1) == 0);
      part(false);
    }
  }
  // A byte of the file as its two hexadecimal digits.
  void digits(std::uint8_t value) {
    constexpr const char* kDigits = "0123456789ABCDEF";
    byte(static_cast<std::uint8_t>(kDigits[value >> 4]));
    byte(static_cast<std::uint8_t>(kDigits[value & 0x0F]));
  }
  TapeBlock& block() { return block_; }

private:
  void part(bool high) {
    const int waves = high ? kHighWaves : kLowWaves;
    for (int half = 0; half < 2 * waves; ++half) {
      microseconds_ += high ? kHighHalf : kLowHalf;
      const std::int64_t end = microseconds_ * kTapeHz / 1'000'000;
      block_.add_period(static_cast<int>(end - at_), half % 2 == 0);
      at_ = end;
    }
  }

  TapeBlock block_;
  std::int64_t microseconds_ = 0;
  std::int64_t at_ = 0;
};

} // namespace

bool is_kim_tape(std::span<const std::uint8_t> file) {
  return file.size() > kHeader && std::equal(kSignature.begin(), kSignature.end(), file.begin());
}

KimTape read_kim_file(std::span<const std::uint8_t> file) {
  if (!is_kim_tape(file)) {
    throw TapeFormatError("Not a KIM-1 tape file");
  }
  KimTape tape;
  tape.address = tape_detail::word(file, 4);
  const std::size_t size = tape_detail::word(file, 6);
  tape.id = file[8];
  const auto data = file.subspan(kHeader);
  tape.data.assign(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(std::min(size, data.size())));
  return tape;
}

TapeBlock kim_tape_block(const KimTape& tape) {
  Signal signal;
  for (int count = 0; count < kSyncBytes; ++count) {
    signal.byte(kSync);
  }
  signal.byte(kStart);
  signal.digits(tape.id);
  const auto low = static_cast<std::uint8_t>(tape.address & 0xFF);
  const auto high = static_cast<std::uint8_t>(tape.address >> 8);
  signal.digits(low);
  signal.digits(high);
  unsigned sum = low + high;
  for (const std::uint8_t value : tape.data) {
    signal.digits(value);
    sum += value;
  }
  signal.byte(kEnd);
  signal.digits(static_cast<std::uint8_t>(sum & 0xFF));
  signal.digits(static_cast<std::uint8_t>((sum >> 8) & 0xFF));
  signal.byte(kEndOfTape);
  signal.byte(kEndOfTape);

  TapeBlock& block = signal.block();
  block.data = tape.data;
  constexpr const char* kDigits = "0123456789ABCDEF";
  block.add_info(TapeInfo::Program, std::string("ID ") + kDigits[tape.id >> 4] + kDigits[tape.id & 0x0F]);
  block.add_info(TapeInfo::DataBytes, std::to_string(tape.data.size()) + " Bytes");
  return block;
}

std::vector<TapeBlock> read_kim_tape(std::span<const std::uint8_t> file) {
  return {kim_tape_block(read_kim_file(file))};
}

} // namespace vitrine::devices
