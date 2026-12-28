// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Frank Palazzolo, Jarek Burczynski, Aaron Giles, Jonathan Gevaryahu, Couriersud
// Derived from: MAME @ db241df3f0 src/devices/sound/tms5110.cpp, tms5110.h, and the TMS5110A's pitch table in
// tms5110r.hxx Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. The TMS5110A alone, with its
// speech ROM.

#pragma once

#include "devices/sound/tms6100/tms6100.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

// Texas Instruments' TMS5110A speech processor and the TMS6100s beside it (README.md). The machine puts a command on
// the four lines CTL and pulls PDC low, and takes a sample every 80 of the chip's clocks.
class Tms5110 {
public:
  static constexpr int kClockDivider = 80; // clocks in a sample

  // The speech ROMs of every chip select, 16K each and a power of two in all.
  explicit Tms5110(std::vector<std::uint8_t> rom);

  void power_on();

  void write_ctl(std::uint8_t lines) { ctl_ = lines & 0x0F; }
  void write_pdc(bool high);
  // What stands on CTL: the chip's answer after a command that asks for one, else what was written.
  [[nodiscard]] std::uint8_t read_ctl() const;

  [[nodiscard]] std::int16_t sample();
  [[nodiscard]] bool talking() const { return wanted_ || talking_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Bus : std::uint8_t { Input, TalkSoon, Talk, BitsSoon, Bits };

  void reset();
  void command();
  void speak(std::uint8_t first_part);
  void drive_rom(bool clock, bool m0, bool m1, std::uint8_t address);
  void load_address(std::uint8_t nibble);
  [[nodiscard]] unsigned read_bits(int count);
  void read_and_branch();
  void pass_a_bit();
  void parse_frame();
  void interpolate();
  void end_period();
  void count_parts();
  [[nodiscard]] std::int32_t filter();

  [[nodiscard]] bool stop() const { return energy_index_ == 15; }
  [[nodiscard]] bool silence() const { return energy_index_ == 0; }
  [[nodiscard]] bool unvoiced() const { return pitch_index_ == 0; }

  Tms6100 rom_;
  std::uint8_t ctl_ = 0;
  bool pdc_ = false;
  Bus bus_ = Bus::Input;
  bool address_next_ = false;
  bool bit_to_pass_ = false; // the first bit after an address is not the ROM's
  std::uint8_t bits_ = 0;    // that READ BIT collected

  bool wanted_ = false;  // SPEN
  bool talk_ = false;    // TALK
  bool talking_ = false; // TALKD
  std::uint8_t energy_index_ = 0;
  std::uint8_t pitch_index_ = 0;
  std::array<std::uint8_t, 10> k_index_{};
  std::int32_t energy_ = 0;
  std::int32_t pitch_ = 0;
  std::array<std::int32_t, 10> k_{};
  std::int32_t previous_energy_ = 0;
  bool was_silent_ = true;
  bool was_unvoiced_ = true;
  bool zero_ = false;       // every parameter is nought in this frame
  bool zero_upper_ = false; // K5 to K10 are
  bool hold_ = true;        // no interpolation in this frame
  bool pitch_zero_ = false; // the pitch counter is held
  std::uint8_t period_ = 0; // of eight in a frame
  std::uint8_t part_ = 0;   // of thirteen in a period
  std::uint8_t phase_ = 0;  // of two or three in a part
  std::uint8_t first_phase_ = 1;
  std::uint16_t pitch_count_ = 0;
  std::uint16_t noise_ = 0x1FFF;
  std::array<std::int32_t, 11> upper_{}; // the lattice
  std::array<std::int32_t, 10> lower_{};
};

} // namespace vitrine::devices
