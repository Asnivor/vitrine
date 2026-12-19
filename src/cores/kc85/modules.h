// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace vitrine::cores::kc85 {

// The KC 85 expansion modules MAME's bus/kc emulates: the RAM modules (M011, M022 and the segmented
// M032, M034, M035, M036), the ROM modules (M006 BASIC, M012, M033 TypeStar and a generic 8 KB ROM)
// and the bus driver D002. A module sits in a slot of the MEI/MEO chain: the first module that
// decodes an address answers it and clears the chain for the modules behind it.
enum class ModuleKind : int {
  None,
  M011, // 64 KB RAM
  M022, // 16 KB RAM
  M032, // 256 KB segmented RAM (16 x 16 KB)
  M034, // 512 KB segmented RAM (32 x 16 KB)
  M035, // 1 MB segmented RAM (64 x 16 KB, fixed at 8000)
  M036, // 128 KB segmented RAM (8 x 16 KB)
  M006, // BASIC for the KC 85/2, 16 KB ROM
  M012, // Texor, 8 KB ROM
  M033, // TypeStar, 16 KB ROM (two 8 KB banks)
  Rom8, // generic 8 KB ROM module
  D002, // bus driver (its own slots live in the Machine)
  D004, // floppy disk interface (a machine of its own, see d004.cpp)
};

[[nodiscard]] ModuleKind module_from_string(std::string_view id);
[[nodiscard]] const char* module_name(ModuleKind kind);
[[nodiscard]] int module_id_byte(ModuleKind kind);

// One module's registers and memory. RAM is zeroed at power-on (a fixed pattern); a ROM image is
// copied into `rom` (zero padded to the module's size).
struct Module {
  ModuleKind kind = ModuleKind::None;
  bool enabled = false;
  bool write_enabled = false;
  bool mei = false;
  std::uint16_t base = 0;
  int segment = 0;
  int bank = 0;
  std::vector<std::uint8_t> ram;
  std::vector<std::uint8_t> rom;

  [[nodiscard]] bool is_none() const { return kind == ModuleKind::None; }
  [[nodiscard]] bool is_ram() const;
  [[nodiscard]] bool is_rom() const;
  [[nodiscard]] int rom_size() const; // bytes the module decodes

  void configure(ModuleKind new_kind);
  void reset();
  void control_w(std::uint8_t data);
  // True when the module answers the address (and has put the byte in `data`). `active` is the
  // module's MEI line: only a module whose MEI is asserted decodes the bus.
  bool read(std::uint16_t offset, std::uint8_t& data, bool active) const;
  bool write(std::uint16_t offset, std::uint8_t data, bool active);
  void set_rom(const std::vector<std::uint8_t>& image);
};

// The D002 bus driver: 4 cartridge slots behind its own MEI/MEO chain and one expansion slot that
// this core leaves empty. Its device id is selected with 4 jumpers: high nibble of the port address.
struct D002 {
  static constexpr int kSlots = 4;
  bool present = false;
  std::uint8_t id = 0x10;
  Module slots[kSlots];

  void configure(std::uint8_t device_id, const std::array<ModuleKind, kSlots>& kinds);
  void reset();
  // The MEI/MEO chain: `mei` is true while no higher-priority module has answered.
  bool read(std::uint16_t offset, std::uint8_t& data, bool mei) const;
  bool write(std::uint16_t offset, std::uint8_t data, bool mei);
  // I/O: returns true if the D002 answered (a slot id in its range, or its own id).
  bool io_read(std::uint16_t offset, std::uint8_t& data);
  bool io_write(std::uint16_t offset, std::uint8_t data);
  std::uint8_t module_id_r(std::uint16_t slot);
  void control_w(std::uint16_t slot, std::uint8_t data);
};

} // namespace vitrine::cores::kc85
