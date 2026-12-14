// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best
// Derived from: MAME src/mame/bus/cgenie/expansion/floppy.cpp and floppy.h (the EG2013's memory map,
//               its drive/side latch, the 25 ms timer interrupt and the WD2793's commands)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
// The EG2013 disk controller, from MAME's floppy.cpp (GPL-2.0-or-later, Dirk Best). MAME's chip is a
// WD2793 at 1 MHz; this uses Vitrine's WD1793 (the same command set and registers, the 2797's head
// load and READY behaviour), which is the nearest part the shared devices have. The DOS ROM is the
// core's; this class is the controller and its two 5.25" drives.

#include "cores/cgenie/disk.h"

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
constexpr std::uint8_t kDensitySingleBit = 0x01;

} // namespace

Disk::Disk(std::int64_t cpu_hz) : cpu_hz_(cpu_hz > 0 ? cpu_hz : 2'216'808) {
  fdc_.drives = {&drives_[0], &drives_[1], nullptr, nullptr};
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
  const int valid = drive >= 0 && drive < drive_count_ ? drive : 0;
  fdc_.set_system(valid, (control_ >> 4) & 1, dden_);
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
    value = fdc_.read_status();
    break;
  case kTrack:
    value = fdc_.read_track();
    break;
  case kSector:
    value = fdc_.read_sector();
    break;
  case kData:
    value = fdc_.read_data();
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
    // Density is encoded as a pseudo-command (&FE/&FF), as MAME's floppy.cpp has it.
    if ((value & kDensityMask) == kDensityCommand) {
      dden_ = (value & kDensitySingleBit) == 0;
      select();
    } else {
      fdc_.write_command(value);
    }
    break;
  case kTrack:
    fdc_.write_track(value);
    break;
  case kSector:
    fdc_.write_sector(value);
    break;
  case kData:
    fdc_.write_data(value);
    break;
  default:
    break;
  }
  return true;
}

void Disk::sync_state(emu::StateArchive& ar) {
  ar.section("fdc", 1, [&] {
    ar.sync("last", last_);
    ar.sync("timer_next", timer_next_);
    ar.sync("control", control_);
    ar.sync("irq_status", irq_status_);
    ar.sync("dden", dden_);
    fdc_.sync_state(ar);
  });
}

namespace {

// The Colour Genie's own .cgd container: an 80-byte header whose first four little-endian words
// are the geometry (tracks, sides, 18 sectors, 256 bytes), four sectors of reserved header area,
// then the sectors track by track in sector-ID order (cylinder by cylinder, side 0 then side 1)
// and trailing padding. The directory is on the middle track, whose sectors carry a deleted data
// mark as in MAME's cgenie_dsk.cpp.
bool read_cgd_header(std::span<const std::uint8_t> data, int& tracks, int& sides) {
  if (data.size() < 80) {
    return false;
  }
  auto word = [&](std::size_t at) {
    return static_cast<std::uint32_t>(data[at]) | (static_cast<std::uint32_t>(data[at + 1]) << 8) |
           (static_cast<std::uint32_t>(data[at + 2]) << 16) | (static_cast<std::uint32_t>(data[at + 3]) << 24);
  };
  const auto t = word(0), h = word(4), sec = word(8), size = word(12);
  if (t < 35 || t > 85 || h < 1 || h > 2 || sec != 18 || size != 256) {
    return false;
  }
  const auto need = 80u + 4u * 256u + static_cast<std::size_t>(t) * h * 18u * 256u;
  if (data.size() < need) {
    return false;
  }
  tracks = static_cast<int>(t);
  sides = static_cast<int>(h);
  return true;
}

devices::FluxDisk flux_from_cgd(std::span<const std::uint8_t> data, int header_tracks, int sides) {
  // The files carry every sector of the formatted disk, sometimes with extra sectors at the end.
  // The geometry's own track count is a lower bound; the payload can hold more tracks (the
  // directory track is 21 on a single-sided disk and 41 on a double-sided one).
  const int sectors = 18;
  // The image's first 80 bytes are the header; four sectors of reserved header area follow it before
  // track 0's first sector.
  constexpr std::size_t kBase = 80 + 4 * 256;
  const auto chunks = data.size() > kBase ? (data.size() - kBase) / 256 : 0;
  const int payload_tracks = static_cast<int>(chunks / (static_cast<std::size_t>(sectors) * sides));
  const int tracks = std::max(header_tracks, payload_tracks);
  devices::FluxDisk disk;
  disk.declare_geometry(tracks, sides);
  const int directory_track = header_tracks / 2 + 1;
  for (int cyl = 0; cyl < tracks; ++cyl) {
    for (int head = 0; head < sides; ++head) {
      std::vector<devices::TrackSector> secs;
      secs.reserve(sectors);
      for (int i = 0; i < sectors; ++i) {
        devices::TrackSector ts;
        ts.c = static_cast<std::uint8_t>(cyl);
        ts.h = static_cast<std::uint8_t>(head);
        ts.r = static_cast<std::uint8_t>(i);
        ts.n = 1;
        const auto chunk = (static_cast<std::size_t>(cyl) * sides + head) * sectors + i;
        ts.data.assign(256, 0xE5);
        if (kBase + (chunk + 1) * 256 <= data.size()) {
          std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(kBase + chunk * 256), 256, ts.data.begin());
        }
        ts.deleted = cyl == directory_track;
        secs.push_back(std::move(ts));
      }
      disk.set_track(cyl, head, devices::mfm_format::build_standard_track(secs, 21));
    }
  }
  return disk;
}

} // namespace

devices::FluxDisk load_cgenie_disk(std::span<const std::uint8_t> data) {
  if (data.size() < 8) {
    throw devices::DiskFormatError("the disk image is empty or too small");
  }
  int cgd_tracks = 0, cgd_sides = 0;
  if (read_cgd_header(data, cgd_tracks, cgd_sides)) {
    return flux_from_cgd(data, cgd_tracks, cgd_sides);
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
