// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Andrei I. Holub
// Derived from: MAME @ db241df3f0 src/mame/sinclair/next/specnext.cpp (bank_update and memory_change)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::specnext {

// The Next's 2 MB and what the CPU sees of it: eight slots of 8K, each with a page of its own (registers &50-&57).
// The Spectrum 128's, the +3's and the clones' paging ports set the slots too, and Layer 2 may be laid over the lower
// ones for reading, for writing or for both.
//
//   the memory, in pages of 8K: 0-7 the four ROMs, 8-11 divMMC's and the Multiface's, 12-15 the alternative ROMs,
//   16-31 divMMC's RAM, 32-255 the 224 pages of RAM
class Memory {
public:
  static constexpr std::size_t kSize = 0x200000;
  static constexpr std::size_t kPageSize = 0x2000;
  static constexpr std::size_t kRomSize = 0x4000;
  static constexpr std::size_t kFirstRamPage = 32;
  static constexpr int kRamPages = 224;
  static constexpr std::uint8_t kRomPage = 0xFF;

  Memory();

  void power_on();
  void reset();
  void load_rom(int number, std::span<const std::uint8_t> image);

  [[nodiscard]] std::uint8_t read(std::uint16_t address) const {
    return read_[address >> 13][address & (kPageSize - 1)];
  }
  void write(std::uint16_t address, std::uint8_t value) { write_[address >> 13][address & (kPageSize - 1)] = value; }
  // Whether a write there may change what the ULA or the tilemap show.
  [[nodiscard]] bool shows(std::uint16_t address) const { return shows_[address >> 13]; }
  // The RAM page that a slot reads, or -1.
  [[nodiscard]] int ram_page(std::uint16_t address) const { return ram_page_[address >> 13]; }

  // Registers &50-&57.
  [[nodiscard]] std::uint8_t page(int slot) const { return pages_[static_cast<std::size_t>(slot)]; }
  void set_page(int slot, std::uint8_t page);

  // The paging ports, and register &8E, which is all of them in one.
  void write_7ffd(std::uint8_t value);
  void write_dffd(std::uint8_t value);
  void write_1ffd(std::uint8_t value);
  void write_eff7(std::uint8_t value);
  void write_all(std::uint8_t value);
  [[nodiscard]] std::uint8_t read_all() const;
  void unlock() { port_7ffd_ &= 0xDF; }
  [[nodiscard]] bool locked() const;
  [[nodiscard]] bool shadow_screen() const { return (port_7ffd_ & 0x08) != 0; }
  void set_shadow_screen(bool on);
  void set_mapping_mode(std::uint8_t value); // register &8F
  [[nodiscard]] std::uint8_t mapping_mode() const { return mapping_mode_; }
  void set_alternative_rom(std::uint8_t value); // register &8C
  [[nodiscard]] std::uint8_t alternative_rom() const { return alternative_rom_; }
  void set_machine(int type); // register &03: how many ROMs there are to page

  // ---- what comes before all of that in the lowest 16K ----
  // The FPGA's own 8K of ROM, twice, from power-on until a program writes register &03.
  void load_boot_rom(std::span<const std::uint8_t> image);
  void set_boot_rom(bool on);
  [[nodiscard]] bool boot_rom() const { return boot_rom_in_; }
  // While the machine is being set up, any 16K of the memory instead of a ROM, to read and to write.
  void set_config(bool on, std::uint8_t bank);
  // divMMC's ROM and RAM, and the Multiface's.
  void set_divmmc(bool in, bool ram_for_rom, int page);
  void set_multiface(bool in);
  // Whether the 48K's ROM is read there.
  [[nodiscard]] bool rom3(std::uint16_t address) const { return rom3_[address >> 13]; }

  [[nodiscard]] std::uint8_t port_7ffd() const { return port_7ffd_; }
  [[nodiscard]] std::uint8_t port_dffd() const { return port_dffd_; }
  [[nodiscard]] std::uint8_t port_1ffd() const { return port_1ffd_; }
  [[nodiscard]] std::uint8_t port_eff7() const { return port_eff7_; }

  // Layer 2 over the CPU's memory: port &123B, and its two banks of 16K (registers &12 and &13).
  void write_123b(std::uint8_t value);
  [[nodiscard]] std::uint8_t read_123b(bool layer2_shown) const;
  void set_layer2_banks(std::uint8_t shown, std::uint8_t shadow);

  [[nodiscard]] std::span<std::uint8_t> all() { return memory_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return all().subspan(kFirstRamPage * kPageSize); }

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] bool pentagon_1024() const { return mapping_mode_ == 3 && (port_eff7_ & 0x04) == 0; }
  [[nodiscard]] int bank() const;
  void change_from_ports(bool ram_too);
  void set_bank(int slot, int bank);
  void map();
  void map_slot(int slot);
  void map_low() {
    map_slot(0);
    map_slot(1);
  }

  std::vector<std::uint8_t> memory_;
  std::array<std::uint8_t, kPageSize> nothing_{}; // reads as FF
  std::array<std::uint8_t, kPageSize> discarded_{};
  std::array<const std::uint8_t*, 8> read_{};
  std::array<std::uint8_t*, 8> write_{};
  std::array<bool, 8> shows_{};
  std::array<int, 8> ram_page_{};
  std::array<bool, 8> rom3_{};

  std::array<std::uint8_t, kPageSize> boot_rom_{};
  bool boot_rom_in_ = false;
  bool config_ = false;
  std::uint8_t config_bank_ = 0;
  bool divmmc_in_ = false;
  bool divmmc_ram_for_rom_ = false;
  int divmmc_page_ = 0;
  bool multiface_in_ = false;

  std::array<std::uint8_t, 8> pages_{};
  std::uint8_t port_7ffd_ = 0;
  std::uint8_t port_dffd_ = 0;
  std::uint8_t port_1ffd_ = 0;
  std::uint8_t port_eff7_ = 0;
  bool was_special_ = false;
  std::uint8_t mapping_mode_ = 0;
  std::uint8_t alternative_rom_ = 0;
  int machine_ = 3;
  std::uint8_t layer2_port_ = 0;
  std::uint8_t layer2_offset_ = 0;
  std::uint8_t layer2_bank_ = 8;
  std::uint8_t layer2_shadow_bank_ = 11;
};

} // namespace vitrine::cores::specnext
