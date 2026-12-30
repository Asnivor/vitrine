// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: gigatron-rom @ f072262b94
//               Docs/gtemu.c (BSD-2-Clause, Copyright (c) 2017-2019 Marcel van Kervinck), for the
// instruction decoding
// Modifications: written anew as a device of Vitrine's

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <optional>
#include <span>

namespace vitrine::devices {

// The Gigatron's processor, which is no chip but some thirty TTL ones: an accumulator, X, Y and an output register, a
// ROM of 16-bit words (an instruction and its operand) and 32K of RAM. Every instruction takes one clock, and the next
// is fetched while it runs, so the one after a jump is always done. See README.md.
class GigatronCpu {
public:
  static constexpr std::size_t kRomWords = 0x10000;
  static constexpr std::size_t kRamSize = 0x8000;

  // The ROM is the words' two bytes in turn, the instruction first.
  GigatronCpu(std::span<const std::uint8_t> rom, std::span<std::uint8_t> ram) : rom_(rom), ram_(ram) {}

  void reset() {
    pc_ = 0;
    instruction_ = 0;
    operand_ = 0;
  }

  // One clock, with what the input register holds.
  void step(std::uint8_t input) {
    const std::uint8_t instruction = instruction_;
    const std::uint8_t operand = operand_;
    instruction_ = rom_[static_cast<std::size_t>(pc_) * 2];
    operand_ = rom_[static_cast<std::size_t>(pc_) * 2 + 1];
    const std::uint16_t here = pc_;
    pc_ = static_cast<std::uint16_t>(pc_ + 1);

    const int operation = instruction >> 5;
    const int mode = instruction >> 2 & 7;
    const int bus = instruction & 3;
    const bool store = operation == 6;
    const bool jump = operation == 7;

    std::uint8_t low = operand;
    std::uint8_t high = 0;
    std::uint8_t* to = nullptr;
    bool count_x = false;
    if (!jump) {
      switch (mode) {
      case 0:
        to = store ? nullptr : &ac_;
        break;
      case 1:
        to = store ? nullptr : &ac_;
        low = x_;
        break;
      case 2:
        to = store ? nullptr : &ac_;
        high = y_;
        break;
      case 3:
        to = store ? nullptr : &ac_;
        low = x_;
        high = y_;
        break;
      case 4:
        to = &x_;
        break;
      case 5:
        to = &y_;
        break;
      case 6:
        to = store ? nullptr : &out_;
        break;
      default:
        to = store ? nullptr : &out_;
        low = x_;
        high = y_;
        count_x = true;
        break;
      }
    }
    const std::size_t address = static_cast<std::size_t>(high << 8 | low) & (kRamSize - 1);

    std::uint8_t value = 0; // a store from the RAM puts nothing on the bus
    switch (bus) {
    case 0:
      value = operand;
      break;
    case 1:
      value = store ? std::uint8_t{0} : ram_[address];
      break;
    case 2:
      value = ac_;
      break;
    default:
      value = input;
      break;
    }
    if (store) {
      ram_[address] = value;
    }

    std::uint8_t result = 0;
    switch (operation) {
    case 0:
      result = value;
      break;
    case 1:
      result = ac_ & value;
      break;
    case 2:
      result = ac_ | value;
      break;
    case 3:
      result = ac_ ^ value;
      break;
    case 4:
      result = static_cast<std::uint8_t>(ac_ + value);
      break;
    case 5:
      result = static_cast<std::uint8_t>(ac_ - value);
      break;
    case 6:
      result = ac_;
      break;
    default:
      result = static_cast<std::uint8_t>(-ac_);
      break;
    }
    if (to != nullptr) {
      *to = result;
    }
    if (count_x) {
      x_ = static_cast<std::uint8_t>(x_ + 1);
    }

    if (jump) {
      if (mode != 0) { // a branch in the page: on the accumulator's sign and whether it is nothing
        const int condition = (ac_ >> 7) + 2 * (ac_ == 0 ? 1 : 0);
        if ((mode & (1 << condition)) != 0) {
          pc_ = static_cast<std::uint16_t>((here & 0xFF00) | value);
        }
      } else {
        pc_ = static_cast<std::uint16_t>(y_ << 8 | value);
      }
    }
  }

  [[nodiscard]] std::uint8_t out() const { return out_; }
  [[nodiscard]] std::uint8_t ac() const { return ac_; }
  [[nodiscard]] std::uint8_t x() const { return x_; }
  [[nodiscard]] std::uint8_t y() const { return y_; }
  [[nodiscard]] std::uint16_t pc() const { return pc_; }
  // What the next clock does with the RAM, for a debugger.
  struct Access {
    std::uint16_t address;
    bool write;
  };
  [[nodiscard]] std::optional<Access> next_access() const {
    const bool store = instruction_ >> 5 == 6;
    if (!store && (instruction_ & 3) != 1) {
      return std::nullopt;
    }
    const int mode = instruction_ >> 5 == 7 ? 0 : instruction_ >> 2 & 7;
    const std::uint8_t low = mode == 1 || mode == 3 || mode == 7 ? x_ : operand_;
    const std::uint8_t high = mode == 2 || mode == 3 || mode == 7 ? y_ : std::uint8_t{0};
    return Access{static_cast<std::uint16_t>((high << 8 | low) & (kRamSize - 1)), store};
  }
  void set_pc(std::uint16_t value) { pc_ = value; }
  void set_ac(std::uint8_t value) { ac_ = value; }
  void set_x(std::uint8_t value) { x_ = value; }
  void set_y(std::uint8_t value) { y_ = value; }
  void set_out(std::uint8_t value) { out_ = value; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("gigatron_cpu", 1, [&] {
      archive.sync("pc", pc_);
      archive.sync("instruction", instruction_);
      archive.sync("operand", operand_);
      archive.sync("ac", ac_);
      archive.sync("x", x_);
      archive.sync("y", y_);
      archive.sync("out", out_);
    });
  }

private:
  std::span<const std::uint8_t> rom_;
  std::span<std::uint8_t> ram_;
  std::uint16_t pc_ = 0;
  std::uint8_t instruction_ = 0; // fetched, to be done at the next clock
  std::uint8_t operand_ = 0;
  std::uint8_t ac_ = 0;
  std::uint8_t x_ = 0;
  std::uint8_t y_ = 0;
  std::uint8_t out_ = 0;
};

} // namespace vitrine::devices
