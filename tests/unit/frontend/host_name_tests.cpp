// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/input/analogue.h"
#include "host/input/binding.h"

#include <SDL3/SDL_keyboard.h>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

// Every name the frontend can give a key or a button (frontend/host_input_sdl.cpp).
std::set<std::string> host_names() {
  std::set<std::string> names{"Shift",      "Ctrl",         "Alt",         "Gui",     "Mouse Left",
                              "Mouse Right", "Mouse Middle", "Mouse X1", "Mouse X2"};
  for (int code = 0; code < SDL_SCANCODE_COUNT; ++code) {
    std::string name = SDL_GetScancodeName(static_cast<SDL_Scancode>(code));
    for (auto at = name.find('+'); at != std::string::npos; at = name.find('+', at)) name.replace(at, 1, "Plus");
    if (name == "Keypad ,") name = "Keypad Comma";
    if (!name.empty()) names.insert(name);
  }
  for (int pad = 1; pad <= 8; ++pad) {
    for (const char* control :
         {"A", "B", "X", "Y", "Back", "Guide", "Start", "LStick", "RStick", "LB", "RB", "LT", "RT", "Up", "Down",
          "Left", "Right", "LStickUp", "LStickDown", "LStickLeft", "LStickRight", "RStickUp", "RStickDown",
          "RStickLeft", "RStickRight", "LStickX", "LStickY", "RStickX", "RStickY", "DPadX", "DPadY"}) {
      names.insert("Pad" + std::to_string(pad) + " " + control);
    }
  }
  return names;
}

// The names of a stick's bindings, which are pairs of keys and the pads' axes.
std::set<std::string> axis_names(std::set<std::string> names) {
  for (int pad = 1; pad <= 8; ++pad) {
    for (const char* axis : {"LStickX", "LStickY", "RStickX", "RStickY", "DPadX", "DPadY"}) {
      names.insert("Pad" + std::to_string(pad) + " " + axis);
    }
  }
  return names;
}

bool all_known(const std::vector<std::string>& names, const std::set<std::string>& known) {
  return !names.empty() && std::ranges::all_of(names, [&](const std::string& name) { return known.contains(name); });
}

} // namespace

TEST_CASE("Every machine's default controls name keys and buttons that exist", "[input][allcores]") {
  const auto known = host_names();
  const auto axes = axis_names(known);
  for (const auto* factory : cores::all_cores()) {
    for (const auto& [control, text] : factory->default_bindings()) {
      INFO(factory->info().id << ": " << control << " is on \"" << text << '"');
      CHECK((all_known(host::Binding::parse(text).names(), known) ||
             all_known(host::AxisBinding::parse(text).names(), axes)));
    }
  }
}
