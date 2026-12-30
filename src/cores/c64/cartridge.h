// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/nvram/am29f040/am29f040.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::c64 {

// A cartridge in the expansion port: its ROM chips and the logic that banks them, the EXROM and GAME lines it
// pulls (which choose the PLA's map: 8K, 16K or Ultimax), and what it does at I/O 1 ($DE00) and I/O 2 ($DF00).
//
// One class for every kind, switching on the hardware type (no virtual calls: ROM reads happen on most
// cycles). A bank switch moves the ROML and ROMH pointers, so a read is a pointer and an index.
//
// The freezers (the Action Replay, the Final Cartridge III, the Retro Replay) are in freezer.cpp: a Freeze button
// that pulls NMI and switches the cartridge to Ultimax, their RAM, and their registers.
class Cartridge {
public:
  // The hardware types, as CRT files number them (VICE's list).
  enum class Type : std::uint16_t {
    Normal = 0,
    ActionReplay = 1, // 4.2 to 6 (and the Power Cartridge-alike "AR5"): 32K of ROM, 8K of RAM
    AtomicPower = 9,  // (the Nordic Power): an Action Replay 5 with one more mode, its RAM at $A000
    FinalCartridge3 = 3,
    SimonsBasic = 4,
    Ocean = 5,
    FunPlay = 7,
    SuperGames = 8,
    EpyxFastload = 10,
    SuperSnapshot5 = 20, // 64K of ROM in four 16K banks, 8K of RAM (VICE's stock; 32K was an option)
    C64GameSystem = 15,
    Dinamic = 17,
    MagicDesk = 19,
    EasyFlash = 32,
    ActionReplay2 = 50,  // (and the first, MK1): 16K of ROM in two banks, switched by a capacitor
    ActionReplay3 = 35,  // 16K of ROM in two banks
    ActionReplay4 = 30,  // 32K of ROM in four banks (the 4.1 and later are type 1)
    SuperSnapshot4 = 40, // (and versions 2 and 3): 32K of ROM in two 16K banks, 8K of RAM
    Snapshot64 = 47,     // LMS's: 4K of ROM, seen only when frozen
    MaxBasic = 61,       // the MAX Machine's BASIC: 16K of ROM in the Ultimax map, 2K of RAM at $0800
    MultiMax = 70,       // a megabyte of MAX Machine cartridges in 64 banks of 16K, with 2K of RAM for MAX BASIC
    RetroReplay = 36,    // (and the Nordic Replay): 64K of ROM, 32K of RAM; its flash mode not emulated
  };

  struct Chip {
    std::uint16_t bank = 0;
    std::uint16_t address = 0x8000;  // where it loads: $8000 (ROML), $A000 or $E000 (ROMH)
    std::vector<std::uint8_t> data;   // 8K or 16K
  };

  // A CRT file ("C64 CARTRIDGE", its header and CHIP packets), or a raw 8K or 16K ROM image (a normal cartridge
  // at $8000). Throws std::runtime_error for anything else, or a type not yet emulated.
  // `for_max`: for the MAX Machine, where a raw image is 4K or 8K at the top of memory, 16K at $8000 and $E000, or a
  // MultiMAX's megabyte, and one with nothing at $E000 is refused.
  [[nodiscard]] static Cartridge from_image(std::span<const std::uint8_t> image, bool for_max = false);
  [[nodiscard]] static bool is_crt(std::span<const std::uint8_t> image);

  [[nodiscard]] const std::string& name() const { return name_; }
  [[nodiscard]] Type type() const { return type_; }
  [[nodiscard]] std::string type_name() const;

