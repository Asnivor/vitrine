// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "emu/settings.h"
#include "frontend/bezel.h"
#include "frontend/presenter.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::frontend {

// The TV or monitor a machine is plugged into, by its settings (null: none is drawn for it).
[[nodiscard]] const BezelModel* machine_monitor(std::string_view core, const emu::SettingsValues& sync,
                                                const emu::SettingsValues& settings);

// Whether its own screen is flat: liquid crystals, LEDs or lamps, on which nothing of a tube's look belongs.
struct Screen {
  bool flat = false; // no tube
  emu::LcdDots dots = emu::LcdDots::None;
  bool operator==(const Screen&) const = default;
};
[[nodiscard]] Screen machine_screen(const emu::CoreFactory& factory, const emu::SettingsValues& sync);

// The tube to draw the picture on; the monitor's phosphor mask only where it is wanted.
[[nodiscard]] BezelTube screen_tube(const BezelModel* monitor, const Screen& screen, bool mask);

// The view settings' words.
[[nodiscard]] BezelFit bezel_fit(std::string_view name);
[[nodiscard]] Presenter::Style picture_style(std::string_view name);

// A piece of the lettering on a case, in pixels (its classes are ui/bezel.rcss's).
struct BezelText {
  std::string text;
  float left = 0, top = 0;
  float width = 0;  // 0: as wide as the text
  float font_px = 0;
  std::uint32_t color = 0;
  std::string style;
};
[[nodiscard]] std::vector<BezelText> bezel_lettering(const BezelModel& model, const BezelLayout& layout);
[[nodiscard]] std::string bezel_text_color(std::uint32_t color);

} // namespace vitrine::frontend
