// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::sc3000 {

// How a cartridge maps its ROM and RAM. MAME's sega8 slot devices (BSD-3-Clause, Curt Coder) are the reference
// for the special boards: BASIC Level III and the Music Editor carry 32K of RAM at &8000-&FFFF; the Othello
// board has RAM at &8000; the RAM cartridges add 4K, 8K or 32K of RAM at &8000.
enum class Mapper {
  Plain,
  BasicL3,
  MusicEditor,
  Ram4K,
  Ram8K,
  Ram32K,
  Othello,
  TerebiOekaki,
};

[[nodiscard]] Mapper mapper_from_key(std::string_view key);
[[nodiscard]] const char* mapper_key(Mapper mapper);
[[nodiscard]] const char* mapper_name(Mapper mapper);
// The mapper a cartridge image uses, from its size and its reset code.
[[nodiscard]] Mapper guess_mapper(std::span<const std::uint8_t> image);

class Cartridge {
public:
  void load(std::vector<std::uint8_t> image, std::string name, Mapper mapper);
  void eject();
  void power_on();
  void reset() {}

  [[nodiscard]] bool loaded() const { return !rom_.empty() || ram_.size() > 0; }
  [[nodiscard]] Mapper mapper() const { return mapper_; }
  [[nodiscard]] const std::string& name() const { return name_; }
  [[nodiscard]] std::span<const std::uint8_t> rom() const { return rom_; }
  [[nodiscard]] std::span<const std::uint8_t> ram() const { return ram_; }

  // The cartridge's address space at &0000-&BFFF: its ROM, and any RAM the board puts there.
  [[nodiscard]] std::uint8_t read_low(std::uint16_t address) const;
  void write_low(std::uint16_t address, std::uint8_t value);

  // Whether the board's RAM takes over the upper 16K (&C000-&FFFF) from the machine's own RAM.
  [[nodiscard]] bool maps_upper_ram() const;
  [[nodiscard]] std::uint8_t read_upper(std::uint16_t address) const;
  void write_upper(std::uint16_t address, std::uint8_t value);

  void sync_state(emu::StateArchive& ar);

private:
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  std::string name_;
  Mapper mapper_ = Mapper::Plain;
  // Terebi Oekaki's drawing tablet interface (memory-mapped at &6000, &8000 and &A000).
  std::uint8_t terebi_latch_ = 0, terebi_value_ = 0;
};

} // namespace vitrine::cores::sc3000
