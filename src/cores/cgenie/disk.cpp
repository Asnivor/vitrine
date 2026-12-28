// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best
// Derived from: MAME @ db241df3f0 src/devices/bus/cgenie/expansion/floppy.cpp and floppy.h (the EG2013's memory map,
//               its drive/side latch, the 25 ms timer interrupt and the WD2793's commands)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
// The EG2013 disk controller, from MAME's floppy.cpp (GPL-2.0-or-later, Dirk Best). MAME's chip is a
// WD2793 at 1 MHz; this uses Vitrine's WD1793 (the same command set and registers, the 2797's head
// load and READY behaviour), which is the nearest part the shared devices have. The DOS ROM is the
// core's; this class is the controller and its two 5.25" drives.

#include "cores/cgenie/disk.h"

#include "devices/storage/floppy/controllers/wd1772/wd1793_states.h"
#include "devices/storage/floppy/formats/cgd/cgd.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::cgenie {

namespace {

// The controller decodes the low nibble of a port in &FF00-&FFFF: A4-A7 are the mirror MAME's
// mirror(0x10) folds, so &E0-&E3/&F0-&F3 are the interrupt/select latch and &EC-&EF/&FC-&FF the
// chip's four registers.
constexpr int kSelectBase = 0x00;
constexpr int kCommand = 0x0C;
constexpr int kTrack = 0x0D;
constexpr int kSector = 0x0E;
constexpr int kData = 0x0F;
constexpr std::uint8_t kDensityMask = 0xFE;
constexpr std::uint8_t kDensityCommand = 0xFE;
constexpr std::uint8_t kDensityDouble = 0x01;

} // namespace

Disk::Disk(std::int64_t cpu_hz) : cpu_hz_(cpu_hz > 0 ? cpu_hz : 2'216'808) {
  fdc_.set_1793(true);
  fdc_.set_drive_ready(true);
  fdc_.set_type1_commit_us(32);
  fdc_.set_external_motor(true);
  fdc_.drives = {&drives_[0], &drives_[1]};
  fdc_.configure_timing(cpu_hz_);
  host_.disk = this;
  fdc_.host = &host_;
  fdc_.reset();
  timer_next_ = 0;
}

bool Disk::ours(std::uint16_t address) const {
  if ((address & 0xFF00) != 0xFF00) {
    return false;
  }
  const int low = address & 0x0F;
  return (low >= kSelectBase && low <= kSelectBase + 3) || low >= kCommand;
}

void Disk::catch_up(std::int64_t cycle) {
  std::int64_t delta = cycle - last_;
  last_ = cycle;
  while (delta > 0) {
    const auto step = static_cast<int>(std::min<std::int64_t>(delta, 100'000));
    fdc_.clock(step);
    delta -= step;
  }
  while (timer_next_ <= cycle) {
    irq_status_ = static_cast<std::uint8_t>(irq_status_ | kIrqTimer);
    timer_next_ += (cpu_hz_ * 25) / 1000; // 25 ms (MAME's TIMER)
  }
}

void Disk::Host::on_fdc_interrupt(bool on) {
  if (on) {
    disk->irq_status_ = static_cast<std::uint8_t>(disk->irq_status_ | kIrqWdc);
  } else {
    disk->irq_status_ = static_cast<std::uint8_t>(disk->irq_status_ & ~kIrqWdc);
  }
}

void Disk::reset(std::int64_t cycle) {
  catch_up(cycle);
  fdc_.reset();
  control_ = 0;
  irq_status_ = 0;
  dden_ = true;
  select();
  timer_next_ = cycle + (cpu_hz_ * 25) / 1000;
}

// The drive/side latch: bits 0-3 pick a drive (the last one selected wins, as MAME), bit 4 the side,
// and a selected drive's motor runs.
void Disk::select() {
  int drive = -1;
  for (int i = 0; i < 4; ++i) {
    if ((control_ & (1u << i)) != 0) {
      drive = i;
    }
  }
  const int valid = drive >= 0 && drive < drive_count_ ? drive : -1;
  fdc_.select(valid, (control_ >> 4) & 1, dden_);
  for (int i = 0; i < 2; ++i) {
    drives_[static_cast<std::size_t>(i)].motor_on = drive >= 0 && drive < drive_count_ && i == drive;
  }
}

bool Disk::read(std::uint16_t address, std::int64_t cycle, std::uint8_t& value) {
  if (!ours(address)) {
    return false;
  }
  catch_up(cycle);
  const int low = address & 0x0F;
  if (low <= kSelectBase + 3) {
    value = irq_status_;
    irq_status_ = static_cast<std::uint8_t>(irq_status_ & ~kIrqTimer);
    return true;
  }
  switch (low) {
  case kCommand:
    value = fdc_.read(0);
    break;
  case kTrack:
    value = fdc_.read(1);
    break;
  case kSector:
    value = fdc_.read(2);
    break;
  case kData:
    value = fdc_.read(3);
    break;
  default:
    value = 0xFF;
    break;
  }
  return true;
}

bool Disk::write(std::uint16_t address, std::uint8_t value, std::int64_t cycle) {
  if (!ours(address)) {
    return false;
  }
  catch_up(cycle);
  const int low = address & 0x0F;
  if (low <= kSelectBase + 3) {
    control_ = value;
    select();
    return true;
  }
  switch (low) {
  case kCommand:
    // The density is a command of its own: &FE single, &FF double. (The DOS writes &FE with bit 0 of its drive table's
    // flags, which its own table sets for 18 sectors a track and clears for 10.)
    if ((value & kDensityMask) == kDensityCommand) {
      dden_ = (value & kDensityDouble) != 0;
      select();
    } else {
      fdc_.write(0, value);
    }
    break;
  case kTrack:
    fdc_.write(1, value);
    break;
  case kSector:
    fdc_.write(2, value);
    break;
  case kData:
    fdc_.write(3, value);
    break;
  default:
    break;
  }
  return true;
}

void Disk::sync_state(emu::StateArchive& ar) {
  ar.section("fdc", 2, [&] {
    ar.sync("last", last_);
    ar.sync("timer_next", timer_next_);
    ar.sync("control", control_);
    ar.sync("irq_status", irq_status_);
    ar.sync("dden", dden_);
    const bool current = ar.section_version() >= 2;
    devices::sync_1793_state(fdc_, ar, current);
    if (!current) {
      dden_ = !dden_; // (it was held the other way round)
      select();
    }
  });
}

devices::FluxDisk load_cgenie_disk(std::span<const std::uint8_t> data) {
  if (data.size() < 8) {
    throw devices::DiskFormatError("the disk image is empty or too small");
  }
  if (devices::is_cgd(data)) {
    return devices::flux_from_cgd(data);
  }
  // The shared reader handles extended DSK and the flux formats; a raw image is a Colour Genie 5.25"
  // disk: 40 tracks, one side, 9 sectors of 512 bytes (180K) or 16 of 256 (160K).
  devices::DiskGeometry geometry{40, 1, 9, 512, 1, 78};
  if (data.size() == 40u * 16u * 256u) {
    geometry = {40, 1, 16, 256, 1, 78};
  } else if (data.size() == 80u * 2u * 9u * 512u) {
    geometry = {80, 2, 9, 512, 1, 78};
  }
  return devices::load_disk_image(data, &geometry);
}

std::vector<std::uint8_t> cgenie_disk_image(const devices::FluxDisk& disk) { return devices::edsk_from_flux(disk); }

} // namespace vitrine::cores::cgenie
