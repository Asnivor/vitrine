// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/visual/v1050_v.cpp and v1050.cpp (BSD-3-Clause, copyright-holders Curt Coder)

#pragma once

#include "cores/cpm/mono_screen.h"
#include "cores/v1050/handshake.h"
#include "devices/cpu/m6502/m6502.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::cores::v1050 {

// The display's half of the machine: a 6502 with its ROM, 32K of memory in which it draws every character by itself,
// two bits more for each byte of that, and a 6845 that shows it.
class Display {
public:
  static constexpr int kWidth = 640;
  static constexpr int kHeight = 300;
  static constexpr std::int64_t kCharacterHz = 1'920'000; // 15.36 MHz / 8
  static constexpr std::size_t kMemory = 0x8000;

  Display(std::vector<std::uint8_t> rom, cpm::MonoScreen& screen);

  void reset();
  // Up to a time in the CRT controller's characters, of which the 6502 has a clock for every second one.
  void run_to(std::int64_t characters);
  [[nodiscard]] Handshake& handshake() { return handshake_; }

  // The end of a picture's lines, and a sign from the 6502, each given once.
  [[nodiscard]] bool take_frame() { return std::exchange(frame_, false); }
  [[nodiscard]] bool take_call() { return std::exchange(call_, false); }
  [[nodiscard]] bool vertical_sync() const { return position_ < sync_end_; }
  void draw();

  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }
  [[nodiscard]] std::span<const std::uint8_t> registers() const { return registers_; }

  void sync_state(emu::StateArchive& archive);

  // ---- the 6502's bus ----
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);

private:
  struct Link {
    Display* display;
    std::uint8_t read(std::uint16_t address) { return display->read(address); }
    void write(std::uint16_t address, std::uint8_t value) { display->write(address, value); }
  };

  void draw_line(int y);
  [[nodiscard]] int rows_lines() const { return (registers_[9] & 0x1F) + 1; }
  void start_frame();

  std::vector<std::uint8_t> rom_;
  cpm::MonoScreen& screen_;
  Handshake handshake_{0x40, 0x80};
  Link link_{this};
  devices::M6502<Link> cpu_{link_, devices::M6502Variant::Nmos6502};
  std::array<std::uint8_t, kMemory> memory_{};
  std::array<std::uint8_t, kMemory> shades_{}; // two bits of each byte's attributes
  std::array<std::uint8_t, 18> registers_{};
  std::uint8_t register_ = 0;
  std::uint8_t attribute_ = 0;
  bool interrupt_ = false;
  bool frame_ = false;
  bool call_ = false;
  std::int64_t clock_ = 0;    // in characters
  std::int32_t position_ = 0; // in the picture, which starts here with its vertical sync
  std::int32_t sync_end_ = 0;
  std::int32_t length_ = 0;
};

} // namespace vitrine::cores::v1050
