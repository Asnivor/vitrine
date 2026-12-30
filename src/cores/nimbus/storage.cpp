// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Phill Harvey-Smith, Carl
// Derived from: MAME @ db241df3f0 src/mame/rm/rmnimbus_m.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/nimbus/storage.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::nimbus {
namespace {

// Port 400h.
constexpr int kDriveBits = 0x0F;
constexpr int kSideShift = 4;
constexpr int kMotor = 0x20;
constexpr int kBusDma = 0x40;
constexpr int kFloppyDma = 0x80;

// Port 410h, written: the SCSI bus's lines and its interrupt.
constexpr int kBusReset = 0x01;
constexpr int kBusSelect = 0x02;
constexpr int kBusInterrupt = 0x04;
// And read.
constexpr int kReady = 0x01;
constexpr int kNoIndex = 0x02;
constexpr int kMotorOn = 0x04;
constexpr int kNoMessage = 0x08;
constexpr int kBusy = 0x10;
constexpr int kInput = 0x20;
constexpr int kCommand = 0x40;
constexpr int kRequest = 0x80;

// How finely the floppy controller's time is cut: 4 us while it works, whose bytes are 32 us apart.
constexpr std::int64_t kBusyStep = 32;
constexpr std::int64_t kIdleStep = 4096;

// A disk of the time: 28 ms to a block somewhere else and 1 us a byte.
constexpr int kAccessMilliseconds = 28;
constexpr int kMicrosecondsPerSecond = 1'000'000;

} // namespace

Storage::Storage(int clock_hz)
    : clock_hz_(clock_hz), drives_{PcDriveSlot({"drive_a", "Drive A", PcDriveSlot::extensions()},
                                               devices::FloppyDriveProfile::kFloppy35, "3.5inch", clock_hz),
                                   PcDriveSlot({"drive_b", "Drive B", PcDriveSlot::extensions()},
                                               devices::FloppyDriveProfile::kFloppy35, "3.5inch", clock_hz)},
      hard_disk_({"hard_disk", "Hard disk", HardDiskSlot::extensions()}),
      disk_(0, static_cast<std::int64_t>(clock_hz) * kAccessMilliseconds / 1000, clock_hz / kMicrosecondsPerSecond) {
  for (std::size_t i = 0; i < kDrives; ++i) {
    floppy_.drives[i] = &drives_[i].drive();
    reports_.attach(drives_[i]);
  }
  floppy_.ready_tied = true;
  floppy_.paced_reads = true;
  floppy_.configure_timing(clock_hz);
  floppy_.set_rates(true, false);
}

void Storage::attach(SlotBay& bay) {
  for (PcDriveSlot& drive : drives_) {
    bay.attach(drive);
  }
  bay.attach(hard_disk_);
}

void Storage::reset() {
  floppy_.reset();
  disk_.reset();
  write_control(0);
  bus_control_ = 0;
  bus_data_ = 0;
  was_requesting_ = false;
  request_latch_ = false;
}

void Storage::run_to(std::int64_t clock) {
  clock_ = clock;
  for (PcDriveSlot& drive : drives_) {
    drive.run_to(clock);
  }
  if (clock > floppy_clock_) {
    floppy_.clock(static_cast<int>(clock - floppy_clock_));
    floppy_clock_ = clock;
  }
  disk_.run_to(clock);
  watch_request();
  reports_.set_hard_disk_busy(disk_.busy());
}

std::int64_t Storage::next_event() const {
  std::int64_t next = floppy_clock_ + (floppy_.active() ? kBusyStep : kIdleStep);
  for (const PcDriveSlot& drive : drives_) {
    next = std::min(next, drive.next_event());
  }
  return std::min(next, disk_.next_event());
}

bool Storage::interrupt() const {
  // The bus's: a status or a message byte waits.
  const bool bus = disk_.request() && (disk_.phase() & devices::ScsiDisk::kStatus) == devices::ScsiDisk::kStatus &&
                   (bus_control_ & kBusInterrupt) != 0;
  return floppy_.int_request() || bus;
}

bool Storage::dma_request() const {
  const bool command = (disk_.phase() & devices::ScsiDisk::kCommand) != 0;
  return ((control_ & kFloppyDma) != 0 && floppy_.data_request()) ||
         ((control_ & kBusDma) != 0 && request_latch_ && !command);
}

// ---- the floppy drives ----

int Storage::selected_drive() const {
  switch (control_ & kDriveBits) {
  case 2:
    return 1;
  case 4:
    return 2;
  case 8:
    return 3;
  default:
    return 0;
  }
}

