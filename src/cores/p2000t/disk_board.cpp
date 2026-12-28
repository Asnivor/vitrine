// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/p2000t/disk_board.h"

namespace vitrine::cores::p2000t {
namespace {

constexpr int kFinished = 0; // the CTC's channels
constexpr int kNotReady = 1;

// One side of 35 tracks, whose sectors' cylinder numbers start at 1.
constexpr devices::DiskGeometry kGeometry{
    .cylinders = 35, .heads = 1, .sectors_per_track = 16, .sector_size = 256, .gap3 = 50, .first_cylinder_id = 1};

constexpr DiskMechanism kDrives{.profile = devices::FloppyDriveProfile::kFloppy525Pc360, .first_unit = 1};

} // namespace

DiskBoard::DiskBoard(devices::Z80Ctc& ctc, std::int64_t clock_hz)
    : ctc_(ctc), station_(kGeometry, {"dsk", "img", "bin", "td0", "imd", "hfe"}, clock_hz, kDrives),
      patience_(clock_hz / 2) {
  auto& controller = station_.controller();
  controller.ready_tied = true; // the board looks for the index pulses itself
  controller.waits_for_disk = true;
  // The monitor asks once after a reset how things are, and waits for its next command's interrupt: none may be pending.
  controller.ready_change_irq = false;
}

void DiskBoard::reset(std::int64_t now) {
  station_.reset(now);
  latch_ = 0;
  interrupt_ = not_ready_ = false;
  waiting_since_ = -1;
}

void DiskBoard::catch_up(std::int64_t now) {
  if (!running()) {
    return;
  }
  station_.catch_up(now);
  const bool interrupt = station_.controller().int_pending();
  if (interrupt && !interrupt_) {
    ctc_.pulse_trigger(kFinished, now);
  }
  interrupt_ = interrupt;

  if (!station_.controller().waiting_for_disk()) {
    waiting_since_ = -1;
    not_ready_ = false;
  } else if (waiting_since_ < 0) {
    waiting_since_ = now;
  } else if (!not_ready_ && now - waiting_since_ >= patience_) {
    not_ready_ = true;
    ctc_.pulse_trigger(kNotReady, now);
  }
}

std::uint8_t DiskBoard::read(std::uint8_t port, std::int64_t now) {
  catch_up(now);
  auto& controller = station_.controller();
  switch (port) {
  case kStatus:
    return running() ? controller.read_status() : std::uint8_t{0};
  case kData:
    return (latch_ & kAcknowledge) != 0 ? controller.dma_read() : controller.read_data();
  case kLatch:
    return controller.drq() ? 0xFF : 0xFE;
  default:
    return 0xFF;
  }
}

void DiskBoard::write(std::uint8_t port, std::uint8_t value, std::int64_t now) {
  catch_up(now);
  auto& controller = station_.controller();
  if (port == kData && running()) {
    if ((latch_ & kAcknowledge) != 0) {
      controller.dma_write(value);
    } else {
      controller.write_data(value);
    }
  } else if (port == kLatch) {
    const auto risen = static_cast<std::uint8_t>(value & ~latch_);
    latch_ = value;
    if ((value & kEnable) == 0) {
      station_.reset(now);
      interrupt_ = false;
    } else if ((risen & kEnable) != 0) {
      station_.catch_up(now); // the time in reset
    }
    if ((risen & kTerminalCount) != 0) {
      controller.terminal_count();
    }
    station_.set_motors((value & kMotor) != 0);
  }
  catch_up(now);
}

void DiskBoard::sync_state(emu::StateArchive& archive) {
  archive.section("P2000 disk board", 1, [&] {
    archive.sync("Latch", latch_);
    archive.sync("Interrupt", interrupt_);
    archive.sync("Waiting since", waiting_since_);
    archive.sync("Not ready", not_ready_);
    station_.sync_state(archive);
  });
}

} // namespace vitrine::cores::p2000t
