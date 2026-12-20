// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/archimedes/ioc.h"
#include "emu/core.h"

namespace vitrine::cores::archimedes {

// Archimedes keyboard controller at the byte protocol boundary. A3000 TRM,
// System description pp. 14-18. KART carries mouse reports and key pairs.
class Keyboard final : public emu::OnScreenKeyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);
  void update(const emu::InputFrame& input);
  void advance(Ioc& ioc, unsigned clocks);
  void sync_state(emu::StateArchive& archive);
  std::vector<emu::KeyboardRow> keyboard_layout() const override;
  emu::KeyboardStyle keyboard_style() const override { return {"archimedes"}; }
  std::vector<std::string> lit_keys() const override;
  static std::map<std::string, std::string> bindings();

private:
  static constexpr unsigned kMouse = 0x70;
  std::array<std::size_t, kMouse + 3> buttons_{};
  std::array<std::uint8_t, kMouse + 3> down_{};
  std::array<std::uint8_t, kMouse + 3> reported_{};
  // Keys pressed since their last report: a press that ends before the next scan is still sent, down then up, as
  // the keyboard's own controller queues it (the host may take several frames to acknowledge a byte).
  std::array<std::uint8_t, kMouse + 3> tapped_{};
  std::size_t horizontal_ = 0;
  std::size_t vertical_ = 0;
  int x_ = 0;
  int y_ = 0;
  unsigned leds_ = 0;
  unsigned mode_ = 0;
  unsigned delay_ = 0;
  int pending_ = -1;
  int second_ = -1;
  bool waiting_ = false;
  bool changed_ = false;
  void command(int value);
  void send(int value);
  void scan();
  void mouse();
};

} // namespace vitrine::cores::archimedes