void Storage::write_control(std::uint8_t value) {
  control_ = value;
  floppy_.set_system(selected_drive(), value >> kSideShift & 1, true);
  for (PcDriveSlot& drive : drives_) {
    drive.drive().motor_on = (value & kMotor) != 0;
  }
}

// ---- the bus ----

// The latch is a flip-flop that REQ's edge sets and that a command's phase holds clear.
void Storage::watch_request() {
  const bool requesting = disk_.request();
  if (requesting && !was_requesting_) {
    request_latch_ = true;
  }
  was_requesting_ = requesting;
  if ((disk_.phase() & devices::ScsiDisk::kCommand) != 0) {
    request_latch_ = false;
  }
}

// Each byte read or written acknowledges itself.
std::uint8_t Storage::handshake(std::uint8_t value) {
  const std::uint8_t data = disk_.data();
  request_latch_ = false;
  if (disk_.request()) {
    disk_.acknowledge(value);
    disk_.release_acknowledge(clock_, medium());
  }
  watch_request();
  return data;
}

void Storage::write_bus_control(std::uint8_t value) {
  const int rising = value & ~bus_control_;
  bus_control_ = value;
  if ((rising & kBusReset) != 0) {
    disk_.reset();
  }
  if ((rising & kBusSelect) != 0) {
    disk_.select(bus_data_, false, clock_, medium());
  }
  watch_request();
}

// ---- the ports ----

std::uint8_t Storage::read(int port) {
  switch (port) {
  case 0x408:
    return floppy_.read_status();
  case 0x40A:
    return floppy_.read_track();
  case 0x40C:
    return floppy_.read_sector();
  case 0x40E:
    return floppy_.read_data();
  case 0x410: {
    int value = 0;
    if (disk_.busy()) {
      const int phase = disk_.phase();
      value |= kBusy;
      value |= disk_.request() ? kRequest : 0;
      value |= (phase & devices::ScsiDisk::kCommand) != 0 ? kCommand : 0;
      value |= (phase & devices::ScsiDisk::kDataIn) != 0 ? kInput : 0;
      value |= (phase & 4) == 0 ? kNoMessage : 0;
    } else {
      value |= kNoMessage;
    }
    const auto unit = static_cast<std::size_t>(selected_drive());
    if (unit < kDrives) {
      const devices::FloppyDrive& drive = std::as_const(drives_[unit]).drive();
      value |= drive.motor_on ? kMotorOn : 0;
      value |= drive.index() ? 0 : kNoIndex;
      value |= drive.disk != nullptr ? kReady : 0;
    }
    return static_cast<std::uint8_t>(value);
  }
  case 0x418:
    return handshake(0);
  default:
    return 0xFF;
  }
}

void Storage::write(int port, std::uint8_t value) {
  switch (port) {
  case 0x400:
    write_control(value);
    break;
  case 0x408:
    floppy_.write_command(value);
    break;
  case 0x40A:
    floppy_.write_track(value);
    break;
  case 0x40C:
    floppy_.write_sector(value);
    break;
  case 0x40E:
    floppy_.write_data(value);
    break;
  case 0x410:
    write_bus_control(value);
    break;
  case 0x418:
    bus_data_ = value;
    (void)handshake(value);
    break;
  default:
    break;
  }
}

// ---- the hard disk's bytes ----

std::uint32_t Storage::Medium::blocks() const {
  const devices::DiskImage* disk = slot_.disk();
  return disk != nullptr ? static_cast<std::uint32_t>(disk->sectors()) : 0;
}

void Storage::Medium::read_block(std::uint32_t block, std::span<std::uint8_t, kBlock> data) {
  const devices::DiskImage* disk = slot_.disk();
  if (disk == nullptr || !disk->read(block, data)) {
    std::ranges::fill(data, std::uint8_t{0});
  }
}

void Storage::Medium::write_block(std::uint32_t block, std::span<const std::uint8_t, kBlock> data) {
  devices::DiskImage* disk = slot_.disk();
  if (disk != nullptr) {
    (void)disk->write(block, data);
  }
}

void Storage::sync_state(emu::StateArchive& archive) {
  archive.section("storage", 1, [&] {
    archive.sync("clock", clock_);
    archive.sync("floppy_clock", floppy_clock_);
    archive.sync("control", control_);
    archive.sync("bus_control", bus_control_);
    archive.sync("bus_data", bus_data_);
    archive.sync("was_requesting", was_requesting_);
    archive.sync("request_latch", request_latch_);
    for (PcDriveSlot& drive : drives_) {
      drive.sync_state(archive);
    }
    hard_disk_.sync_state(archive);
    floppy_.sync_state(archive);
    disk_.sync_state(archive);
  });
}

} // namespace vitrine::cores::nimbus
