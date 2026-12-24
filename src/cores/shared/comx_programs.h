// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/program/comx/comx_program.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>

namespace vitrine::cores {

// The program slot of the COMX-35, the Pecoms and the TMC-600: a .comx, .pecom or .tmc600 file, put into memory with
// BASIC's pointers to it as if BASIC had loaded it. BASIC clears both as it starts, so the program waits until its
// pointers stand and a moment more, and goes in again after each power-on.
class ComxPrograms {
public:
  // `memory_end` is one past the machine's last byte of RAM.
  ComxPrograms(const devices::ComxFormat& format, std::size_t memory_end) : format_(format), memory_end_(memory_end) {}

  // Throws std::runtime_error for a file that can't be read or doesn't fit.
  void check(std::span<const std::uint8_t> image) const {
    for (const devices::CosmacBlock& block : devices::read_comx_program(image, format_).blocks) {
      if (block.address + block.data.size() > memory_end_) {
        throw std::runtime_error("The program needs more memory than the machine has.");
      }
    }
  }
  // Takes a file that check() passed; an empty image takes the program out. `restored` when a savestate did it, whose
  // memory has the program already.
  void insert(std::span<const std::uint8_t> image, bool restored) {
    program_ = image.empty() ? devices::ComxProgram{} : devices::read_comx_program(image, format_);
    if (!restored) {
      wait_again();
    }
  }
  void power_on() { wait_again(); }

  // At a frame's end. `peek` and `poke` reach the CPU's memory.
  template <class Peek, class Poke>
  void end_frame(const Peek& peek, const Poke& poke) {
    if (!waiting_) {
      return;
    }
    settled_ = basic_ready(peek) ? settled_ + 1 : 0;
    if (settled_ < kSettleFrames) {
      return;
    }
    waiting_ = false;
    for (const devices::CosmacBlock& block : program_.blocks) {
      for (std::size_t index = 0; index < block.data.size(); ++index) {
        poke(static_cast<std::uint16_t>(block.address + index), block.data[index]);
      }
    }
  }
  [[nodiscard]] bool waiting() const { return waiting_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("comx_programs", 1, [&] {
      archive.sync("waiting", waiting_);
      archive.sync("settled", settled_);
    });
  }

private:
  static constexpr int kSettleFrames = 40;

  void wait_again() {
    waiting_ = !program_.blocks.empty();
    settled_ = 0;
  }

  // The first and last of BASIC's pointers stand after the program's start.
  template <class Peek>
  [[nodiscard]] bool basic_ready(const Peek& peek) const {
    const auto word = [&](int offset) {
      const auto address = static_cast<std::uint16_t>(format_.variables + offset);
      return (peek(address) << 8) | peek(static_cast<std::uint16_t>(address + 1));
    };
    constexpr int kProgramEnd = 0x81;
    constexpr int kDataEnd = 0x99;
    return word(kProgramEnd) > format_.program && word(kDataEnd) > format_.program;
  }

  const devices::ComxFormat& format_;
  std::size_t memory_end_;
  devices::ComxProgram program_;
  bool waiting_ = false;
  int settled_ = 0; // frames that BASIC has been up
};

} // namespace vitrine::cores
