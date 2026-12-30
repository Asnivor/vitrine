// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include "cores/psx/ports.h"
#include "emu/controller.h"
#include "emu/settings.h"

#include <map>
#include <string>

namespace vitrine::cores::psx {

class Controls {
public:
  static void settings(emu::SettingsSchema& schema);
  static std::map<std::string, std::string> bindings();
  void connect(Ports& ports, emu::ControllerDefinition& definition, const emu::SettingsValues& settings, bool dualshock);
  void sample(Ports& ports, const emu::InputFrame& input, bool pal) const;

private:
  struct Player {
    std::array<std::size_t, 17> buttons{};
    std::array<std::size_t, 4> axes{};
    std::array<std::size_t, 2> pointer{};
    std::array<std::size_t, 3> extra{};
  };
  std::array<Player, 8> players_{};
};

} // namespace vitrine::cores::psx
