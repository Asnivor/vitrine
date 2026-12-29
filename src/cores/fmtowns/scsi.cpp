// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Barry Rodewald, R. Belmont
// Derived from: MAME @ db241df3f0 src/devices/machine/fm_scsi.cpp (what the registers do to the bus)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/fmtowns/scsi.h"

namespace vitrine::cores::fmtowns {

using devices::ScsiDisk;

void Scsi::reset() {
  disk_.reset();
  data_ = 0;
  control_ = 0;
  pending_ = false;
}

std::int64_t Scsi::next_event() const {
  return disk_.next_event() == INT64_MAX ? INT64_MAX : disk_.next_event() * kClock;
}

void Scsi::run_to(std::int64_t time) {
  const bool before = disk_.request();
  disk_.run_to(time / kClock);
  // A request for anything but data tells the program.
  if (!before && disk_.request() && (disk_.phase() & ScsiDisk::kCommand) != 0) {
    pending_ = true;
  }
}

bool Scsi::data_request() const {
  return (control_ & kDma) != 0 && disk_.request() && (disk_.phase() & ScsiDisk::kCommand) == 0;
}

std::uint8_t Scsi::handshake(std::uint8_t value, std::int64_t time, devices::ScsiMedium* medium) {
  const std::uint8_t in = disk_.data();
  disk_.acknowledge(value);
  disk_.release_acknowledge(time / kClock, medium);
  return in;
}

std::uint8_t Scsi::dma_read(std::int64_t time, devices::ScsiMedium* medium) { return handshake(0, time, medium); }

void Scsi::dma_write(std::uint8_t value, std::int64_t time, devices::ScsiMedium* medium) {
  (void)handshake(value, time, medium);
}

std::uint8_t Scsi::read(int port, std::int64_t time, devices::ScsiMedium* medium) {
  run_to(time);
  if (port == 0xC30) {
    pending_ = false;
    const bool input = disk_.request() && (disk_.phase() & ScsiDisk::kDataIn) != 0;
    return input ? handshake(0, time, medium) : 0xFF;
  }
  if (port != 0xC32) {
    return 0xFF;
  }
  int value = pending_ ? 0x02 : 0;
  if (disk_.busy()) {
    const int phase = disk_.phase();
    value |= 0x08 | ((phase & 2) != 0 ? 0x10 : 0) | ((phase & 4) != 0 ? 0x20 : 0) | ((phase & 1) != 0 ? 0x40 : 0) |
             (disk_.request() ? 0x80 : 0);
  }
  return static_cast<std::uint8_t>(value);
}

void Scsi::write(int port, std::uint8_t value, std::int64_t time, devices::ScsiMedium* medium) {
  run_to(time);
  if (port == 0xC30) {
    pending_ = false;
    data_ = value;
    if (disk_.request() && (disk_.phase() & ScsiDisk::kDataIn) == 0) {
      (void)handshake(value, time, medium);
    }
    return;
  }
  if (port != 0xC32) {
    return;
  }
  const bool selects = (value & kSelect) != 0 && (control_ & kSelect) == 0;
  control_ = value;
  if ((value & kReset) != 0) {
    disk_.reset();
    pending_ = false;
    return;
  }
  disk_.set_attention((value & kAttention) != 0);
  if (selects) {
    (void)disk_.select(data_, (value & kAttention) != 0, time / kClock, medium);
  }
}

void Scsi::sync_state(emu::StateArchive& archive) {
  archive.section("scsi", 1, [&] {
    disk_.sync_state(archive);
    archive.sync("data", data_);
    archive.sync("control", control_);
    archive.sync("pending", pending_);
  });
}

} // namespace vitrine::cores::fmtowns
