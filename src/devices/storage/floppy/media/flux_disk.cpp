// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/media/flux_disk.h"

#include <algorithm>
#include <bit>
#include <string>
#include <utility>

namespace vitrine::devices {

const MfmTrack::FieldTiming* MfmTrack::field_timing(int cell) const {
  for (const auto& timing : field_timings_) {
    if (timing.cell == cell) {
      return &timing;
    }
  }
  return nullptr;
}

namespace {

// The first cell to the top bit, or back.
constexpr std::uint16_t reversed(std::uint32_t v) {
  v = (v >> 1 & 0x5555) | (v & 0x5555) << 1;
  v = (v >> 2 & 0x3333) | (v & 0x3333) << 2;
  v = (v >> 4 & 0x0F0F) | (v & 0x0F0F) << 4;
  return static_cast<std::uint16_t>(v >> 8 | v << 8);
}

} // namespace

// The cells from `pos` on, the first in the lowest bit: at least 16 of them, which must lie before the track's end.
std::uint32_t MfmTrack::three_bytes(int pos) const {
  const auto at = static_cast<std::size_t>(pos >> 3);
  const std::uint32_t third = (pos & 7) != 0 ? cells_[at + 2] : 0U;
  return (cells_[at] | std::uint32_t{cells_[at + 1]} << 8 | third << 16) >> (pos & 7);
}

std::uint16_t MfmTrack::window16(int pos) const {
  if (pos >= 0 && pos + 16 <= count_) {
    return reversed(three_bytes(pos) & 0xFFFF);
  }
  std::uint16_t v = 0;
  for (int i = 0; i < 16; ++i) {
    v = static_cast<std::uint16_t>(v << 1);
    if (cell((pos + i) % count_)) {
      v |= 1;
    }
  }
  return v;
}

int MfmTrack::cells_until(std::uint16_t wanted, int pos) const {
  constexpr int kAtOnce = 48; // places that 64 cells tell about
  const unsigned pattern = reversed(wanted);
  for (int passed = 0; passed < count_;) {
    if (pos + 64 > count_ || pos < 0) { // near the end, one by one
      if (window16(pos) == wanted) {
        return passed;
      }
      pos = (pos + 1) % count_;
      ++passed;
      continue;
    }
    std::uint64_t cells = 0;
    for (int part = 0; part < 4; ++part) {
      cells |= std::uint64_t{three_bytes(pos + part * 16) & 0xFFFF} << (part * 16);
    }
    std::uint64_t places = (std::uint64_t{1} << kAtOnce) - 1;
    for (int cell = 0; cell < 16; ++cell) {
      places &= (pattern >> cell & 1) != 0 ? cells >> cell : ~(cells >> cell);
    }
    if (places != 0) {
      const int found = passed + std::countr_zero(places);
      return found < count_ ? found : -1;
    }
    pos += kAtOnce;
    passed += kAtOnce;
  }
  return -1;
}

std::int64_t MfmTrack::time_at(int cell) const {
  const int slot = cell / kTimingStride;
  const int last = static_cast<int>(timing_.size()) - 1;
  if (slot >= last) {
    return timing_.back();
  }
  // the last slot before the end may be shorter than a stride: it ends at count_
  const int from_cell = slot * kTimingStride;
  const int to_cell = slot + 1 == last ? count_ : from_cell + kTimingStride;
  const std::int64_t t0 = timing_[static_cast<std::size_t>(slot)];
  const std::int64_t t1 = timing_[static_cast<std::size_t>(slot + 1)];
  return to_cell == from_cell ? t0 : t0 + (t1 - t0) * (cell - from_cell) / (to_cell - from_cell);
}

std::int64_t MfmTrack::span_ns(int from, int to) const {
  if (timing_.empty() || count_ <= 0 || to < from) {
    return 0;
  }
  const std::int64_t revolution = timing_.back();
  const int start = ((from % count_) + count_) % count_;
  const int end = start + (to - from);
  const std::int64_t whole = end / count_;
  return whole * revolution + time_at(end % count_) - time_at(start);
}

// ---- writer ----

void MfmTrackWriter::emit_data_bit(int bit) {
  // MFM: a clock cell is set only between two zero data bits.
  add_cell(prev_data_bit_ == 0 && bit == 0);
  add_cell(bit != 0);
  prev_data_bit_ = bit;
}

void MfmTrackWriter::write_byte(std::uint8_t b) {
  for (int i = 7; i >= 0; --i) {
    emit_data_bit((b >> i) & 1);
  }
}

void MfmTrackWriter::write_byte_weak(std::uint8_t b) {
  weak_mode_ = true;
  write_byte(b);
  weak_mode_ = false;
}

void MfmTrackWriter::write_bytes(std::uint8_t value, int count) {
  for (int i = 0; i < count; ++i) {
    write_byte(value);
  }
}

void MfmTrackWriter::write_bytes(std::span<const std::uint8_t> data) {
  for (const auto b : data) {
    write_byte(b);
  }
}

void MfmTrackWriter::emit_fixed16(std::uint16_t pattern) {
  for (int i = 15; i >= 0; --i) {
    add_cell(((pattern >> i) & 1) != 0);
  }
}

void MfmTrackWriter::write_sync_a1() {
  emit_fixed16(kSyncA1);
  prev_data_bit_ = 1;
}

void MfmTrackWriter::write_sync_c2() {
  emit_fixed16(kSyncC2);
  prev_data_bit_ = 0;
}

void MfmTrackWriter::write_raw_cells(std::span<const std::uint8_t> sample, int cell_count, bool weak) {
  weak_mode_ = weak;
  for (int i = 0; i < cell_count; ++i) {
    const auto idx = static_cast<std::size_t>(i >> 3);
    const bool bit = idx < sample.size() && ((sample[idx] >> (7 - (i & 7))) & 1) != 0;
    add_cell(bit);
    prev_data_bit_ = bit ? 1 : 0;
  }
  weak_mode_ = false;
}

void MfmTrackWriter::write_weak_cells(int cell_count) {
  weak_mode_ = true;
  for (int i = 0; i < cell_count; ++i) {
    add_cell(false);
  }
  weak_mode_ = false;
  prev_data_bit_ = 0;
}

std::shared_ptr<const MfmTrack> MfmTrackWriter::build() const {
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

std::uint8_t MfmTrackReader::read_byte_at(int pos) {
  const int n = cell_count();
  if (pos >= 0 && pos + 16 <= n && t_.weak_mask().empty()) {
    unsigned v = t_.window16(pos) & 0x5555U; // the data cells, together
    v = (v | v >> 1) & 0x3333;
    v = (v | v >> 2) & 0x0F0F;
    return static_cast<std::uint8_t>(v | v >> 4);
  }
  int b = 0;
  for (int k = 0; k < 8; ++k) {
    const int c = (pos + 1 + 2 * k) % n;  // the data cell of each clock/data pair
    b <<= 1;
    const bool bit = t_.weak(c) ? rng_.noise_bit() : t_.cell(c);
    if (bit) {
      b |= 1;
    }
  }
  return static_cast<std::uint8_t>(b);
}

bool MfmTrackReader::find_address_mark(int& pos, std::uint8_t& mark, int& a1_count, int& sync_start) {
  mark = 0;
  a1_count = 0;
  sync_start = -1;
  const int n = cell_count();
  const int passed = t_.cells_until(MfmTrackWriter::kSyncA1, pos);
  if (passed < 0) {
    return false; // no address mark on this track
  }
  pos = (pos + passed) % n;
  sync_start = pos;
  while (t_.window16(pos) == MfmTrackWriter::kSyncA1) {
    ++a1_count;
    pos = (pos + 16) % n;
  }
  mark = read_byte_at(pos);
  pos = (pos + 16) % n;
  return true;
}

std::vector<std::uint8_t> MfmTrackReader::read_bytes(int& pos, int count) {
  std::vector<std::uint8_t> buf(static_cast<std::size_t>(count));
  for (auto& b : buf) {
    b = read_byte(pos);
  }
  return buf;
}

std::uint8_t MfmTrackReader::read_byte(int& pos) {
  const auto b = read_byte_at(pos);
  pos = (pos + 16) % cell_count();
  return b;
}

// ---- disk ----

void FluxDisk::set_track(int cylinder, int side, Track track) {
  ++changes_;
  tracks_[key(cylinder, side)] = std::move(track);
  cylinders_ = std::max(cylinders_, cylinder + 1);
  sides_ = std::max(sides_, side + 1);
}

void FluxDisk::declare_geometry(int cylinders, int sides) {
  cylinders_ = std::max(cylinders_, cylinders);
  sides_ = std::max(sides_, sides);
}

void FluxDisk::keep_every_second_cylinder() {
  std::map<int, Track> kept;
  for (int cylinder = 0; cylinder < cylinders_; cylinder += 2) {
    for (int side = 0; side < sides_; ++side) {
      if (const auto track = this->track(cylinder, side); track) {
        kept[key(cylinder / 2, side)] = track;
      }
    }
  }
  tracks_ = std::move(kept);
  cylinders_ = (cylinders_ + 1) / 2;
  ++changes_;
}

FluxDisk::Track FluxDisk::track(int cylinder, int side) const {
  const auto it = tracks_.find(key(cylinder, side));
  return it == tracks_.end() ? nullptr : it->second;
}

void FluxDisk::write_track(int cylinder, int side, Track t) {
  const int k = key(cylinder, side);
  if (!originals_.contains(k)) {
    originals_[k] = track(cylinder, side);
  }
  set_track(cylinder, side, std::move(t));
}

FluxDisk FluxDisk::extract_side(int side) const {
  FluxDisk one;
  one.write_protected = write_protected;
  for (int cyl = 0; cyl < cylinders_; ++cyl) {
    if (auto t = track(cyl, side)) {
      one.set_track(cyl, 0, std::move(t));
    }
  }
  return one;
}

void FluxDisk::revert_writes() {
  ++changes_;
  for (const auto& [k, original] : originals_) {
    if (original) {
      tracks_[k] = original;
    } else {
      tracks_.erase(k);
    }
  }
  originals_.clear();
}

void FluxDisk::sync_writes(emu::StateArchive& ar) {
  ar.section("FluxDiskWrites", 1, [&] {
    std::vector<int> keys;
    for (const auto& [k, original] : originals_) {
      keys.push_back(k);
    }
    auto count = static_cast<std::uint32_t>(keys.size());
    ar.sync("count", count);
    if (ar.mode() == emu::StateArchive::Mode::Read) {
      revert_writes();
    }
    for (std::uint32_t i = 0; i < count; ++i) {
      const bool reading = ar.mode() == emu::StateArchive::Mode::Read;
      int k = reading ? 0 : keys[i];
      Track t = reading ? nullptr : tracks_[k];
      auto cells = t ? static_cast<std::uint32_t>(t->cell_count()) : 0u;
      std::vector<std::uint8_t> packed = t ? t->packed_cells() : std::vector<std::uint8_t>{};
      std::vector<std::uint8_t> weak = t ? t->weak_mask() : std::vector<std::uint8_t>{};
      const auto n = std::to_string(i);
      ar.sync("key" + n, k);
      ar.sync("cells" + n, cells);
      ar.sync_vector("packed" + n, packed);
      ar.sync_vector("weak" + n, weak);
      if (reading) {
        write_track(k >> 1, k & 1, std::make_shared<const MfmTrack>(std::move(packed), static_cast<int>(cells), std::move(weak)));
      }
    }
  });
}

} // namespace vitrine::devices
