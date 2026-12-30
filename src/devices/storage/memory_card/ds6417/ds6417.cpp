// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/machine/ds6417.{h,cpp}, copyright-holders Carl

#include "devices/storage/memory_card/ds6417/ds6417.h"

namespace vitrine::devices {

namespace {

constexpr std::uint32_t kAddressMask = Ds6417::kBytes - 1;

} // namespace

void Ds6417::restart() {
  reading_ = started_ = false;
  count_ = 0;
  command_ = 0;
}

void Ds6417::set_reset(bool level) {
  if (!level && reset_) {
    restart();
  }
  reset_ = level;
}

void Ds6417::add_to_crc(bool bit) {
  constexpr int kPolynomial = 0xE6;
  const bool odd = ((crc_ & 1) != 0) != bit;
  crc_ = static_cast<std::uint8_t>((crc_ >> 1) ^ (odd ? kPolynomial : 0));
}

// The card gives its bits at the clock's fall and takes them at its rise.
void Ds6417::set_clock(bool level) {
  if (!reset_ || clock_ == level) {
    return;
  }
  clock_ = level;
  if (!level && reading_) {
    shift_out();
  } else if (level && !reading_) {
    shift_in();
  }
}

void Ds6417::shift_out() {
  if ((count_ & 7) == 0) {
    switch (command_) {
    case kReadProtection:
      shifter_ = static_cast<std::uint8_t>(protection_);
      break;
    case kReadCrc:
      shifter_ = crc_;
      break;
    default:
      shifter_ = memory_[address_];
      address_ = (address_ + 1) & kAddressMask;
      break;
    }
  }
  data_ = (shifter_ & 1) != 0;
  shifter_ >>= 1;
  ++count_;
  add_to_crc(data_);
}

void Ds6417::shift_in() {
  shifter_ = static_cast<std::uint8_t>(shifter_ >> 1 | (data_ ? 0x80 : 0));
  ++count_;
  if (started_) {
    add_to_crc(data_);
  }
  if ((count_ & 7) != 0) {
    return;
  }
  if (!started_) {
    take_command_byte();
  } else if (command_ == kWrite) {
    memory_[address_] = shifter_;
    address_ = (address_ + 1) & kAddressMask;
  } else if (command_ == kWriteProtection) {
    protection_ = shifter_;
  }
}

// Seven bytes: the card's own number, three of address with the command at their top, two that choose a part, and a
// checksum.
void Ds6417::take_command_byte() {
  switch (count_ / 8) {
  case 1:
    if (shifter_ != 0xE8 && shifter_ != 0x17) {
      restart();
    }
    break;
  case 2:
    address_ = shifter_;
    break;
  case 3:
    address_ |= static_cast<std::uint32_t>(shifter_) << 8;
    break;
  case 4:
    command_ = shifter_ >> 3;
    address_ &= kAddressMask;
    break;
  case 7:
    start();
    break;
  default:
    break;
  }
}

void Ds6417::start() {
  if ((command_ & kReadMasked) == kReadMasked) {
    command_ = kReadMasked;
  }
  switch (command_) {
  case kRead:
  case kReadMasked:
    crc_ = 0;
    reading_ = true;
    break;
  case kReadProtection:
  case kReadCrc:
    reading_ = true;
    break;
  case kWrite:
    crc_ = 0;
    break;
  case kWriteProtection:
    break;
  default:
    restart();
    return;
  }
  started_ = true;
}

void Ds6417::sync_state(emu::StateArchive& archive) {
  archive.section("ds6417", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync("reset", reset_);
    archive.sync("clock", clock_);
    archive.sync("data", data_);
    archive.sync("reading", reading_);
    archive.sync("started", started_);
    archive.sync("command", command_);
    archive.sync("address", address_);
    archive.sync("protection", protection_);
    archive.sync("crc", crc_);
    archive.sync("shifter", shifter_);
    archive.sync("count", count_);
  });
}

} // namespace vitrine::devices
