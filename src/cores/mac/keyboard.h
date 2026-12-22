// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/mcs48/mcs48.h"
#include "devices/io/adb/adb_device.h"
#include "emu/core.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::mac {

// The keyboards of the Macintoshes before the Desktop Bus, each run by its own microcontroller and ROM: the M0110 (an
// Intel 8021) and the Macintosh Plus's M0110A (an 8048, with a keypad and arrows). Two wires join one to the VIA: a
// clock that the keyboard always drives, and a data line that either side pulls low. The Macintosh SE's M0116 is on the
// Desktop Bus instead: here it is only its keys, which the machine passes to the bus's keyboard.
class Keyboard final : public emu::OnScreenKeyboard {
public:
  enum class Model : std::uint8_t { kM0110, kM0110A, kM0116 };

  Keyboard(Model model, emu::ControllerDefinition& controller, const emu::CoreCreateParams& params);

  void power_on();
  void update(const emu::InputFrame& input);
  // Runs it for so many clocks of the machine's `frequency`, with the data line as the computer drives it.
  void advance(int clocks, int frequency, bool data);
  [[nodiscard]] bool clock_line() const { return clock_out_; }
  [[nodiscard]] bool data_line() const { return data_out_; }

  // The keys held, by their codes on the Desktop Bus (the M0116's).
  [[nodiscard]] const devices::AdbKeyboard::Keys& bus_keys() const { return bus_keys_; }

  [[nodiscard]] static std::map<std::string, std::string> bindings();
  [[nodiscard]] std::vector<emu::KeyboardRow> keyboard_layout() const override;
  [[nodiscard]] emu::KeyboardStyle keyboard_style() const override {
    return {model_ == Model::kM0116 ? "mac-m0116" : model_ == Model::kM0110A ? "mac-m0110a" : "mac-m0110"};
  }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kRows = 10;

  // The microcontroller's wiring. The 8021's port 0 reaches it as the bus.
  struct Link {
    Keyboard* board;
    std::uint8_t port_in(int port) { return board->port_in(port); }
    void port_out(int port, std::uint8_t value) { board->port_out(port, value); }
    std::uint8_t bus_in() { return board->columns(); }
    void bus_out(std::uint8_t value) { board->bus_out(value); }
    bool t0() { return true; }
    bool t1() { return board->model_ == Model::kM0110A || !board->option_; }
    bool irq() { return false; }
  };

  std::uint8_t port_in(int port) const;
  void port_out(int port, std::uint8_t value);
  void bus_out(std::uint8_t value);
  [[nodiscard]] std::uint8_t columns() const;
  void reset_controller();

  Model model_;
  std::vector<std::uint8_t> rom_;
  devices::Mcs48<Link> cpu_;
  std::vector<std::size_t> buttons_;       // in the key table's order
  std::array<std::uint8_t, kRows> matrix_{};  // a pressed key is a set bit
  devices::AdbKeyboard::Keys bus_keys_{};     // this frame's; not state
  bool shift_ = false;
  bool caps_ = false;
  bool option_ = false;
  bool command_ = false;

  std::int64_t phase_ = 0;
  int watchdog_ = 0;   // the M0110's: machine cycles since the ROM last kicked it
  std::uint8_t port0_ = 0xff;
  std::uint8_t port1_ = 0xff;
  std::uint8_t port2_ = 0xff;
  bool clock_out_ = true;
  bool data_out_ = true;
  bool data_in_ = true;
};

} // namespace vitrine::cores::mac
