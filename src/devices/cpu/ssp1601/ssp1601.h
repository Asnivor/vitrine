// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/component/processor/ssp1601/ (the instructions and flags), Copyright (c)
// 2004-2025 ares team, Near et al

// Samsung's SSP1601, a signal processor of 16-bit words with a multiplier, two memories of 256 words and eight
// pointers. The Mega Drive's SVP chip has one inside. See README.md.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Bus is called directly and has:
//   std::uint16_t dsp_read(std::uint16_t address);      // a word of the program's memory; it counts the time too
//   std::uint16_t dsp_port_read(int port);              // the external registers, 0 to 7
//   void dsp_port_write(int port, std::uint16_t value);
template <class Bus>
class Ssp1601 {
public:
  explicit Ssp1601(Bus& bus) : bus_(bus) {}

  void reset(std::uint16_t start) {
    ram_.fill(0);
    frames_.fill(0);
    pointers_.fill(0);
    x_ = y_ = 0;
    a_ = 0;
    status_ = 0;
    stack_ = 0;
    pc_ = start;
  }

  [[nodiscard]] std::uint16_t pc() const { return pc_; }
  [[nodiscard]] std::uint16_t status() const { return status_; }
  [[nodiscard]] std::uint32_t accumulator() const { return a_; }
  [[nodiscard]] std::span<std::uint16_t> ram() { return ram_; }

  void execute() {
    const std::uint16_t op = fetch();
    const int upper = op >> 9;
    const int low = op & 15;
    const int high = op >> 4 & 15;
    switch (upper) {
    case 0x00: // ld d,s
      if (op == 0) {
        break;
      }
      if (low == kProduct && high == kAccumulator) {
        a_ = product();
      } else {
        write_register(high, read_register(low));
      }
      return;
    case 0x01: // ld d,(ri)
      write_register(high, read_pointed(op));
      return;
    case 0x02: // ld (ri),s
      write_pointed(op, read_register(high));
      return;
    case 0x03: // ld a,address
      set_upper(ram_[op & 0x1FF]);
      return;
    case 0x04: // ldi d,number
      write_register(high, fetch());
      return;
    case 0x05: // ld d,((ri))
      write_register(high, read_twice(op));
      return;
    case 0x06: // ldi (ri),number
      write_pointed(op, fetch());
      return;
    case 0x07: // ld address,a
      ram_[op & 0x1FF] = static_cast<std::uint16_t>(a_ >> 16);
      return;
    case 0x09: // ld d,ri
      write_register(high, pointers_[pointer(op)]);
      return;
    case 0x0A: // ld ri,s
      pointers_[pointer(op)] = static_cast<std::uint8_t>(read_register(high));
      return;
    case 0x0C:
    case 0x0D:
    case 0x0E:
    case 0x0F: // ldi ri,small number
      pointers_[op >> 8 & 7] = static_cast<std::uint8_t>(op);
      return;
    case 0x24: { // call condition,address
      const std::uint16_t target = fetch();
      if (holds(op)) {
        push(pc_);
        pc_ = target;
      }
      return;
    }
    case 0x25: // ld d,(a)
      write_register(high, bus_.dsp_read(static_cast<std::uint16_t>(a_ >> 16)));
      return;
    case 0x26: { // bra condition,address
      const std::uint16_t target = fetch();
      if (holds(op)) {
        pc_ = target;
      }
      return;
    }
    case 0x48: // mod condition,operation
      if (holds(op)) {
        modify(op & 7);
      }
      return;
    case 0x1B: // mpys
      a_ -= product();
      set_sign();
      load_factors(op);
      return;
    case 0x4B: // mpya
      a_ += product();
      set_sign();
      load_factors(op);
      return;
    case 0x5B: // mld
      a_ = 0;
      set_flag(kCarry, false);
      set_flag(kOverflow, false);
      set_sign();
      load_factors(op);
      return;
    default:
      calculate(op);
      return;
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("ssp1601", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("frames", std::span(frames_));
      archive.sync_array("pointers", std::span(pointers_));
      archive.sync("x", x_);
      archive.sync("y", y_);
      archive.sync("a", a_);
      archive.sync("status", status_);
      archive.sync("stack", stack_);
      archive.sync("pc", pc_);
    });
    stack_ %= kFrames + 1;
  }

private:
  static constexpr int kAccumulator = 3;
  static constexpr int kProduct = 7;
  static constexpr std::uint8_t kFrames = 6;
  // The status register's bits
  static constexpr unsigned kLoop = 0x0007; // how many bits of a pointer go round
  static constexpr unsigned kUser0 = 0x0020;
  static constexpr unsigned kUser1 = 0x0040;
  static constexpr unsigned kSaturate = 0x0100;
  static constexpr unsigned kWhole = 0x0200; // products aren't doubled
  static constexpr unsigned kCarry = 0x1000;
  static constexpr unsigned kZero = 0x2000;
  static constexpr unsigned kOverflow = 0x4000;
  static constexpr unsigned kNegative = 0x8000;

