// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

// The pieces the on-screen keyboards of the CP/M machines are laid out with.
namespace vitrine::cores::cpm {

inline emu::KeyCap key(const char* control, const char* label, const char* alt = "", float width = 1.0f) {
  emu::KeyCap cap;
  cap.control = control;
  cap.label = label;
  cap.alt = alt;
  cap.width = width;
  return cap;
}

inline emu::KeyCap gap(float width) {
  emu::KeyCap cap;
  cap.width = width;
  return cap;
}

// A key in the keyboard's second colour.
inline emu::KeyCap grey(const char* control, const char* label, float width = 1.0f, const char* alt = "") {
  auto cap = key(control, label, alt, width);
  cap.modifier = true;
  return cap;
}

// SHIFT or CTRL: it stays down until another key has been pressed.
inline emu::KeyCap shift(const char* control, const char* label, float width) {
  auto cap = grey(control, label, width);
  cap.sticky = true;
  return cap;
}

inline constexpr const char* kArrowLeft = "\xE2\x86\x90";
inline constexpr const char* kArrowUp = "\xE2\x86\x91";
inline constexpr const char* kArrowRight = "\xE2\x86\x92";
inline constexpr const char* kArrowDown = "\xE2\x86\x93";

} // namespace vitrine::cores::cpm
