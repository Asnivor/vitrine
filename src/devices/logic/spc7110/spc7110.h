// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/coprocessor/spc7110/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Unpacks the SPC7110's characters: an arithmetic coder with a model that adapts, and the latest colours before the
// others. It was found out by neviksti, and written shorter by talarubi. `read` gives the packed bytes one after the
// other.
class Spc7110Unpacker {
public:
  void begin(unsigned mode, std::uint32_t at);
  // The next eight dots.
  template <class Read>
  void next(Read&& read) {
    if (!begun_) {
      begun_ = true;
      input_ = static_cast<std::uint16_t>(read(at_) << 8 | read(at_ + 1));
      at_ += 2;
    }
    for (unsigned dot = 0; dot < 8; ++dot) {
      begin_dot();
      for (unsigned plane = 0; plane < planes_; ++plane) {
        unsigned shifts = find_bit(dot, plane);
        for (; shifts != 0; --shifts) {
          input_ = static_cast<std::uint16_t>(input_ << 1);
          if (--bits_ == 0) {
            bits_ = 8;
            input_ = static_cast<std::uint16_t>(input_ + read(at_++));
          }
        }
      }
      end_dot();
    }
  }
  // Their bits by planes: one byte for each plane, the first in the lowest.
  [[nodiscard]] std::uint32_t row() const;
  [[nodiscard]] unsigned planes() const { return planes_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Context {
    std::uint8_t state = 0;
    std::uint8_t swapped = 0;
  };

  void begin_dot();
  // One bit, and how far the input has to move.
  unsigned find_bit(unsigned dot, unsigned plane);
  void end_dot();

  std::array<std::array<Context, 15>, 5> contexts_{};
  std::uint8_t planes_ = 1; // 1, 2 or 4
  bool begun_ = false;
  std::uint32_t at_ = 0;
  std::uint8_t bits_ = 8; // until the next byte
  std::uint16_t range_ = 0;
  std::uint16_t input_ = 0;
  std::uint8_t output_ = 0;
  std::uint64_t dots_ = 0;
  std::uint64_t colors_ = 0; // the latest first
  // only while a dot is made
  std::uint64_t likely_ = 0;
  unsigned alike_ = 0;
};

// Epson's SPC7110 in three of Hudson's cartridges for the Super Nintendo, Far East of Eden Zero among them. It lies
// between the console and two ROMs, one for the program and one for the data, unpacks characters, reads the data by a
// port of its own, and multiplies and divides.
class Spc7110 {
public:
  // The memories have to stay where they are.
  Spc7110(std::span<const std::uint8_t> program, std::span<const std::uint8_t> data, std::span<std::uint8_t> ram)
      : program_(program), data_(data), ram_(ram) {
    reset();
  }

  void reset();
  void run(int clocks); // of the console's crystal

  // 4800h to 483Fh.
  std::uint8_t read_register(unsigned number);
  void write_register(unsigned number, std::uint8_t value);
  // The ROMs: 4M that begin at C0h, and in the lower banks' upper halves.
  [[nodiscard]] std::uint8_t read_rom(std::uint32_t address) const;
  [[nodiscard]] std::uint8_t read_ram(std::uint32_t place) const;
  void write_ram(std::uint32_t place, std::uint8_t value);

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] std::uint8_t read_data(std::uint32_t address) const;
  [[nodiscard]] unsigned word(unsigned number) const { return numbers_[number] | numbers_[number + 1U] << 8; }
  [[nodiscard]] std::uint32_t three(unsigned number) const {
    return word(number) | static_cast<std::uint32_t>(numbers_[number + 2U]) << 16;
  }
  [[nodiscard]] std::uint32_t four(unsigned number) const {
    return word(number) | static_cast<std::uint32_t>(word(number + 2)) << 16;
  }
  void put(unsigned number, unsigned bytes, std::uint32_t value);

  // ---- characters ----
  void find_entry();
  void begin_unpacking();
  void unpack();
  std::uint8_t read_unpacked();

  // ---- the data's port ----
  [[nodiscard]] std::uint32_t adjustment() const;
  void fill_port();
  void step_port();
  void adjust_port(unsigned when);

  void multiply();
  void divide();

  std::span<const std::uint8_t> program_;
  std::span<const std::uint8_t> data_;
  std::span<std::uint8_t> ram_;
  std::array<std::uint8_t, 0x40> numbers_{}; // the registers

  int unpacking_left_ = 0; // clocks
  int product_left_ = 0;
  int quotient_left_ = 0;

  std::uint8_t mode_ = 0;
  std::uint32_t from_ = 0;
  Spc7110Unpacker unpacker_;
  std::array<std::uint8_t, 32> character_{};
  std::uint8_t offset_ = 0;
};

} // namespace vitrine::devices