  std::uint16_t fetch() { return bus_.dsp_read(pc_++); }
  static std::size_t pointer(std::uint16_t op) { return (op & 3U) | (op >> 6 & 4U); }

  void set_flag(unsigned flag, bool on) { status_ = static_cast<std::uint16_t>(on ? status_ | flag : status_ & ~flag); }
  void set_sign() {
    set_flag(kZero, a_ == 0);
    set_flag(kNegative, (a_ >> 31) != 0);
  }
  void set_upper(std::uint16_t value) { a_ = (a_ & 0xFFFF) | static_cast<std::uint32_t>(value) << 16; }

  [[nodiscard]] std::uint32_t product() const {
    const auto whole = static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(x_)) *
                                                  static_cast<std::int16_t>(y_));
    return (status_ & kWhole) != 0 ? whole : whole << 1;
  }

  [[nodiscard]] bool holds(std::uint16_t op) const {
    const bool wanted = (op & 0x100) != 0;
    constexpr std::array<unsigned, 8> kFlags = {0, 0, kUser0, kUser1, kCarry, kZero, kOverflow, kNegative};
    const int condition = op >> 4 & 7;
    if (condition < 2) {
      return condition == 0 && !wanted;
    }
    return ((status_ & kFlags[static_cast<std::size_t>(condition)]) != 0) == wanted;
  }

  // ---- the registers ----
  void push(std::uint16_t value) {
    if (stack_ >= kFrames) {
      stack_ = 0;
    }
    frames_[stack_++] = value;
  }
  std::uint16_t read_register(int number) {
    switch (number) {
    case 0:
      return 0xFFFF;
    case 1:
      return x_;
    case 2:
      return y_;
    case 3:
      return static_cast<std::uint16_t>(a_ >> 16);
    case 4:
      return status_;
    case 5:
      stack_ = static_cast<std::uint8_t>((stack_ == 0 ? kFrames : stack_) - 1);
      return frames_[stack_];
    case 6:
      return pc_;
    case 7:
      return static_cast<std::uint16_t>(product() >> 16);
    case 15:
      bus_.dsp_port_read(7);
      return static_cast<std::uint16_t>(a_);
    default:
      return bus_.dsp_port_read(number - 8);
    }
  }
  void write_register(int number, std::uint16_t value) {
    switch (number) {
    case 1:
      x_ = value;
      break;
    case 2:
      y_ = value;
      break;
    case 3:
      set_upper(value);
      break;
    case 4:
      status_ = value;
      break;
    case 5:
      push(value);
      break;
    case 6:
      pc_ = value;
      break;
    case 0:
    case 7:
      break;
    case 15:
      bus_.dsp_port_write(7, value);
      a_ = (a_ & 0xFFFF0000U) | value;
      break;
    default:
      bus_.dsp_port_write(number - 8, value);
      break;
    }
  }

  // ---- the two memories, by their pointers ----
  std::uint16_t read_pointed(unsigned number, unsigned bank, unsigned mode) {
    if (number == 3) {
      return ram_[bank << 8 | mode];
    }
    std::uint8_t& at = pointers_[bank << 2 | number];
    const std::uint16_t value = ram_[bank << 8 | at];
    const unsigned loop = status_ & kLoop;
    const unsigned mask = loop == 0 ? 0xFF : (1U << loop) - 1;
    if (mode == 1) {
      ++at;
    } else if (mode != 0) {
      const unsigned next = mode == 2 ? at - 1U : at + 1U;
      at = static_cast<std::uint8_t>((at & ~mask) | (next & mask));
    }
    return value;
  }
  std::uint16_t read_pointed(std::uint16_t op) { return read_pointed(op & 3U, op >> 8 & 1U, op >> 2 & 3U); }
  void write_pointed(std::uint16_t op, std::uint16_t value) {
    const unsigned bank = op >> 8 & 1U;
    const unsigned mode = op >> 2 & 3U;
    if ((op & 3) == 3) {
      ram_[bank << 8 | mode] = value;
      return;
    }
    std::uint8_t& at = pointers_[bank << 2 | (op & 3U)];
    ram_[bank << 8 | at] = value;
    if (mode != 0) {
      at = static_cast<std::uint8_t>(mode == 2 ? at - 1 : at + 1);
    }
  }
  // The word there is an address in the program's memory, and counts on.
  std::uint16_t read_twice(std::uint16_t op) {
    const unsigned bank = op >> 8 & 1U;
    const unsigned mode = op >> 2 & 3U;
    if ((op & 3) == 3) {
      return bus_.dsp_read(ram_[bank << 8 | mode]++);
    }
    return mode == 0 ? bus_.dsp_read(ram_[bank << 8 | pointers_[bank << 2 | (op & 3U)]]++) : std::uint16_t{0};
  }
  void load_factors(std::uint16_t op) {
    x_ = read_pointed(op & 3U, 0, op >> 2 & 3U);
    y_ = read_pointed(op >> 4 & 3U, 1, op >> 6 & 3U);
  }

  // ---- arithmetic ----
  void modify(int operation) {
    switch (operation) {
    case 2:
      a_ = a_ >> 1 | (a_ & 0x80000000U);
      break;
    case 3:
      a_ <<= 1;
      break;
    case 6:
      a_ = 0U - a_;
      break;
    case 7:
      if ((a_ & 0x80000000U) != 0) {
        a_ = 0U - a_;
      }
      break;
    default:
      return;
    }
    set_sign();
  }

  void calculate(std::uint16_t op) {
    std::uint32_t value = 0;
    switch (op >> 9 & 15) { // where the other number is
    case 0x0:
      value = (op & 15) == kAccumulator ? a_
              : (op & 15) == kProduct   ? product()
                                        : static_cast<std::uint32_t>(read_register(op & 15)) << 16;
      break;
    case 0x1:
      value = static_cast<std::uint32_t>(read_pointed(op)) << 16;
      break;
    case 0x3:
      value = static_cast<std::uint32_t>(ram_[op & 0x1FF]) << 16;
      break;
    case 0x4:
      value = static_cast<std::uint32_t>(fetch()) << 16;
      break;
    case 0x5:
      value = static_cast<std::uint32_t>(read_twice(op)) << 16;
      break;
    case 0x9:
      value = static_cast<std::uint32_t>(pointers_[pointer(op)]) << 16;
      break;
    case 0xC:
      value = (op & 0xFFU) << 16;
      break;
    default:
      return;
    }
    switch (op >> 13) {
    case 1:
      a_ = subtract(value, true);
      set_sign();
      break;
    case 3: {
      const std::uint32_t result = subtract(value, false);
      set_flag(kZero, result == 0);
      set_flag(kNegative, (result >> 31) != 0);
      break;
    }
    case 4: {
      const std::uint32_t result = a_ + value;
      const std::uint32_t overflow = (a_ ^ result) & (value ^ result);
      set_flag(kCarry, ((a_ ^ value ^ result ^ overflow) >> 31) != 0);
      set_flag(kOverflow, (overflow >> 31) != 0);
      a_ = (status_ & kSaturate) != 0 && (status_ & kOverflow) != 0 ? 0x7FFFFFFFU : result;
      set_sign();
      break;
    }
    case 5:
      a_ &= value;
      set_sign();
      break;
    case 6:
      a_ |= value;
      set_sign();
      break;
    case 7:
      a_ ^= value;
      set_sign();
      break;
    default:
      break;
    }
  }
  std::uint32_t subtract(std::uint32_t value, bool saturates) {
    const std::uint32_t result = a_ - value;
    const std::uint32_t overflow = (a_ ^ result) & (value ^ a_);
    set_flag(kCarry, ((a_ ^ value ^ result ^ overflow) >> 31) != 0);
    set_flag(kOverflow, (overflow >> 31) != 0);
    return saturates && (status_ & kSaturate) != 0 && (status_ & kOverflow) != 0 ? 0x80000000U : result;
  }

  Bus& bus_;
  std::array<std::uint16_t, 512> ram_{};
  std::array<std::uint16_t, kFrames> frames_{};
  std::array<std::uint8_t, 8> pointers_{}; // four for each memory, the fourth of which isn't one
  std::uint16_t x_ = 0;
  std::uint16_t y_ = 0;
  std::uint32_t a_ = 0;
  std::uint16_t status_ = 0;
  std::uint8_t stack_ = 0;
  std::uint16_t pc_ = 0;
};

} // namespace vitrine::devices
