// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::rc2014 {

// Which memory and ROM module the machine has. The Classic and the Mini II have 32K of RAM and an 8K switchable ROM;
// the Mini with its CP/M upgrade and the Pro have 64K with a pageable 16K ROM; the Zed has the 512K ROM and 512K RAM
// module whose banks are chosen by ports.
enum class Machine : std::uint8_t { kClassic, kMini, kMiniCpm, kPro, kZed };

// The RAM and ROM modules and their paging, as MAME's rc2014 bus modules wire them (ram.cpp, rom.cpp, romram.cpp):
//   Classic, Mini    32K RAM at 8000-FFFF, 8K of the ROM at 0000-1FFF (the jumper's bank).
//   Mini CP/M, Pro   64K RAM; while the ROM is in, 0000-3FFF reads the ROM's 16K page and 0000-7FFF takes writes into
//                    the RAM behind it; a write to port 38 pages the ROM out and a write to port 30 puts it back.
//   Zed              512K flash and 512K RAM in four 16K windows chosen by page registers at 70-73 (78-7B), the
//                    paging enable at 74 (7C).
class Memory {
public:
  Memory(Machine machine, std::size_t rom_bank, std::vector<std::uint8_t> rom);

  void power_on();
  // A reset through the reset button: the paging goes back to the jumpers' setting, the RAM keeps what it holds.
  void reset_paging();
  // A program put into the RAM from the program slot: whatever hides the RAM at 0000 is paged out of the way.
  void prepare_program();
  [[nodiscard]] std::uint8_t read(std::uint16_t address) const;
  void write(std::uint16_t address, std::uint8_t value);
  // A write to an I/O port: true if it was the paging's.
  bool port_write(std::uint16_t port, std::uint8_t value);
  // The module's ROM is replaced by what is in the ROM slot.
  void set_rom(std::vector<std::uint8_t> rom);
  // For debuggers: the RAM as it is, without the ROM over it.
  void poke_ram(std::uint16_t address, std::uint8_t value);

  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] const std::vector<std::uint8_t>& rom() const { return rom_; }

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] bool is_32k() const { return machine_ == Machine::kClassic || machine_ == Machine::kMini; }
  [[nodiscard]] std::uint8_t rom_byte(std::size_t at) const {
    return at < rom_.size() ? rom_[at] : std::uint8_t{0xFF};
  }

  Machine machine_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  std::size_t rom_bank_ = 0;
  bool rom_paged_out_ = false;               // Mini CP/M and Pro: port 38 toggles it
  std::array<std::uint8_t, 4> page_{};       // Zed: each 16K window's bank
  bool page_enabled_ = false;                // Zed: port 74's bit 0
};

// An Intel HEX file (types 00, 01, 02, 04 and 05) as one image, filled with 0xFF. Throws std::runtime_error.
[[nodiscard]] std::vector<std::uint8_t> read_hex_image(std::span<const std::uint8_t> text);

} // namespace vitrine::cores::rc2014
