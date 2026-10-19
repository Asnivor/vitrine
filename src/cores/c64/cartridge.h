// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::c64 {

// A cartridge in the expansion port: its ROM chips and the logic that banks them, the EXROM and GAME lines it
// pulls (which choose the PLA's map: 8K, 16K or Ultimax), and what it does at I/O 1 ($DE00) and I/O 2 ($DF00).
//
// One class for every kind, switching on the hardware type (no virtual calls: ROM reads happen on most
// cycles). A bank switch moves the ROML and ROMH pointers, so a read is a pointer and an index.
class Cartridge {
public:
  // The hardware types, as CRT files number them (VICE's list).
  enum class Type : std::uint16_t {
    Normal = 0,
    SimonsBasic = 4,
    Ocean = 5,
    FunPlay = 7,
    SuperGames = 8,
    EpyxFastload = 10,
    C64GameSystem = 15,
    Dinamic = 17,
    MagicDesk = 19,
    EasyFlash = 32,
  };

  struct Chip {
    std::uint16_t bank = 0;
    std::uint16_t address = 0x8000;  // where it loads: $8000 (ROML), $A000 or $E000 (ROMH)
    std::vector<std::uint8_t> data;   // 8K or 16K
  };

  // A CRT file ("C64 CARTRIDGE", its header and CHIP packets), or a raw 8K or 16K ROM image (a normal cartridge
  // at $8000). Throws std::runtime_error for anything else, or a type not yet emulated.
  [[nodiscard]] static Cartridge from_image(std::span<const std::uint8_t> image);
  [[nodiscard]] static bool is_crt(std::span<const std::uint8_t> image);

  [[nodiscard]] const std::string& name() const { return name_; }
  [[nodiscard]] Type type() const { return type_; }
  [[nodiscard]] std::string type_name() const;

  // ---- the port's lines ----
  [[nodiscard]] bool exrom() const { return exrom_; }  // true: pulled low (asserted)
  [[nodiscard]] bool game() const { return game_; }
  [[nodiscard]] const std::uint8_t* roml() const { return roml_; }
  [[nodiscard]] const std::uint8_t* romh() const { return romh_; }
  // Something changed the lines or the banks (the machine reworks its map and the VIC's view); it clears it.
  bool changed = false;

  // Power on and RESET: the hardware's registers to their start.
  void reset();
  // I/O 1 and 2; `bus` is what the data bus holds otherwise (the VIC's last fetch).
  [[nodiscard]] std::uint8_t read_io1(std::uint16_t address, std::uint8_t bus);
  [[nodiscard]] std::uint8_t read_io2(std::uint16_t address, std::uint8_t bus);
  void write_io1(std::uint16_t address, std::uint8_t value);
  void write_io2(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek_io1(std::uint16_t address, std::uint8_t bus) const;
  [[nodiscard]] std::uint8_t peek_io2(std::uint16_t address, std::uint8_t bus) const;
  // A read of ROML (the Epyx FastLoad's capacitor charges on it).
  void roml_read();
  // One cycle: only the Epyx FastLoad does anything (its capacitor discharging).
  void tick() {
    if (fastload_cycles_ > 0 && --fastload_cycles_ == 0) {
      exrom_ = false;
      changed = true;
    }
  }

  void sync_state(emu::StateArchive& ar);

private:
  void select(int bank);
  void set_lines(bool exrom, bool game);

  std::string name_;
  Type type_ = Type::Normal;
  std::vector<Chip> chips_;
  bool header_exrom_ = false, header_game_ = false;  // the lines as the header sets them
  bool exrom_ = false, game_ = false;
  const std::uint8_t* roml_ = nullptr;
  const std::uint8_t* romh_ = nullptr;
  int bank_ = 0;
  std::uint8_t control_ = 0;             // EasyFlash's $DE02
  std::array<std::uint8_t, 256> ram_{};  // EasyFlash's RAM at $DF00
  int fastload_cycles_ = 0;              // the Epyx FastLoad's capacitor
};

} // namespace vitrine::cores::c64
