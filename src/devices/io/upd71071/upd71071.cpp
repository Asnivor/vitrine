// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/upd71071/upd71071.h"

#include <span>

namespace vitrine::devices {
namespace {

enum Register {
  kInitialise = 0,
  kChannel = 1,
  kCountLow = 2,
  kCountHigh = 3,
  kAddress = 4, // to 7
  kControlLow = 8,
  kControlHigh = 9,
  kMode = 10,
  kStatus = 11,
  kTemporaryLow = 12,
  kTemporaryHigh = 13,
  kRequest = 14,
  kMask = 15
};

constexpr int kAutoInitialise = 0x10;
constexpr int kAddressDown = 0x20;

} // namespace

void Upd71071::reset() {
  channels_ = {};
  selected_ = 0;
  base_ = false;
  control_ = 0;
  ended_ = 0;
  request_ = 0;
  mask_ = 0x0F;
}

void Upd71071::write(int reg, std::uint8_t value) {
  Channel& channel = channels_[index(selected_)];
  switch (reg & 15) {
  case kInitialise:
    if ((value & 1) != 0) { // RES
      reset();
    }
    initialise_ = value & 2; // the bus's width
    break;
  case kChannel:
    selected_ = value & 3;
    base_ = (value & 4) != 0;
    break;
  case kCountLow:
  case kCountHigh: {
    const int shift = (reg & 1) * 8;
    const auto merge = [&](std::uint16_t old) {
      return static_cast<std::uint16_t>((old & ~(0xFF << shift)) | (value << shift));
    };
    channel.base_count = merge(channel.base_count);
    if (!base_) {
      channel.count = merge(channel.count);
    }
    break;
  }
  case kAddress:
  case kAddress + 1:
  case kAddress + 2:
  case kAddress + 3: {
    const int shift = (reg & 3) * 8;
    const auto merge = [&](std::uint32_t old) {
      return (old & ~(std::uint32_t{0xFF} << shift)) | (static_cast<std::uint32_t>(value) << shift);
    };
    channel.base_address = merge(channel.base_address);
    if (!base_) {
      channel.address = merge(channel.address);
    }
    break;
  }
  case kControlLow:
    control_ = static_cast<std::uint16_t>((control_ & 0xFF00) | value);
    break;
  case kControlHigh:
    control_ = static_cast<std::uint16_t>((control_ & 0x00FF) | ((value & 3) << 8));
    break;
  case kMode:
    channel.mode = value;
    break;
  case kRequest:
    request_ = value & 0x0F;
    break;
  case kMask:
    mask_ = value & 0x0F;
    break;
  default:
    break; // the status and temporary registers are read only
  }
}

std::uint8_t Upd71071::read(int reg) {
  const Channel& channel = channels_[index(selected_)];
  switch (reg & 15) {
  case kInitialise:
    return initialise_;
  case kChannel:
    return static_cast<std::uint8_t>((1 << selected_) | (base_ ? 0x10 : 0));
  case kCountLow:
  case kCountHigh:
    return static_cast<std::uint8_t>((base_ ? channel.base_count : channel.count) >> ((reg & 1) * 8));
  case kAddress:
  case kAddress + 1:
  case kAddress + 2:
  case kAddress + 3:
    return static_cast<std::uint8_t>((base_ ? channel.base_address : channel.address) >> ((reg & 3) * 8));
  case kControlLow:
    return static_cast<std::uint8_t>(control_);
  case kControlHigh:
    return static_cast<std::uint8_t>(control_ >> 8);
  case kMode:
    return channel.mode & 0xFD;
  case kStatus: {
    const std::uint8_t value = ended_;
    ended_ = 0;
    return value;
  }
  case kRequest:
    return request_;
  case kMask:
    return mask_;
  default:
    return 0; // the temporary register, for transfers between memories
  }
}

std::optional<Upd71071::Transfer> Upd71071::take(int number) {
  if (!enabled(number)) {
    return std::nullopt;
  }
  Channel& channel = channels_[index(number)];
  const int bytes = bytes_per_count(number);
  Transfer transfer{channel.address, bytes, Direction::Verify, channel.count == 0};
  if (((channel.mode >> 2) & 3) == 1) {
    transfer.direction = Direction::ToMemory;
  } else if (((channel.mode >> 2) & 3) == 2) {
    transfer.direction = Direction::FromMemory;
  }
  if ((channel.mode & kAddressDown) != 0) {
    channel.address -= static_cast<std::uint32_t>(bytes);
  } else {
    channel.address += static_cast<std::uint32_t>(bytes);
  }
  --channel.count;
  if (transfer.last) {
    ended_ = static_cast<std::uint8_t>(ended_ | (1 << number));
    if ((channel.mode & kAutoInitialise) != 0) {
      // Both of them (data sheet, page 19; Shadow of the Beast on the FM Towns needs the address too).
      channel.address = channel.base_address;
      channel.count = channel.base_count;
    } else {
      mask_ = static_cast<std::uint8_t>(mask_ | (1 << number));
    }
  }
  return transfer;
}

void Upd71071::sync_state(emu::StateArchive& archive) {
  archive.section("upd71071", 1, [&] {
    for (Channel& channel : channels_) {
      archive.sync("address", channel.address);
      archive.sync("base_address", channel.base_address);
      archive.sync("count", channel.count);
      archive.sync("base_count", channel.base_count);
      archive.sync("mode", channel.mode);
    }
    archive.sync("selected", selected_);
    archive.sync("base", base_);
    archive.sync("initialise", initialise_);
    archive.sync("control", control_);
    archive.sync("ended", ended_);
    archive.sync("request", request_);
    archive.sync("mask", mask_);
  });
}

} // namespace vitrine::devices
