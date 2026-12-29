// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Nathan Woods, R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/apple3_m.cpp, apple3_v.cpp and apple3.cpp (BSD-3-Clause)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::apple3 {

// The environment register: port A of the first VIA.
inline constexpr std::uint8_t kSlowClock = 0x80;    // 1 MHz always
inline constexpr std::uint8_t kIoEnabled = 0x40;    // the devices at C000 to CFFF
inline constexpr std::uint8_t kVideoEnabled = 0x20;
inline constexpr std::uint8_t kResetEnabled = 0x10; // the RESET key
inline constexpr std::uint8_t kWriteProtect = 0x08; // C000 to FFFF
inline constexpr std::uint8_t kPlainStack = 0x04;   // the stack at 0100, else beside the zero page
inline constexpr std::uint8_t kRomEnabled = 0x01;   // the ROM at F000

// The memory as the 6502 sees it. The top 32K of the RAM, the "system bank", is always there but for 2000 to 9FFF,
// where one of the other 32K banks is. The zero page is any page of the two. A pointer read from the zero page brings a
// third byte with it when that page is one of 18 to 1F: the "X byte", which for the access through the pointer puts two
// whole banks in the 6502's 64K.
class Memory {
public:
  static constexpr std::size_t kBank = 0x8000;
  static constexpr std::size_t kRomSize = 0x1000;

  enum class Device : std::uint8_t { kNone, kIo, kSlots, kVia0, kVia1 };

  explicit Memory(std::size_t ram_size) : ram_(ram_size) {}
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<std::uint8_t> rom() { return rom_; }
  // The bank that is always there.
  [[nodiscard]] std::span<const std::uint8_t> system() const { return std::span(ram_).last(kBank); }

  void power_on();
  // What the VIAs' ports hold now.
  void set_registers(std::uint8_t environment, std::uint8_t zero_page, std::uint8_t bank);
  [[nodiscard]] std::uint8_t environment() const { return environment_; }
  // An Apple II is being emulated: the VIAs are gone until the next reset.
  [[nodiscard]] bool emulating() const { return (bank_ & kNative) == 0; }

  // The device that an access goes to, or none: then it is the memory's.
  [[nodiscard]] Device device_at(std::uint16_t address, bool opcode_fetch) const;
  [[nodiscard]] std::uint8_t read(std::uint16_t address, bool opcode_fetch);
  void write(std::uint16_t address, std::uint8_t value);
  // As the 6502 would see it without an X byte.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  void poke(std::uint16_t address, std::uint8_t value);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kNative = 0x40; // of the bank register
  static constexpr std::uint8_t kExtended = 0x80;

  [[nodiscard]] std::size_t in_system(std::size_t offset) const { return ram_.size() - kBank + offset; }
  [[nodiscard]] std::size_t in_bank(std::size_t bank, std::size_t offset) const;
  [[nodiscard]] std::size_t in_zero_page(std::uint8_t page, std::size_t offset) const;
  [[nodiscard]] std::size_t through_x_byte(std::uint16_t address) const;
  // Where an address without a device is in the RAM.
  [[nodiscard]] std::size_t place(std::uint16_t address) const;
  [[nodiscard]] bool from_rom(std::uint16_t address) const;
  [[nodiscard]] Device mapped_device(std::uint16_t address) const;

  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kRomSize> rom_{};
  std::uint8_t environment_ = 0xFF;
  std::uint8_t zero_page_ = 0xFF;
  std::uint8_t bank_ = 0xFF;
  std::uint8_t x_byte_ = 0;
};

} // namespace vitrine::cores::apple3
