// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/host_input_sdl.h"

#include <algorithm>
#include <array>
#include <string_view>
#include <utility>

namespace vitrine::frontend {

namespace {

constexpr float kAxisThreshold = 0.5f;

constexpr std::array<std::pair<SDL_GamepadButton, std::string_view>, 15> kPadButtons = {{
    {SDL_GAMEPAD_BUTTON_SOUTH, "A"},
    {SDL_GAMEPAD_BUTTON_EAST, "B"},
    {SDL_GAMEPAD_BUTTON_WEST, "X"},
    {SDL_GAMEPAD_BUTTON_NORTH, "Y"},
    {SDL_GAMEPAD_BUTTON_BACK, "Back"},
    {SDL_GAMEPAD_BUTTON_GUIDE, "Guide"},
    {SDL_GAMEPAD_BUTTON_START, "Start"},
    {SDL_GAMEPAD_BUTTON_LEFT_STICK, "LStick"},
    {SDL_GAMEPAD_BUTTON_RIGHT_STICK, "RStick"},
    {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "LB"},
    {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "RB"},
    {SDL_GAMEPAD_BUTTON_DPAD_UP, "Up"},
    {SDL_GAMEPAD_BUTTON_DPAD_DOWN, "Down"},
    {SDL_GAMEPAD_BUTTON_DPAD_LEFT, "Left"},
    {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, "Right"},
}};

std::string key_name(SDL_Scancode code) {
  std::string name = SDL_GetScancodeName(code);
  if (name == "Keypad ,") return "Keypad Comma";  // (a comma parts two bindings)
  for (std::size_t at = name.find('+'); at != std::string::npos; at = name.find('+', at)) {
    name.replace(at, 1, "Plus");
  }
  return name;
}

float axis(SDL_Gamepad* pad, SDL_GamepadAxis a) {
  return static_cast<float>(SDL_GetGamepadAxis(pad, a)) / 32767.0f;
}

// A joystick or an adapter that SDL has no layout for: the stick or cross moves, and the buttons are in their order.
std::string plain_layout(SDL_Joystick* joystick) {
  const int axes = SDL_GetNumJoystickAxes(joystick);
  const int buttons = SDL_GetNumJoystickButtons(joystick);
  const int hats = SDL_GetNumJoystickHats(joystick);
  if ((axes < 2 && hats == 0) || buttons == 0) {
    return {};
  }
  std::array<char, 33> guid{};
  SDL_GUIDToString(SDL_GetJoystickGUID(joystick), guid.data(), static_cast<int>(guid.size()));
  const char* given = SDL_GetJoystickName(joystick);
  std::string name = given != nullptr ? given : "Joystick";
  std::ranges::replace(name, ',', ' ');
  std::string layout = std::string(guid.data()) + "," + name + ",";
  constexpr std::array kInOrder = {"a", "b", "x", "y", "leftshoulder", "rightshoulder", "back", "start"};
  for (int i = 0; i < std::min(buttons, static_cast<int>(kInOrder.size())); ++i) {
    layout += std::string(kInOrder[static_cast<std::size_t>(i)]) + ":b" + std::to_string(i) + ",";
  }
  if (axes >= 2) {
    layout += "leftx:a0,lefty:a1,";
  }
  if (axes >= 4) { // a third alone is a throttle
    layout += "rightx:a2,righty:a3,";
  }
  if (hats > 0) {
    layout += "dpup:h0.1,dpright:h0.2,dpdown:h0.4,dpleft:h0.8,";
  }
  return layout;
}

} // namespace

SdlHostInput::SdlHostInput() {
  int count = 0;
  if (SDL_JoystickID* ids = SDL_GetJoysticks(&count)) {
    for (int i = 0; i < count; ++i) {
      learn(ids[i]);
    }
    SDL_free(ids);
  }
  if (SDL_JoystickID* ids = SDL_GetGamepads(&count)) {
    for (int i = 0; i < count; ++i) {
      open(ids[i]);
    }
    SDL_free(ids);
  }
}

SdlHostInput::~SdlHostInput() {
  for (SDL_Gamepad* pad : pads_) {
    SDL_CloseGamepad(pad);
  }
}

void SdlHostInput::learn(SDL_JoystickID id) {
  if (SDL_IsGamepad(id)) {
    return;
  }
  if (SDL_Joystick* joystick = SDL_OpenJoystick(id)) {
    const auto layout = plain_layout(joystick);
    if (!layout.empty()) {
      SDL_AddGamepadMapping(layout.c_str());
    }
    SDL_CloseJoystick(joystick);
  }
}

void SdlHostInput::open(SDL_JoystickID id) {
  for (SDL_Gamepad* pad : pads_) {
    if (pad != nullptr && SDL_GetGamepadID(pad) == id) {
      return;
    }
  }
  if (SDL_Gamepad* pad = SDL_OpenGamepad(id)) {
    auto place = std::ranges::find(pads_, nullptr);
    if (place == pads_.end()) {
      place = pads_.insert(place, nullptr);
    }
    *place = pad;
    SDL_Log("Vitrine: gamepad Pad%d connected: %s", static_cast<int>(place - pads_.begin()) + 1,
            SDL_GetGamepadName(pad));
  }
}

void SdlHostInput::handle_event(const SDL_Event& event) {
  if (event.type == SDL_EVENT_JOYSTICK_ADDED && !SDL_IsGamepad(event.jdevice.which)) {
    learn(event.jdevice.which);
    if (SDL_IsGamepad(event.jdevice.which)) {
      open(event.jdevice.which);
    }
  } else if (event.type == SDL_EVENT_GAMEPAD_ADDED) {
    open(event.gdevice.which);
  } else if (event.type == SDL_EVENT_GAMEPAD_REMOVED) {
    const auto it = std::find_if(pads_.begin(), pads_.end(), [&](SDL_Gamepad* pad) {
      return pad != nullptr && SDL_GetGamepadID(pad) == event.gdevice.which;
    });
    if (it != pads_.end()) {
      SDL_CloseGamepad(*it);
      if (const auto index = static_cast<std::size_t>(it - pads_.begin()); index < rumble_.size()) {
        rumble_[index] = {};
      }
      *it = nullptr; // the others keep their numbers
    }
  }
}

void SdlHostInput::vibrate(int pad, float strong, float weak) {
  const auto index = static_cast<std::size_t>(pad - 1);
  if (pad < 1 || index >= pads_.size() || pads_[index] == nullptr) {
    return;
  }
  rumble_.resize(pads_.size());
  constexpr Uint32 kLastsMs = 500;
  constexpr Uint64 kRepeatNs = 250'000'000;
  const auto level = [](float v) { return static_cast<Uint16>(std::clamp(v, 0.0f, 1.0f) * 65535.0f); };
  Rumble& last = rumble_[index];
  const Rumble now{level(strong), level(weak), SDL_GetTicksNS()};
  const bool still = now.strong == 0 && now.weak == 0;
  if (now.strong == last.strong && now.weak == last.weak && (still || now.sent_ns - last.sent_ns < kRepeatNs)) {
    return;
  }
  SDL_RumbleGamepad(pads_[index], now.strong, now.weak, kLastsMs);
  last = now;
}

host::HostInput SdlHostInput::poll() const {
  host::HostInput in;

  int count = 0;
  const bool* keys = SDL_GetKeyboardState(&count);
  for (int i = 0; i < count; ++i) {
    if (keys[i]) {
      in.pressed.insert(key_name(static_cast<SDL_Scancode>(i)));
    }
  }
  const SDL_Keymod mods = SDL_GetModState();
  if ((mods & SDL_KMOD_SHIFT) != 0) {
    in.pressed.insert("Shift");
  }
  if ((mods & SDL_KMOD_CTRL) != 0) {
    in.pressed.insert("Ctrl");
  }
  if ((mods & SDL_KMOD_ALT) != 0) {
    in.pressed.insert("Alt");
  }
  if ((mods & SDL_KMOD_GUI) != 0) {
    in.pressed.insert("Gui");
  }

  const SDL_MouseButtonFlags mouse = SDL_GetMouseState(nullptr, nullptr);
  if ((mouse & SDL_BUTTON_LMASK) != 0) {
    in.pressed.insert("Mouse Left");
  }
  if ((mouse & SDL_BUTTON_MMASK) != 0) {
    in.pressed.insert("Mouse Middle");
  }
  if ((mouse & SDL_BUTTON_RMASK) != 0) {
    in.pressed.insert("Mouse Right");
  }
  if ((mouse & SDL_BUTTON_X1MASK) != 0) {
    in.pressed.insert("Mouse X1");
  }
  if ((mouse & SDL_BUTTON_X2MASK) != 0) {
    in.pressed.insert("Mouse X2");
  }

  for (std::size_t n = 0; n < pads_.size(); ++n) {
    SDL_Gamepad* pad = pads_[n];
    if (pad == nullptr) {
      continue;
    }
    const std::string prefix = "Pad" + std::to_string(n + 1) + " ";
    for (const auto& [button, name] : kPadButtons) {
      if (SDL_GetGamepadButton(pad, button)) {
        in.pressed.insert(prefix + std::string(name));
      }
    }
    const auto stick = [&](SDL_GamepadAxis x, SDL_GamepadAxis y, const char* name) {
      const float ax = axis(pad, x);
      const float ay = axis(pad, y);
      in.axes[prefix + name + "X"] = ax;
      in.axes[prefix + name + "Y"] = ay;
      if (ax <= -kAxisThreshold) in.pressed.insert(prefix + name + "Left");
      if (ax >= kAxisThreshold) in.pressed.insert(prefix + name + "Right");
      if (ay <= -kAxisThreshold) in.pressed.insert(prefix + name + "Up");
      if (ay >= kAxisThreshold) in.pressed.insert(prefix + name + "Down");
    };
    const auto held = [&](SDL_GamepadButton button) { return SDL_GetGamepadButton(pad, button) ? 1.0f : 0.0f; };
    in.axes[prefix + "DPadX"] = held(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) - held(SDL_GAMEPAD_BUTTON_DPAD_LEFT);
    in.axes[prefix + "DPadY"] = held(SDL_GAMEPAD_BUTTON_DPAD_DOWN) - held(SDL_GAMEPAD_BUTTON_DPAD_UP);
    stick(SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, "LStick");
    stick(SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY, "RStick");
    in.axes[prefix + "LT"] = axis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
    in.axes[prefix + "RT"] = axis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
    if (axis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) >= kAxisThreshold) {
      in.pressed.insert(prefix + "LT");
    }
    if (axis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) >= kAxisThreshold) {
      in.pressed.insert(prefix + "RT");
    }
  }
  return in;
}

} // namespace vitrine::frontend
