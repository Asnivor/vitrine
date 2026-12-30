// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/advantage/keyboard.h"
#include "emu/state_archive.h"

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores::advantage {

// The Advantage's second processor, an 8035: it scans the keyboard, keeps the codes, turns the drives' motors on and
// off and says which sector is under the heads. Its program was never dumped, so that this does what the Technical
// Manual says of it (sections 3.4, 3.5, 3.7 and 4.1.4) in our own way.
class AuxProcessor {
public:
  using Keys = std::bitset<kKeys>;

  void power_on();
  // The I/O reset bit of the control register: it stands still while that is 0.
  void hold(bool held);
  // The control register's low three bits. A command is carried out when they change.
  void command(int value, std::int64_t now);
  void run_to(std::int64_t now);
  void set_keys(const Keys& keys, std::int64_t now);

  // Status register 2; `sector` is the one passing.
  [[nodiscard]] std::uint8_t status(int sector) const;
  [[nodiscard]] bool interrupts() const { return interrupt_flag_ && waiting_ > 0; }
  [[nodiscard]] bool motors() const { return motors_; }
  // Cmnd, both Shift keys and Delete, while the program allows it.
  [[nodiscard]] bool take_reset();
  [[nodiscard]] bool all_caps() const { return all_caps_; }
  [[nodiscard]] bool cursor_lock() const { return cursor_lock_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kBuffer = 7;

  void carry_out(std::int64_t now);
  void press(int key, std::int64_t now);
  void store(std::uint8_t code);
  [[nodiscard]] std::uint8_t first() const { return waiting_ > 0 ? buffer_[0] : std::uint8_t{0}; }

  Keys keys_;
  std::array<std::uint8_t, kBuffer> buffer_{};
  int waiting_ = 0;
  bool overrun_ = false;
  int last_key_ = 0; // the one that would repeat, or none
  std::int64_t repeats_at_ = 0;
  bool repeating_ = false;

  bool held_ = false;
  int wanted_ = 0;      // the command in the register
  int carried_out_ = 0; // the last one done
  int before_ = 0;      // the one before that
  std::int64_t due_ = 0;
  bool acknowledge_ = false;
  std::uint8_t nibble_ = 0;
  bool motors_ = false;
  std::int64_t motors_until_ = 0;

  bool interrupt_flag_ = false;
  bool reset_allowed_ = true;
  bool reset_pressed_ = false;
  bool cursor_lock_ = false;
  bool all_caps_ = false;
};

} // namespace vitrine::cores::advantage
