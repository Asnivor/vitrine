// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::galaksija {

// The Galaksija's keyboard: a 56-entry keyboard scanner, memory-mapped at &2000-&2037 (mirrored
// through &27FF). Reading an address returns &FE when the key wired to that contact is down and
// &FF when it is up. Contact 0 is the cassette input, not a key; contacts 54 and 55 are unused.
// The contacts follow MAME's galaxy.cpp matrix (the machine's wiring), named for the legends on
// the key caps.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);
  void sample(const emu::InputFrame& input);
  // Contact 1..55 (0 is handled by the cassette input), true when the key is down.
  [[nodiscard]] bool pressed(int contact) const { return contact > 0 && contact < 56 && keys_[contact]; }
  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const;
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  std::array<bool, 64> keys_{};
  std::array<int, 64> buttons_{};
};

} // namespace vitrine::cores::galaksija
