// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Carl
// Derived from: MAME @ db241df3f0
//               src/mame/olivetti/m24.cpp and m24_kbd.cpp (github.com/mamedev/mame): the system ports, how the two
//   microcontrollers are wired, the key matrix and the mouse
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/time.h"
#include "devices/cpu/mcs48/mcs48.h"
#include "devices/cpu/tms7000/tms7000.h"
#include "devices/rtc/mm58174/mm58174.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::ibmpc {

// What the Olivetti M24 has at ports 60h to 7Fh in place of a PC's 8255: a keyboard controller that can be sent
// commands, two blocks of switches and a clock. The controller is a TMS7000 with its own ROM, and at the other end of
// the cable is the keyboard's 8049, with a mouse plugged into it. Both run their programs here.
class M24System {
public:
  struct Config {
    std::uint32_t ram_bytes = 0;
    bool coprocessor = false;
    bool large_drives = false; // of 720 KB
    int drives = 1;
    int year = 1987;
  };

  // `roms` is the controller's and then the keyboard's.
  M24System(emu::ControllerDefinition& controller, const Config& config, std::span<const std::uint8_t> roms);

  void reset(std::int64_t time);
  // The keys that are down, by their scan codes.
  void update(const emu::InputFrame& input, std::span<const bool> keys);
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return now_ + kStep; }
  [[nodiscard]] bool keyboard_interrupt() const { return full_; }

  // Ports 60h, 64h, 66h, 67h and 70h to 7Fh, by the low five bits. Run to the time of the access first.
  std::uint8_t read_port(int port);
  void write_port(int port, std::uint8_t value);
  // Bit 6 of port 61h goes to the controller.
  void set_keyboard_clock(bool high);
  [[nodiscard]] bool coprocessor() const { return config_.coprocessor; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::int64_t kStep = 100 * kMicrosecond;
  static constexpr std::size_t kRomBytes = 0x800;
  static constexpr std::size_t kRows = 16;

  // The controller's wiring: port A is what it reads of the lines, B drives the two of the keyboard's cable.
  struct ControllerLink {
    M24System* system;
    std::uint8_t read(std::uint16_t address) { return system->controller_read(address); }
    void write(std::uint16_t address, std::uint8_t value) { system->controller_write(address, value); }
    std::uint8_t port_in(int port) { return port == 0 ? system->controller_lines() : std::uint8_t{0xFF}; }
    void port_out(int port, std::uint8_t value) {
      if (port == 1) {
        system->drive_cable(value);
      }
    }
    void instruction_start(std::uint16_t, std::uint8_t, bool) {}
    void data_access(std::uint16_t, bool) {}
  };
  // The keyboard's: the bus chooses a key, port 1 has the cable's data line and port 2 the key and the mouse.
  struct KeyboardLink {
    M24System* system;
    std::uint8_t port_in(int port) { return port == 1 ? system->keyboard_port() : system->mouse_port(); }
    void port_out(int port, std::uint8_t value) {
      if (port == 1) {
        system->set_keyboard_port(value);
      }
    }
    std::uint8_t bus_in() { return 0xFF; }
    void bus_out(std::uint8_t value) { system->choose_key(value); }
    bool t0() { return false; }
    bool t1() { return false; }
    bool irq() { return !system->cable_clock_; }
  };

  std::uint8_t controller_read(std::uint16_t address);
  void controller_write(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t controller_lines() const;
  void drive_cable(std::uint8_t value);
  [[nodiscard]] std::uint8_t keyboard_port() const;
  void set_keyboard_port(std::uint8_t value);
  void choose_key(std::uint8_t value);
  std::uint8_t mouse_port();
  void run_keyboard();

  Config config_;
  std::array<std::uint8_t, kRomBytes> controller_rom_{};
  std::array<std::uint8_t, kRomBytes> keyboard_rom_{};
  ControllerLink controller_link_{this};
  devices::Tms7000<ControllerLink> controller_;
  devices::Mcs48<KeyboardLink> keyboard_;
  devices::Mm58174 clock_;
  std::size_t axis_x_;
  std::size_t axis_y_;
  std::array<std::size_t, 3> mouse_buttons_{};

  std::int64_t now_ = 0;
  std::int64_t controller_time_ = 0;
  std::int64_t keyboard_time_ = 0;
  // Between the processor and the controller.
  std::uint8_t to_processor_ = 0;
  std::uint8_t to_controller_ = 0;
  bool full_ = false;    // a code waits for the processor
  bool pending_ = false; // a command waits for the controller
  bool clock_enabled_ = false;
  // The cable, as each end drives it.
  std::uint8_t driven_ = 0; // the controller's port B
  bool cable_clock_ = true;
  bool cable_data_ = true;
  bool keyboard_data_ = true;
  std::int64_t clock_low_since_ = kNever;
  bool keyboard_held_ = false; // in reset
  std::uint8_t keyboard_latch_ = 0;
  bool key_down_ = false;
  std::array<std::uint8_t, kRows> matrix_{};
  // The mouse's two pairs of signals, and how far it has still to go.
  std::uint8_t mouse_lines_ = 0; // the buttons that are up
  int mouse_reads_ = 0;
  int left_x_ = 0;
  int left_y_ = 0;
  std::uint8_t phase_x_ = 0;
  std::uint8_t phase_y_ = 0;
};

} // namespace vitrine::cores::ibmpc
