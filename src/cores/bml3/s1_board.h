// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/bml3/s1_picture.h"
#include "devices/io/mc6821/mc6821.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::bml3 {

// What an S1 has beside a Level 3's parts: a mapper that gives the processor 16 pages of 4K out of a megabyte, 64K of
// ROM in it, its picture's memory, the processor's two speeds, and two joysticks.
//
//   80000  RAM, 64K, seen again at F0000
//   B0000  the picture's three planes, one behind the other
//   B4000  32K more RAM: Mario Bros. Special keeps its shapes there, and reads them whatever planes are selected
//   BC000  the characters
//   BD000  the characters a program draws (the picture's)
//   E0000  ROM; at EFE00 the S1's registers, and at EFF00 the devices of the Level 3
class S1Board {
public:
  static constexpr std::size_t kBasicSize = 0x8000;
  static constexpr std::size_t kSystemSize = 0x7E00;
  static constexpr std::size_t kVectorsSize = 0x10;
  static constexpr int kStickDirections = 0x0F; // up, down, left and right
  static constexpr int kStickButton = 0x20;

  static constexpr std::uint32_t kPlanes = 0xB0000;

  // What lies at a place.
  enum class Region : std::uint8_t { Nothing, Ram, UpperRam, Rom, Planes, Text, Patterns, Registers, Devices };

  void load(std::span<const std::uint8_t> basic, std::span<const std::uint8_t> system,
            std::span<const std::uint8_t> vectors);
  void power_on();
  void reset();

  // The processor's address in the megabyte.
  [[nodiscard]] std::uint32_t place_of(std::uint16_t address) const;
  [[nodiscard]] static Region region_of(std::uint32_t place);

  // The RAM and the ROM, and the picture's memory without the effects that reading has.
  [[nodiscard]] std::uint8_t peek(std::uint32_t place) const;
  void poke(std::uint32_t place, std::uint8_t value);

  // The registers from EFE00.
  [[nodiscard]] std::uint8_t read_register(int number);
  void write_register(int number, std::uint8_t value);
  [[nodiscard]] static bool is_stick_register(int number) { return number >= kSticks && number < kSticks + 2; }

  // The speeds: EFFEB, which also says that the machine is an S1.
  [[nodiscard]] bool fast() const { return fast_; }
  [[nodiscard]] std::uint8_t speed() const;
  void set_speed(std::uint8_t value);

  // A bit set for each contact that is closed.
  void set_stick(std::size_t number, int contacts) { sticks_[number] = contacts; }

  void sync_state(emu::StateArchive& archive);

  S1Picture picture;
  std::array<std::uint8_t, 0x10000> ram{};
  std::array<std::uint8_t, 0x8000> upper_ram{}; // from B4000
  std::vector<std::uint8_t> rom = std::vector<std::uint8_t>(0x10000, std::uint8_t{0xFF});

private:
  static constexpr int kPictureRegisters = 0x20;
  static constexpr int kSticks = 0x40;

  std::array<std::uint8_t, 16> pages_{};
  std::array<int, 2> sticks_{};
  devices::Mc6821 stick_port_;
  bool fast_ = false;
};

} // namespace vitrine::cores::bml3
