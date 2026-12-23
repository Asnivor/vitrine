// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

struct SDL_Window;

namespace vitrine::frontend {

// The system's title bar and border in Vitrine's colours (docs/backlog.md item 10): on Windows 11, a
// dark caption the menu bar's colour with light text and the menu bar's edge as the border, through
// DWM; Windows 10 takes the dark mode alone, and other systems keep their desktop's theme.
void style_window_chrome(SDL_Window* window);

} // namespace vitrine::frontend
