// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pc6001/internal_disk.h"

#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/floppy/formats/disk_formats.h"

namespace vitrine::cores::pc6001 {
namespace {
enum Port { kBufferEnd = 0xD3, kMotorState = 0xD4, kMotors = 0xD6, kLength = 0xDA, kStatus = 0xDC, kData = 0xDD };
constexpr devices::DiskGeometry kSingleSided{40, 1, 16, 256, 1, 51}; // the ROM's FORMAT: GPL 33
constexpr std::size_t kSingleSidedBytes = 40 * 16 * 256;
constexpr int kReceive = 0x40; // the status register's DIO: the controller has a byte for the computer
} // namespace

void InternalDisk::configure(int clock, bool eighty_tracks, bool second_drive) {
  auto profile = devices::FloppyDriveProfile::kFloppy35;
  profile.sides = 1;
  profile.cylinders = eighty_tracks ? 80 : 40;
  for (auto& drive : drives_) {
    drive.set_profile(profile);
  }
  fdc_.drives = {&drives_[0], second_drive ? &drives_[1] : nullptr, nullptr, nullptr};
  // A drive answers a RECALIBRATE with no disk in it. The ROM looks for its drives once, at the start (voicerom.66
  // 3936), and one that didn't answer would stay missing when a disk goes in later.
  fdc_.ready_tied = true;
  // It waits for one interrupt a command (3BD0) and expects it to be the command's own.
  fdc_.ready_change_irq = false;
  fdc_.configure_timing(clock);
}

void InternalDisk::reset() {
  fdc_.reset();
  buffer_.fill(0);
  length_ = position_ = elapsed_ = 0;
  motors_ = 0xFF;
  for (auto& drive : drives_) {
    drive.motor_on = false;
  }
}

void InternalDisk::clock() {
  if (++elapsed_ < kDivider) {
    return;
  }
  fdc_.clock(elapsed_);
  elapsed_ = 0;
  if (fdc_.data_request()) {
    transfer();
  }
}

void InternalDisk::transfer() {
  auto& byte = buffer_[static_cast<std::size_t>(position_) % buffer_.size()];
  if ((fdc_.read_status() & kReceive) != 0) {
    byte = fdc_.dma_read();
  } else {
    fdc_.dma_write(byte);
  }
  if (++position_ >= length_) {
    fdc_.terminal_count();
  }
}

std::uint8_t InternalDisk::read(std::uint16_t port) {
  const int low = port & 0xFF;
  if (low <= kBufferEnd) {
    return buffer_[static_cast<std::size_t>((low & 3) * kPage + (port >> 8))];
  }
  switch (low) {
  case kMotorState:
    return motors_;
  case kStatus:
    return fdc_.read_status();
  case kData:
    return fdc_.read_data();
  default:
    return 0xFF;
  }
}

void InternalDisk::write(std::uint16_t port, std::uint8_t value) {
  const int low = port & 0xFF;
  if (low <= kBufferEnd) {
    buffer_[static_cast<std::size_t>((low & 3) * kPage + (port >> 8))] = value;
    return;
  }
  switch (low) {
  case kMotors:
    motors_ = value;
    drives_[0].motor_on = (value & 1) == 0;
    drives_[1].motor_on = (value & 2) == 0;
    break;
  case kLength:
    length_ = (0x0F - (value & 0x0F)) * kPage;
    position_ = 0;
    break;
  case kData:
    fdc_.write_data(value);
    break;
  default:
    break;
  }
}

devices::FluxDisk InternalDisk::decode(std::span<const std::uint8_t> image, bool eighty_tracks) {
  if (devices::is_d88(image)) {
    return devices::flux_from_d88(image);
  }
  if (image.size() == kSingleSidedBytes || (eighty_tracks && image.size() == 2 * kSingleSidedBytes)) {
    auto geometry = kSingleSided;
    geometry.cylinders = image.size() == kSingleSidedBytes ? 40 : 80;
    return devices::flux_from_raw_sectors(image, geometry);
  }
  if (devices::is_known_disk_image(image)) {
    return devices::load_disk_image(image);
  }
  throw devices::DiskFormatError(eighty_tracks ? "Expected a D88 disk or a sector image of 160 or 320 KB."
                                               : "Expected a D88 disk or a sector image of 160 KB.");
}

void InternalDisk::sync_state(emu::StateArchive& archive) {
  archive.section("pc6601_disk", 1, [&] {
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync("length", length_);
    archive.sync("position", position_);
    archive.sync("elapsed", elapsed_);
    archive.sync("motors", motors_);
    fdc_.sync_state(archive);
    for (auto& drive : drives_) {
      drive.sync_state(archive);
    }
  });
}
} // namespace vitrine::cores::pc6001
