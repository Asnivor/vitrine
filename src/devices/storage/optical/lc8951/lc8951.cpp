// SPDX-License-Identifier: GPL-3.0-or-later AND MIT AND ISC
// Copyright (C) 2026 Vitrine contributors
// Derived from: krikzz/mega-ed-pub @ 80708bec1c fpga/mapper/lib_mcd/cdc.sv, Copyright (c) 2026 krikzz
// Derived from: ares @ 620acad1fa ares/md/mcd/cdc.cpp, Copyright (c) 2004-2025 ares team, Near et al

#include "devices/storage/optical/lc8951/lc8951.h"

#include "devices/storage/optical/cd_image/cd_image.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::size_t kSyncBytes = 12;

void set_low(std::uint16_t& word, std::uint8_t value) { word = static_cast<std::uint16_t>((word & 0xFF00) | value); }
void set_high(std::uint16_t& word, std::uint8_t value) {
  word = static_cast<std::uint16_t>((word & 0x00FF) | value << 8);
}
std::uint8_t low(int word) { return static_cast<std::uint8_t>(word & 0xFF); }
std::uint8_t high(int word) { return static_cast<std::uint8_t>(word >> 8 & 0xFF); }

} // namespace

void Lc8951::reset() {
  interface_ = 0;
  control_ = {};
  mode_ = 0;
  header_ = kNoHeader;
  subheader_ = {};
  received_ = false;
  valid_ = false;
  interrupt_time_ = false;
  block_pending_ = false;
  transfer_pending_ = false;
  transferring_ = false;
  trigger_ = false;
}

std::uint8_t Lc8951::read(int reg) {
  switch (reg) {
  case 1: // the interface's status; a nought says that it is so
    return static_cast<std::uint8_t>(0x95 | (transfer_pending_ ? 0 : 0x40) | (block_pending_ ? 0 : 0x20) |
                                     (transferring_ ? 0 : 0x0A));
  case 2:
    return low(count_);
  case 3: // the upper half tells of the transfer's interrupt, four times
    return static_cast<std::uint8_t>(high(count_) | (transfer_pending_ ? 0xF0 : 0));
  case 4:
  case 5:
  case 6:
  case 7: {
    const auto index = static_cast<std::size_t>(reg - 4);
    return (control_[1] & kSubheader) != 0 ? subheader_[index] : header_[index];
  }
  case 8:
    return low(block_read_);
  case 9:
    return high(block_read_);
  case 10:
    return low(write_address_);
  case 11:
    return high(write_address_);
  case 12: // no errors: the check was right
    return decoding() ? 0x80 : 0;
  case 13:
    return 0;
  case 14:
    return mode_;
  case 15:
    block_pending_ = false;
    return valid_ ? 0 : 0x80;
  default:
    return 0xFF;
  }
}

void Lc8951::set_mode() {
  mode_ = static_cast<std::uint8_t>(control_[1] & kMode);
  if ((control_[0] & kAutomatic) != 0) {
    mode_ = static_cast<std::uint8_t>(mode_ | (control_[1] & kForm));
  }
}

void Lc8951::write(int reg, std::uint8_t value) {
  switch (reg) {
  case 1:
    interface_ = value;
    if ((value & kDataOn) == 0) {
      transferring_ = false;
      transfer_pending_ = false;
      trigger_ = false;
    }
    break;
  case 2:
    set_low(count_, value);
    break;
  case 3:
    set_high(count_, value & 0x0F);
    break;
  case 4:
    set_low(source_, value);
    break;
  case 5:
    set_high(source_, value);
    break;
  case 6:
    if ((interface_ & kDataOn) != 0) {
      transferring_ = true;
      trigger_ = true;
    }
    break;
  case 7:
    transfer_pending_ = false;
    break;
  case 8:
    set_low(write_address_, value);
    break;
  case 9:
    set_high(write_address_, value);
    break;
  case 10:
    control_[0] = value;
    set_mode();
    if ((value & kDecoderOn) == 0) {
      header_ = kNoHeader;
      block_pending_ = false;
      received_ = false;
    }
    break;
  case 11:
    control_[1] = value;
    set_mode();
    if ((value & kSyncInterrupt) == 0) {
      block_pending_ = false;
    }
    break;
  case 12:
    set_low(block_, value);
    set_low(block_read_, value);
    break;
  case 13:
    set_high(block_, value);
    set_high(block_read_, value);
    break;
  case 15:
    reset();
    break;
  default:
    break;
  }
}

void Lc8951::receive(std::span<const std::uint8_t, kSectorBytes> sector) {
  if (!decoding()) {
    return;
  }
  std::copy_n(sector.begin() + kSyncBytes, next_header_.size(), next_header_.begin());
  std::copy_n(sector.begin() + kSyncBytes + 4, next_subheader_.size(), next_subheader_.begin());
  received_ = true;
  if ((control_[0] & kWriteOn) != 0) {
    std::array<std::uint8_t, kSectorBytes> bytes{};
    std::ranges::copy(sector, bytes.begin());
    const bool q = (control_[0] & kCorrectQ) != 0;
    const bool p = (control_[0] & kCorrectP) != 0;
    constexpr std::size_t kModeAt = 15;
    if ((q || p) && bytes[kModeAt] == 1) {
      optical::correct_mode1_sector(bytes, q, p);
    }
    // From the header on; the sync that ends it is the next one's.
    for (std::size_t index = 0; index < kSectorBytes; ++index) {
      buffer_[(block_ + index) % buffer_.size()] = bytes[(index + kSyncBytes) % kSectorBytes];
    }
  }
}

void Lc8951::block() {
  if (!decoding()) {
    return;
  }
  if (std::exchange(received_, false)) {
    header_ = next_header_;
    subheader_ = next_subheader_;
    if ((control_[0] & kWriteOn) != 0) {
      write_address_ = static_cast<std::uint16_t>(write_address_ + kSectorBytes);
      block_read_ = block_;
      block_ = static_cast<std::uint16_t>(block_ + kSectorBytes);
    }
  } else {
    header_ = kNoHeader;
    subheader_ = {};
  }
  valid_ = true;
  interrupt_time_ = true;
  block_pending_ = (control_[1] & kSyncInterrupt) != 0;
}

int Lc8951::step_block() {
  if (std::exchange(interrupt_time_, false)) {
    block_pending_ = false;
    return kValidTicks - kInterruptTicks;
  }
  valid_ = false;
  return 0;
}

void Lc8951::end_transfer() {
  transferring_ = false;
  transfer_pending_ = true;
}

bool Lc8951::take_trigger() { return std::exchange(trigger_, false); }

void Lc8951::sync_state(emu::StateArchive& archive) {
  archive.section("lc8951", 1, [&] {
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync_array("header", std::span(header_));
    archive.sync_array("next_header", std::span(next_header_));
    archive.sync_array("subheader", std::span(subheader_));
    archive.sync_array("next_subheader", std::span(next_subheader_));
    archive.sync_array("control", std::span(control_));
    archive.sync("interface", interface_);
    archive.sync("mode", mode_);
    archive.sync("count", count_);
    archive.sync("source", source_);
    archive.sync("write_address", write_address_);
    archive.sync("block", block_);
    archive.sync("block_read", block_read_);
    archive.sync("received", received_);
    archive.sync("valid", valid_);
    archive.sync("interrupt_time", interrupt_time_);
    archive.sync("block_pending", block_pending_);
    archive.sync("transfer_pending", transfer_pending_);
    archive.sync("transferring", transferring_);
    archive.sync("trigger", trigger_);
  });
}

} // namespace vitrine::devices
