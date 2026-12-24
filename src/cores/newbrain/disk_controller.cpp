// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/newbrain/disk_controller.h"

#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/disk_formats.h"

namespace vitrine::cores::newbrain {
namespace {

// The controller's ports, by A6 and A5.
constexpr std::uint16_t kPortSelect = 0x60;
constexpr std::uint16_t kFloppyChip = 0x00;
constexpr std::uint16_t kLatch = 0x20;
constexpr std::uint16_t kCallStatus = 0x40;

constexpr std::uint8_t kMotor = 0x01;
constexpr std::uint8_t kChipReset = 0x02;
constexpr std::uint8_t kTerminalCount = 0x04;

// What the controller reads of the call.
constexpr std::uint8_t kInterruptSeen = 0x20;
constexpr std::uint8_t kPagedSeen = 0x40;
constexpr std::uint8_t kCallSeen = 0x80;

constexpr int kMoreTracks = 80;

Upd765Station::Setup setup(int tracks) {
  Upd765Station::Setup out;
  out.geometry = {tracks, 2, 10, 512, 1, 24};
  out.extensions = {"img", "imd", "td0", "dsk", "hfe"};
  out.drive =
      tracks == kMoreTracks ? devices::FloppyDriveProfile::kFloppy525 : devices::FloppyDriveProfile::kFloppy525Pc360;
  return out;
}

} // namespace

DiskController::DiskController(int tracks, std::int64_t clock_hz) : station_(setup(tracks), clock_hz) {
  station_.controller().clock_8mhz = true;
  station_.controller().ready_tied = true;
}

void DiskController::reset(std::int64_t now) {
  station_.reset(now);
  call_ = 0;
  latch_ = 0;
}

bool DiskController::write_call(std::uint8_t value, std::int64_t now) {
  const bool was_running = running();
  call_ = value;
  if (!running()) {
    write_port(kLatch, 0, now); // its reset clears the latch
  }
  return running() && !was_running;
}

std::uint8_t DiskController::read_port(std::uint16_t port, std::int64_t now) {
  auto& chip = station_.controller();
  station_.catch_up(now);
  switch (port & kPortSelect) {
  case kFloppyChip:
    return (port & 1) != 0 ? chip.read_data() : chip.read_status();
  case kCallStatus:
    return static_cast<std::uint8_t>((chip.int_pending() ? kInterruptSeen : 0) |
                                     ((call_ & kPaged) != 0 ? kPagedSeen : 0) | ((call_ & kCall) != 0 ? kCallSeen : 0));
  default:
    return 0xFF;
  }
}

void DiskController::write_port(std::uint16_t port, std::uint8_t value, std::int64_t now) {
  auto& chip = station_.controller();
  station_.catch_up(now);
  switch (port & kPortSelect) {
  case kFloppyChip:
    if ((port & 1) != 0 && (latch_ & kChipReset) == 0) {
      chip.write_data(value);
    }
    break;
  case kLatch:
    if ((value & kChipReset) != 0) {
      chip.reset();
    }
    if ((value & kTerminalCount) != 0) {
      chip.terminal_count();
    }
    station_.set_motors((value & kMotor) != 0);
    latch_ = value;
    break;
  default:
    break;
  }
}

void DiskController::sync_state(emu::StateArchive& archive) {
  archive.section("disk_controller", 1, [&] {
    archive.sync("call", call_);
    archive.sync("latch", latch_);
    station_.sync_state(archive);
  });
}

} // namespace vitrine::cores::newbrain
