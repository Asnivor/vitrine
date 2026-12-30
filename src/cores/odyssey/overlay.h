// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace vitrine::cores::odyssey {

void draw_overlay(std::string_view game, std::span<std::uint32_t> film, int width, int height);

} // namespace vitrine::cores::odyssey
