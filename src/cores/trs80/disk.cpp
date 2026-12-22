// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Dirk Best, Wilbert Pol, tim lindner
// Derived from: MAME src/lib/formats/trs80_dsk.cpp (JV1 and JV3) and dmk_dsk.cpp (DMK): the sector
//               orders, sizes and flags, JV1's deleted directory track, and DMK's IDAM table and
//               doubled single-density bytes
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
// The disk images, from MAME's trs80_dsk.cpp (JV1 and JV3) and dmk_dsk.cpp (DMK), both BSD-3-Clause:
// the sector orders and sizes, JV1's deleted directory track, JV3's descriptor flags, and DMK's IDAM
// table and doubled single-density bytes. The images become flux through the shared FM and MFM track
// builders, so the WD1771/FD1793 in the core finds ordinary address marks and CRCs.

#include "cores/trs80/disk.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <string>

namespace vitrine::cores::trs80 {

namespace {

constexpr int kJv1Sectors = 10, kJv1SectorSize = 256;
constexpr int kJv3Header = 2901 * 3 + 1;

std::uint16_t le16(const std::uint8_t* p) {
  return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}

std::shared_ptr<const devices::MfmTrack> build_track(int cylinder, int side, std::vector<devices::TrackSector> sectors,
                                                     bool mfm, bool directory_track) {
  if (mfm) {
    return devices::mfm_format::build_standard_track(sectors, 22);
  }
  if (directory_track) {
    // TRSDOS's directory track is written with deleted data address marks (MAME's JV1 reader).
    for (auto& s : sectors) {
      s.deleted = true;
    }
  }
  return devices::fm_format::build_standard_track(sectors, 21);
}

devices::TrackSector sector(int c, int h, int r, int size, const std::uint8_t* data, bool deleted = false) {
  devices::TrackSector s;
  s.c = static_cast<std::uint8_t>(c);
  s.h = static_cast<std::uint8_t>(h);
  s.r = static_cast<std::uint8_t>(r);
  s.n = static_cast<std::uint8_t>(size == 128 ? 0 : size == 256 ? 1 : size == 512 ? 2 : 3);
  s.data.assign(data, data + size);
  s.deleted = deleted;
  return s;
}

// JV1: a plain string of 256-byte sectors, ten a track, each track in turn, single density and one side.
bool is_jv1(std::size_t size) {
  return size == 35u * kJv1Sectors * kJv1SectorSize || size == 40u * kJv1Sectors * kJv1SectorSize ||
         size == 80u * kJv1Sectors * kJv1SectorSize;
}

devices::FluxDisk load_jv1(std::span<const std::uint8_t> data) {
  const int tracks = static_cast<int>(data.size() / (kJv1Sectors * kJv1SectorSize));
  devices::FluxDisk disk;
  disk.declare_geometry(tracks, 1);
  for (int t = 0; t < tracks; ++t) {
    std::vector<devices::TrackSector> sectors;
    for (int r = 0; r < kJv1Sectors; ++r) {
      const auto* p = data.data() + (static_cast<std::size_t>(t) * kJv1Sectors + static_cast<std::size_t>(r)) *
                                       kJv1SectorSize;
      sectors.push_back(sector(t, 0, r, kJv1SectorSize, p));
    }
    disk.set_track(t, 0, build_track(t, 0, std::move(sectors), false, t == 17));
  }
  return disk;
}

// JV3: a table of 2901 sector descriptors (track, sector, flags) then the sectors' data in the same
// order. A track is single density unless one of its sectors says MFM.
bool is_jv3(std::span<const std::uint8_t> data) {
  if (data.size() < static_cast<std::size_t>(kJv3Header)) {
    return false;
  }
  if (data[0x21FF] != 0 && data[0x21FF] != 0xFF) {
    return false;
  }
  if (data[1] >= 19) {
    return false;
  }
  // DMK's own header has zeros here; JV3 has descriptors.
  std::uint8_t probe = 0;
  for (int i = 5; i < 16; ++i) {
    probe = static_cast<std::uint8_t>(probe | data[static_cast<std::size_t>(i)]);
  }
  return probe != 0;
}

devices::FluxDisk load_jv3(std::span<const std::uint8_t> data) {
  struct Entry {
    int track, sector, side, size;
    bool unused, deleted, mfm;
    std::size_t data_offset;
  };
  std::vector<Entry> entries;
  std::size_t data_offset = static_cast<std::size_t>(kJv3Header);
  for (int i = 0; i < 2901; ++i) {
    Entry e{};
    e.track = data[static_cast<std::size_t>(i * 3)];
    e.sector = data[static_cast<std::size_t>(i * 3 + 1)];
    const std::uint8_t flags = data[static_cast<std::size_t>(i * 3 + 2)];
    e.unused = e.track == 0xFF;
    e.side = (flags & 0x10) != 0 ? 1 : 0;
    e.deleted = (flags & 0xE0) == 0x60 || (flags & 0xE0) == 0xA0;
    e.mfm = (flags & 0x80) != 0;
    const int code = flags & 3;
    e.size = 128 << ((e.unused ? code ^ 2 : code ^ 1));
    e.data_offset = data_offset;
    data_offset += static_cast<std::size_t>(e.size);
    entries.push_back(e);
  }
  int tracks = 0, sides = 1;
  for (const auto& e : entries) {
    if (!e.unused) {
      tracks = std::max(tracks, e.track + 1);
      sides = std::max(sides, e.side + 1);
    }
  }
  devices::FluxDisk disk;
  disk.declare_geometry(tracks, sides);
  for (int side = 0; side < sides; ++side) {
    for (int track = 0; track < tracks; ++track) {
      std::vector<devices::TrackSector> sectors;
      int highest = -1;
      bool mfm = false;
      for (const auto& e : entries) {
        if (!e.unused && e.track == track && e.side == side) {
          highest = std::max(highest, e.sector);
          mfm = mfm || e.mfm;
        }
      }
      for (int r = 0; r <= highest; ++r) {
        const Entry* found = nullptr;
        for (const auto& e : entries) {
          if (!e.unused && e.track == track && e.side == side && e.sector == r) {
            found = &e;
            break;
          }
        }
        if (found != nullptr && found->data_offset + static_cast<std::size_t>(found->size) <= data.size()) {
          sectors.push_back(sector(track, side, r, found->size, data.data() + found->data_offset, found->deleted));
        } else {
          const std::vector<std::uint8_t> filler(static_cast<std::size_t>(found != nullptr ? found->size : 256), 0xE5);
          sectors.push_back(sector(track, side, r, static_cast<int>(filler.size()), filler.data(), true));
        }
      }
      if (highest >= 0) {
        disk.set_track(track, side, build_track(track, side, std::move(sectors), mfm, false));
      }
    }
  }
  return disk;
}

// DMK: a header (tracks, track length, flags), then each track's 0x80-byte IDAM pointer table and its
// bytes. Single density stores each byte twice; an IDAM pointer's top bit says the field is MFM.
struct DmkTrack {
  int stride = 1;
  bool mfm = false;
  std::vector<devices::TrackSector> sectors;
};

// A dump may run on past the tracks its header gives (TOSEC's BASICG 1.01.01 has one track more than its 80).
bool parse_dmk(std::span<const std::uint8_t> data, devices::FluxDisk& disk) {
  if (data.size() < 16 || (data[0] != 0 && data[0] != 0xFF)) {
    return false;
  }
  for (int i = 5; i < 16; ++i) {
    if (data[static_cast<std::size_t>(i)] != 0) {
      return false;
    }
  }
  const int tracks = data[1];
  const int heads = (data[4] & 0x10) != 0 ? 1 : 2;
  const int track_size = le16(&data[2]);
  const std::uint8_t flags = data[4];
  if (tracks == 0 || track_size <= 0x80 || track_size > 0x3FFF ||
      data.size() < 16u + static_cast<std::size_t>(tracks) * static_cast<std::size_t>(heads) *
                               static_cast<std::size_t>(track_size)) {
    return false;
  }
  const int fm_stride = (flags & 0xC0) != 0 ? 1 : 2;
  disk.declare_geometry(tracks, heads);
  for (int track = 0; track < tracks; ++track) {
    for (int side = 0; side < heads; ++side) {
      const auto* raw = data.data() + 16 + (static_cast<std::size_t>(heads) * track + side) *
                                              static_cast<std::size_t>(track_size);
      std::vector<int> idams;
      bool mfm = false;
      for (int i = 0; i < 64; ++i) {
        const std::uint16_t entry = le16(raw + i * 2);
        if (entry == 0) {
          break;
        }
        idams.push_back(entry & 0x3FFF);
        mfm = mfm || (entry & 0x8000) != 0;
      }
      const int stride = mfm ? 1 : fm_stride;
      std::vector<devices::TrackSector> sectors;
      for (std::size_t k = 0; k < idams.size(); ++k) {
        const int offset = idams[k];
        if (offset + 7 * stride >= track_size || raw[offset] != 0xFE) {
          continue;
        }
        const int c = raw[offset + stride];
        const int h = raw[offset + 2 * stride];
        const int r = raw[offset + 3 * stride];
        const int n = raw[offset + 4 * stride];
        const int size = 128 << (n & 3);
        // The data mark: the gap after the ID, up to the next ID. MFM's is behind A1 syncs; single
        // density's is behind six zero bytes, and the ID's CRC can look like a mark, so the gaps are
        // checked too.
        int mark = -1;
        const int limit = k + 1 < idams.size() ? idams[k + 1] : track_size;
        for (int i = offset + 7 * stride; i + stride < limit; i += stride) {
          const std::uint8_t b = raw[i];
          if (b < 0xF8 || b > 0xFB) {
            continue;
          }
          if (mfm) {
            if (i >= 3 && raw[i - 1] == 0xA1 && raw[i - 2] == 0xA1 && raw[i - 3] == 0xA1) {
              mark = i;
              break;
            }
          } else {
            bool sync = true;
            for (int z = 1; z <= 6; ++z) {
              sync = sync && raw[i - z * stride] == 0x00;
            }
            if (sync) {
              mark = i;
              break;
            }
          }
        }
        if (mark < 0) {
          auto s = sector(track, side, r, size, std::vector<std::uint8_t>(static_cast<std::size_t>(size), 0xE5).data());
          s.no_data = true;
          sectors.push_back(std::move(s));
          continue;
        }
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
        for (int i = 0; i < size; ++i) {
          const int at = mark + (1 + i) * stride;
          bytes[static_cast<std::size_t>(i)] = at < track_size ? raw[at] : 0;
        }
        sectors.push_back(sector(track, side, r, size, bytes.data(), raw[mark] == 0xF8 || raw[mark] == 0xF9 ||
                                                                     raw[mark] == 0xFA));
      }
      if (!sectors.empty()) {
        disk.set_track(track, side, build_track(track, side, std::move(sectors), mfm, false));
      }
    }
  }
  return true;
}

// A Model 4 drive turns at 299 rpm, inside the 1.5% a 5.25" drive is allowed. At exactly 300 a turn is twelve frames,
// so the 60 Hz interrupt would fall on the same byte in every turn. TRSDOS 6 waits for a sector's first byte with
// interrupts on, and a sector that lost that byte to the interrupt would then lose it in every retry.
devices::FloppyDriveProfile drive_profile(Disk::Machine machine) {
  if (machine == Disk::Machine::Model4) {
    return {40, 2, 299, 500, 12, 15};
  }
  return {40, 1, 300, 500, 12, 15};
}

} // namespace

Disk::Disk(Machine machine, std::int64_t cpu_hz)
    : drives_{devices::FloppyDrive(drive_profile(machine)), devices::FloppyDrive(drive_profile(machine))},
      machine_(machine) {
  fdc_.drives = {&drives_[0], &drives_[1]};
  fdc_.host = this;
  fdc_.configure_timing(cpu_hz);
  if (machine == Machine::ModelI) {
    fdc_.set_1771(true);
  } else {
    fdc_.set_1793(true);
  }
  fdc_.reset();
}

void Disk::catch_up(std::int64_t cycle) {
  auto delta = cycle - last_;
  last_ = cycle;
  while (delta > 0) {
    const auto step = std::min<std::int64_t>(delta, 100'000);
    fdc_.clock(static_cast<int>(step));
    delta -= step;
  }
}

void Disk::reset(std::int64_t cycle) {
  catch_up(cycle);
  fdc_.reset();
  fdc_.select(-1, 0, machine_ != Machine::ModelI);
  for (auto& d : drives_) {
    d.motor_on = false;
  }
  // The Model I's drive-select latch comes up with drive 0 chosen and its motor running (the Level II
  // ROM's cold start reads the controller's status before it selects anything).
  if (machine_ == Machine::ModelI && drive_count_ > 0) {
    select_model1(cycle, 0x01);
  }
}

std::uint8_t Disk::read(std::int64_t cycle, int reg) {
  catch_up(cycle);
  if (machine_ == Machine::ModelI && (reg & 3) == 0) {
    const int d = fdc_.selected_drive();
    if (d < 0 || drives_[static_cast<std::size_t>(d & 1)].disk == nullptr) {
      return 0xFF;  // nothing there: the bus is pulled high, as the ROM's cold start expects
    }
  }
  return fdc_.read(reg & 3);
}

void Disk::write(std::int64_t cycle, int reg, std::uint8_t value) {
  catch_up(cycle);
  fdc_.write(reg & 3, value);
}

void Disk::select_model1(std::int64_t cycle, std::uint8_t value) {
  catch_up(cycle);
  int selected = -1;
  for (int i = 0; i < drive_count_; ++i) {
    if ((value & (1u << i)) != 0) {
      selected = i;
    }
  }
  for (int i = 0; i < 2; ++i) {
    drives_[static_cast<std::size_t>(i)].motor_on = i == selected;
  }
  // the 1771's interface is single density: FM always
  fdc_.select(selected, (value >> 4) & 1, false);
}

void Disk::select_model3(std::int64_t cycle, std::uint8_t value) {
  catch_up(cycle);
  int selected = -1;
  for (int i = 0; i < drive_count_; ++i) {
    if ((value & (1u << i)) != 0) {
      selected = i;
    }
  }
  for (int i = 0; i < 2; ++i) {
    drives_[static_cast<std::size_t>(i)].motor_on = i == selected;
  }
  fdc_.select(selected, (value >> 4) & 1, (value & 0x80) != 0);
}

bool Disk::selected_motor() const {
  return drives_[0].motor_on || drives_[1].motor_on;
}

void Disk::sync_state(emu::StateArchive& ar) {
  ar.section("wd177x", 1, [&] {
    ar.sync("last", last_);
    fdc_.sync_state(ar);
    drives_[0].sync_state(ar);
    drives_[1].sync_state(ar);
  });
}

devices::FluxDisk load_trs80_disk(std::span<const std::uint8_t> data, std::string_view name) {
  devices::FluxDisk disk;
  if (parse_dmk(data, disk)) {
    return disk;
  }
  if (is_jv3(data)) {
    return load_jv3(data);
  }
  if (is_jv1(data.size())) {
    return load_jv1(data);
  }
  if (devices::is_known_disk_image(data)) {
    return devices::load_disk_image(data);
  }
  throw devices::DiskFormatError("Not a TRS-80 disk image (" + std::to_string(data.size()) + " bytes): " +
                                 std::string(name) + " is not JV1, JV3 or DMK");
}

DiskWritten disk_from_flux(const devices::FluxDisk& disk, std::string_view name) {
  // A single-density disk is written back as JV1, which every TRS-80 emulator reads. Anything else
  // goes back as an extended DSK when the shared writer can.
  bool jv1 = disk.sides() == 1 && disk.cylinders() > 0;
  std::vector<std::vector<devices::DecodedSector>> tracks;
  devices::WeakBitRng rng(0);
  for (int t = 0; jv1 && t < disk.cylinders(); ++t) {
    const auto track = disk.track(t, 0);
    if (!track) {
      jv1 = false;
      break;
    }
    tracks.push_back(devices::fm_format::decode_sectors(*track, rng));
    if (tracks.back().size() != kJv1Sectors) {
      jv1 = false;
      break;
    }
  }
  if (jv1) {
    std::vector<std::uint8_t> out;
    out.reserve(static_cast<std::size_t>(disk.cylinders()) * kJv1Sectors * kJv1SectorSize);
    for (const auto& track : tracks) {
      for (int r = 0; r < kJv1Sectors; ++r) {
        const auto& sector = track[static_cast<std::size_t>(r)];
        for (int i = 0; i < kJv1SectorSize; ++i) {
          out.push_back(i < static_cast<int>(sector.data.size()) ? sector.data[static_cast<std::size_t>(i)] : 0xE5);
        }
      }
    }
    return {std::move(out), "jv1"};
  }
  if (auto written = devices::write_disk_image(disk, name, "dsk")) {
    return {std::move(written->image), std::move(written->extension)};
  }
  return {};
}

} // namespace vitrine::cores::trs80