// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/bus/apple2/block_card/block_card.h"

#include <algorithm>
#include <span>

namespace vitrine::devices {

namespace {

// The ports, after firmware.asm.
enum Port : unsigned { kRun = 0, kDrive = 2, kBlockLow = 3, kBlockHigh = 4, kData = 5, kSizeLow = 6, kSizeHigh = 7 };
enum Command : std::uint8_t { kStatus = 0, kRead = 1, kWrite = 2, kFormat = 3 };

} // namespace

void BlockCard::set_disk(std::size_t index, AppleBlockDisk* disk) {
  disks_[index] = disk;
  present_ = present_ || disk != nullptr;
}

void BlockCard::reset() {
  present_ = std::ranges::any_of(disks_, [](const auto* disk) { return disk != nullptr; });
  writing_ = false;
  result_ = 0;
  place_ = 0;
}

std::uint16_t BlockCard::size() const {
  constexpr std::uint32_t kMost = 0xffff; // ProDOS's numbers have 16 bits
  return disk() == nullptr ? std::uint16_t{0} : static_cast<std::uint16_t>(std::min(disk()->blocks(), kMost));
}

std::uint8_t BlockCard::peek_port(unsigned port) const {
  switch (port) {
  case kRun:
    return result_;
  case kData:
    return place_ < data_.size() ? data_[place_] : std::uint8_t{0xff};
  case kSizeLow:
    return static_cast<std::uint8_t>(size());
  case kSizeHigh:
    return static_cast<std::uint8_t>(size() >> 8);
  default:
    return 0xff;
  }
}

std::uint8_t BlockCard::read_port(unsigned port) {
  const auto value = peek_port(port);
  if (port == kData && place_ < data_.size()) {
    ++place_;
  }
  return value;
}

void BlockCard::write_port(unsigned port, std::uint8_t value) {
  switch (port) {
  case kRun:
    run(value);
    break;
  case kDrive:
    drive_ = value >> 7;
    break;
  case kBlockLow:
    block_ = static_cast<std::uint16_t>((block_ & 0xff00) | value);
    break;
  case kBlockHigh:
    block_ = static_cast<std::uint16_t>((block_ & 0xff) | value << 8);
    break;
  case kData:
    if (writing_ && place_ < data_.size()) {
      data_[place_++] = value;
      if (place_ == data_.size()) {
        store();
      }
    }
    break;
  default:
    break;
  }
}

void BlockCard::run(std::uint8_t command) {
  writing_ = false;
  place_ = 0;
  if (disk() == nullptr) {
    result_ = kNoDisk;
    return;
  }
  const bool moves = command == kRead || command == kWrite;
  if (command > kFormat || (moves && block_ >= size())) {
    result_ = kReadError;
    return;
  }
  if (command == kStatus || command == kRead) { // a protected disk still answers with its size
    result_ = 0;
  } else {
    result_ = disk()->write_protected() ? kProtected : 0;
  }
  if (result_ != 0 || !moves) {
    return;
  }
  ++accesses_[drive_];
  if (command == kRead) {
    std::ranges::copy(disk()->block(block_), data_.begin());
  } else {
    writing_ = true;
  }
}

// The last byte of a block has come.
void BlockCard::store() {
  writing_ = false;
  if (disk() == nullptr) { // taken out meanwhile
    result_ = kNoDisk;
    return;
  }
  disk()->write(block_, data_);
}

void BlockCard::sync_state(emu::StateArchive& ar) {
  ar.section("BlockCard", 1, [&] {
    ar.sync_array("Data", std::span(data_));
    ar.sync_array("Accesses", std::span(accesses_));
    ar.sync("Place", place_);
    ar.sync("Block", block_);
    ar.sync("Drive", drive_);
    ar.sync("Result", result_);
    ar.sync("Writing", writing_);
    ar.sync("Present", present_);
    if (ar.is_reading() && (drive_ >= kDisks || place_ > data_.size())) {
      throw emu::StateError("hard disk card: out of range");
    }
  });
}

} // namespace vitrine::devices
