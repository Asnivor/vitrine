// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/husky/serial.h"

namespace vitrine::cores::husky {
namespace {

constexpr int kDataBits = 8;

} // namespace

void FileSender::insert(std::span<const std::uint8_t> file) {
  file_.assign(file.begin(), file.end());
  sending_ = false;
  level_ = true;
}

void FileSender::send() {
  position_ = 0;
  phase_ = 0;
  bit_ = 0;
  level_ = true;
  sending_ = !file_.empty();
}

void FileSender::tick() {
  constexpr std::uint8_t kBitsInAll = 1 + kDataBits + 2;
  if (!sending_) {
    return;
  }
  phase_ += static_cast<std::uint32_t>(baud_);
  if (phase_ < static_cast<std::uint32_t>(clock_hz_)) {
    return;
  }
  phase_ -= static_cast<std::uint32_t>(clock_hz_);
  if (bit_ == kBitsInAll) {
    bit_ = 0;
    ++position_;
  }
  if (position_ >= file_.size()) {
    sending_ = false;
    level_ = true;
    return;
  }
  if (bit_ == 0) {
    level_ = false;
  } else if (bit_ <= kDataBits) {
    level_ = ((file_[position_] >> (bit_ - 1)) & 1) != 0;
  } else {
    level_ = true;
  }
  ++bit_;
}

void FileSender::sync_state(emu::StateArchive& archive) {
  archive.section("file_sender", 1, [&] {
    archive.sync("position", position_);
    archive.sync("phase", phase_);
    archive.sync("bit", bit_);
    archive.sync("sending", sending_);
    archive.sync("level", level_);
  });
}

void SerialListener::set_level(bool level, int bit_clocks) {
  if (level_ && !level && left_ == 0) {
    bit_clocks_ = bit_clocks;
    left_ = bit_clocks + bit_clocks / 2;
    bits_ = 0;
    value_ = 0;
  }
  level_ = level;
}

std::optional<std::uint8_t> SerialListener::sample() {
  if (bits_ == kDataBits) {
    return level_ ? std::optional<std::uint8_t>(value_) : std::nullopt; // the stop bit
  }
  value_ = static_cast<std::uint8_t>(value_ | ((level_ ? 1 : 0) << bits_));
  ++bits_;
  left_ = bit_clocks_;
  return std::nullopt;
}

void SerialListener::sync_state(emu::StateArchive& archive) {
  archive.section("serial_listener", 1, [&] {
    archive.sync("level", level_);
    archive.sync("bit_clocks", bit_clocks_);
    archive.sync("left", left_);
    archive.sync("bits", bits_);
    archive.sync("value", value_);
    if (archive.is_reading() && (bits_ > kDataBits || bit_clocks_ < 0)) {
      throw emu::StateError("state: the serial line's bits are out of range");
    }
  });
}

} // namespace vitrine::cores::husky
