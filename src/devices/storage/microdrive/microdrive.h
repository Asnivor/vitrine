// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder, Sylvain Glaize
// Derived from: MAME @ db241df3f0 src/devices/imagedev/microdrv.cpp and microdrv.h
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// A QL microdrive cartridge: an endless loop of tape with two tracks, held as the byte pairs recorded on it. A pair
// takes 80 us to pass the head. `recorded` is 0 where the tape is erased, which is what the drive reports as a gap.
class MicrodriveTape {
public:
  static constexpr int kSectors = 255;
  static constexpr int kHeaderPairs = 14;    // the sector header and its preamble
  static constexpr int kHeaderGapPairs = 35; // 2.8 ms erased
  static constexpr int kBlockPairs = 269;    // the block header, the data and their preambles
  static constexpr int kSectorGapPairs = 60; // 4.8 ms erased
  static constexpr int kSectorPairs = kHeaderPairs + kHeaderGapPairs + kBlockPairs + kSectorGapPairs;
  static constexpr int kLongest = kSectors * kSectorPairs;

  // A blank cartridge, ready for FORMAT.
  MicrodriveTape();
  // Reads a QLAY .mdv, an MDI or a Q-emuLator Mdump 1 or 2 image; throws std::runtime_error for anything else.
  explicit MicrodriveTape(std::span<const std::uint8_t> image);

  struct Pair {
    std::uint8_t left = 0;
    std::uint8_t right = 0;
    std::uint8_t recorded = 0;
  };
  // How long the loop is. Cartridges differ: one that formats to 215 sectors is shorter than one of 255, and the ROM
  // gives up on a tape with half a second of nothing on it.
  [[nodiscard]] int pairs() const { return static_cast<int>(tape_.size()); }
  [[nodiscard]] const Pair& at(int position) const { return tape_[static_cast<std::size_t>(position)]; }
  void record(int position, Pair pair) {
    tape_[static_cast<std::size_t>(position)] = pair;
    written_ = true;
  }

  // The machine has recorded on it since it was loaded.
  [[nodiscard]] bool written() const { return written_; }
  // The tape as a QLAY image, found by its gaps and preambles as the ROM finds them.
  [[nodiscard]] std::vector<std::uint8_t> image() const;
  // The first header's cartridge name, trimmed; empty for a blank tape.
  [[nodiscard]] std::string name() const;

  bool write_protected = false;

  // Only what the machine wrote: an untouched tape saves nothing but the fact.
  void sync_state(emu::StateArchive& archive);

private:
  void load_qlay(std::span<const std::uint8_t> image);

  std::vector<Pair> tape_;
  std::vector<std::uint8_t> original_; // the QLAY image it was loaded from; empty for a blank tape
  bool written_ = false;
};

// The drives on the QL's daisy chain. The select bit moves one drive along at each falling edge of the select clock,
// and the drive that holds it runs its motor.
class MicrodriveChain {
public:
  static constexpr int kDrives = 2;
  static constexpr int kBitRate = 100000; // bits a second on each track

  std::array<std::shared_ptr<MicrodriveTape>, kDrives> tapes;

  void reset();
  void set_select_data(bool level) { select_data_ = level; }
  void set_select_clock(bool level);
  void set_write(bool on) { write_ = on; }
  void set_erase(bool on) { erase_ = on; }
  [[nodiscard]] bool running(int drive) const { return selected_[static_cast<std::size_t>(drive)]; }
  [[nodiscard]] int position(int drive) const { return position_[static_cast<std::size_t>(drive)]; }

  // What the head gives in one bit time.
  struct Bit {
    bool gap = true;
    bool left = false;
    bool right = false;
  };
  // Whether tick() will record a pair, which it then needs.
  [[nodiscard]] bool wants_pair() const { return write_ && bit_ == 0; }
  Bit tick(std::uint16_t pair);

  void sync_state(emu::StateArchive& archive);

private:
  std::array<bool, kDrives> selected_{};
  std::array<std::int32_t, kDrives> position_{};
  bool select_data_ = false;
  bool select_clock_ = false;
  bool write_ = false;
  bool erase_ = false;
  std::int32_t bit_ = 0;
};

} // namespace vitrine::devices