  // ---- the port's lines ----
  [[nodiscard]] bool exrom() const { return exrom_; }  // true: pulled low (asserted)
  [[nodiscard]] bool game() const { return game_; }
  [[nodiscard]] const std::uint8_t* roml() const { return roml_; }
  [[nodiscard]] const std::uint8_t* romh() const { return romh_; }
  // The VIC-II's view: Ultimax, but for a Final Cartridge III frozen and not yet set up (the CPU's view alone).
  [[nodiscard]] bool vic_ultimax() const { return game_ && !exrom_ && !vic_off_; }
  // The NMI line it pulls (a freezer's).
  [[nodiscard]] bool nmi() const { return nmi_; }
  // For the cartridge panel: the selected bank, how many there are, the ROM's size, its RAM's (0: none), and
  // whether that RAM is mapped in now.
  [[nodiscard]] int bank() const { return bank_; }
  [[nodiscard]] int banks() const;
  [[nodiscard]] std::size_t rom_bytes() const;
  [[nodiscard]] std::size_t ram_bytes() const {
    if (type_ == Type::EasyFlash) {
      return ram_.size();
    }
    return has_max_ram() ? std::size_t{0x800} : cart_ram_.size();
  }
  [[nodiscard]] bool ram_in() const { return export_ram_ || type_ == Type::EasyFlash || max_ram(); }
  // A cartridge with a Freeze button.
  [[nodiscard]] bool freezer() const {
    return action_replay_like() || type_ == Type::FinalCartridge3 || type_ == Type::RetroReplay ||
           type_ == Type::SuperSnapshot5 || early_freezer();
  }
  // The freezers before the Action Replay 5 and the Super Snapshot 5.
  [[nodiscard]] bool early_freezer() const {
    return type_ == Type::ActionReplay2 || type_ == Type::ActionReplay3 || type_ == Type::ActionReplay4 ||
           type_ == Type::SuperSnapshot4 || type_ == Type::Snapshot64;
  }
  // The Action Replay 2 leaves the C64's RAM showing in ROML's last page, $9F00.
  [[nodiscard]] bool roml_shows_ram(std::uint16_t address) const {
    return type_ == Type::ActionReplay2 && (address & 0x1F00) == 0x1F00;
  }
  [[nodiscard]] bool action_replay_like() const { return type_ == Type::ActionReplay || type_ == Type::AtomicPower; }
  // The MAX Machine's port has a line for RAM at $0800: whether the cartridge has any, and whether it is there now; and
  // a write to $0800-$0FFF while it isn't (the MultiMAX's bank register, which is at I/O 1 on a C64).
  [[nodiscard]] bool has_max_ram() const { return type_ == Type::MaxBasic || type_ == Type::MultiMax; }
  [[nodiscard]] bool max_ram() const { return type_ == Type::MaxBasic || (type_ == Type::MultiMax && control_ != 0); }
  void max_write(std::uint8_t value);
  // Something changed the lines or the banks (the machine reworks its map and the VIC's view); it clears it.
  bool changed = false;

