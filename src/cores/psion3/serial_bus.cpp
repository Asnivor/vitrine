// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Nigel Barnes
// Derived from: MAME @ db241df3f0 src/devices/machine/psion_asic5.cpp, psion_ssd.cpp and psion_asic3.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/psion3/serial_bus.h"

#include <stdexcept>
#include <utility>

namespace vitrine::cores::psion3 {
namespace {

constexpr int kRegister = 0x0F; // in a control frame
constexpr int kOperation = 0xC0;
constexpr int kSelect = 0x40;
constexpr int kRead = 0xC0;
constexpr std::uint8_t kPackId = 0x02;  // selects an ASIC5 on a disk
constexpr std::uint8_t kPowerId = 0x43; // selects the power supply

constexpr std::uint8_t kReadOnly = 0xE0; // the kind of memory: one that can't be written

// How many chips of what size make a disk, as its pins say it, and a chip's address lines.
struct Size {
  std::size_t bytes;
  std::uint8_t information;
  int width;
};
constexpr std::array<Size, 8> kSizes{{
    {0x010000, 0x09, 15},
    {0x020000, 0x03, 17},
    {0x040000, 0x0B, 17},
    {0x080000, 0x0C, 18},
    {0x100000, 0x1C, 18},
    {0x200000, 0x1D, 19},
    {0x400000, 0x1E, 20},
    {0x800000, 0x1F, 21},
}};

} // namespace

DiskImage DiskImage::from_file(std::vector<std::uint8_t> bytes) {
  if (!fits(bytes.size())) {
    throw std::runtime_error("This isn't a Psion Solid State Disk: they hold 64K, 128K and so on up to 8M");
  }
  DiskImage disk;
  disk.flash = bytes[0] == 0xA5 && bytes[1] == 0xF1;
  disk.bytes = std::move(bytes);
  return disk;
}

DiskImage DiskImage::new_ram(std::size_t size) {
  DiskImage disk;
  disk.bytes.assign(size, 0);
  return disk;
}

// A flash disk never changes.
void DiskImage::sync_state(emu::StateArchive& archive) {
  if (flash) {
    return;
  }
  archive.section("disk", 1, [&] {
    const std::size_t size = bytes.size();
    archive.sync_vector("bytes", bytes);
    archive.sync("changed", changed);
    if (bytes.size() != size) {
      bytes.resize(size);
      throw emu::StateError("state: a Solid State Disk has another size");
    }
  });
}

void DiskDrive::insert(DiskImage* disk) {
  disk_ = disk;
  information_ = 0;
  width_ = 0;
  if (disk == nullptr) {
    return;
  }
  for (const Size& size : kSizes) {
    if (size.bytes == disk->bytes.size()) {
      information_ = static_cast<std::uint8_t>(size.information | (disk->flash ? kReadOnly : 0));
      width_ = size.width;
    }
  }
}

void DiskDrive::reset() {
  mode_ = 0;
  high_next_ = false;
  low_ = 0;
  middle_ = 0;
  high_ = 0;
}

std::size_t DiskDrive::address() const {
  constexpr int kChipBits = 6; // of the high byte: which chip
  const std::size_t whole = low_ | (static_cast<std::size_t>(middle_) << 8) | (static_cast<std::size_t>(high_) << 16);
  const std::size_t chip = high_ >> kChipBits;
  return ((whole & ((std::size_t{1} << width_) - 1)) | (chip << width_)) & (disk_->bytes.size() - 1);
}

void DiskDrive::take(Frame frame, std::uint8_t value) {
  if (disk_ == nullptr) {
    return;
  }
  switch (frame) {
  case Frame::Null:
    reset();
    return;
  case Frame::Control: {
    constexpr std::uint8_t kWriteAddress = 0x93;
    control_ = value;
    if (value == kWriteAddress) {
      high_next_ = false;
    }
    return;
  }
  case Frame::Data:
    break;
  }
  switch (control_ & kRegister) {
  case 0x00:
    if (!disk_->flash) {
      disk_->bytes[address()] = value;
      disk_->changed = true;
    }
    count();
    break;
  case 0x01:
    if (port_b_mode() == kLatch) {
      low_ = value;
    }
    break;
  case 0x02:
    mode_ = value;
    break;
  case 0x03:
    if (high_next_) {
      high_ = value;
    } else {
      middle_ = value;
      if (port_b_mode() == kCounter) {
        low_ = 0;
      }
    }
    high_next_ = true;
    break;
  default:
    break;
  }
}

std::uint8_t DiskDrive::answer() {
  if (disk_ == nullptr) {
    return 0;
  }
  const int which = control_ & kRegister;
  if ((control_ & kOperation) == kSelect) {
    return which == kPackId ? information_ : 0;
  }
  if ((control_ & kOperation) != kRead) {
    return 0;
  }
  switch (which) {
  case 0x00: {
    const std::uint8_t value = disk_->bytes[address()];
    count();
    return value;
  }
  case 0x01:
    return port_b_mode() == kLatch ? low_ : 0;
  case 0x02:
    count();
    return 0;
  default:
    return 0;
  }
}

void DiskDrive::sync_state(emu::StateArchive& archive) {
  archive.section("ssd", 1, [&] {
    archive.sync("control", control_);
    archive.sync("mode", mode_);
    archive.sync("high_next", high_next_);
    archive.sync("low", low_);
    archive.sync("middle", middle_);
    archive.sync("high", high_);
  });
}

void PowerSupply::reset() {
  control_ = 0;
  source_ = 0;
  high_byte_ = false;
}

void PowerSupply::take(Frame frame, std::uint8_t value) {
  switch (frame) {
  case Frame::Null:
    reset();
    return;
  case Frame::Control:
    control_ = value;
    return;
  case Frame::Data:
    break;
  }
  const int which = control_ & kRegister;
  if (kind_ == Kind::Asic5) {
    if (which == 0x03) {
      source_ = value >> 6;
    } else if (which == 0x07) {
      high_byte_ = (value & 0x04) != 0;
    }
  } else if (which == 0x01) {
    source_ = (value >> 5) & 3;
  }
}

// The converter's four inputs: the touchpad, the disks' programming volts, and the batteries, which are always good.
std::uint16_t PowerSupply::convert() const {
  constexpr std::uint16_t kGood = 0x7FF;
  if (source_ == 0) {
    return touch_;
  }
  if (kind_ == Kind::Asic5) {
    return source_ == 1 ? 0 : kGood;
  }
  return source_ == 2 ? 0 : kGood;
}

std::uint8_t PowerSupply::answer() {
  constexpr std::uint8_t kInformation = 0x80;
  if ((control_ & kOperation) == kSelect) {
    return control_ == kPowerId ? kInformation : 0;
  }
  if ((control_ & kOperation) != kRead) {
    return 0;
  }
  const std::uint16_t value = convert();
  const int which = control_ & kRegister;
  if (kind_ == Kind::Asic5) {
    constexpr std::uint8_t kPowerFailed = 0x02; // or the MC doesn't set itself up
    if (which == 0x00) {
      return static_cast<std::uint8_t>(high_byte_ ? (value >> 8) & 0x0F : (value & 0xFF) ^ 0x80);
    }
    return which == 0x0D ? kPowerFailed : 0;
  }
  constexpr std::uint8_t kColdStart = 0x40;
  if (which == 0x00) {
    return static_cast<std::uint8_t>(value);
  }
  return which == 0x01 ? static_cast<std::uint8_t>(((value >> 8) & 7) | kColdStart) : 0;
}

void PowerSupply::sync_state(emu::StateArchive& archive) {
  archive.section("power", 1, [&] {
    archive.sync("control", control_);
    archive.sync("source", source_);
    archive.sync("high_byte", high_byte_);
    archive.sync("touch", touch_);
  });
}

} // namespace vitrine::cores::psion3
