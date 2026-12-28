// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/cpu/upd177x/upd177x.cpp, upd177xd.cpp, copyright-holders Wilbert Pol

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// NEC's uPD1771C, a microcomputer for sound: 512 words of ROM, 64 bytes of RAM, a timer whose interrupt plays the tone,
// two noise counters and a converter of eight bits and a sign. What it plays is its ROM's business.
//
// An instruction is eight of its clock's periods, step().
class Upd1771 {
public:
  static constexpr int kClocksPerStep = 8;
  static constexpr std::size_t kRomSize = 0x400;

  // The ROM, each word's lower byte first.
  void load(std::span<const std::uint8_t> rom);

  // The RESET pin: it stands still, with all its registers cleared, while this is held.
  void hold_reset(bool held);
  [[nodiscard]] bool held() const { return held_; }

  // One instruction, or a half of those that read the ROM.
  void step();

  void write_port_a(std::uint8_t value) { port_a_ = value; } // from outside
  [[nodiscard]] std::uint8_t port_a() const { return port_a_; }
  [[nodiscard]] std::uint8_t port_b() const { return port_b_; }
  // The converter, -255 to 255.
  [[nodiscard]] int output() const { return negative_ ? -int{level_} : int{level_}; }

  [[nodiscard]] std::uint16_t pc() const { return pc_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }

  void sync_state(emu::StateArchive& archive);

private:
  // How the arithmetic's result, or a test, decides about the next instruction.
  enum class Operation : std::uint8_t {
    Add,
    And,
    Subtract,
    Or,
    AddSkip,
    AndSkip,
    SubtractSkip,
    Xor,
    SkipNoCarry,
    SkipBitsOn,
    SkipNoBorrow,
    SkipNotEqual,
    SkipCarry,
    SkipBitsOff,
    SkipBorrow,
    SkipEqual,
  };
  static constexpr std::size_t kStack = 0x20; // in the RAM, eight addresses

  [[nodiscard]] static Operation operation_of(unsigned code) { return static_cast<Operation>((code >> 9) & 0x0F); }
  [[nodiscard]] static std::size_t register_of(unsigned code) { return (code >> 4) & 0x1F; }
  [[nodiscard]] std::uint8_t& at_h() { return ram_[h_ & 0x3F]; }
  [[nodiscard]] std::uint8_t table_byte(std::size_t pair) const;

  std::uint8_t operate(Operation operation, unsigned left, unsigned right);
  void push_pc();
  void pull_pc();
  void run_timer();
  void run_noise();

  void execute(unsigned code);
  void plain(unsigned code);
  void moves(unsigned code);
  void mix(unsigned code);
  void small_constants(unsigned code);

  std::array<std::uint16_t, kRomSize / 2> rom_{};
  std::array<std::uint8_t, 0x40> ram_{};
  std::uint16_t pc_ = 0;
  std::uint8_t sp_ = 0;
  std::uint8_t a_ = 0;
  std::uint8_t saved_a_ = 0; // the interrupt's
  std::uint8_t h_ = 0;
  std::uint8_t n_ = 0; // the tone's period
  std::uint8_t x_ = 0; // the multiplier's operands
  std::uint8_t y_ = 0;
  std::uint8_t port_a_ = 0;
  std::uint8_t port_b_ = 0;
  std::uint8_t mode0_ = 0;
  std::uint8_t mode1_ = 0;
  std::uint8_t timer_ = 0;
  std::uint16_t counter_ = 0; // of instructions, for the noise
  std::uint8_t noise1_ = 0;   // 7 bits
  std::uint8_t noise2_ = 0;   // 3 bits
  std::uint8_t level_ = 0;
  bool skip_ = false;
  bool saved_skip_ = false;
  bool tone_sign_ = false;
  bool mixed_sign_ = false;
  bool complement_ = false;
  bool negative_ = true;
  bool in_tone_ = false; // the timer's routine runs
  bool second_half_ = false;
  bool held_ = false;
};

} // namespace vitrine::devices
