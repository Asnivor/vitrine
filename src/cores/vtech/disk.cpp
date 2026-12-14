// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME src/devices/bus/vtech/memexp/floppy.cpp (GPL-2.0-or-later, copyright-holders Dirk Best and Olivier Galibert) and src/lib/formats/vt_dsk.cpp (BSD-3-Clause, copyright-holder Olivier Galibert)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

// The VZ DOS disk controller and its .dsk image (MAME's floppy.cpp and vt_dsk.cpp). MAME's driver is a bit-banger:
// the ROM software shifts the flux transitions in through a latching inverter and a shift register, so the disk is
// modelled at the flux level. The image holds the FM data bits of each sector; a revolution at the drive's 85 RPM
// is 32.2 us a bit cell, with the data pulse a quarter of a cell after the clock.

#include "cores/vtech/disk.h"

#include <algorithm>
#include <cstring>
#include <string>

namespace vitrine::cores::vtech {

namespace {

// The DOS's physical sector order within a track (the manual, "Diskette Formatting"; MAME's sector_map).
constexpr std::array<std::uint8_t, DiskImage::kSectors> kSectorMap = {0, 11, 6, 1, 12, 7, 2, 13, 8, 3, 14, 9, 4, 15, 10, 5};

constexpr std::array<std::uint8_t, 8> kHeaderMark = {0x80, 0x80, 0x80, 0x00, 0xFE, 0xE7, 0x18, 0xC3};
constexpr std::array<std::uint8_t, 8> kDataMark = {0x80, 0x80, 0x80, 0x00, 0xC3, 0x18, 0xE7, 0xFE};

// A sector record as the DOS writes it: six gap bytes, the ID field, a gap, the data field with its checksum.
void append_sector(std::vector<std::uint8_t>& out, int track, int sector, const std::uint8_t* data) {
  for (int i = 0; i < 6; ++i) out.push_back(0x80);
  out.push_back(0x00);
  out.push_back(0xFE);
  out.push_back(0xE7);
  out.push_back(0x18);
  out.push_back(0xC3);
  out.push_back(static_cast<std::uint8_t>(track));
  out.push_back(static_cast<std::uint8_t>(sector));
  out.push_back(static_cast<std::uint8_t>(track + sector));
  for (int i = 0; i < 5; ++i) out.push_back(0x80);
  out.push_back(0x00);
  out.push_back(0xC3);
  out.push_back(0x18);
  out.push_back(0xE7);
  out.push_back(0xFE);
  std::uint16_t checksum = 0;
  for (int i = 0; i < DiskImage::kSectorBytes; ++i) {
    checksum = static_cast<std::uint16_t>(checksum + data[i]);
    out.push_back(data[i]);
  }
  out.push_back(static_cast<std::uint8_t>(checksum & 0xFF));
  out.push_back(static_cast<std::uint8_t>(checksum >> 8));
}

std::size_t find_mark(std::span<const std::uint8_t> image, std::span<const std::uint8_t> mark, std::size_t from) {
  if (from >= image.size()) return std::string::npos;
  const auto it = std::search(image.begin() + static_cast<std::ptrdiff_t>(from), image.end(), mark.begin(), mark.end());
  return it == image.end() ? std::string::npos : static_cast<std::size_t>(it - image.begin());
}

} // namespace

DiskImage DiskImage::from_dsk(std::span<const std::uint8_t> image) {
  DiskImage disk;
  std::size_t at = 0;
  for (;;) {
    const auto header = find_mark(image, kHeaderMark, at);
    if (header == std::string::npos) break;
    const std::size_t id = header + kHeaderMark.size();
    if (id + 3 > image.size()) break;
    const int track = image[id];
    const int sector = image[id + 1];
    const int check = image[id + 2];
    at = id + 3;
    if (check != ((track + sector) & 0xFF) || track >= kTracks || sector >= kSectors) continue;
    const auto data_mark = find_mark(image, kDataMark, at);
    if (data_mark == std::string::npos) break;
    const std::size_t start = data_mark + kDataMark.size();
    if (start + kSectorBytes > image.size()) break;
    for (int i = 0; i < kSectorBytes; ++i) {
      disk.data[static_cast<std::size_t>(track)][static_cast<std::size_t>(sector)][static_cast<std::size_t>(i)] =
          image[start + static_cast<std::size_t>(i)];
    }
    at = start + kSectorBytes + 2;
  }
  return disk;
}

std::vector<std::uint8_t> DiskImage::to_dsk() const {
  std::vector<std::uint8_t> out;
  out.reserve(static_cast<std::size_t>(kTracks) * kSectors * kBytesPerSector);
  for (int track = 0; track < kTracks; ++track) {
    for (int physical = 0; physical < kSectors; ++physical) {
      const int sector = kSectorMap[static_cast<std::size_t>(physical)];
      append_sector(out, track, sector, data[static_cast<std::size_t>(track)][static_cast<std::size_t>(sector)].data());
    }
  }
  return out;
}

void DiskImage::track_bits(int track, std::vector<std::uint8_t>& bits) const {
  std::vector<std::uint8_t> bytes;
  bytes.reserve(static_cast<std::size_t>(kSectors) * kBytesPerSector);
  for (int physical = 0; physical < kSectors; ++physical) {
    const int sector = kSectorMap[static_cast<std::size_t>(physical)];
    append_sector(bytes, track, sector, data[static_cast<std::size_t>(track)][static_cast<std::size_t>(sector)].data());
  }
  bits.clear();
  bits.reserve(bytes.size() * 8);
  for (const auto byte : bytes) {
    for (int bit = 7; bit >= 0; --bit) {
      bits.push_back(static_cast<std::uint8_t>((byte >> bit) & 1));
    }
  }
}

Disk::Disk() { configure_clock(cpu_hz_); }

void Disk::configure_clock(std::int64_t cpu_hz) {
  cpu_hz_ = cpu_hz;
  rev_cycles_ = cpu_hz_ * 60 / 85;  // the DOS's 85 RPM spindle
  // A bit cell is 32.2 us (the manual), and MAME's data pulse sits 2237/9187 of a cell after its clock.
  cell_cycles_ = static_cast<int>((cpu_hz_ * 322 + 5'000'000) / 10'000'000);
  data_offset_ = static_cast<int>((static_cast<std::int64_t>(cell_cycles_) * 2237 + 9187 / 2) / 9187);
  if (cell_cycles_ < 1) cell_cycles_ = 1;
  if (data_offset_ < 1) data_offset_ = 1;
}

void Disk::reset(std::int64_t now) {
  selected_ = -1;
  motor_ = false;
  latch_ = 0;
  shifter_ = 0;
  inverter_ = false;
  write_pending_ = false;
  last_update_ = now;
  transitions_.clear();
  for (size_t d = 0; d < cylinder_.size(); ++d) {
    cylinder_[d] = 0;
    half_phase_[d] = 0;
    steps_[d] = 0;
  }
}

void Disk::set_image(int drive, std::shared_ptr<DiskImage> image) {
  if (drive < 0 || drive >= kDrives) return;
  images_[static_cast<std::size_t>(drive)] = std::move(image);
  if (selected_ == drive) rebuild_track();
}

void Disk::select_drive(int drive, std::int64_t cycle) {
  selected_ = drive;
  inverter_ = false;
  last_update_ = cycle;
  if (drive >= 0) {
    half_phase_[static_cast<std::size_t>(drive)] = cylinder_[static_cast<std::size_t>(drive)] * 2;
    motor_ = images_[static_cast<std::size_t>(drive)] != nullptr;
  } else {
    motor_ = false;
  }
  rebuild_track();
}

void Disk::rebuild_track() {
  transitions_.clear();
  if (selected_ < 0 || images_[static_cast<std::size_t>(selected_)] == nullptr) return;
  const int track = cylinder_[static_cast<std::size_t>(selected_)];
  if (track < 0 || track >= DiskImage::kTracks) return;
  std::vector<std::uint8_t> bits;
  images_[static_cast<std::size_t>(selected_)]->track_bits(track, bits);
  transitions_.reserve(bits.size() * 3 / 2);
  std::int64_t phase = 0;
  for (const auto bit : bits) {
    transitions_.push_back(phase);  // the clock pulse of the cell
    if (bit != 0) transitions_.push_back(phase + data_offset_);
    phase += cell_cycles_;
  }
}

void Disk::step(std::uint8_t latch) {
  if (selected_ < 0) return;
  auto& half = half_phase_[static_cast<std::size_t>(selected_)];
  const int previous_cylinder = cylinder_[static_cast<std::size_t>(selected_)];
  const int cph = half & 3;
  if ((latch & (1u << cph)) == 0) {
    if (half < 84 * 2 && (latch & (1u << ((cph + 1) & 3))) != 0) ++half;
    if (half > 0 && (latch & (1u << ((cph + 3) & 3))) != 0) --half;
    if ((half & 1) == 0 && half / 2 != previous_cylinder) {
      cylinder_[static_cast<std::size_t>(selected_)] = half / 2;
      ++steps_[static_cast<std::size_t>(selected_)];
      rebuild_track();
    }
  }
}

void Disk::write_latch(std::uint8_t value, std::int64_t cycle) {
  update_inverter(cycle);
  const std::uint8_t diff = static_cast<std::uint8_t>(latch_ ^ value);
  latch_ = value;

  int drive = -1;
  if ((value & 0x10) != 0) {
    drive = 0;
  } else if ((value & 0x80) != 0) {
    drive = 1;
  }
  if (drive != selected_) select_drive(drive, cycle);
  step(latch_);

  // Bit 6 low requests a write; bit 5 is the write data, a flux reversal on every change. Writes are not yet
  // decoded back into sectors (docs/vtech.md's open items), so the image stays read-only.
  if ((diff & 0x40) != 0) {
    write_pending_ = (latch_ & 0x40) == 0;
  }
}

// The latching inverter flips on every flux transition; its parity is therefore all the shift register and the
// polling input need, and a binary search counts the transitions in the interval.
void Disk::update_inverter(std::int64_t cycle) {
  if (selected_ < 0 || transitions_.empty() || rev_cycles_ <= 0) {
    last_update_ = cycle;
    return;
  }
  std::int64_t delta = cycle - last_update_;
  if (delta < 0) delta = 0;
  std::int64_t toggles = 0;
  if (delta >= rev_cycles_) {
    const std::int64_t revolutions = delta / rev_cycles_;
    if ((static_cast<std::int64_t>(transitions_.size()) & 1) != 0 && (revolutions & 1) != 0) {
      ++toggles;
    }
    delta %= rev_cycles_;
  }
  if (delta > 0) {
    const std::int64_t start = (last_update_ % rev_cycles_);
    const std::int64_t end = start + delta;
    const auto count_between = [&](std::int64_t lo, std::int64_t hi) -> std::int64_t {
      const auto a = std::upper_bound(transitions_.begin(), transitions_.end(), lo);
      const auto b = std::upper_bound(transitions_.begin(), transitions_.end(), hi);
      return b - a;
    };
    if (end < rev_cycles_) {
      toggles += count_between(start, end);
    } else {
      toggles += count_between(start, rev_cycles_ - 1);
      toggles += count_between(-1, end - rev_cycles_);
    }
  }
  if ((toggles & 1) != 0) inverter_ = !inverter_;
  last_update_ = cycle;
}

std::uint8_t Disk::read_shifter(std::int64_t cycle) {
  update_inverter(cycle);
  shifter_ = static_cast<std::uint8_t>((shifter_ << 1) | (inverter_ ? 0 : 1));
  inverter_ = false;
  return shifter_;
}

std::uint8_t Disk::read_polling(std::int64_t cycle) {
  update_inverter(cycle);
  return inverter_ ? 0x80 : 0x00;
}

std::uint8_t Disk::read_write_protect() const {
  return write_protected() ? 0x80 : 0x00;
}

bool Disk::write_protected() const {
  if (selected_ < 0) return false;
  const auto& image = images_[static_cast<std::size_t>(selected_)];
  return image == nullptr || image->write_protected;
}

void Disk::sync_state(emu::StateArchive& ar) {
  ar.section("VTechDisk", 1, [&] {
    ar.sync("selected", selected_);
    ar.sync("motor", motor_);
    ar.sync("latch", latch_);
    ar.sync("shifter", shifter_);
    ar.sync("inverter", inverter_);
    ar.sync("write_pending", write_pending_);
    ar.sync("last_update", last_update_);
    ar.sync_array("cylinder", std::span(cylinder_));
    ar.sync_array("half_phase", std::span(half_phase_));
    ar.sync_array("steps", std::span(steps_));
    if (ar.is_reading()) rebuild_track();
  });
}

} // namespace vitrine::cores::vtech
