// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/ncr/dmv.cpp, dmv_keyb.cpp (BSD-3-Clause, copyright-holders Sandro Ronco): the key
//               matrix and how the two 8741s' pins are wired

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "devices/cpu/mcs48/mcs48.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores::dmv {

// The keyboard as it looks and as it is wired: line 0 to 12 of the matrix, a key closing one of eight contacts.
[[nodiscard]] const std::vector<MatrixRow>& keyboard_rows();

// The Decision Mate V's keyboard and the chip on the main board that listens to it: two Intel 8741s at 6 MHz, each
// with its own program, joined by one wire that both pull low. The main board's raises "poll", which interrupts the
// keyboard's, and that one answers a bit at a time. The Z80 reads the main board's 8741 at ports 40 and 41 as any
// UPI-41: a status and a byte. The same chip has the loudspeaker on a pin.
//
// Time is the Z80's cycles: a machine cycle of an 8741 at 6 MHz is ten of them. The two run in step.
class Keyboard {
public:
  static constexpr std::size_t kRomSize = 0x400;
  static constexpr std::size_t kLines = 16;
  static constexpr std::size_t kSwitchLine = 15; // the language's switches, read as a line of keys

  // What the loudspeaker's pin does, with the time it does it.
  using SpeakerListener = void (*)(void* context, bool level, std::int64_t time);

  Keyboard(std::vector<std::uint8_t> controller_rom, std::vector<std::uint8_t> keyboard_rom);

  void set_speaker_listener(SpeakerListener listener, void* context) {
    speaker_listener_ = listener;
    speaker_context_ = context;
  }

  // Both chips' reset; `time` is now.
  void reset(std::int64_t time);
  void set_line(std::size_t line, std::uint8_t contacts) { matrix_[line] = contacts; }
  void run_to(std::int64_t time);

  // The Z80's side, after run_to(): `command` is the address line (port 41).
  [[nodiscard]] std::uint8_t read(bool command) { return controller_.host_read(command); }
  void write(bool command, std::uint8_t value) { controller_.host_write(command, value); }

  // P2's bit 4, the keyboard's interrupt for a 16-bit processor with an interrupt controller.
  [[nodiscard]] bool interrupt() const { return (controller_port2_ & 0x10) != 0; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::int64_t kCyclesPerMachineCycle = 10;

  // The main board's chip. P1 bit 0 hears the wire, bit 1 is "poll"; P2 bit 0 is the loudspeaker.
  struct ControllerWiring {
    Keyboard* keyboard;
    std::uint8_t port_in(int port) { return port == 1 ? keyboard->controller_port1_pins() : std::uint8_t{0xFF}; }
    void port_out(int port, std::uint8_t value) { keyboard->controller_port_out(port, value); }
    std::uint8_t bus_in() { return 0xFF; }
    void bus_out(std::uint8_t /*value*/) {}
    bool t0() { return false; }
    bool t1() { return false; }
    bool irq() { return false; }
  };
  // The keyboard's own. P1 reads the line of keys that P2's low four bits choose; P2 bit 7 is the wire.
  struct KeysWiring {
    Keyboard* keyboard;
    std::uint8_t port_in(int port) {
      return port == 1 ? keyboard->matrix_[keyboard->line_] : keyboard->keys_port2_pins();
    }
    void port_out(int port, std::uint8_t value) {
      if (port == 2) {
        keyboard->line_ = static_cast<std::uint8_t>(value & 0x0F);
        keyboard->data_ = (value & 0x80) != 0;
      }
    }
    std::uint8_t bus_in() { return 0xFF; }
    void bus_out(std::uint8_t /*value*/) {}
    bool t0() { return false; }
    bool t1() { return false; }
    bool irq() { return false; }
  };

  [[nodiscard]] std::uint8_t controller_port1_pins() const;
  [[nodiscard]] std::uint8_t keys_port2_pins() const;
  void controller_port_out(int port, std::uint8_t value);

  std::vector<std::uint8_t> controller_rom_;
  std::vector<std::uint8_t> keyboard_rom_;
  std::array<std::uint8_t, kLines> matrix_{};

  std::int64_t controller_time_ = 0;
  std::int64_t keys_time_ = 0;
  bool poll_ = false;     // the main board's P1 bit 1
  bool keys_poll_ = true; // the same wire as the keyboard has it: low while it is polled
  bool data_ = true;      // the keyboard's P2 bit 7
  std::uint8_t line_ = 0; // of the matrix
  std::uint8_t controller_port2_ = 0xFF;
  bool started_ = false; // false while reset() runs, when the chips aren't both there yet

  SpeakerListener speaker_listener_ = nullptr;
  void* speaker_context_ = nullptr;

  devices::Mcs48<ControllerWiring> controller_;
  devices::Mcs48<KeysWiring> keys_;
};

} // namespace vitrine::cores::dmv
