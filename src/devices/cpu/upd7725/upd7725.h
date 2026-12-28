// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/component/processor/upd96050/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// NEC's signal processor uPD7725 and its larger sister, the uPD96050. Both have a program and tables of their own in a
// ROM, a multiplier that works all the time, two accumulators, and one register to the world outside, in two bytes.
// Every instruction takes one cycle.
class Upd7725 {
public:
  enum class Kind : std::uint8_t { Upd7725, Upd96050 };

  explicit Upd7725(Kind kind);

  [[nodiscard]] Kind kind() const { return kind_; }
  // The chip's ROM in either of the forms that dumps have: with three bytes for an instruction and the low byte first,
  // or with four and the high byte first. False if it has neither's size.
  bool load(std::span<const std::uint8_t> image);
  // The same for the program and the tables as words, for tests.
  void load(std::span<const std::uint32_t> program, std::span<const std::uint16_t> tables);

  void reset();
  void run(int cycles) {
    for (; cycles > 0; --cycles) {
      execute();
    }
  }

  // ---- the world outside ----
  [[nodiscard]] std::uint8_t status() const { return static_cast<std::uint8_t>(status_ >> 8); }
  [[nodiscard]] std::uint8_t read_data();
  void write_data(std::uint8_t value);
  // The uPD96050's RAM, byte by byte.
  [[nodiscard]] std::uint8_t read_ram(unsigned address) const;
  void write_ram(unsigned address, std::uint8_t value);
  [[nodiscard]] std::span<std::uint16_t> ram() { return ram_; }

  void sync_state(emu::StateArchive& archive);

private:
  // An accumulator with its flags.
  struct Accumulator {
    std::uint16_t value = 0;
    bool overflow0 = false;
    bool overflow1 = false; // over several sums
    bool zero = false;
    bool carry = false;
    bool sign0 = false;
    bool sign1 = false;

    void sync_state(emu::StateArchive& archive);
  };

  void execute();
  void operate(std::uint32_t opcode);
  void calculate(unsigned operation, std::uint16_t with, Accumulator& to, bool carry);
  void jump(std::uint32_t opcode);
  [[nodiscard]] bool condition(unsigned branch) const;
  void load_register(unsigned to, std::uint16_t value);
  [[nodiscard]] std::uint16_t source(unsigned from);
  void set_status(std::uint16_t value);
  // The next byte to or from outside: true if it is the upper one.
  bool next_byte();

  Kind kind_;
  std::vector<std::uint32_t> program_;
  std::vector<std::uint16_t> tables_;
  std::vector<std::uint16_t> ram_;

  std::array<std::uint16_t, 16> stack_{};
  std::uint8_t depth_ = 0;
  std::uint16_t pc_ = 0;
  std::uint16_t table_ = 0;
  std::uint16_t data_ = 0;
  std::int16_t k_ = 0;
  std::int16_t l_ = 0;
  std::uint16_t product_high_ = 0;
  std::uint16_t product_low_ = 0;
  Accumulator a_;
  Accumulator b_;
  std::uint16_t temporary_ = 0;
  std::uint16_t temporary_b_ = 0;
  std::uint16_t serial_in_ = 0;
  std::uint16_t serial_out_ = 0;
  std::uint16_t port_ = 0;
  std::uint16_t status_ = 0;
};

} // namespace vitrine::devices
