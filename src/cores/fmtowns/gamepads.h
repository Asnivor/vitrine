// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright 2020 Soji Yamakawa (CaptainYS, http://www.ysflight.com)
// Derived from: Tsugaru @ 778cfd6898 src/towns/gameport/gameport.cpp (how the pads and the mouse answer)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::fmtowns {

// The two ports for pads and mice (4D0h, 4D2h and 4D6h). Fujitsu's pads have two buttons, SELECT and RUN, which close the
// opposed directions; the Marty's has a ZOOM button too.
class Gamepads {
public:
  enum class Kind : std::uint8_t { None, Pad, MartyPad, SixButton, Mouse };
  [[nodiscard]] static Kind kind_from(std::string_view name);

  Gamepads(emu::ControllerDefinition& controller, Kind first, Kind second);

  void reset();
  void update(const emu::InputFrame& input);
  [[nodiscard]] std::uint8_t read(int port, std::int64_t time);
  void write(std::uint8_t value);

  void sync_state(emu::StateArchive& archive);

  static std::map<std::string, std::string> bindings();

private:
  static constexpr std::size_t kButtons = 13;
  static constexpr std::size_t kNone = SIZE_MAX;

  struct Port {
    Kind kind = Kind::None;
    std::array<std::size_t, kButtons> controls{};
    std::uint16_t pressed = 0;
    bool common = false;
    std::uint8_t triggers = 3; // the two outputs that share the buttons' lines
    // The mouse: how far it has moved since it was last asked, and the reading under way.
    int x = 0;
    int y = 0;
    int sent_x = 0;
    int sent_y = 0;
    std::uint8_t nibble = 0;
    std::int64_t last_read = 0;
  };

  std::uint8_t read_mouse(Port& port, std::int64_t time);

  std::array<Port, 2> ports_;
  std::array<std::size_t, 2> mouse_buttons_{kNone, kNone};
  std::array<std::size_t, 2> mouse_axes_{kNone, kNone};
};

} // namespace vitrine::cores::fmtowns
