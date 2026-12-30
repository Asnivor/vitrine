// SPDX-License-Identifier: LGPL-2.1-or-later AND GPL-3.0-or-later
// copyright-holders:Michael Zapf
// Derived from: MAME @ db241df3f0
//               src/devices/bus/ti99/internal/genboard.cpp (what the gate array decodes, its memory mapper, its
//   GROM simulator, its keyboard's register and the wait states)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::geneve {

// Myarc's gate array, which is most of the Geneve apart from its bought chips. It turns the processor's 64K into 2M
// through eight registers of 8K pages, has the devices at one set of addresses for the Geneve's own programs and at the
// TI-99/4A's for that machine's, plays the part of the 99/4A's GROMs with 64K of the main memory, and takes the
// keyboard's codes.
class GateArray {
public:
  static constexpr int kPageBits = 13;
  static constexpr int kPageSize = 1 << kPageBits;

  // The physical pages.
  static constexpr int kFirstCartridgePage = 0x36; // and the next is its second bank
  static constexpr int kFirstGromPage = 0x38;
  static constexpr int kBoxPage = 0xB8; // the expansion box as a TI-99/4A sees it, 64K of it
  static constexpr int kRomPage = 0xF0;

  enum class Target : std::uint8_t {
    kMemory, // the physical address says what
    kVideo,
    kMapper,
    kKeyboard,
    kSound,
    kClock,
    kGromAddress,
    kBankSwitch,
    kProtected
  };
  struct Decoded {
    Target target = Target::kMemory;
    std::uint32_t physical = 0;
  };

  void reset();

  // Where an access goes. One to the GROM simulator moves its address on, unless `look` is set.
  Decoded decode(std::uint16_t address, bool write, bool look);

  [[nodiscard]] std::uint8_t read_mapper(int index) const { return pages_[static_cast<unsigned>(index) & 7]; }
  void write_mapper(int index, std::uint8_t page) { pages_[static_cast<unsigned>(index) & 7] = page; }
  [[nodiscard]] std::uint8_t read_grom_address();
  void write_grom_address(std::uint8_t value);
  void switch_bank(std::uint16_t address) { second_bank_ = (address & 2) != 0; }

  // The processor's own flags 5 to 15, which it also puts out on its serial bus.
  void write_flag(int flag, bool level);
  [[nodiscard]] bool native() const { return native_; }
  [[nodiscard]] bool extra_waits() const { return extra_waits_; }

  // The keyboard's lines: a code is taken while the register is enabled and empty.
  [[nodiscard]] bool keyboard_clock() const { return keyboard_clock_; }
  [[nodiscard]] bool keyboard_ready() const { return !code_waiting_; }
  void take_code(std::uint8_t code);
  [[nodiscard]] std::uint8_t code() const { return code_; }
  [[nodiscard]] bool code_waiting() const { return code_waiting_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum Flag {
    kKeyboardClock = 8,
    kKeyboardRegister = 9,
    kNative = 10,
    kDirect = 11,
    kOneBank = 12,
    kWriteLow = 13,
    kWriteHigh = 14,
    kNoExtraWaits = 15
  };

  [[nodiscard]] static std::uint32_t at_page(int page, std::uint16_t address) {
    return static_cast<std::uint32_t>(page) << kPageBits | (address & (kPageSize - 1));
  }
  [[nodiscard]] Decoded decode_native(std::uint16_t address) const;
  Decoded decode_ti(std::uint16_t address, bool write, bool look);
  [[nodiscard]] Decoded decode_cartridge(std::uint16_t address, bool write) const;
  [[nodiscard]] Decoded decode_page(std::uint16_t address) const;
  void next_grom_address();

  std::array<std::uint8_t, 8> pages_{};
  std::uint16_t grom_address_ = 0;
  bool grom_second_ = false; // the next byte of an address is its low one
  bool native_ = false;
  bool direct_ = true; // only the ROM, everywhere
  bool two_banks_ = false;
  bool second_bank_ = false;
  bool write_low_ = false;
  bool write_high_ = false;
  bool extra_waits_ = false;
  bool keyboard_clock_ = true;
  bool register_on_ = false;
  bool code_waiting_ = false;
  std::uint8_t code_ = 0;
};

} // namespace vitrine::cores::geneve
