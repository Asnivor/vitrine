// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/mcs48/mcs48.h"
#include "emu/core.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::lisa {

// The Lisa's keyboard (Key Tronic's A6MB101), run by its own 8049 and ROM. One line joins it to the computer: both
// ends pull it low, the computer for 20 us of every millisecond, and the keyboard answers with a byte if it has one.
class Keyboard final : public emu::OnScreenKeyboard {
public:
  // The keyboard's three switches and a jumper, which tell the computer whose layout it has.
  static constexpr std::uint8_t kUnitedStates = 0xbf;

  Keyboard(int clock, emu::ControllerDefinition& controller, const emu::CoreCreateParams& params);

  void power_on(std::uint64_t now);
  void update(const emu::InputFrame& input);
  // Runs it up to a time on the machine's clock, with the line as the computer has held it since the last.
  void run_to(std::uint64_t now);
  void set_computer_low(bool low);
  [[nodiscard]] bool line_low() const { return computer_low_ || keyboard_low_; }

  [[nodiscard]] static std::map<std::string, std::string> bindings();
  [[nodiscard]] std::vector<emu::KeyboardRow> keyboard_layout() const override;
  [[nodiscard]] emu::KeyboardStyle keyboard_style() const override { return {"lisa"}; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kColumns = 16;  // twelve have keys

  struct Link {
    Keyboard* board;
    std::uint8_t port_in(int port) { return board->port_in(port); }
    void port_out(int port, std::uint8_t value) { board->port_out(port, value); }
    std::uint8_t bus_in() { return 0xff; }
    void bus_out(std::uint8_t) {}
    bool t0() { return true; }
    bool t1() { return true; }
    bool irq() { return board->line_low(); }
    bool irq_sampled() { return board->line_was_low(); }
  };

  // The line at the start of the cycle before.
  [[nodiscard]] bool line_was_low() const;
  [[nodiscard]] std::uint8_t port_in(int port) const;
  void port_out(int port, std::uint8_t value);

  std::uint64_t clock_;
  std::vector<std::uint8_t> rom_;
  devices::Mcs48<Link> cpu_;
  std::vector<std::size_t> buttons_;               // in the key table's order
  std::array<std::uint8_t, kColumns> matrix_{};    // a pressed key is a set bit

  std::uint64_t start_ = 0;   // when the power came on
  std::uint64_t cycles_ = 0;  // machine cycles since then
  int low_cycles_ = 0;        // how long the line has been low
  bool held_ = false;         // in reset
  std::uint8_t column_ = 0;
  bool keyboard_low_ = false;
  bool next_keyboard_low_ = false;  // as the instruction running will leave it when it ends
  bool computer_low_ = false;
  std::uint64_t reached_ = 0;           // the cycle that it was last run up to
  std::uint64_t computer_changed_ = 0;  // and that of the computer's last change of the line
};

} // namespace vitrine::cores::lisa
