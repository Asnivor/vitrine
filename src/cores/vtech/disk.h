// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/vtech/vtech_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::cores::vtech {

// A VZ DOS disk: 40 tracks of 16 sectors of 128 bytes, FM at 85 RPM (the drive's spindle runs slow, 32.2 us a bit
// cell), soft sectored with the DOS's interleave. The sector data is kept by its ID, as MAME's vt_dsk does; the
// physical track order is the DOS's own (0, 11, 6, 1, ...).
class DiskImage {
public:
  static constexpr int kTracks = devices::kVtechTracks;
  static constexpr int kSectors = devices::kVtechSectors;
  static constexpr int kSectorBytes = devices::kVtechSectorBytes;
  // The image's layout: per sector a gap of six &80, the ID field, a gap, the data mark, 128 bytes and a checksum.
  static constexpr int kBytesPerSector = 154;

  using TrackData = std::array<std::array<std::uint8_t, kSectorBytes>, kSectors>;
  std::array<TrackData, kTracks> data{};
  bool write_protected = false;
  std::uint64_t changes = 0;  // every sector written, for a disk panel's cache

  static DiskImage from_dsk(std::span<const std::uint8_t> image);
  [[nodiscard]] std::vector<std::uint8_t> to_dsk() const;

  // The track as the FM data-bit stream the controller shifts (eight bits a byte, most significant first).
  void track_bits(int track, std::vector<std::uint8_t>& bits) const;

  // A sector the controller wrote: the track's original is kept so savestates can undo the write.
  void write_sector(int track, int sector, const std::uint8_t* bytes);
  [[nodiscard]] bool has_writes() const { return !originals_.empty(); }
  void sync_writes(emu::StateArchive& ar);

private:
  std::map<int, TrackData> originals_;  // the image's track for each track written since it was loaded
};

// The Laser DD 20 / X-7304 disk controller: a bit-banging interface (MAME's floppy.cpp). Its latch at port &10
// selects a drive, steps the head and writes flux transitions; the shifter at &11 shifts in the transitions since
// the last read, the polling input at &12 shows the latching inverter, and &13 reads the write-protect tab.
class Disk {
public:
  static constexpr int kDrives = 2;

  // The ROM is patched at these offsets as MAME's driver does: the original jumps were timed for a real Z80.
  static constexpr int kPatchAt1 = 0x1678, kPatchAt2 = 0x1688;

  Disk();

  void configure_clock(std::int64_t cpu_hz);
  void reset(std::int64_t now);
  void set_image(int drive, std::shared_ptr<DiskImage> image);
  [[nodiscard]] bool has_drive(int drive) const { return drive >= 0 && drive < kDrives && images_[drive] != nullptr; }
  [[nodiscard]] const std::shared_ptr<DiskImage>& image(int drive) const { return images_[drive]; }

  // The controller's ports, in CPU cycles (the machine's clock).
  void write_latch(std::uint8_t value, std::int64_t cycle);
  [[nodiscard]] std::uint8_t read_shifter(std::int64_t cycle);
  [[nodiscard]] std::uint8_t read_polling(std::int64_t cycle);
  [[nodiscard]] std::uint8_t read_write_protect() const;

  // For the drive panel and its sounds.
  [[nodiscard]] int cylinder(int drive) const { return cylinder_[drive & 1]; }
  [[nodiscard]] bool motor(int drive) const { return motor_ && selected_ == (drive & 1); }
  [[nodiscard]] std::uint64_t steps(int drive) const { return steps_[drive & 1]; }
  [[nodiscard]] bool write_protected() const;
  [[nodiscard]] bool write_pending() const { return write_pending_; }

  void sync_state(emu::StateArchive& ar);

private:
  void select_drive(int drive, std::int64_t cycle);
  void step(std::uint8_t latch);
  void rebuild_track();
  void update_inverter(std::int64_t cycle);
  void end_write(std::int64_t cycle);
  void decode_track();

  std::int64_t cpu_hz_ = 3'579'500;
  std::int64_t rev_cycles_ = 0;
  int cell_cycles_ = 115;
  int data_offset_ = 28;
  std::array<std::shared_ptr<DiskImage>, kDrives> images_;
  std::array<int, kDrives> cylinder_{};
  std::array<int, kDrives> half_phase_{};
  std::array<std::uint64_t, kDrives> steps_{};

  int selected_ = -1;
  bool motor_ = false;
  std::uint8_t latch_ = 0;
  std::uint8_t shifter_ = 0;
  bool inverter_ = false;
  bool write_pending_ = false;
  bool writing_ = false;
  std::int64_t write_start_ = 0;
  std::vector<std::int64_t> write_flux_;  // transitions since write_start_, in CPU cycles
  std::int64_t last_update_ = 0;

  // The selected track's flux transitions within one revolution, in CPU cycles, ascending.
  std::vector<std::int64_t> transitions_;
  std::int64_t transition_phase_ = 0;
};

} // namespace vitrine::cores::vtech
