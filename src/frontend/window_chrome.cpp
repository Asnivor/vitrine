// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/window_chrome.h"

#include <SDL3/SDL.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#endif

namespace vitrine::frontend {

void style_window_chrome(SDL_Window* window) {
#ifdef _WIN32
  auto* hwnd = static_cast<HWND>(
      SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
  if (hwnd == nullptr) {
    return;
  }
  // DWM's attributes by number: the SDK names them only from the Windows 11 headers on
  constexpr DWORD kUseImmersiveDarkMode = 20, kBorderColour = 34, kCaptionColour = 35, kTextColour = 36;
  const BOOL dark = TRUE;
  DwmSetWindowAttribute(hwnd, kUseImmersiveDarkMode, &dark, sizeof dark);
  // the menu bar's colours (theme.rcss .menubar): ignored before Windows 11
  const COLORREF caption = RGB(0x0F, 0x14, 0x1E), text = RGB(0xE6, 0xE9, 0xF0), border = RGB(0x28, 0x30, 0x44);
  DwmSetWindowAttribute(hwnd, kCaptionColour, &caption, sizeof caption);
  DwmSetWindowAttribute(hwnd, kTextColour, &text, sizeof text);
  DwmSetWindowAttribute(hwnd, kBorderColour, &border, sizeof border);
#else
  (void)window;
#endif
}

} // namespace vitrine::frontend
