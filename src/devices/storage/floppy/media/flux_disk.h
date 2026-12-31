// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::devices {

// CRC-16/CCITT as the floppy controllers use it (initial &FFFF, polynomial &1021).
namespace crc16 {
inline constexpr std::uint16_t kInit = 0xFFFF;
[[nodiscard]] inline std::uint16_t update(std::uint16_t crc, std::uint8_t b) {
  crc = static_cast<std::uint16_t>(crc ^ (b << 8));
  for (int i = 0; i < 8; ++i) {
    crc = (crc & 0x8000) != 0 ? static_cast<std::uint16_t>((crc << 1) ^ 0x1021) : static_cast<std::uint16_t>(crc << 1);
  }
  return crc;
}
} // namespace crc16

// The random source for weak (unstable) cells: SplitMix64, so it is deterministic and its state can
// be saved.
class WeakBitRng {
public:
  explicit WeakBitRng(std::uint64_t seed = 0) : state_(seed) {}
  [[nodiscard]] std::uint64_t state() const { return state_; }
  void set_state(std::uint64_t s) { state_ = s; }
  int next(int max_exclusive) {
    state_ += 0x9E3779B97F4A7C15ull;
    std::uint64_t z = state_;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return max_exclusive <= 1 ? 0 : static_cast<int>(z % static_cast<std::uint64_t>(max_exclusive));
  }

  // One weak cell's value: how many of 16 read as 1. An even draw by default. A drive whose read
  // amplifier, at full gain over an area without flux, gives a transition in nearly every cell sets more.
  // Wiring, not state.
  void set_ones_of_16(int ones) { ones_of_16_ = ones; }
  bool noise_bit() { return ones_of_16_ == kEven ? next(2) != 0 : next(16) < ones_of_16_; }

private:
  static constexpr int kEven = 8;
  std::uint64_t state_;
  int ones_of_16_ = kEven;
};

// One track as the drive head sees it: a ring of MFM cells (two per data bit, clock then data),
// with an optional mask of weak cells that read randomly, and optional timing: a flux capture
// keeps how long its cells really took, so a sector written at a different speed (a copy
// protection that times a read) reads in its own time.
class MfmTrack {
public:
  // The timing table holds the time from cell 0, in nanoseconds, at every kTimingStride-th cell below
  // cell_count, then the whole revolution's time: ceil(cell_count / stride) + 1 entries. Empty: every
  // cell takes the controller's nominal cell time.
  static constexpr int kTimingStride = 64;

  // A data field's own measured timing (a Pasti STX's variable-rate sector): the field's first cell, then
  // the time from that cell to the end of each byte, entry 0 the start and entry n the end of byte n.
  struct FieldTiming {
    int cell;
    std::vector<std::int64_t> nanoseconds;
  };

  MfmTrack(std::vector<std::uint8_t> packed_cells, int cell_count, std::vector<std::uint8_t> weak_mask = {},
           std::vector<std::uint32_t> timing = {}, std::vector<FieldTiming> field_timings = {})
      : cells_(std::move(packed_cells)), weak_(std::move(weak_mask)), timing_(std::move(timing)), count_(cell_count),
        field_timings_(std::move(field_timings)) {}

  // The measured timing of the data field starting at `cell`, or null.
  [[nodiscard]] const FieldTiming* field_timing(int cell) const;

  [[nodiscard]] int cell_count() const { return count_; }
  [[nodiscard]] bool cell(int i) const { return (cells_[static_cast<std::size_t>(i >> 3)] & (1 << (i & 7))) != 0; }
  [[nodiscard]] bool weak(int i) const {
    return !weak_.empty() && (weak_[static_cast<std::size_t>(i >> 3)] & (1 << (i & 7))) != 0;
  }
  [[nodiscard]] const std::vector<std::uint8_t>& packed_cells() const { return cells_; }
  [[nodiscard]] const std::vector<std::uint8_t>& weak_mask() const { return weak_; }
  [[nodiscard]] bool has_timing() const { return !timing_.empty(); }
  [[nodiscard]] const std::vector<std::uint32_t>& timing() const { return timing_; }
  // The time the head takes from cell `from` to cell `to` (to >= from; wrapping past the index is
  // allowed up to one more revolution), from the timing table; 0 when the track has none.
  [[nodiscard]] std::int64_t span_ns(int from, int to) const;
  // 16 cells starting at `pos` (wrapping), first cell in the top bit.
  [[nodiscard]] std::uint16_t window16(int pos) const;
  // How many cells after `pos` (wrapping) the 16 cells `wanted` begin, or -1 where the track doesn't have them.
  [[nodiscard]] int cells_until(std::uint16_t wanted, int pos) const;

private:
  std::vector<std::uint8_t> cells_;  // cell i at cells_[i >> 3] bit (i & 7)
  std::vector<std::uint8_t> weak_;   // same packing; empty = no weak cells
  std::vector<std::uint32_t> timing_;                 // see kTimingStride; empty = nominal
  [[nodiscard]] std::uint32_t three_bytes(int pos) const;
  [[nodiscard]] std::int64_t time_at(int cell) const; // from cell 0, 0 <= cell <= count_
  int count_;
  std::vector<FieldTiming> field_timings_;
};

