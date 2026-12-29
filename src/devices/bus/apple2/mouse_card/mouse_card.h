// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0 src/devices/bus/a2bus/mouse.cpp (how the card's chips are connected), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/cpu/m68705p3/m68705p3.h"
#include "devices/io/mc6821/mc6821.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

// Apple's mouse card for the Apple II's slots: a 68705P3 that counts the mouse's steps and interrupts once a frame, a
// 6821 between it and the bus, and firmware in eight pages. See README.md.
class MouseCard {
public:
  static constexpr std::size_t kRomSize = 0x800;

  // `rom`: the slot's firmware. `program`: the microcontroller's.
  MouseCard(std::vector<std::uint8_t> rom, std::vector<std::uint8_t> program);
  MouseCard(const MouseCard&) = delete;
  MouseCard& operator=(const MouseCard&) = delete;

  void power_on();
  void reset();

  // One cycle of the bus.
  void tick() {
    if (++step_wait_ >= kStepCycles) {
      step_wait_ = 0;
      step_mouse();
    }
    ++time_;
    while (time_ > 0) {
      mcu_.step();
    }
  }
  [[nodiscard]] bool irq() const { return irq_; }

  void move(int dx, int dy) {
    left_x_ += dx;
    left_y_ += dy;
  }
  void set_button(bool down) { button_ = down; }

  // The slot's page, and its ports.
  [[nodiscard]] std::uint8_t rom(std::uint8_t offset) const;
  [[nodiscard]] std::uint8_t peek_port(unsigned port) const { return pia_.read(static_cast<int>(port & 3)); }
  [[nodiscard]] std::uint8_t read_port(unsigned port);
  void write_port(unsigned port, std::uint8_t value);
  // What a read of $CFFF gave, on whichever card's behalf.
  void see_strobe(std::uint8_t value) {
    sync_ = (value & 1) != 0;
    put_pins();
  }

  void sync_state(emu::StateArchive& ar);

  // ---- the microcontroller's ----
  void mcu_cycles(int count) { time_ -= count * kBusCyclesPerMcu; }
  [[nodiscard]] std::uint8_t mcu_port_in(int port) const;
  void mcu_port_out(int port, std::uint8_t value, std::uint8_t direction);

private:
  static constexpr int kBusCyclesPerMcu = 2;
  static constexpr int kStepCycles = 8 * 65; // eight scanlines

  void step_mouse();
  void put_pins();

  std::vector<std::uint8_t> rom_;
  Mc6821 pia_;
  M68705p3<MouseCard> mcu_;
  std::int32_t time_ = 0; // of the bus's, that the microcontroller hasn't used
  std::int32_t step_wait_ = 0;
  std::int32_t left_x_ = 0, left_y_ = 0; // steps still to make
  std::uint8_t mouse_ = 0;               // the lines on port B
  std::uint8_t port_a_ = 0xff, port_c_ = 0;
  bool button_ = false;
  bool sync_ = false;
  bool irq_ = false;
};

} // namespace vitrine::devices
