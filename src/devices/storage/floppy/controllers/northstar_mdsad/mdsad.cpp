// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: SIMH @ 990b388103
//               AltairZ80/s100_mdsad.c (MIT licence, Copyright (c) 2007-2022 Howard M. Harte), for the registers,
// the orders and commands, the checksum and the image's order of sides
// Modifications: written anew as a device of Vitrine's; the sectors pass in time and not by counting questions

#include "devices/storage/floppy/controllers/northstar_mdsad/mdsad.h"

#include "devices/storage/floppy/formats/disk_formats.h"

#include <algorithm>
#include <string>

namespace vitrine::devices {

namespace {

// The quarters of the controller's kilobyte.
constexpr int kWriteData = 1, kOrders = 2, kCommand = 3;

// Orders: the low four bits choose a drive, one bit each.
constexpr int kOrderDouble = 0x80, kOrderSide = 0x40, kOrderStepIn = 0x20, kOrderStep = 0x10;

// Commands, the low four bits; the next four say which status comes back, or the data.
constexpr int kNothing = 0, kClearFlag = 1, kInterruptsOff = 2, kInterruptsOn = 3, kSetBody = 4, kMotorsOn = 5,
              kBeginWrite = 6, kResetController = 7;
constexpr int kStatusA = 1, kStatusB = 2, kStatusC = 3, kReadData = 4;

// Status: the top four bits are in all three.
constexpr int kSectorFlag = 0x80, kIndex = 0x40, kDouble = 0x20, kMotors = 0x10;
constexpr int kWindow = 0x08, kReadEnabled = 0x04, kBody = 0x01;     // A
constexpr int kWriting = 0x08, kProtected = 0x02, kTrackZero = 0x01; // B

// From a sector's hole: the window, in which a write may begin, and where the data's sync byte has gone by.
constexpr std::int64_t kWindowMicroseconds = 96;
constexpr std::int64_t kBodyMicroseconds = 1200;
constexpr int kMotorSeconds = 3; // they go on turning this long after the last command

constexpr std::size_t kSingleSize = std::size_t{NorthStarMdsad::kTracks} * NorthStarMdsad::kSectors * 256;
constexpr std::size_t kDoubleSize = 2 * kSingleSize;
constexpr std::size_t kTwoSidedSize = 2 * kDoubleSize;

} // namespace

void NorthStarMdsad::reset() {
  selected_ = 0;
  double_density_ = false;
  side_ = 0;
  step_in_ = false;
  step_ = false;
  motors_until_ = 0;
  interrupts_ = false;
  read_count_ = -1;
  writing_ = false;
}

bool NorthStarMdsad::turning(std::int64_t now) const {
  const Drive& drive = drives_[static_cast<std::size_t>(selected_)];
  return drive.disk != nullptr && motors_on(now) && (!single_ || drive.disk->layout().sector_bytes == kSingleBytes);
}

void NorthStarMdsad::begin_write(std::int64_t now) {
  writing_ = true;
  write_hole_ = holes(now);
  sync_left_ = double_density_ ? 2 : 1;
  write_count_ = 0;
}

// The MDS-A: the write data in the third quarter, and in the fourth one register. Its address's bit 7 turns the motors
// on, bit 6 asks for data, bit 5 for the second status; bits 2 to 4 are the command and bits 0 and 1 what it takes.
std::uint8_t NorthStarMdsad::read_single(int address, std::int64_t now) {
  constexpr int kMotorsBit = 0x80, kDataBit = 0x40, kSecondStatus = 0x20;
  constexpr int kChooseDrive = 0, kWrite = 1, kStep = 2, kInterrupts = 3, kClear = 5, kStop = 6, kDirection = 7;
  constexpr int kWindowBit = 0x40, kMayWrite = 0x08, kBodyBit = 0x04, kProtectedBit = 0x02, kTrackZeroBit = 0x01;
  switch (address >> 8 & 3) {
  case 2:
    write_data(static_cast<std::uint8_t>(address), now);
    return 0;
  case 3:
    break;
  default:
    return 0xFF; // the PROM, twice
  }
  if ((address & kMotorsBit) != 0) {
    motors_until_ = now + kMotorSeconds * clock_hz_;
  }
  if ((address & kDataBit) != 0) {
    return turning(now) ? read_data(now) : std::uint8_t{0xE5};
  }
  const int taken = address & 3;
  switch (address >> 2 & 7) {
  case kChooseDrive:
    selected_ = taken == 0 ? 0 : taken - 1;
    break;
  case kWrite:
    double_density_ = false;
    side_ = 0;
    begin_write(now);
    break;
  case kStep: // the head moves as the step bit is set
    if (Drive* drive = chosen(); (taken & 1) != 0 && !step_) {
      const int to = std::clamp(drive->cylinder + (step_in_ ? 1 : -1), 0, kTracks - 1);
      drive->steps += to != drive->cylinder ? 1 : 0;
      drive->cylinder = to;
    }
    step_ = (taken & 1) != 0;
    break;
  case kInterrupts:
    interrupts_ = (taken & 1) != 0;
    break;
  case kClear:
    flag_cleared_ = holes(now);
    read_count_ = -1;
    break;
  case kStop:
    motors_until_ = 0;
    writing_ = false;
    break;
  case kDirection:
    step_in_ = (taken & 1) != 0;
    break;
  default:
    break;
  }
  const Drive& drive = *chosen();
  const bool turns = turning(now);
  const std::int64_t since = now % sector_clocks();
  const bool window = since < kWindowMicroseconds * clock_hz_ / 1'000'000;
  int status = motors_on(now) ? kMotors : 0;
  status |= turns && holes(now) > flag_cleared_ ? kSectorFlag : 0;
  status |= turns && window ? kWindowBit : 0;
  if ((address & kSecondStatus) != 0) {
    status |= turns ? static_cast<int>(holes(now) % kSectors) : 0;
  } else {
    status |= turns && !window ? kMayWrite : 0;
    status |= turns && since >= kBodyMicroseconds * clock_hz_ / 1'000'000 ? kBodyBit : 0;
    status |= drive.disk != nullptr && drive.disk->write_protected ? kProtectedBit : 0;
    status |= drive.cylinder == 0 ? kTrackZeroBit : 0;
  }
  return static_cast<std::uint8_t>(status);
}

std::uint8_t NorthStarMdsad::read(int address, std::int64_t now) {
  if (single_) {
    return read_single(address, now);
  }
  switch (address >> 8 & 3) {
  case kWriteData:
    write_data(static_cast<std::uint8_t>(address), now);
    return 0;
  case kOrders:
    write_orders(address & 0xFF);
    return 0;
  case kCommand:
    break;
  default:
    return 0xFF; // the PROM is the machine's
  }

  const Drive* drive = chosen();
  const bool turns = turning(now);
  if ((address & 0xF0) >> 4 == kReadData) {
    return read_data(now);
  }
  command(address & 0x0F, now);

  // What the head is over: the hole count is only of use with a disk turning.
  const std::int64_t hole = holes(now);
  const std::int64_t since = now % sector_clocks();
  const int sector = static_cast<int>(hole % kSectors);
  int status = motors_on(now) ? kMotors : 0;
  if (turns) {
    status |= hole > flag_cleared_ ? kSectorFlag : 0;
    status |= sector == 0 ? kIndex : 0;
    status |= drive->disk->layout().sector_bytes == kDoubleBytes ? kDouble : 0;
  }
  switch ((address & 0xF0) >> 4) {
  case kStatusA:
    if (turns) {
      const std::int64_t window = kWindowMicroseconds * clock_hz_ / 1'000'000;
      status |= since < window ? kWindow : kReadEnabled;
      status |= since >= kBodyMicroseconds * clock_hz_ / 1'000'000 ? kBody : 0;
    }
    break;
  case kStatusB:
    status |= writing_ && hole == write_hole_ ? kWriting : 0;
    if (drive != nullptr) {
      status |= drive->cylinder == 0 ? kTrackZero : 0;
      status |= drive->disk != nullptr && drive->disk->write_protected ? kProtected : 0;
    }
    break;
  case kStatusC:
    status |= turns ? sector : 0;
    break;
  default:
    break;
  }
  return static_cast<std::uint8_t>(status);
}

void NorthStarMdsad::write_orders(int value) {
  double_density_ = (value & kOrderDouble) != 0;
  side_ = (value & kOrderSide) != 0 ? 1 : 0;
  step_in_ = (value & kOrderStepIn) != 0;
  const bool step = (value & kOrderStep) != 0;
  // One bit for each drive. With none, the first drive's sector holes still reach the controller: the PROM counts
  // them while the motors come up to speed, before it has chosen a drive.
  switch (value & 0x0F) {
  case 2:
    selected_ = 1;
    break;
  case 4:
    selected_ = 2;
    break;
  case 8:
    selected_ = 3;
    break;
  default:
    selected_ = 0;
    break;
  }
  // The head moves when the step line falls.
  if (Drive* drive = chosen(); drive != nullptr && step_ && !step) {
    const int to = std::clamp(drive->cylinder + (step_in_ ? 1 : -1), 0, kTracks - 1);
    drive->steps += to != drive->cylinder ? 1 : 0;
    drive->cylinder = to;
  }
  step_ = step;
}

void NorthStarMdsad::command(int value, std::int64_t now) {
  switch (value) {
  case kClearFlag:
    flag_cleared_ = holes(now);
    read_count_ = -1;
    break;
  case kInterruptsOff:
    interrupts_ = false;
    break;
  case kInterruptsOn:
    interrupts_ = true;
    break;
  case kMotorsOn:
    motors_until_ = now + kMotorSeconds * clock_hz_;
    break;
  case kBeginWrite:
    begin_write(now);
    break;
  case kResetController:
    motors_until_ = 0;
    writing_ = false;
    break;
  case kNothing:
  case kSetBody:
  default:
    break;
  }
  if (value != kResetController && motors_on(now)) { // a controller in use keeps its motors on
    motors_until_ = now + kMotorSeconds * clock_hz_;
  }
}

// The sector that was under the head when its first byte was asked for, then its checksum: each byte is added by
// exclusive or and the sum turned one bit to the left.
std::uint8_t NorthStarMdsad::read_data(std::int64_t now) {
  const Drive* drive = chosen();
  if (drive == nullptr || drive->disk == nullptr) {
    return 0xE5;
  }
  const HardSectorDisk& disk = *drive->disk;
  if (read_count_ < 0) {
    read_count_ = 0;
    read_cylinder_ = drive->cylinder;
    read_side_ = side_;
    read_sector_ = static_cast<int>(holes(now) % kSectors);
    checksum_ = 0;
  }
  if (!disk.has_track(read_cylinder_, read_side_)) {
    return 0;
  }
  const auto sector = disk.sector(read_cylinder_, read_side_, read_sector_);
  if (read_count_ >= static_cast<int>(sector.size())) {
    return checksum_;
  }
  const std::uint8_t value = sector[static_cast<std::size_t>(read_count_++)];
  checksum_ = static_cast<std::uint8_t>(checksum_ ^ value);
  checksum_ = static_cast<std::uint8_t>(checksum_ << 1 | checksum_ >> 7);
  return value;
}

// What the program writes after its command: zeros, the sync byte (two in double density), the sector's bytes and
// their checksum. The sector is the one whose hole went by before the command.
void NorthStarMdsad::write_data(std::uint8_t value, std::int64_t now) {
  Drive* drive = chosen();
  if (!writing_ || drive == nullptr || drive->disk == nullptr) {
    return;
  }
  HardSectorDisk& disk = *drive->disk;
  const int length = disk.layout().sector_bytes;
  if (holes(now) != write_hole_ || disk.write_protected || !disk.has_track(drive->cylinder, side_) ||
      (length == kDoubleBytes) != double_density_) {
    writing_ = false; // the next hole ends it; a disk of the other density isn't written here
    return;
  }
  if (sync_left_ > 0) {
    sync_left_ -= value != 0 ? 1 : 0;
    return;
  }
  if (write_count_ < length) {
    disk.write_byte(drive->cylinder, side_, static_cast<int>(write_hole_ % kSectors), write_count_++, value);
  } else {
    writing_ = false; // the checksum, which the image doesn't keep
  }
}

void NorthStarMdsad::sync_state(emu::StateArchive& archive) {
  archive.section("northstar_mdsad", 1, [&] {
    for (std::size_t index = 0; index < drives_.size(); ++index) {
      archive.section("drive" + std::to_string(index), 1, [&] {
        archive.sync("cylinder", drives_[index].cylinder);
        archive.sync("steps", drives_[index].steps);
      });
    }
    archive.sync("selected", selected_);
    archive.sync("double_density", double_density_);
    archive.sync("side", side_);
    archive.sync("step_in", step_in_);
    archive.sync("step", step_);
    archive.sync("motors_until", motors_until_);
    archive.sync("flag_cleared", flag_cleared_);
    archive.sync("interrupts", interrupts_);
    archive.sync("read_count", read_count_);
    archive.sync("read_cylinder", read_cylinder_);
    archive.sync("read_side", read_side_);
    archive.sync("read_sector", read_sector_);
    archive.sync("checksum", checksum_);
    archive.sync("writing", writing_);
    archive.sync("write_hole", write_hole_);
    archive.sync("sync_left", sync_left_);
    archive.sync("write_count", write_count_);
  });
}

namespace {

// Where a track's sectors are in the image: the second side's tracks come after the first's, the innermost first.
std::size_t image_offset(const HardSectorDisk::Layout& layout, int cylinder, int side) {
  const auto track = static_cast<std::size_t>(layout.sectors) * static_cast<std::size_t>(layout.sector_bytes);
  const int place = side == 0 ? cylinder : 2 * layout.cylinders - 1 - cylinder;
  return static_cast<std::size_t>(place) * track;
}

} // namespace

HardSectorDisk read_nsi(std::span<const std::uint8_t> image) {
  HardSectorDisk::Layout layout{NorthStarMdsad::kTracks, 1, NorthStarMdsad::kSectors, NorthStarMdsad::kSingleBytes};
  if (image.size() == kDoubleSize) {
    layout.sector_bytes = NorthStarMdsad::kDoubleBytes;
  } else if (image.size() == kTwoSidedSize) {
    layout.sector_bytes = NorthStarMdsad::kDoubleBytes;
    layout.sides = 2;
  } else if (image.size() != kSingleSize) {
    throw DiskFormatError("A North Star disk image is 89,600, 179,200 or 358,400 bytes long.");
  }
  HardSectorDisk disk(layout);
  const auto track = static_cast<std::size_t>(layout.sectors) * static_cast<std::size_t>(layout.sector_bytes);
  for (int cylinder = 0; cylinder < layout.cylinders; ++cylinder) {
    for (int side = 0; side < layout.sides; ++side) {
      const auto from = image.subspan(image_offset(layout, cylinder, side), track);
      for (int sector = 0; sector < layout.sectors; ++sector) {
        const auto bytes =
            from.subspan(static_cast<std::size_t>(sector) * static_cast<std::size_t>(layout.sector_bytes),
                         static_cast<std::size_t>(layout.sector_bytes));
        std::ranges::copy(bytes, disk.sector_to_fill(cylinder, side, sector).begin());
      }
    }
  }
  disk.finish_loading();
  return disk;
}

bool starts_advantage(std::span<const std::uint8_t> image) {
  constexpr std::size_t kSector = std::size_t{4} * 512, kJump = kSector + 10;
  constexpr std::uint8_t kFirstPage = 0xC0, kLastPage = 0xF8, kJumpCode = 0xC3;
  return image.size() > kJump && image[kSector] >= kFirstPage && image[kSector] <= kLastPage &&
         image[kJump] == kJumpCode;
}

std::vector<std::uint8_t> write_nsi(const HardSectorDisk& disk) {
  const HardSectorDisk::Layout& layout = disk.layout();
  const auto track = static_cast<std::size_t>(layout.sectors) * static_cast<std::size_t>(layout.sector_bytes);
  std::vector<std::uint8_t> image(track * static_cast<std::size_t>(layout.cylinders) *
                                  static_cast<std::size_t>(layout.sides));
  for (int cylinder = 0; cylinder < layout.cylinders; ++cylinder) {
    for (int side = 0; side < layout.sides; ++side) {
      auto to = image.begin() + static_cast<std::ptrdiff_t>(image_offset(layout, cylinder, side));
      for (int sector = 0; sector < layout.sectors; ++sector) {
        to = std::ranges::copy(disk.sector(cylinder, side, sector), to).out;
      }
    }
  }
  return image;
}

} // namespace vitrine::devices