// Builds a track cell by cell with the MFM clock rule.
class MfmTrackWriter {
public:
  // The IBM System-34 missing-clock syncs: &A1 (before ID and data marks) and &C2 (index mark).
  static constexpr std::uint16_t kSyncA1 = 0x4489;
  static constexpr std::uint16_t kSyncC2 = 0x5224;

  void write_byte(std::uint8_t b);
  void write_byte_weak(std::uint8_t b);
  void write_bytes(std::uint8_t value, int count);
  void write_bytes(std::span<const std::uint8_t> data);
  void write_sync_a1();
  void write_sync_c2();
  // Raw cells (MSB first in each byte), e.g. from a flux image.
  void write_raw_cells(std::span<const std::uint8_t> sample, int cell_count, bool weak = false);
  void write_weak_cells(int cell_count);
  [[nodiscard]] int cell_count() const { return static_cast<int>(cells_.size()); }
  [[nodiscard]] std::shared_ptr<const MfmTrack> build() const;

private:
  void add_cell(bool c) {
    cells_.push_back(c ? 1 : 0);
    weak_.push_back(weak_mode_ ? 1 : 0);
  }
  void emit_data_bit(int bit);
  void emit_fixed16(std::uint16_t pattern);

  std::vector<std::uint8_t> cells_;
  std::vector<std::uint8_t> weak_;
  int prev_data_bit_ = 0;
  bool weak_mode_ = false;
};

// Reads bytes and address marks back off a track.
class MfmTrackReader {
public:
  MfmTrackReader(const MfmTrack& track, WeakBitRng& rng) : t_(track), rng_(rng) {}
  [[nodiscard]] int cell_count() const { return t_.cell_count(); }
  std::uint8_t read_byte_at(int pos);
  // Finds the next run of A1 syncs from `pos`; returns the mark byte after it and leaves `pos` after
  // that. `sync_start` identifies the mark uniquely (its cell position).
  bool find_address_mark(int& pos, std::uint8_t& mark, int& a1_count, int& sync_start);
  std::vector<std::uint8_t> read_bytes(int& pos, int count);
  std::uint8_t read_byte(int& pos);

private:
  const MfmTrack& t_;
  WeakBitRng& rng_;
};

// A disk as tracks of MFM cells, by cylinder and side. Tracks are shared (immutable) so the
// original image costs nothing to keep; writes replace whole tracks and remember the originals,
// which is what savestates carry - the written tracks, not the image.
class FluxDisk {
public:
  using Track = std::shared_ptr<const MfmTrack>;

  [[nodiscard]] int cylinders() const { return cylinders_; }
  [[nodiscard]] int sides() const { return sides_; }
  bool write_protected = false;
  // It came from a file that keeps tracks and not sectors (HFE, SCP, KryoFlux...), so a changed one is saved as an HFE:
  // a format of sectors would lose what such a file is made for.
  bool captured = false;

  void set_track(int cylinder, int side, Track track);
  // The size the image declares, unformatted tracks included: a disk whose tracks are all unformatted (a blank
  // disc) still has its cylinders, and a drive holding it is ready.
  void declare_geometry(int cylinders, int sides);
  // A dump made in an 80-track drive from a 40-track disk: keep its even-numbered cylinders.
  void keep_every_second_cylinder();
  [[nodiscard]] Track track(int cylinder, int side) const;
  // A write by the machine (kept apart from the image so it can be saved and reverted).
  void write_track(int cylinder, int side, Track track);
  [[nodiscard]] bool has_writes() const { return !originals_.empty(); }
  // Counts every change to the tracks (a write, a state's writes loaded): what a disk panel's cached report checks.
  // Not state.
  [[nodiscard]] std::uint64_t changes() const { return changes_; }
  // One side as a single-sided disk.
  [[nodiscard]] FluxDisk extract_side(int side) const;

  // The written tracks, in savestates.
  void sync_writes(emu::StateArchive& ar);

private:
  static int key(int cylinder, int side) { return (cylinder << 1) | (side & 1); }
  void revert_writes();

  std::map<int, Track> tracks_;
  std::map<int, Track> originals_;  // the image's track for each written key (null = there was none)
  int cylinders_ = 0;
  int sides_ = 0;
  std::uint64_t changes_ = 0;
};

} // namespace vitrine::devices
