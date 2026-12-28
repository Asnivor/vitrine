// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 1995-2026 Bradford W. Mott, Stephen Anthony and the Stella Team (GPL-2.0-or-later)
// Derived from: Stella @ c0541eba79 src/emucore/Cart*.{cxx,hxx} (how each kind of cartridge switches its banks)
// Modifications: Copyright (C) 2026 Vitrine contributors: one class with a table of the kinds, which the bus calls for
// each access; the Supercharger's own program written anew.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::atari2600 {

// The kinds of cartridge, by the names that have grown for them (mostly the address that switches).
enum class Kind : std::uint8_t {
  Plain,    // up to 4K, not switched
  PlainRam, // 4K with 128 bytes of RAM
  F8,       // Atari 8K
  F8Sc,     // the same with the Superchip's 128 bytes of RAM, as those below
  F6,       // Atari 16K
  F6Sc,
  F4, // Atari 32K
  F4Sc,
  F0, // Dynacom Megaboy, 64K
  Ef, // 64K, homebrew
  EfSc,
  Df, // 128K
  DfSc,
  Bf, // 256K
  BfSc,
  Fa,             // CBS RAM Plus, 12K and 256 bytes of RAM
  Fa2,            // 24K to 28K
  Fc,             // Amiga (Power Play Arcade)
  Jane,           // Coleco's Tarzan
  E0,             // Parker Brothers, 8K
  E7,             // M Network, 16K and 2K of RAM
  Fe,             // Activision, 8K
  Tigervision,    // 3F
  TigervisionRam, // 3E
  ThreeEPlus,     // 3E+
  Ua,             // UA Limited, 8K
  UaSwapped,      // Digivision's
  Econobank,      // 0840
  Fotomania,      // 0FA0
  Brazil,         // 03E0, Parker's games again
  Superbank,      // SB, 128K and 256K
  X07,            // Atariage
  TvBoy,          // 512K of 4K games
  CommaVid,       // 2K and 1K of RAM
  Wickstead,      // 8K in quarters
  FourA50,        // 4A50, 128K and 32K of RAM
  Dpc,            // Activision's Pitfall II, with the DPC chip
  Supercharger,   // Starpath's, 6K of RAM filled from tape
};

struct KindInfo {
  Kind kind;
  std::string_view name;  // of the setting's value
  std::string_view label; // for people
};
[[nodiscard]] std::span<const KindInfo> kinds();

// A cartridge in the slot, which sees every access of the CPU's.
class Cartridge {
public:
  Cartridge();

  // `games`: how many share the image, the next one's turn coming each time the console is turned on.
  void insert(std::span<const std::uint8_t> image, Kind kind, std::size_t games = 1);
  void eject();
  [[nodiscard]] bool inserted() const { return !rom_.empty(); }
  [[nodiscard]] Kind kind() const { return kind_; }

  void power_on();
  // The CPU's clock, for those that count it.
  void tick() { ++cycles_; }

  // An access in the cartridge's 4K (`address` below 2000h, A12 set). `bus` is what the data lines still hold.
  [[nodiscard]] std::uint8_t read(std::uint16_t address, std::uint8_t bus);
  void write(std::uint16_t address, std::uint8_t value);
  // An access below it, with what went over the data lines.
  void watch(std::uint16_t address, std::uint8_t value, bool write);
  // Without effect.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;

  // The Supercharger's program leaves the load that it wants at 80h, and is told of what came by three bytes of the
  // console's own RAM.
  void lend_console_ram(std::span<std::uint8_t, 128> ram) { console_ram_ = ram.data(); }

  [[nodiscard]] std::span<std::uint8_t> rom() { return rom_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }

  void sync_state(emu::StateArchive& archive);

  static constexpr std::size_t kMostRam = 0x8000;

private:
  static constexpr std::size_t kSegments = 4;

  [[nodiscard]] std::size_t rom_banks() const { return rom_.size() >> shift_; }
  [[nodiscard]] std::uint8_t rom_at(std::size_t offset) const { return offset < rom_.size() ? rom_[offset] : 0; }
  void select(std::size_t segment, std::size_t bank);
  void switch_by(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t mapped(std::uint16_t address) const;
  // Where an address of the cartridge is in its RAM, and by which port.
  struct RamPlace {
    bool in_ram = false;
    bool write_port = false;
    std::size_t offset = 0;
  };
  [[nodiscard]] RamPlace ram_place(std::uint16_t address) const;

  void switch_4a50(std::uint16_t address, std::uint8_t value);
  void end_4a50(std::uint16_t address, std::uint8_t value);

  [[nodiscard]] std::uint8_t dpc_read(std::uint16_t address);
  void dpc_write(std::uint16_t address, std::uint8_t value);
  void dpc_random();
  void dpc_music();

  void supercharger_access(std::uint16_t address);
  void supercharger_banks(std::uint8_t configuration);
  void supercharger_load(std::uint8_t number);
  void count_access(std::uint16_t address);
  void take_game();

  Kind kind_ = Kind::Plain;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> whole_; // the Supercharger's loads, or all of a multiple cartridge
  std::array<std::uint8_t, kMostRam> ram_{};
  std::size_t shift_ = 12;   // of a bank's size
  std::size_t ram_size_ = 0; // of a RAM that stays in its place
  bool ram_write_high_ = false;
  std::int64_t cycles_ = 0;

  std::array<std::uint16_t, kSegments> banks_{};
  std::uint8_t latch_ = 0;
  bool watching_ = false; // FE: the next access tells the bank; TV Boy: no more switching
  std::size_t games_ = 1;
  std::uint32_t game_ = 0;
  bool started_ = false; // turned on since it was put in
  std::int64_t pending_since_ = 0;
  std::uint8_t pending_bank_ = 0;

  // 4A50
  std::uint8_t last_value_ = 0xFF;
  std::uint16_t last_address_ = 0xFFFF;

  // The DPC: eight data fetchers, of which three make music, and a random number
  std::array<std::uint8_t, 8> tops_{};
  std::array<std::uint8_t, 8> bottoms_{};
  std::array<std::uint16_t, 8> counters_{};
  std::array<std::uint8_t, 8> flags_{};
  std::array<std::uint8_t, 3> music_{};
  std::uint8_t random_ = 1;
  std::int64_t music_at_ = 0;
  std::int64_t music_part_ = 0;

  // The Supercharger
  std::uint16_t accessed_ = 0;
  std::uint32_t accesses_ = 0;
  std::uint32_t held_at_ = 0;
  bool write_pending_ = false;
  bool write_enabled_ = false;
  std::uint8_t* console_ram_ = nullptr;
};

} // namespace vitrine::cores::atari2600
