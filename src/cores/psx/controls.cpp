// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "cores/psx/controls.h"

namespace vitrine::cores::psx {
namespace {

using Kind = Pad::Kind;
constexpr const char* kButtons[] = {"Select", "L3", "R3", "Start", "Up", "Right", "Down", "Left", "L2",
                                    "R2", "L1", "R1", "Triangle", "Circle", "Cross", "Square", "Analog"};
constexpr unsigned kAnalog = 16;
constexpr const char* kAxes[] = {"Right Stick X", "Right Stick Y", "Left Stick X", "Left Stick Y"};
constexpr const char* kGamepad[] = {"Back", "LStick", "RStick", "Start", "Up", "Right", "Down", "Left", "LT",
                                    "RT", "LB", "RB", "Y", "B", "A", "X", "RStick", "RStickX", "RStickY",
                                    "LStickX", "LStickY"};
constexpr const char* kKeyboard[2][21] = {
    {"Backspace", "T", "Y", "Return", "Up", "Right", "Down", "Left", "Q", "W", "A", "S", "D", "X", "Z", "C",
     "Tab", "J to L", "I to K", "F to H", "R to G"},
    {"Keypad 0", "7", "8", "Keypad Enter", "Keypad 8", "Keypad 6", "Keypad 2", "Keypad 4", "1", "2", "3", "4",
     "Keypad 9", "Keypad 3", "Keypad 1", "Keypad 7", "P", "O to U", "9 to 0", "V to N", "B to M"}};

struct Device {
  const char* key;
  const char* label;
  Kind kind;
};
constexpr Device kDevices[] = {
    {"none", "Disconnected", Kind::None}, {"digital", "Digital pad", Kind::Digital},
    {"dualshock", "DualShock", Kind::DualShock}, {"dualanalog", "Dual Analog", Kind::DualAnalog},
    {"joystick", "Analog Joystick", Kind::Joystick}, {"mouse", "Mouse", Kind::Mouse},
    {"negcon", "neGcon", Kind::Negcon}, {"guncon", "GunCon", Kind::Guncon},
    {"justifier", "Justifier", Kind::Justifier}, {"dance", "Dance mat", Kind::Dance}};

} // namespace

void Controls::settings(emu::SettingsSchema& schema) {
  std::vector<emu::SettingOption> devices;
  for (const auto& device : kDevices) {
    devices.push_back({device.key, device.label});
  }
  devices.push_back({"multitap", "Multitap with four DualShock pads"});
  for (const auto* number : {"1", "2"}) {
    schema.add_enum(
        std::string("port") + number, std::string("Port ") + number,
        "Controller plugged into this port. The DualShock starts as a digital pad: press Analog where a game "
        "doesn't switch its sticks on by itself",
        "dualshock", devices);
    schema.add_bool(std::string("card") + number, std::string("Memory card ") + number,
                    "Connect a 128K memory card", true);
  }
}

std::map<std::string, std::string> Controls::bindings() {
  std::map<std::string, std::string> result;
  for (unsigned player = 0; player < 2; ++player) {
    const auto prefix = "P" + std::to_string(player + 1) + " ";
    const auto pad = "Pad" + std::to_string(player + 1) + " ";
    for (unsigned i = 0; i < std::size(kGamepad); ++i) {
      const auto* name = i < 17 ? kButtons[i] : kAxes[i - 17];
      result[prefix + name] = kKeyboard[player][i] + (", " + pad) + kGamepad[i];
    }
    result[prefix + "Analog"] = kKeyboard[player][kAnalog] + (", " + pad) + "LStick+" + pad + "RStick"; // both pushed in
    result[prefix + "Trigger"] = "Mouse Left, " + pad + "RT";
    result[prefix + "Offscreen"] = "Mouse Right, " + pad + "LT";
    result[prefix + "Mouse Left"] = "Mouse Left";
    result[prefix + "Mouse Right"] = "Mouse Right";
  }
  return result;
}

void Controls::connect(Ports& ports, emu::ControllerDefinition& definition, const emu::SettingsValues& settings) {
  for (unsigned port = 0; port < 2; ++port) {
    const auto& selection = settings.get_string(port == 0 ? "port1" : "port2");
    ports.present[port] = settings.get_bool(port == 0 ? "card1" : "card2");
    ports.multitap[port] = selection == "multitap";
    // Every pad behind a multitap is a DualShock.
    Kind kind = Kind::DualShock;
    for (const auto& device : kDevices) {
      if (selection == device.key) {
        kind = device.kind;
      }
    }
    for (unsigned i = port; i < (ports.multitap[port] ? 8u : 2u); i += 2) {
      ports.pads[i].kind = kind;
      const auto prefix = "P" + std::to_string(i + 1) + " ";
      auto& player = players_[i];
      for (unsigned j = 0; j < std::size(kButtons); ++j) {
        player.buttons[j] = definition.add_button(prefix + kButtons[j], "Controller");
      }
      for (unsigned j = 0; j < std::size(kAxes); ++j) {
        player.axes[j] = definition.add_axis(prefix + kAxes[j], {0, 255, 128}, "Controller");
      }
      if (kind == Kind::Mouse) {
        player.pointer[0] = definition.add_axis(prefix + "Mouse X", {-128, 127, 0}, "Mouse");
        player.pointer[1] = definition.add_axis(prefix + "Mouse Y", {-128, 127, 0}, "Mouse");
        player.extra[0] = definition.add_button(prefix + "Mouse Left", "Mouse");
        player.extra[1] = definition.add_button(prefix + "Mouse Right", "Mouse");
      } else if (kind == Kind::Guncon || kind == Kind::Justifier) {
        player.pointer[0] = definition.add_axis(prefix + "Gun X", {0, 2799, 1400}, "Gun");
        player.pointer[1] = definition.add_axis(prefix + "Gun Y", {0, 575, 288}, "Gun");
        player.extra[0] = definition.add_button(prefix + "Trigger", "Gun");
        player.extra[1] = definition.add_button(prefix + "Offscreen", "Gun");
      } else if (kind == Kind::Negcon) {
        player.extra[0] = definition.add_axis(prefix + "I", {0, 255, 0}, "neGcon");
        player.extra[1] = definition.add_axis(prefix + "II", {0, 255, 0}, "neGcon");
        player.extra[2] = definition.add_axis(prefix + "L", {0, 255, 0}, "neGcon");
      }
    }
  }
}

void Controls::sample(Ports& ports, const emu::InputFrame& input, bool pal) const {
  ports.polled = false;
  for (unsigned i = 0; i < players_.size(); ++i) {
    auto& pad = ports.pads[i];
    if (pad.kind == Kind::None) {
      continue;
    }
    const auto& player = players_[i];
    pad.buttons = 0;
    for (unsigned j = 0; j < 16; ++j) {
      if (input.pressed(player.buttons[j])) {
        pad.buttons |= 1u << j;
      }
    }
    pad.toggle(input.pressed(player.buttons[16]));
    for (unsigned j = 0; j < 4; ++j) {
      pad.sticks[j] = static_cast<std::uint8_t>(input.axis(player.axes[j]));
    }
    if (const bool sticks = pad.kind == Kind::DualShock || pad.kind == Kind::DualAnalog;
        pad.kind == Kind::Digital || (sticks && !pad.analog)) {
      // A pad without sticks, or with them off: the left one of the host's gamepad steers like the four directions.
      constexpr int kNear = 64, kFar = 192;
      constexpr unsigned kUp = 1u << 4, kRight = 1u << 5, kDown = 1u << 6, kLeft = 1u << 7;
      const int x = pad.sticks[2], y = pad.sticks[3];
      pad.buttons |= (x < kNear ? kLeft : x > kFar ? kRight : 0u) | (y < kNear ? kUp : y > kFar ? kDown : 0u);
    }
    if (pad.kind == Kind::Mouse) {
      for (unsigned j = 0; j < 2; ++j) {
        pad.sticks[j] = static_cast<std::uint8_t>(input.axis(player.pointer[j]));
        if (input.pressed(player.extra[j])) {
          pad.buttons |= 0x800u >> j;
        }
      }
    } else if (pad.kind == Kind::Guncon || pad.kind == Kind::Justifier) {
      const auto x = static_cast<unsigned>(input.axis(player.pointer[0])) + 488;
      const auto y = static_cast<unsigned>(input.axis(player.pointer[1]));
      const bool off = input.pressed(player.extra[1]);
      pad.x = off ? 1 : x * 8000 / (pal ? 53203 : 53693);
      pad.y = off ? 10 : pal ? 20 + y / 2 : 16 + y * 240 / 576;
      if (off || input.pressed(player.extra[0])) {
        pad.buttons |= pad.kind == Kind::Guncon ? 0x2000 : 0x8000;
      }
    } else if (pad.kind == Kind::Negcon) {
      constexpr unsigned kPressure[] = {0x4000, 0x8000, 0x400};
      pad.sticks[0] = pad.sticks[2];
      for (unsigned j = 0; j < 3; ++j) {
        pad.sticks[j + 1] = (pad.buttons & kPressure[j]) ? 255 : static_cast<std::uint8_t>(input.axis(player.extra[j]));
      }
    }
  }
}

} // namespace vitrine::cores::psx
