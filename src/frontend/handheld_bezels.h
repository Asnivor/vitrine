// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "frontend/bezel.h"

#include <span>
#include <string_view>

namespace vitrine::frontend {

// The cases of the LCD games, each round its own screen: a dozen shapes that the makers used again and again, in each
// game's colours (docs/research/bezels-and-overlays.md says what they were measured from). The pictures printed on
// them aren't drawn. Null for a game whose case nobody here has seen.
[[nodiscard]] const BezelModel* handheld_bezel(std::string_view game);

// All of them, for the tests.
[[nodiscard]] std::span<const BezelModel> handheld_bezels();

} // namespace vitrine::frontend
