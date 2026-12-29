// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/ws/cartridge/{cartridge.hpp,cartridge.cpp,memory.cpp,io.cpp,karnak.cpp} and
// mia/medium/wonderswan.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/nvram/mbm29dl400/mbm29dl400.h"
#include "devices/rtc/s3511/s3511.h"
#include "devices/soc/aswan/aswan_eeprom.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::wonderswan {

// A cartridge: ROM behind Bandai's 2001 or 2003, a RAM or an EEPROM that is kept, and in some a clock, or the KARNAK
// with its timer and its samples, or (the WonderWitch) flash in place of the ROM.
class Cartridge {
public:
  static constexpr std::size_t kSmallest = 0x400;
  static constexpr std::size_t kLargest = 0x1000000;
  static constexpr std::size_t kHeader = 16; // at its end

  // What the header says.
  struct Header {
    bool colour = false; // not for the first console
    bool upright = false;
    bool wide = true;
    bool clock = false;
    std::size_t ram = 0;
    std::size_t eeprom = 0;
  };

  // Throws if this is none.
  static void check(std::span<const std::uint8_t> image);

  void insert(std::span<const std::uint8_t> image);
  void remove();
  void power_on();
  [[nodiscard]] bool present() const { return !rom_.empty(); }
  [[nodiscard]] const Header& header() const { return header_; }
  // Its last sixteen bytes; none without a cartridge.
  [[nodiscard]] std::span<const std::uint8_t> header_bytes() const;

  [[nodiscard]] std::span<std::uint8_t> rom() { return rom_; }
  // What the battery keeps, or the flash; none in most.
  [[nodiscard]] std::span<std::uint8_t> kept();
  [[nodiscard]] bool has_flash() const { return has_flash_; }
  [[nodiscard]] devices::S3511& calendar() { return calendar_; }

  // The console's 10000-FFFFF.
  std::uint8_t read(std::uint32_t address, bool wide);
  void write(std::uint32_t address, std::uint8_t value);
  // Its ports from C0; `now` counts the console's clocks.
  std::uint8_t in(unsigned port, std::int64_t now);
  void out(unsigned port, std::uint8_t value, std::int64_t now);

  // One of the console's clocks.
  void clock();
  [[nodiscard]] bool interrupt() const { return header_.clock ? calendar_.interrupt() : timer_due_; }

  void sync_state(emu::StateArchive& archive);

private:
  // The KARNAK: a timer, and a decoder for samples of four bits, which goes with it.
  struct Karnak {
    std::uint8_t timer = 0; // its port
    std::uint16_t left = 0;
    std::uint16_t level = 0x100;
    std::uint8_t step = 0;
    bool second_half = false;
  };
  struct Calendar { // the 2003's wires to it
    std::uint8_t command = 0;
    std::uint8_t data = 0xFF;
    bool ready = false;
    std::uint8_t left = 0; // bytes
  };

  std::uint8_t read_rom(std::uint32_t address);
  void calendar_command(std::uint8_t value);
  void calendar_write(std::uint8_t value);
  std::uint8_t calendar_read();
  void take_nibble(unsigned nibble);

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> eeprom_bytes_;
  Header header_;
  bool has_flash_ = false;
  std::array<std::uint8_t, 2> bus_{}; // what was on it last

  std::array<std::uint16_t, 2> rom_banks_{}; // 20000 and 30000
  std::uint8_t rom_top_ = 0xFF;              // the rest, sixteen times as large
  std::uint16_t ram_bank_ = 0;
  std::uint8_t pins_out_ = 0;
  std::uint8_t pins_ = 0;
  bool flash_open_ = false;
  devices::AswanEeprom eeprom_{false};
  devices::Mbm29dl400 flash_;
  devices::S3511 calendar_;
  Calendar wires_;
  std::uint32_t calendar_clocks_ = 0;
  Karnak karnak_;
  std::uint8_t karnak_clocks_ = 0;
  bool timer_due_ = false;
};

} // namespace vitrine::cores::wonderswan
