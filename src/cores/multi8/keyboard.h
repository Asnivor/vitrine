// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vitrine::cores::multi8 {

[[nodiscard]] std::vector<MatrixRow> keyboard_rows();

// The keyboard has a microcontroller of its own, whose program isn't dumped: it sends characters, not contacts. This
// does what its two ports show of it.
class Keyboard {
public:
  explicit Keyboard(const MatrixKeyboard& keys);

  void reset();
  // Looks at the keys, once a frame.
  void scan();

  [[nodiscard]] std::uint8_t read_status();
  [[nodiscard]] std::uint8_t read_code();

  [[nodiscard]] std::vector<std::string> lit_keys() const;
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kKeyCount = 82;
  static constexpr std::int32_t kNoKey = -1;

  // What the ROM waits for after power-on: the status 1, a code of 3, and the status 1 and then 0.
  enum class Greeting : std::uint8_t { Code, FirstStatus, SecondStatus, Done };

  [[nodiscard]] std::uint8_t code_of(std::size_t key, bool shifted) const;
  static void toggle(bool down, bool& held, bool& lock);

  const MatrixKeyboard& keys_;
  std::array<std::size_t, kKeyCount> indices_{};
  std::size_t shift_ = 0;
  std::size_t control_ = 0;
  std::size_t caps_ = 0;
  std::size_t graph_ = 0;
  std::size_t kana_ = 0;

  Greeting greeting_ = Greeting::Code;
  std::array<bool, kKeyCount> held_{};
  std::int32_t latest_ = kNoKey; // the key whose code it sends
  std::uint8_t code_ = 0;
  bool new_key_ = false;
  bool shifted_ = false;
  bool caps_lock_ = false;
  bool graph_lock_ = false;
  bool kana_lock_ = false;
  bool caps_held_ = false;
  bool graph_held_ = false;
  bool kana_held_ = false;
};

} // namespace vitrine::cores::multi8
