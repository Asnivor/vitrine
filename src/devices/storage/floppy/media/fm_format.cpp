// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/media/fm_format.h"

namespace vitrine::devices {

namespace {

constexpr int kTrackCells = 100'000;  // 200 ms at 2 us a cell

bool is_mark(std::uint8_t data, std::uint8_t clock) {
  return (clock == FmTrackWriter::kMarkClock && (data == 0xFE || (data >= 0xF8 && data <= 0xFB))) ||
         (clock == FmTrackWriter::kIndexClock && data == 0xFC);
}

} // namespace

// ---- writer ----

void FmTrackWriter::write_byte(std::uint8_t data, std::uint8_t clock) {
  for (int i = 7; i >= 0; --i) {
    cells_.push_back(static_cast<std::uint8_t>((clock >> i) & 1));
    cells_.push_back(0);
    cells_.push_back(static_cast<std::uint8_t>((data >> i) & 1));
    cells_.push_back(0);
    weak_.insert(weak_.end(), 4, 0);
  }
}

void FmTrackWriter::write_byte_weak(std::uint8_t data) {
  for (int i = 7; i >= 0; --i) {
    cells_.push_back(1);
    cells_.push_back(0);
    cells_.push_back(static_cast<std::uint8_t>((data >> i) & 1));
    cells_.push_back(0);
    weak_.insert(weak_.end(), {0, 0, 1, 0});  // the data pulse reads either way
  }
}

void FmTrackWriter::write_bytes(std::uint8_t value, int count) {
  for (int i = 0; i < count; ++i) {
    write_byte(value);
  }
}

void FmTrackWriter::write_bytes(std::span<const std::uint8_t> data) {
  for (const auto b : data) {
    write_byte(b);
  }
}

void FmTrackWriter::pad_to(int cells, std::uint8_t gap) {
  while (cell_count() + kCellsPerByte <= cells) {
    write_byte(gap);
  }
  while (cell_count() < cells) {
    cells_.push_back(0);
    weak_.push_back(0);
  }
}

std::shared_ptr<const MfmTrack> FmTrackWriter::build() const {
  const std::size_t n = cells_.size();
  std::vector<std::uint8_t> packed((n + 7) >> 3);
  bool any_weak = false;
  for (std::size_t i = 0; i < n; ++i) {
    if (cells_[i] != 0) {
      packed[i >> 3] = static_cast<std::uint8_t>(packed[i >> 3] | (1 << (i & 7)));
    }
    any_weak = any_weak || weak_[i] != 0;
  }
  std::vector<std::uint8_t> weak;
  if (any_weak) {
    weak.resize((n + 7) >> 3);
    for (std::size_t i = 0; i < n; ++i) {
      if (weak_[i] != 0) {
        weak[i >> 3] = static_cast<std::uint8_t>(weak[i >> 3] | (1 << (i & 7)));
      }
    }
  }
  return std::make_shared<const MfmTrack>(std::move(packed), static_cast<int>(n), std::move(weak));
}

// ---- reader ----

std::uint8_t FmTrackReader::data_at(int pos) {
  const int n = cell_count();
  int b = 0;
  for (int k = 0; k < 8; ++k) {
    const int c = (pos + 2 + 4 * k) % n;
    b = (b << 1) | ((t_.weak(c) ? rng_.noise_bit() : t_.cell(c)) ? 1 : 0);
  }
  return static_cast<std::uint8_t>(b);
}

std::uint8_t FmTrackReader::clock_at(int pos) const {
  const int n = t_.cell_count();
  int b = 0;
  for (int k = 0; k < 8; ++k) {
    b = (b << 1) | (t_.cell((pos + 4 * k) % n) ? 1 : 0);
  }
  return static_cast<std::uint8_t>(b);
}

// A mark is found where the clock bits read &C7 or &D7: the cells are checked for that clock first (no
// weak data is drawn until one is found), then the data byte must be a mark's.
bool FmTrackReader::find_address_mark(int& pos, std::uint8_t& mark, std::uint8_t& clock, int& mark_start) {
  // A byte's clock as it lies among its 32 cells, the first in the top bit.
  const auto among_cells = [](std::uint8_t clock_bits) {
    std::uint32_t cells = 0;
    for (int k = 0; k < 8; ++k) {
      cells = cells << 4 | (clock_bits >> (7 - k) & 1U) << 3;
    }
    return cells;
  };
  const std::uint32_t mark_cells = among_cells(FmTrackWriter::kMarkClock);
  const std::uint32_t index_cells = among_cells(FmTrackWriter::kIndexClock);
  constexpr std::uint32_t kClocksAndGaps = 0xDDDDDDDD; // all but the data's cells
  const int n = cell_count();
  for (int scanned = 0; scanned < n; ++scanned, pos = pos + 1 < n ? pos + 1 : 0) {
    // The data pulses must sit where FM puts them: no stray pulse in the gaps.
    const std::uint32_t cells = (std::uint32_t{t_.window16(pos)} << 16 | t_.window16((pos + 16) % n)) & kClocksAndGaps;
    if (cells != mark_cells && cells != index_cells) {
      continue;
    }
    const std::uint8_t c = cells == mark_cells ? FmTrackWriter::kMarkClock : FmTrackWriter::kIndexClock;
    const std::uint8_t d = data_at(pos);
    if (!is_mark(d, c)) {
      continue;
    }
    mark = d;
    clock = c;
    mark_start = pos;
    pos = (pos + FmTrackWriter::kCellsPerByte) % n;
    return true;
  }
  return false;
}

std::uint8_t FmTrackReader::read_byte(int& pos) {
  const auto b = data_at(pos);
  pos = (pos + FmTrackWriter::kCellsPerByte) % cell_count();
  return b;
}

std::vector<std::uint8_t> FmTrackReader::read_bytes(int& pos, int count) {
  std::vector<std::uint8_t> buf(static_cast<std::size_t>(count));
  for (auto& b : buf) {
    b = read_byte(pos);
  }
  return buf;
}

// ---- the IBM 3740 layout ----

namespace fm_format {

std::uint16_t crc(std::uint8_t mark, const std::uint8_t* bytes, std::size_t count) {
  std::uint16_t c = crc16::update(crc16::kInit, mark);
  for (std::size_t i = 0; i < count; ++i) {
    c = crc16::update(c, bytes[i]);
  }
  return c;
}

std::shared_ptr<const MfmTrack> build_standard_track(const std::vector<TrackSector>& sectors, int gap3, int gap1) {
  FmTrackWriter w;
  w.write_bytes(0xFF, gap1);
  for (const auto& s : sectors) {
    w.write_bytes(0x00, 6);
    const std::uint8_t id[4] = {s.c, s.h, s.r, s.n};
    w.write_byte(0xFE, FmTrackWriter::kMarkClock);
    w.write_bytes(std::span<const std::uint8_t>(id, 4));
    auto id_crc = crc(0xFE, id, 4);
    if (s.id_crc_error) {
      id_crc ^= 0x5A5A;
    }
    w.write_byte(static_cast<std::uint8_t>(id_crc >> 8));
    w.write_byte(static_cast<std::uint8_t>(id_crc));
    w.write_bytes(0xFF, 11);
    if (!s.no_data) {
      w.write_bytes(0x00, 6);
      const std::uint8_t mark = s.fm_mark != 0 ? s.fm_mark : s.deleted ? 0xF8 : 0xFB;
      w.write_byte(mark, FmTrackWriter::kMarkClock);
      const int size = s.data_size_override > 0 ? s.data_size_override : s.size_bytes();
      std::vector<std::uint8_t> data = s.data;
      data.resize(static_cast<std::size_t>(size), 0xE5);
      for (std::size_t i = 0; i < data.size(); ++i) {
        // where recorded reads disagree, the byte is weak
        bool weak = false;
        for (const auto& copy : s.weak_copies) {
          weak = weak || (i < copy.size() && copy[i] != data[i]);
        }
        if (weak) {
          w.write_byte_weak(data[i]);
        } else {
          w.write_byte(data[i]);
        }
      }
      auto data_crc = crc(mark, data.data(), data.size());
      if (s.data_crc_error) {
        data_crc ^= 0xA5A5;
      }
      w.write_byte(static_cast<std::uint8_t>(data_crc >> 8));
      w.write_byte(static_cast<std::uint8_t>(data_crc));
    }
    w.write_bytes(0xFF, gap3);
  }
  w.pad_to(std::max(kTrackCells, w.cell_count()));
  return w.build();
}

std::vector<SectorLocation> decode_sector_locations(const MfmTrack& track, WeakBitRng& rng) {
  std::vector<SectorLocation> out;
  FmTrackReader r(track, rng);
  const int n = track.cell_count();
  int pos = 0;
  int last = -1;
  for (int guard = 0; guard < 512; ++guard) {
    std::uint8_t mark = 0, clock = 0;
    int start = 0;
    if (!r.find_address_mark(pos, mark, clock, start) || start <= last) {
      break;  // none, or round to the first again
    }
    last = start;
    if (mark != 0xFE) {
      continue;
    }
    int p = pos;
    const auto id = r.read_bytes(p, 6);
    SectorLocation loc;
    auto& s = loc.sector;
    s.c = id[0];
    s.h = id[1];
    s.r = id[2];
    s.n = id[3];
    s.id_crc_ok = crc(0xFE, id.data(), 4) == static_cast<std::uint16_t>((id[4] << 8) | id[5]);
    // the data field within 30 bytes of the ID
    int q = p;
    std::uint8_t dmark = 0, dclock = 0;
    int dstart = 0;
    if (r.find_address_mark(q, dmark, dclock, dstart) && dmark != 0xFE && dmark != 0xFC &&
        ((dstart - p + n) % n) <= 30 * FmTrackWriter::kCellsPerByte) {
      const int size = s.size_bytes();
      loc.data_start_cell = q;
      s.data = r.read_bytes(q, size + 2);
      const auto read_crc = static_cast<std::uint16_t>((s.data[static_cast<std::size_t>(size)] << 8) |
                                                       s.data[static_cast<std::size_t>(size) + 1]);
      s.data.resize(static_cast<std::size_t>(size));
      s.has_data = true;
      s.deleted = dmark != 0xFB;
      s.data_crc_ok = crc(dmark, s.data.data(), s.data.size()) == read_crc;
    }
    out.push_back(std::move(loc));
    if (static_cast<int>(out.size()) > 64) {
      break;
    }
  }
  return out;
}

std::vector<DecodedSector> decode_sectors(const MfmTrack& track, WeakBitRng& rng) {
  std::vector<DecodedSector> out;
  for (auto& l : decode_sector_locations(track, rng)) {
    out.push_back(std::move(l.sector));
  }
  return out;
}

} // namespace fm_format

} // namespace vitrine::devices
