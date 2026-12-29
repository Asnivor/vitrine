// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/misc/3do_madam.{h,cpp} (the registers, the transfers, the matrix unit),
// license BSD-3-Clause, copyright-holders Angelo Salese

#pragma once

#include "cores/threedo/cel_engine.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <utility>

namespace vitrine::cores::threedo {

// Madam: where the memory is, the transfers' addresses, the cel engine and a unit that multiplies matrices.
class Madam {
public:
  static constexpr std::uint32_t kTimedOut = 4; // an abort bit: nobody answered on the expansion bus

  // Registers of a transfer.
  enum Transfer : unsigned { kToMemory = 0, kLength = 1, kFromMemory = 2 };
  static constexpr unsigned kDrive = 20;
  static constexpr unsigned kPlayers = 23;
  static constexpr unsigned kDisplay = 24;
  static constexpr unsigned kCels = 26;

  CelEngine cels;

  void power_on();

  // An offset into its 2K. The transfers of the sound processor's channels are in Clio, and don't come here.
  [[nodiscard]] std::uint32_t read(std::uint32_t offset) const;
  void write(std::uint32_t offset, std::uint32_t value, std::uint32_t mask);
  // The offset is a sound channel's.
  [[nodiscard]] static bool is_sound(std::uint32_t offset);

  [[nodiscard]] std::uint32_t& transfer(unsigned channel, unsigned which) { return transfers_[channel * 4 + which]; }
  [[nodiscard]] std::uint32_t memory_setting() const { return memory_; }
  [[nodiscard]] bool shows_list() const { return (control_ & 0x4000) != 0; }
  [[nodiscard]] bool shows_picture() const { return (control_ & 0x2000) != 0; }
  void abort(std::uint32_t reason) { aborts_ |= reason; }

  // The program asked for the controllers.
  [[nodiscard]] bool take_player_start() { return std::exchange(players_start_, false); }
  [[nodiscard]] bool reads_players() const { return (control_ & 0x8000) != 0; }
  void end_players() { control_ &= ~0x8000U; }

  // The engine has the bus until its list ends, or an interrupt comes and pause_cels() lets the processor in.
  [[nodiscard]] bool draws() const { return cels.running() && !paused_; }
  void pause_cels() { paused_ = true; }
  // One more cel; gives the ticks that it took.
  int draw(Memory& memory);

  void sync_state(emu::StateArchive& archive);

private:
  void multiply(std::uint32_t kind);

  std::uint32_t memory_ = 0x51;
  std::uint32_t control_ = 0;
  std::uint32_t slack_ = 0;
  std::uint32_t aborts_ = 0;
  std::uint32_t privileges_ = 0;
  std::uint32_t status_ = 0;
  std::uint32_t diagnosis_ = 0;
  std::array<std::uint32_t, 8> positions_{};
  std::array<std::uint32_t, 4> fences_{};
  std::array<std::uint32_t, 64> protection_{};
  std::array<std::uint32_t, 128> transfers_{};
  std::array<std::uint32_t, 40> matrix_{};
  std::uint32_t matrix_control_ = 0;
  bool players_start_ = false;
  bool paused_ = false;
};

} // namespace vitrine::cores::threedo
