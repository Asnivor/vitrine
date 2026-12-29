// SPDX-License-Identifier: BSD-2-Clause AND GPL-3.0-or-later
// Copyright (c) 2019 Michael Steil
// Copyright (c) 2020 Frank van den Hoef
// Derived from: the Commander X16 emulator (github.com/X16Community/x16-emulator) @ 15ebcbbf45,
//               src/sdcard.c, 2-clause BSD
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/sd_card/sd_card.h"

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <span>
#include <utility>

namespace vitrine::devices {
namespace {

// The commands' numbers; an application's have bit 7 set here.
enum Command : int {
  kGoIdle = 0,
  kSendInterfaceCondition = 8,
  kSendCardData = 9,
  kSendIdentity = 10,
  kStopTransmission = 12,
  kSendStatus = 13,
  kReadBlock = 17,
  kReadBlocks = 18,
  kWriteBlock = 24,
  kWriteBlocks = 25,
  kApplicationCommand = 55,
  kReadConditions = 58,
  kSendOperatingCondition = 0x80 | 41
};

constexpr int kStartBlock = 0xFE;
constexpr int kStartOneOfMany = 0xFC;
constexpr int kStopWriting = 0xFD;
constexpr int kOutOfRange = 0x08;
constexpr int kAccepted = 0x05;
constexpr int kBusy = 0x00;
constexpr int kNothing = 0xFF;
constexpr int kCommandBytes = 6;

} // namespace

void SdCard::insert(std::shared_ptr<DiskImage> image) {
  image_ = std::move(image);
  idle_ = true;
  ready_ = false;
  application_ = false;
  streaming_ = false;
  received_count_ = 0;
  response_count_ = 0;
  response_at_ = 0;
}

void SdCard::select(bool on) {
  selected_ = on;
  received_count_ = 0;
}

void SdCard::answer(std::initializer_list<int> bytes) {
  response_count_ = 0;
  response_at_ = 0;
  for (const int byte : bytes) {
    response_[static_cast<std::size_t>(response_count_)] = static_cast<std::uint8_t>(byte);
    ++response_count_;
  }
}

// The card-specific data register, as an SDHC card's.
void SdCard::answer_capacity() {
  constexpr int kUnitLog2 = 10; // of 512K, in blocks
  const auto units = static_cast<int>(std::max<std::uint64_t>(image_->sectors() >> kUnitLog2, 1)) - 1;
  answer({kNothing, kNothing, 0x00, kNothing, kStartBlock,
          0x40, 0x0E, 0x00, 0x32, 0x5B, 0x59, 0x00,                       // times, speed and classes of commands
          (units >> 16) & 0x3F, (units >> 8) & 0xFF, units & 0xFF,        // the capacity
          0x7F, 0x80, 0x0A, 0x40, 0x00, 0x01});
}

// The card's identification register: who made it, its name, its number and when.
void SdCard::answer_identity() {
  answer({kNothing, 0x00, kNothing, kStartBlock,
          0x00, 'V', 'T', 'V', 'C', 'A', 'R', 'D', 0x10, 0x00, 0x00, 0x00, 0x01, 0x01, 0x81, 0x01, 0x00, 0x01});
}

// Puts the block after what is already in the response.
void SdCard::answer_block() {
  auto out = response_.begin() + response_count_;
  std::array<std::uint8_t, DiskImage::kSectorBytes> data{};
  if (!image_->read(block_, data)) {
    *out = kOutOfRange;
    ++response_count_;
    streaming_ = false;
    return;
  }
  *out++ = kStartBlock;
  out = std::copy(data.begin(), data.end(), out);
  *out++ = 0; // the check bytes, which nobody looks at in SPI mode
  *out++ = 0;
  response_count_ = static_cast<int>(out - response_.begin());
}

void SdCard::command() {
  command_ = (received_[0] & 0x3F) | (application_ ? 0x80 : 0);
  application_ = false;
  const std::uint32_t argument = (static_cast<std::uint32_t>(received_[1]) << 24) |
                                 (static_cast<std::uint32_t>(received_[2]) << 16) |
                                 (static_cast<std::uint32_t>(received_[3]) << 8) | received_[4];
  switch (command_) {
  case kGoIdle:
    idle_ = true;
    streaming_ = false;
    answer_status();
    break;
  case kSendInterfaceCondition: // it repeats the voltage and the check pattern
    answer({0x01, 0x00, 0x00, received_[3] & 0x0F, received_[4]});
    break;
  case kSendCardData:
    answer_capacity();
    break;
  case kSendIdentity:
    answer_identity();
    break;
  case kSendOperatingCondition:
    idle_ = false;
    ready_ = true;
    answer_status();
    break;
  case kStopTransmission:
    streaming_ = false;
    answer_status();
    break;
  case kSendStatus:
    if (ready_) {
      answer({0x00, 0x00});
    } else {
      answer({0x1F, 0xFF});
    }
    break;
  case kReadBlock:
  case kReadBlocks:
    streaming_ = command_ == kReadBlocks;
    block_ = argument;
    answer({0x00});
    answer_block();
    break;
  case kWriteBlock:
  case kWriteBlocks:
    block_ = argument;
    if (block_ >= image_->sectors()) {
      answer({0x00, kOutOfRange});
    } else {
      answer_status();
    }
    break;
  case kApplicationCommand:
    application_ = true;
    answer_status();
    break;
  case kReadConditions: // powered up, and numbered by blocks
    answer({0x00, 0xC0, 0xFF, 0x80, 0x00});
    break;
  default:
    answer_status();
    break;
  }
}

void SdCard::write_block() {
  const bool one = command_ == kWriteBlock && received_[0] == kStartBlock;
  const bool one_of_many = command_ == kWriteBlocks && received_[0] == kStartOneOfMany;
  if (!one && !one_of_many) {
    return;
  }
  const bool written = image_->write(block_, std::span(received_).subspan<1, DiskImage::kSectorBytes>());
  answer({written ? kAccepted : kOutOfRange, kBusy});
  if (one_of_many) {
    ++block_;
  }
}

std::uint8_t SdCard::exchange(std::uint8_t value) {
  if (!selected_ || image_ == nullptr) {
    return kNothing;
  }
  if (received_count_ == 0 && value == kNothing) {
    if (response_at_ == response_count_) {
      return kNothing;
    }
    const std::uint8_t out = response_[static_cast<std::size_t>(response_at_)];
    ++response_at_;
    if (response_at_ == response_count_ && streaming_) {
      ++block_;
      response_at_ = 0;
      response_count_ = 0;
      answer_block();
    }
    return out;
  }
  if (received_count_ == 0 && value == kStopWriting && command_ == kWriteBlocks) {
    command_ = kGoIdle;
    answer({kBusy});
    return kNothing;
  }
  received_[static_cast<std::size_t>(received_count_)] = value;
  ++received_count_;
  const bool is_command = (received_[0] & 0xC0) == 0x40;
  if (is_command && received_count_ == kCommandBytes) {
    received_count_ = 0;
    command();
  } else if (received_count_ == static_cast<int>(received_.size())) {
    received_count_ = 0;
    write_block();
  }
  return kNothing;
}

void SdCard::sync_state(emu::StateArchive& archive) {
  archive.section("SdCard", 1, [&] {
    archive.sync("selected", selected_);
    archive.sync("idle", idle_);
    archive.sync("ready", ready_);
    archive.sync("application", application_);
    archive.sync("streaming", streaming_);
    archive.sync("command", command_);
    archive.sync("block", block_);
    archive.sync_array("received", std::span(received_));
    archive.sync("received_count", received_count_);
    archive.sync_array("response", std::span(response_));
    archive.sync("response_count", response_count_);
    archive.sync("response_at", response_at_);
  });
}

} // namespace vitrine::devices
