// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/svi/disk.h"

#include "devices/storage/floppy/controllers/wd1793/wd1793.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/imd/imd.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <array>
#include <map>
#include <string_view>

namespace vitrine::cores::svi {

namespace {

constexpr std::uint16_t kBasePort = 0x30;
constexpr int kTracks = 40;
constexpr int kGap3 = 22;
constexpr int kBootTrackGap3 = 8; // eighteen sectors in single density hardly fit

// The sectors of one track of the SVI's disks: track 0 side 0 has 18 of 128 bytes, the others 17 of 256.
void add_track(devices::FluxDisk& disk, int cylinder, int side, std::span<const std::uint8_t> data,
               std::size_t& offset) {
  const bool boot_track = cylinder == 0 && side == 0;
  const int count = boot_track ? 18 : 17;
  const int size = boot_track ? 128 : 256;
  std::vector<devices::TrackSector> sectors;
  sectors.reserve(static_cast<std::size_t>(count));
  for (int i = 0; i < count; ++i) {
    devices::TrackSector s;
    s.c = static_cast<std::uint8_t>(cylinder);
    s.h = static_cast<std::uint8_t>(side);
    s.r = static_cast<std::uint8_t>(i + 1);
    s.n = static_cast<std::uint8_t>(boot_track ? 0 : 1); // 128 or 256 bytes
    s.data.assign(data.begin() + static_cast<std::ptrdiff_t>(offset),
                  data.begin() + static_cast<std::ptrdiff_t>(offset + static_cast<std::size_t>(size)));
    offset += static_cast<std::size_t>(size);
    sectors.push_back(std::move(s));
  }
  disk.set_track(cylinder, side,
                 boot_track ? devices::fm_format::build_standard_track(sectors, kBootTrackGap3)
                            : devices::mfm_format::build_standard_track(sectors, kGap3));
}

} // namespace

DiskInterface::DiskInterface(std::int64_t cpu_hz) {
  fdc_.set_1793(true);
  fdc_.set_type1_commit_us(32);
  fdc_.set_external_motor(true);
  fdc_.drives = {&drives_[0], &drives_[1]};
  fdc_.configure_timing(cpu_hz);
  for (auto& d : drives_) {
    d.configure_timing(cpu_hz);
  }
  fdc_.reset();
}

void DiskInterface::catch_up(std::int64_t cycle) {
  auto delta = cycle - last_;
  last_ = cycle;
  while (delta > 0) {
    const int step = static_cast<int>(std::min<std::int64_t>(delta, 100'000));
    fdc_.clock(step); // (the drives too)
    delta -= step;
  }
}

void DiskInterface::reset(std::int64_t cycle) {
  catch_up(cycle);
  fdc_.reset();
  motor_ = 0;
  side_ = 0;
  double_density_ = true;
  select();
}

// The drive-select and motor register: bits 0-1 pick the FDC's drive, bits 2-3 run the motors.
void DiskInterface::select() {
  int selected = -1;
  if ((motor_ & 0x01) != 0) {
    selected = 0;
  } else if ((motor_ & 0x02) != 0) {
    selected = 1;
  }
  const bool valid = selected >= 0 && selected < drive_count_;
  fdc_.select(valid ? selected : -1, side_, double_density_);
  for (int i = 0; i < 2; ++i) {
    drives_[static_cast<std::size_t>(i)].motor_on = i < drive_count_ && (motor_ & (0x04 << i)) != 0;
  }
}

std::uint8_t DiskInterface::peek(std::uint16_t port) const {
  switch (port - kBasePort) {
  case 1:
  case 2:
    return fdc_.peek(port - kBasePort);
  case 4:
    return static_cast<std::uint8_t>((fdc_.drq() ? 0x40 : 0) | (fdc_.intrq() ? 0x80 : 0));
  default:
    return 0xFF;
  }
}

bool DiskInterface::read(std::uint16_t port, std::int64_t cycle, std::uint8_t& value) {
  if (port < kBasePort || port > kBasePort + 8) {
    return false;
  }
  catch_up(cycle);
  switch (port - kBasePort) {
  case 0:
  case 3:
    value = fdc_.read(port - kBasePort);
    break;
  default:
    value = peek(port);
    break;
  }
  return true;
}

bool DiskInterface::write(std::uint16_t port, std::uint8_t value, std::int64_t cycle) {
  if (port < kBasePort || port > kBasePort + 8) {
    return false;
  }
  catch_up(cycle);
  switch (port - kBasePort) {
  case 0:
  case 1:
  case 2:
  case 3:
    fdc_.write(port - kBasePort, value);
    break;
  case 4:
    motor_ = value;
    select();
    break;
  case 8:
    double_density_ = (value & 0x01) == 0; // (bit 0 high: single density)
    side_ = (value >> 1) & 1;
    select();
    break;
  default:
    break;
  }
  return true;
}

void DiskInterface::sync_state(emu::StateArchive& ar) {
  ar.section("sv801", 2, [&] {
    ar.sync("motor", motor_);
    ar.sync("side", side_);
    ar.sync("double_density", double_density_);
    ar.sync("last", last_);
    if (ar.section_version() >= 2) {
      fdc_.sync_state(ar);
    } else { // (the controller was another model of the chip: a command under way is lost)
      devices::Wd1793 earlier;
      earlier.sync_state(ar);
      fdc_.reset();
      fdc_.write(1, earlier.read_track());
      fdc_.write(2, earlier.read_sector());
    }
    for (auto& d : drives_) {
      d.sync_state(ar);
    }
  });
}

devices::FluxDisk load_svi_disk(std::span<const std::uint8_t> data) {
  int sides = 0;
  if (data.size() == 172032) {
    sides = 1;
  } else if (data.size() == 346112) {
    sides = 2;
  } else {
    throw devices::DiskFormatError("Not an SVI disk image: an SV-801 .dsk is 172032 or 346112 bytes");
  }
  devices::FluxDisk disk;
  disk.declare_geometry(kTracks, sides);
  std::size_t offset = 0;
  for (int cylinder = 0; cylinder < kTracks; ++cylinder) {
    for (int side = 0; side < sides; ++side) {
      add_track(disk, cylinder, side, data, offset);
    }
  }
  return disk;
}

std::vector<std::uint8_t> svi_dsk_from_imd(std::span<const std::uint8_t> data) {
  std::array<std::array<std::map<std::uint8_t, std::vector<std::uint8_t>>, 2>, kTracks> tracks;
  for (auto& t : devices::parse_imd(data)) {
    if (t.cylinder < kTracks) {
      for (auto& s : t.sectors) {
        tracks[static_cast<std::size_t>(t.cylinder)][static_cast<std::size_t>(t.side)][s.r] = std::move(s.data);
      }
    }
  }
  bool two_sides = false;
  for (int cyl = 0; cyl < kTracks; ++cyl) {
    two_sides = two_sides || !tracks[static_cast<std::size_t>(cyl)][1].empty();
  }
  std::vector<std::uint8_t> out;
  out.reserve(static_cast<std::size_t>(kTracks * (two_sides ? 2 : 1)) * 17 * 256);
  for (int cyl = 0; cyl < kTracks; ++cyl) {
    for (int side = 0; side < (two_sides ? 2 : 1); ++side) {
      const bool boot_track = cyl == 0 && side == 0;
      const int count = boot_track ? 18 : 17;
      const std::size_t size = static_cast<std::size_t>(boot_track ? 128 : 256);
      const auto& found = tracks[static_cast<std::size_t>(cyl)][static_cast<std::size_t>(side)];
      for (int r = 1; r <= count; ++r) {
        const auto it = found.find(static_cast<std::uint8_t>(r));
        std::vector<std::uint8_t> sector(size, 0);
        if (it != found.end()) {
          std::copy_n(it->second.begin(), std::min(size, it->second.size()), sector.begin());
        }
        out.insert(out.end(), sector.begin(), sector.end());
      }
    }
  }
  return out;
}

std::vector<std::uint8_t> svi_dsk_from_flux(const devices::FluxDisk& disk) {
  const bool two_sides = disk.sides() > 1;
  std::vector<std::uint8_t> out;
  devices::WeakBitRng rng;
  for (int cylinder = 0; cylinder < kTracks; ++cylinder) {
    for (int side = 0; side < (two_sides ? 2 : 1); ++side) {
      const bool boot_track = cylinder == 0 && side == 0;
      const int count = boot_track ? 18 : 17;
      const int size = boot_track ? 128 : 256;
      std::vector<std::vector<std::uint8_t>> sectors(static_cast<std::size_t>(count));
      if (const auto track = disk.track(cylinder, side)) {
        auto found = boot_track ? devices::fm_format::decode_sectors(*track, rng)
                                : devices::mfm_format::decode_sectors(*track, rng);
        if (found.empty() && boot_track) { // (some systems format it in double density)
          found = devices::mfm_format::decode_sectors(*track, rng);
        }
        for (const auto& s : found) {
          if (s.r < 1 || s.r > count || !s.has_data) {
            continue;
          }
          auto& data = sectors[static_cast<std::size_t>(s.r - 1)];
          const auto bytes = std::min<std::size_t>(static_cast<std::size_t>(size), s.data.size());
          data.assign(s.data.begin(), s.data.begin() + static_cast<std::ptrdiff_t>(bytes));
          data.resize(static_cast<std::size_t>(size), 0);
        }
      }
      // (a sector the FDC could not read: zero, so the image keeps its shape)
      for (auto& data : sectors) {
        data.resize(static_cast<std::size_t>(size), 0);
        out.insert(out.end(), data.begin(), data.end());
      }
    }
  }
  return out;
}

} // namespace vitrine::cores::svi