  // Power on: its RAM's start (then a reset). RESET: the hardware's registers to their start.
  void power_on();
  void reset();
  // The Freeze button: NMI, and three cycles on the cartridge takes over (Ultimax).
  void press_freeze();
  // A CPU write in ROML's range: a cartridge with its RAM there takes it (the C64's RAM too, unless Ultimax).
  void roml_write(std::uint16_t address, std::uint8_t value);
  // ... and in ROMH's: true if the cartridge took it instead of the C64's RAM (the Atomic Power's RAM at $A000)
  bool romh_write(std::uint16_t address, std::uint8_t value);
  // I/O 1 and 2; `bus` is what the data bus holds otherwise (the VIC's last fetch).
  [[nodiscard]] std::uint8_t read_io1(std::uint16_t address, std::uint8_t bus);
  [[nodiscard]] std::uint8_t read_io2(std::uint16_t address, std::uint8_t bus);
  void write_io1(std::uint16_t address, std::uint8_t value);
  void write_io2(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek_io1(std::uint16_t address, std::uint8_t bus) const;
  [[nodiscard]] std::uint8_t peek_io2(std::uint16_t address, std::uint8_t bus) const;
  // A read of ROML (the Epyx FastLoad's capacitor charges on it).
  void roml_read();
  // The EasyFlash's two flash chips (ROML's and ROMH's, devices/nvram/am29f040): while one is busy or gives its IDs,
  // a read of it goes through flash_read() (the machine checks flash_status_reads(), rarely true). Its games save
  // to them; flash_written() says the cartridge has been written to, and to_crt() gives it as a CRT file.
  [[nodiscard]] bool flash_status_reads() const { return flash_status_; }
  [[nodiscard]] std::uint8_t flash_read(bool romh, std::uint16_t address);
  [[nodiscard]] bool flash_written() const;
  [[nodiscard]] std::vector<std::uint8_t> to_crt() const;
  // One cycle: the Epyx FastLoad's capacitor discharging, a freeze coming in.
  void tick() {
    if (fastload_cycles_ > 0 && --fastload_cycles_ == 0) {
      exrom_ = false;
      changed = true;
    }
    if (freeze_cycles_ > 0 && --freeze_cycles_ == 0) {
      freeze();
    }
    if (flash_busy_) {
      flash_tick();
    }
  }

  void sync_state(emu::StateArchive& ar);

private:
  void select(int bank);
  void load_max_rom(std::span<const std::uint8_t> image);
  void flash_tick();
  void flash_update();  // flash_busy_ and flash_status_ from the chips
  [[nodiscard]] std::uint32_t flash_address(std::uint16_t address) const {
    return static_cast<std::uint32_t>(bank_ & 0x3F) << 13 | (address & 0x1FFFu);
  }
  void set_lines(bool exrom, bool game);

  // ---- the freezers (freezer.cpp) ----
  // VICE's modes: 0 8K, 1 16K, 2 off, 3 Ultimax
  void set_mode(int mode, int bank, bool export_ram);
  void freeze();
  void freezer_reset();
  [[nodiscard]] std::uint8_t freezer_peek_io1(std::uint16_t address, std::uint8_t bus) const;
  [[nodiscard]] std::uint8_t freezer_peek_io2(std::uint16_t address, std::uint8_t bus) const;
  [[nodiscard]] std::uint8_t freezer_read_io1(std::uint16_t address, std::uint8_t bus);
  void freezer_write_io1(std::uint16_t address, std::uint8_t value);
  void freezer_write_io2(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] const std::uint8_t* bank_rom() const { return chip_rom(bank_); }  // the selected bank's first 8K
  [[nodiscard]] const std::uint8_t* chip_rom(int bank) const;                      // a bank's first 8K
  [[nodiscard]] int current_mode() const { return exrom_ ? (game_ ? 1 : 0) : (game_ ? 3 : 2); }  // VICE's, from the lines
  // the Retro Replay's
  [[nodiscard]] std::uint8_t rr_peek_io(std::uint16_t address, std::uint8_t bus) const;
  void rr_write_io(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::size_t rr_ram_offset(bool banked) const {
    return banked ? static_cast<std::size_t>(bank_ & 3) << 13 : 0;
  }

  // the early freezers': `address` with its bit 8 set for I/O 2
  [[nodiscard]] std::uint8_t early_peek_io(std::uint16_t address, std::uint8_t bus) const;
  [[nodiscard]] std::uint8_t early_read_io(std::uint16_t address, std::uint8_t bus);
  void early_write_io(std::uint16_t address, std::uint8_t value);
  void early_reset();
  void ar2_capacitor(bool io2);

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
  std::unique_ptr<devices::Am29f040> flash_lo_, flash_hi_;  // ... and its flash, ROML's and ROMH's
  bool flash_busy_ = false, flash_status_ = false;
  std::vector<std::uint8_t> crt_header_;  // the CRT's header, for writing it back
  int fastload_cycles_ = 0;              // the Epyx FastLoad's capacitor
  std::vector<std::uint8_t> cart_ram_;   // the Action Replay's 8K
  bool export_ram_ = false;              // ... seen at ROML (and at $DF00)
  bool active_ = true;                   // the Action Replay's register still listening (until bit 2)
  bool register_visible_ = true;         // the Final Cartridge III's $DFFF (until bit 7)
  std::uint8_t register_ = 0;
  bool nmi_ = false;
  bool vic_off_ = false;                 // frozen: the VIC-II doesn't see the Ultimax map
  int freeze_cycles_ = 0;                // the Freeze button pressed: cycles until the cartridge takes over
  // the Retro Replay's: frozen (until bit 6 of $DE00), and $DE01's bits, written once after power on
  bool frozen_ = false;
  bool allow_bank_ = false, no_freeze_ = false, reu_mapping_ = false, write_once_ = false;
  int discharges_ = 0, charges_ = 0; // the Action Replay 2's capacitor: accesses of I/O 1 and of I/O 2
  bool ram_at_a000_ = false;  // the Atomic Power's extra mode: 16K, its RAM at ROMH and in I/O 2
};

} // namespace vitrine::cores::c64
