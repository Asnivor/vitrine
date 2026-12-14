// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/svi/disk.h"

#include "devices/storage/floppy/formats/disk_formats.h"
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
  disk.set_track(cylinder, side, devices::mfm_format::build_standard_track(sectors, kGap3));
}

} // namespace

DiskInterface::DiskInterface(std::int64_t cpu_hz) {
  fdc_.drives = {&drives_[0], &drives_[1], nullptr, nullptr};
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
  fdc_.set_system(valid ? selected : 3, side_, double_density_);
  for (int i = 0; i < 2; ++i) {
    drives_[static_cast<std::size_t>(i)].motor_on = i < drive_count_ && (motor_ & (0x04 << i)) != 0;
  }
}

std::uint8_t DiskInterface::peek(std::uint16_t port) const {
  switch (port - kBasePort) {
  case 1:
    return fdc_.read_track();
  case 2:
    return fdc_.read_sector();
  case 4:
    return static_cast<std::uint8_t>((fdc_.data_request() ? 0x40 : 0) | (fdc_.int_request() ? 0x80 : 0));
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
    value = fdc_.read_status();
    break;
  case 3:
    value = fdc_.read_data();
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
    fdc_.write_command(value);
    break;
  case 1:
    fdc_.write_track(value);
    break;
  case 2:
    fdc_.write_sector(value);
    break;
  case 3:
    fdc_.write_data(value);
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
  ar.section("sv801", 1, [&] {
    ar.sync("motor", motor_);
    ar.sync("side", side_);
    ar.sync("double_density", double_density_);
    ar.sync("last", last_);
    fdc_.sync_state(ar);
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
  if (data.size() < 16 || std::string_view(reinterpret_cast<const char*>(data.data()), 4) != "IMD ") {
    throw devices::DiskFormatError("Not an ImageDisk .imd file");
  }
  const std::string_view text(reinterpret_cast<const char*>(data.data()), data.size());
  const auto header_end = text.find(static_cast<char>(0x1A));
  if (header_end == std::string_view::npos) {
    throw devices::DiskFormatError("the .imd header has no end marker");
  }
  constexpr std::array<int, 7> kSizes = {128, 256, 512, 1024, 4096, 8192, 16384};
  std::array<std::array<std::map<std::uint8_t, std::vector<std::uint8_t>>, 2>, kTracks> tracks;
  bool any = false;
  std::size_t p = header_end + 1;
  while (p + 5 <= data.size()) {
    const int mode = data[p];
    const int cyl = data[p + 1];
    const int head = data[p + 2];
    const int count = data[p + 3];
    const int size_code = data[p + 4];
    p += 5;
    if (count == 0) {
      break;
    }
    if (size_code < 0 || size_code >= static_cast<int>(kSizes.size())) {
      throw devices::DiskFormatError("an .imd track has an unknown sector size");
    }
    const int size = kSizes[static_cast<std::size_t>(size_code)];
    if (p + static_cast<std::size_t>(count) > data.size()) {
      throw devices::DiskFormatError("the .imd file is cut short");
    }
    const auto* ids = data.data() + p;
    p += static_cast<std::size_t>(count);
    const bool kept = mode >= 0 && cyl >= 0 && cyl < kTracks && head >= 0 && head < 2;
    for (int i = 0; i < count; ++i) {
      if (p >= data.size()) {
        throw devices::DiskFormatError("the .imd file is cut short");
      }
      const int type = data[p++];
      std::vector<std::uint8_t> bytes;
      if (type == 1) {
        if (p + static_cast<std::size_t>(size) > data.size()) {
          throw devices::DiskFormatError("the .imd file is cut short");
        }
        bytes.assign(data.data() + p, data.data() + p + size);
        p += static_cast<std::size_t>(size);
      } else if (type == 2) {
        if (p >= data.size()) {
          throw devices::DiskFormatError("the .imd file is cut short");
        }
        bytes.assign(static_cast<std::size_t>(size), data[p++]);
      } else if (type >= 3 && type <= 8) {
        // (deleted/error flags on the sector: the data is still the normal field)
        if (type <= 4) {
          if (p + static_cast<std::size_t>(size) > data.size()) {
            throw devices::DiskFormatError("the .imd file is cut short");
          }
          bytes.assign(data.data() + p, data.data() + p + size);
          p += static_cast<std::size_t>(size);
        } else {
          if (p >= data.size()) {
            throw devices::DiskFormatError("the .imd file is cut short");
          }
          bytes.assign(static_cast<std::size_t>(size), data[p++]);
        }
      } else {
        throw devices::DiskFormatError("an .imd sector has an unknown type");
      }
      if (kept) {
        tracks[static_cast<std::size_t>(cyl)][static_cast<std::size_t>(head)][ids[i]] = std::move(bytes);
        any = true;
      }
    }
  }
  if (!any) {
    throw devices::DiskFormatError("the .imd file has no tracks");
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
        for (const auto& s : devices::mfm_format::decode_sectors(*track, rng)) {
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
