// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/controller.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::yes {

// The :YES's keyboard, as the BIOS sees it. Its processor's program isn't known, so this does what the BIOS expects: a
// byte for the kind of keyboard after a reset, then a byte for each key that goes down and none for one that comes up;
// a byte with bit 7 set gives the keys that are held with others, and the locks, whenever one of them changes. The
// keyboard keeps the locks and repeats a held key.
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, int clock_hz);

  void power_on();
  // The line from the computer.
  void set_reset(bool active);
  // The keys, once a frame.
  void sample(const emu::InputFrame& input, std::int64_t now);
  void run_to(std::int64_t now);
  [[nodiscard]] std::int64_t next_event() const;

  // A byte waits in the computer's latch.
  [[nodiscard]] bool full() const { return full_; }
  [[nodiscard]] std::uint8_t read();

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kLines = 8; // sixteen scan codes each
  static constexpr std::size_t kQueue = 16;

  void send(std::uint8_t value);
  [[nodiscard]] std::uint8_t modifiers() const;

  MatrixKeyboard matrix_;
  std::int64_t byte_clocks_;
  std::int64_t delay_clocks_;  // before a held key repeats
  std::int64_t repeat_clocks_; // from one to the next
  std::array<std::uint16_t, kLines> down_{};
  std::uint8_t held_ = 0; // shift, control and alternate
  std::uint8_t locks_ = 0;
  std::uint8_t lock_keys_ = 0;
  std::uint8_t told_ = 0; // the last byte about them
  std::uint8_t repeating_ = 0;
  std::int64_t repeat_at_ = 0;

  std::array<std::uint8_t, kQueue> queue_{};
  std::uint8_t queued_ = 0;
  std::int64_t free_at_ = 0; // when the line may carry another byte
  bool in_reset_ = false;
  bool full_ = false;
  std::uint8_t latch_ = 0;
};

} // namespace vitrine::cores::yes
