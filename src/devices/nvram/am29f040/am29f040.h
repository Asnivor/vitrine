// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// The AMD Am29F040B: 512K of flash in eight 64K sectors, as the EasyFlash carries two of (README.md). Reads give the
// array, or while the chip is busy or in autoselect its status or IDs; writes are commands, each after the unlock
// cycles (AA to 555, 55 to 2AA; only A0-A10 decoded): program a byte (A0), read the IDs (90), erase sectors or the
// whole chip (80, then AA 55 and 30 at each sector or 10 at 555), back to reading (F0). Programming only clears bits.
// A sector erase can be suspended (B0) to read or program the other sectors, and resumed (30).
// Busy times are the datasheet's typical ones, in the host's cycles; nothing is instant, as software polls for the end.
//
// The same family's other sizes share the command set (Chip): the Am29F010B, 128K in eight 16K sectors (the ZXC3
// Interface 2 cartridge's), and the Am29F032B, 4M in sixty-four 64K sectors (the ZXC4's). A whole-chip erase takes a
// second a sector, as the 040's eight. Spansion's S29GL064N (the VIC-20's UltiMem) in its byte mode is the same
// commands on another scale: 8M in 128 sectors of 64K, its unlock cycles at AAA and 555 (A-1 to A10 decoded), its
// device ID at 2.
class Am29f040 {
public:
  enum class Chip : std::uint8_t { Am29F040B, Am29F010B, Am29F032B, S29GL064N };

  static constexpr std::uint32_t kSize = 512 * 1024;  // (the Am29F040B's)
  static constexpr std::uint32_t kSectorSize = 64 * 1024;

  // `cycles_per_second`: the clock tick() is called at (busy times are counted in it).
  explicit Am29f040(std::uint32_t cycles_per_second, Chip chip = Chip::Am29F040B);

  // The array, erased ($FF). load() fills it from an image (shorter: the rest stays erased) and makes that the
  // content a state is measured against.
  void load(std::span<const std::uint8_t> image, std::uint32_t at = 0);
  [[nodiscard]] const std::uint8_t* data() const { return array_.data(); }

  // Reading the array as it is: true unless busy or in autoselect, when read() must be used.
  [[nodiscard]] bool reads_array() const {
    return mode_ != Mode::Busy && mode_ != Mode::Autoselect && mode_ != Mode::Failed && mode_ != Mode::SectorWindow &&
           !suspended_;
  }
  [[nodiscard]] std::uint8_t read(std::uint32_t address);  // (DQ6 toggles on a status read)
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;
  void write(std::uint32_t address, std::uint8_t value);
  // One cycle: a program or erase going on.
  void tick() {
    if (countdown_ > 0 && --countdown_ == 0) {
      finish();
    }
  }
  // `cycles` at once (as many ticks)
  void advance(std::uint64_t cycles);
  [[nodiscard]] std::uint32_t size() const { return size_; }
  [[nodiscard]] Chip chip() const { return chip_; }
  [[nodiscard]] bool busy() const { return countdown_ > 0; }
  // A sector erase suspended (B0): the other sectors read and program; 30 resumes it.
  [[nodiscard]] bool erase_suspended() const { return suspended_; }
  // Back to reading the array, as at power on (the contents stay).
  void power_on();

  // Written since load(): the 8K pages changed.
  [[nodiscard]] bool written() const;
  [[nodiscard]] bool page_written(int page) const { return written_[static_cast<std::size_t>(page)]; }

  // The command state, and the written pages' contents (the rest is the loaded image).
  void sync_state(emu::StateArchive& ar, const std::string& name);

  static constexpr std::uint8_t kManufacturer = 0x01;  // AMD
  static constexpr std::uint8_t kDevice = 0xA4;        // Am29F040B
  static constexpr std::uint8_t kDevice010 = 0x20;     // Am29F010B
  static constexpr std::uint8_t kDevice032 = 0x41;     // Am29F032B
  static constexpr std::uint8_t kDevice064 = 0x7E;     // S29GL064N (the first of its three ID bytes)

private:
  enum class Mode : std::uint8_t {
    Read,
    Unlock1,      // AA written to 555
    Unlock2,      // ... and 55 to 2AA
    Program,      // A0: the next write programs
    EraseSetup,   // 80
    EraseUnlock1,
    EraseUnlock2,
    SectorWindow,  // 30 written: more sectors may follow, for 50 microseconds
    Busy,          // programming or erasing
    Autoselect,    // 90: the IDs
    Failed,        // a program that tried to set a bit: DQ5 until reset (F0)
  };
  void finish();
  void set_page_written(std::uint32_t address) { written_[(address & (size_ - 1)) >> 13] = true; }
  // the sectors an erase takes (up to 128), a bit each
  [[nodiscard]] std::uint32_t sector_of(std::uint32_t address) const { return (address & (size_ - 1)) / sector_size_; }
  [[nodiscard]] bool marked(std::uint32_t address) const {
    const auto s = sector_of(address);
    return ((sectors_[s >> 6] >> (s & 63)) & 1) != 0;
  }
  void mark(std::uint32_t address) {
    const auto s = sector_of(address);
    sectors_[s >> 6] |= std::uint64_t{1} << (s & 63);
  }
  void mark_all();
  [[nodiscard]] bool all_marked() const;
  [[nodiscard]] bool any_marked() const { return (sectors_[0] | sectors_[1]) != 0; }
  void unmark_all() { sectors_ = {}; }
  [[nodiscard]] int sectors_marked() const;

  Chip chip_;
  std::uint32_t size_, sector_size_, sector_count_;
  std::uint8_t device_;
  std::uint32_t unlock1_, unlock2_, unlock_mask_;  // the unlock cycles' addresses, and the lines they decode
  std::vector<std::uint8_t> array_, loaded_;
  std::uint32_t hz_;
  Mode mode_ = Mode::Read;
  Mode after_unlock_ = Mode::Read;  // where an unlock started (reading, or autoselect)
  std::uint32_t countdown_ = 0;
  bool erasing_ = false;            // busy with an erase (else a program)
  std::uint8_t program_value_ = 0;  // DQ7 while programming is its complement
  std::uint32_t program_address_ = 0;
  bool failed_ = false;  // the program asked for a 1 where a 0 was
  std::array<std::uint64_t, 2> sectors_{};  // the sectors an erase takes, a bit each
  bool toggle_ = false;       // DQ6 (and DQ2 in an erasing sector)
  bool suspending_ = false;   // B0 written during a sector erase: the erase stops when countdown_ runs out
  bool suspended_ = false;    // the erase of sectors_ is suspended, erase_left_ cycles of it to go
  std::uint32_t erase_left_ = 0;
  bool dq2_ = false;          // DQ2, toggling on reads of a suspended sector (DQ6 holds still)
  std::size_t pages_;
  std::unique_ptr<bool[]> written_;  // per 8K page
};

} // namespace vitrine::devices
