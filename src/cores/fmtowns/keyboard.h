// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright 2020 Soji Yamakawa (CaptainYS, http://www.ysflight.com)
// Derived from: Tsugaru @ 778cfd6898
//               src/towns/keyboard/keyboard.cpp and src/towns/townsdef/townsdef.h (the key codes and the
// answers to commands)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::fmtowns {

// The JIS keyboard and its port (600h to 604h). A key pressed or released is two bytes: what happened with the shift
// keys' state, then which key. They come one at a time at 9,600 baud, each waiting for the last to be read.
class Keyboard final : public emu::OnScreenKeyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void reset();
  void update(const emu::InputFrame& input, std::int64_t time);
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  [[nodiscard]] bool interrupt() const { return arrived_ && interrupt_enabled_; }

  [[nodiscard]] std::uint8_t read(int port, std::int64_t time);
  void write(int port, std::uint8_t value, std::int64_t time);

  void sync_state(emu::StateArchive& archive);

  static std::map<std::string, std::string> bindings();
  std::vector<emu::KeyboardRow> keyboard_layout() const override;
  emu::KeyboardStyle keyboard_style() const override { return {"fmtowns"}; }

private:
  static constexpr std::uint32_t kQueueSize = 128;

  void push(int first, int second, std::int64_t time);
  void identify(bool whole, std::int64_t time);

  std::array<std::size_t, 128> buttons_{}; // one more than each code's button, or 0
  std::array<bool, 128> down_{};
  std::array<std::uint8_t, kQueueSize> queue_{};
  std::uint32_t queue_head_ = 0;
  std::uint32_t queue_count_ = 0;
  std::uint8_t data_ = 0xFF;
  bool arrived_ = false; // data_ is waiting to be read
  bool interrupt_enabled_ = false;
  std::uint8_t command_ = 0;
  std::int64_t next_event_ = INT64_MAX;
};

} // namespace vitrine::cores::fmtowns
