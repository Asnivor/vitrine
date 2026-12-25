// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::m100 {

// How the keys are wired and marked: Tandy's three machines are alike, and each of the others differs.
enum class Layout : std::uint8_t { Tandy, M10, Pc8201a, Pc8201 };

// Olivetti's four keyboards, as the M10's ROM numbers them.
enum class National : std::uint8_t { Qwerty, Qwertz, Qzerty, Azerty };
[[nodiscard]] National national_of(std::string_view name);

// The on-screen keyboard's look.
[[nodiscard]] const char* keyboard_style(Layout layout);

// The keys of these machines, on nine lines of eight. CAPS LOCK, and NUM or the PC-8201's kana key, stay down until
// they are pressed again. The M10's keys are named by the QWERTY keyboard's places whatever is printed on them.
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, Layout layout, National national);

  void sample(const emu::InputFrame& input);
  void release_locks();

  // The levels read back with some of the lines pulled low: a clear bit in `lines` for each, and in the result for each
  // key down on it.
  [[nodiscard]] std::uint8_t read(unsigned lines) const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  // Those of every layout, for the settings.
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  struct Lock {
    std::size_t key = 0;
    std::uint8_t contact = 0; // on the last line; 0: this keyboard has no such key
    bool held = false;
    bool down = false;
  };

  MatrixKeyboard keys_;
  Lock caps_;
  Lock num_; // or kana
};

} // namespace vitrine::cores::m100
