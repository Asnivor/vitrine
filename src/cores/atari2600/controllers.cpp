// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 1995-2026 Bradford W. Mott, Stephen Anthony and the Stella Team (GPL-2.0-or-later)
// Derived from: Stella @ c0541eba79 src/emucore/{Joystick,Paddles,Keyboard,Driving,Genesis,BoosterGrip,PointingDevice,
// MindLink,QuadTari,SaveKey}.cxx and {TrakBall,AtariMouse,AmigaMouse}.hxx (what each does to its pins) Modifications:
// Copyright (C) 2026 Vitrine contributors.

#include "cores/atari2600/controllers.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::atari2600 {
namespace {

using Pot = devices::Tia::Pot;

// A port's four pins that are the RIOT's, as they stand in port A's low half; the left port is in the high one.
constexpr unsigned kUp = 1;
constexpr unsigned kDown = 2;
constexpr unsigned kLeft = 4;
constexpr unsigned kRight = 8;

constexpr std::int32_t kMostTurn = 255;
constexpr std::int32_t kTurnPerFrame = 4; // a paddle, by a stick
constexpr std::int32_t kWheelPerStep = 64;
constexpr std::int32_t kWheelPerFrame = 24; // a driving controller, which has 16 steps a turn
constexpr std::int32_t kWheelPerTurn = 4;   // by the axis, for each of its places

// A ball or a mouse makes so many steps for one of the host's counts, in fifths.
constexpr std::int32_t kFifths = 5;
constexpr std::int32_t kBallSteps = 2;
constexpr std::int32_t kMouseSteps = 4;
constexpr std::int32_t kMostSteps = 256;
constexpr std::int32_t kStickCounts = 4; // of a stick held over, a frame

// The places that the MindLink tells: inside those that its games take for raised brows or for a headband that wants
// setting anew. A button here stands for raised brows, by the highest bit.
constexpr std::int32_t kThoughtFirst = 0x0C00;
constexpr std::int32_t kThoughtLast = 0x6000;
constexpr std::uint32_t kThoughtRaised = 0x8000;

bool is_ball(Controller kind) {
  return kind == Controller::TrakBall || kind == Controller::AtariMouse || kind == Controller::AmigaMouse;
}

constexpr Pot kReleased = {Pot::Pull::Up, 0};
constexpr Pot kGrounded = {Pot::Pull::Down, 0};
constexpr Pot kOpen = {Pot::Pull::None, 0};
constexpr std::int32_t kKeypadOhms = 4'700;

constexpr std::size_t kSwitchLine = 8;
enum SwitchBit : int { kSelect, kLeftDifficulty, kRightDifficulty, kTelevision };

std::vector<MatrixRow> key_rows() {
  struct Cap {
    const char* left;
    const char* right;
    const char* label;
    const char* left_host;
    const char* right_host;
  };
  static constexpr std::array<std::array<Cap, 3>, 4> kCaps = {{
      {{{"P1 Key 1", "P2 Key 1", "1", "1", "Keypad 7"},
        {"P1 Key 2", "P2 Key 2", "2", "2", "Keypad 8"},
        {"P1 Key 3", "P2 Key 3", "3", "3", "Keypad 9"}}},
      {{{"P1 Key 4", "P2 Key 4", "4", "Q", "Keypad 4"},
        {"P1 Key 5", "P2 Key 5", "5", "W", "Keypad 5"},
        {"P1 Key 6", "P2 Key 6", "6", "E", "Keypad 6"}}},
      {{{"P1 Key 7", "P2 Key 7", "7", "A", "Keypad 1"},
        {"P1 Key 8", "P2 Key 8", "8", "S", "Keypad 2"},
        {"P1 Key 9", "P2 Key 9", "9", "D", "Keypad 3"}}},
      {{{"P1 Key Star", "P2 Key Star", "*", "Z", "Keypad *"},
        {"P1 Key 0", "P2 Key 0", "0", "X", "Keypad 0"},
        {"P1 Key Hash", "P2 Key Hash", "#", "C", "Keypad Enter"}}},
  }};
  const auto console = [](const char* control, const char* label, int bit, const char* host) {
    MatrixKey key;
    key.control = control;
    key.label = label;
    key.line = static_cast<int>(kSwitchLine);
    key.bit = bit;
    key.host = host;
    key.width = 1.5f;
    key.look = MatrixKey::kAccent;
    return key;
  };
  std::vector<MatrixRow> rows;
  rows.push_back({{console("Select", "SELECT", kSelect, "Tab, Pad1 Back"),
                   console("Toggle Left Difficulty", "LEFT A", kLeftDifficulty, "F, Pad1 LB"),
                   console("Toggle Right Difficulty", "RIGHT A", kRightDifficulty, "V, Pad1 RB"),
                   console("Toggle Colour", "B/W", kTelevision, "B, Pad1 LT")},
                  0.0f});
  for (std::size_t row = 0; row < kCaps.size(); ++row) {
    MatrixRow keys;
    const auto add = [&](std::size_t column, bool left) {
      const Cap& cap = kCaps[row][column];
      MatrixKey key;
      key.control = left ? cap.left : cap.right;
      key.label = cap.label;
      key.line = static_cast<int>(left ? row : row + kCaps.size());
      key.bit = static_cast<int>(column);
      key.host = left ? cap.left_host : cap.right_host;
      keys.keys.push_back(key);
    };
    for (std::size_t column = 0; column < 3; ++column) {
      add(column, true);
    }
    keys.keys.emplace_back();
    for (std::size_t column = 0; column < 3; ++column) {
      add(column, false);
    }
    rows.push_back(std::move(keys));
  }
  return rows;
}

} // namespace

Controllers::Controllers(emu::ControllerDefinition& controller, std::array<bool, kPorts> mice)
    : controls_([&] {
        std::array<Controls, kPlayers> controls;
        for (std::size_t i = 0; i < kPlayers; ++i) {
          const std::string group = "Player " + std::to_string(i + 1);
          const std::string name = "P" + std::to_string(i + 1) + " ";
          Controls& own = controls[i];
          own.up = controller.add_button(name + "Up", group);
          own.down = controller.add_button(name + "Down", group);
          own.left = controller.add_button(name + "Left", group);
          own.right = controller.add_button(name + "Right", group);
          own.buttons = {controller.add_button(name + "Button", group), controller.add_button(name + "Button 2", group),
                         controller.add_button(name + "Button 3", group)};
          // An axis whose name ends in " X" follows the host's pointer over the picture
          own.turn =
              controller.add_axis(name + (i == 0 ? "Paddle X" : "Paddle"), {0, kMostTurn, kMostTurn / 2 + 1}, group);
        }
        return controls;
      }()),
      keys_(controller, key_rows()) {
  for (Player& who : players_) {
    who.position = who.axis_at = kMostTurn / 2 + 1;
  }
  for (std::size_t port = 0; port < kPorts; ++port) {
    if (!mice[port]) {
      continue;
    }
    const std::string name = "P" + std::to_string(port + 1) + " Mouse ";
    Mouse& mouse = mice_[port].emplace(Mouse{}); // clang can't tell yet that it has a constructor without arguments
    mouse.axes = {controller.add_axis(name + "X", {-127, 127, 0}, "Mouse"),
                  controller.add_axis(name + "Y", {-127, 127, 0}, "Mouse")};
    mouse.buttons = {controller.add_button(name + "Left", "Mouse"), controller.add_button(name + "Right", "Mouse")};
  }
  plug({Controller::Joystick, Controller::Joystick}, false, false);
}

void Controllers::plug(std::array<Controller, kPorts> kinds, bool swap_ports, bool swap_paddles) {
  kinds_ = kinds;
  std::size_t next = 0;
  for (std::size_t turn = 0; turn < kPorts; ++turn) {
    const std::size_t port = swap_ports ? kPorts - 1 - turn : turn;
    if (kinds_[port] == Controller::Paddles) {
      owners_[port] = {next + (swap_paddles ? 1 : 0), next + (swap_paddles ? 0 : 1)};
      next += 2;
    } else {
      owners_[port] = {next, next};
      next += kinds_[port] == Controller::SaveKey ? 0 : 1; // which nobody holds
    }
  }
  for (std::size_t turn = 0; turn < kPorts; ++turn) {
    const std::size_t port = swap_ports ? kPorts - 1 - turn : turn;
    if (kinds_[port] == Controller::QuadTari) {
      owners_[port][1] = std::min(next++, kPlayers - 1);
    }
  }
  turning_ = std::any_of(kinds_.begin(), kinds_.end(), is_ball);
  memory_used_ = memory_used_ || std::ranges::find(kinds_, Controller::SaveKey) != kinds_.end();
}

void Controllers::turn(std::size_t port, const emu::InputFrame& input) {
  Ball& ball = balls_[port];
  const Player& who = player(port);
  std::array<std::int32_t, 2> counts = {((who.right ? 1 : 0) - (who.left ? 1 : 0)) * kStickCounts,
                                        ((who.up ? 1 : 0) - (who.down ? 1 : 0)) * kStickCounts};
  ball.pressed = who.buttons[0];
  if (const auto& mouse = mice_[port]) {
    counts[0] += input.axis(mouse->axes[0]);
    counts[1] -= input.axis(mouse->axes[1]);
    ball.pressed = ball.pressed || input.pressed(mouse->buttons[0]) || input.pressed(mouse->buttons[1]);
  }
  const std::int32_t each = kinds_[port] == Controller::TrakBall ? kBallSteps : kMouseSteps;
  for (std::size_t way = 0; way < counts.size(); ++way) {
    Wheel& wheel = ball.wheels[way];
    wheel.count = (wheel.count + wheel.steps) & 3;
    const std::int32_t fifths = counts[way] * each + wheel.part;
    wheel.steps = fifths / kFifths;
    wheel.part = fifths % kFifths;
    if (wheel.steps != 0) {
      wheel.forward = wheel.steps > 0;
    }
  }
}

// The steps are spread evenly over the frame, whose length is taken to be the last one's.
std::uint32_t Controllers::count(const Wheel& wheel) const {
  const std::int64_t at = std::clamp(cycle_, std::int32_t{0}, frame_cycles_);
  return static_cast<std::uint32_t>(wheel.count + wheel.steps * at / frame_cycles_) & 3;
}

// The pins as they are, and not those held low.
unsigned Controllers::ball_pins(std::size_t port) const {
  const auto& [across, up] = balls_[port].wheels;
  // Across the count goes down as the ball goes right
  const std::uint32_t x = (4 - count(across)) & 3;
  const std::uint32_t y = count(up);
  switch (kinds_[port]) {
  case Controller::AtariMouse: {
    constexpr std::array<unsigned, 4> kAcross = {0, kUp, kUp | kDown, kDown};
    constexpr std::array<unsigned, 4> kUpwards = {0, kLeft, kLeft | kRight, kRight};
    return kAcross[x] | kUpwards[y];
  }
  case Controller::AmigaMouse: {
    constexpr std::array<unsigned, 4> kAcross = {0, kRight, kRight | kDown, kDown};
    constexpr std::array<unsigned, 4> kUpwards = {0, kLeft, kLeft | kUp, kUp};
    return kAcross[x] | kUpwards[y];
  }
  default: // the trak-ball: a pin for the way and one that changes with each step
    return (across.forward ? kUp : 0) | ((x & 1) != 0 ? kDown : 0) | (up.forward ? 0 : kLeft) |
           ((y & 1) != 0 ? kRight : 0);
  }
}

void Controllers::drive(std::uint8_t driven, bool written) {
  for (std::size_t port = 0; port < kPorts; ++port) {
    const unsigned pins = port == 0 ? driven >> 4 : driven & 0x0Fu;
    if (kinds_[port] == Controller::SaveKey) {
      memory_.update((pins & kRight) != 0, (pins & kLeft) != 0);
    } else if (kinds_[port] == Controller::MindLink && written && (pins & kUp) != 0) {
      thought_bit_[port] = (thought_[port] & 1) != 0;
      thought_[port] >>= 1;
    }
  }
}

std::vector<std::uint8_t> Controllers::save_ram() const {
  return memory_used_ ? memory_.contents() : std::vector<std::uint8_t>();
}

void Controllers::load_save_ram(std::span<const std::uint8_t> data) { memory_.set_contents(data); }

void Controllers::sample(const emu::InputFrame& input) {
  keys_.sample(input);
  for (std::size_t i = 0; i < kPlayers; ++i) {
    const Controls& controls = controls_[i];
    Player& who = players_[i];
    const bool up = input.pressed(controls.up);
    const bool down = input.pressed(controls.down);
    const bool left = input.pressed(controls.left);
    const bool right = input.pressed(controls.right);
    who.up = up && !down; // a stick can't be on both sides
    who.down = down && !up;
    who.left = left && !right;
    who.right = right && !left;
    for (std::size_t button = 0; button < who.buttons.size(); ++button) {
      who.buttons[button] = input.pressed(controls.buttons[button]);
    }
    // The axis has the last word only when it moves
    const std::int32_t axis = input.axis(controls.turn);
    if (axis != who.axis_at) {
      who.wheel += (axis - who.axis_at) * kWheelPerTurn;
      who.axis_at = axis;
      who.position = axis;
    }
    const std::int32_t way = (who.right ? 1 : 0) - (who.left ? 1 : 0);
    who.position = std::clamp(who.position + way * kTurnPerFrame, std::int32_t{0}, kMostTurn);
    who.wheel = (who.wheel + way * kWheelPerFrame) & (4 * kWheelPerStep - 1);
  }
  for (std::size_t port = 0; port < kPorts; ++port) {
    if (is_ball(kinds_[port])) {
      turn(port, input);
    } else if (kinds_[port] == Controller::MindLink) {
      // A new message each frame, its lowest bit first and already there
      const Player& who = player(port);
      const std::int32_t place = kThoughtFirst + who.position * (kThoughtLast - kThoughtFirst) / kMostTurn;
      const std::uint32_t all = static_cast<std::uint32_t>(place) | (who.buttons[0] ? kThoughtRaised : 0);
      thought_bit_[port] = (all & 1) != 0;
      thought_[port] = all >> 1;
    }
  }
}

bool Controllers::move_switches(Switches& switches) {
  const std::uint32_t now = keys_.line(kSwitchLine);
  const std::uint32_t pressed = now & ~switches_before_;
  switches_before_ = now;
  switches.select = ((now >> kSelect) & 1) != 0;
  const auto toggle = [&](bool& value, int bit) { value = value != (((pressed >> bit) & 1) != 0); };
  toggle(switches.expert[0], kLeftDifficulty);
  toggle(switches.expert[1], kRightDifficulty);
  toggle(switches.colour, kTelevision);
  return (pressed >> kLeftDifficulty) != 0;
}

unsigned Controllers::columns(std::size_t port, std::uint8_t driven) const {
  const unsigned rows = port == 0 ? driven >> 4 : driven & 0x0Fu;
  unsigned low = 0;
  for (std::size_t row = 0; row < 4; ++row) {
    if (((rows >> row) & 1) == 0) {
      low |= keys_.line(port * 4 + row);
    }
  }
  return low;
}

std::uint8_t Controllers::port_a(std::uint8_t driven) const {
  unsigned pins = 0;
  for (std::size_t port = 0; port < kPorts; ++port) {
    const Player& one = player(port);
    unsigned low = 0; // the pins held low
    switch (kinds_[port]) {
    case Controller::Keypad:
      break;
    case Controller::Paddles:
      low = (one.buttons[0] ? kRight : 0) | (player(port, 1).buttons[0] ? kLeft : 0);
      break;
    case Controller::Driving: {
      constexpr std::array<unsigned, 4> kGray = {3, 1, 0, 2};
      low = ~kGray[static_cast<std::size_t>(one.wheel / kWheelPerStep) & 3] & 3u;
      break;
    }
    case Controller::LightGun:
      low = one.buttons[0] ? 0 : kUp; // the trigger lets it go
      break;
    case Controller::TrakBall:
    case Controller::AtariMouse:
    case Controller::AmigaMouse:
      low = ~ball_pins(port);
      break;
    case Controller::MindLink:
      low = kLeft | (thought_bit_[port] ? 0 : kRight);
      break;
    case Controller::SaveKey:
      low = memory_.data() ? 0 : kLeft;
      break;
    case Controller::QuadTari: {
      const Player& held = player(port, second_ ? 1 : 0);
      low = (held.up ? kUp : 0) | (held.down ? kDown : 0) | (held.left ? kLeft : 0) | (held.right ? kRight : 0);
      break;
    }
    default:
      low = (one.up ? kUp : 0) | (one.down ? kDown : 0) | (one.left ? kLeft : 0) | (one.right ? kRight : 0);
      break;
    }
    pins |= (~low & 0x0Fu) << (port == 0 ? 4 : 0);
  }
  return static_cast<std::uint8_t>(pins & driven);
}

bool Controllers::trigger(std::size_t port, std::uint8_t driven) const {
  switch (kinds_[port]) {
  case Controller::Keypad:
    return (columns(port, driven) & 4) != 0;
  case Controller::Paddles:
  case Controller::LightGun: // the pin has its light, which is the machine's to tell
  case Controller::MindLink:
  case Controller::SaveKey:
    return false;
  case Controller::TrakBall:
  case Controller::AtariMouse:
  case Controller::AmigaMouse:
    return balls_[port].pressed;
  case Controller::QuadTari:
    return player(port, second_ ? 1 : 0).buttons[0];
  case Controller::ProLine:
    return player(port).buttons[0] || player(port).buttons[1];
  default:
    return player(port).buttons[0];
  }
}

Pot Controllers::pot(std::size_t index, std::uint8_t driven) const {
  const std::size_t port = index / 2;
  const std::size_t which = index % 2;
  switch (kinds_[port]) {
  case Controller::Paddles:
    return {Pot::Pull::Up, (kMostTurn - player(port, which).position) * (devices::Tia::kPaddleOhms / kMostTurn)};
  case Controller::Keypad:
    return ((columns(port, driven) >> which) & 1) != 0 ? kGrounded : Pot{Pot::Pull::Up, kKeypadOhms};
  case Controller::Genesis: // which a joystick isn't: its second button is read here
    return which == 1 && player(port).buttons[1] ? kGrounded : kReleased;
  case Controller::ProLine:
    return player(port).buttons[which == 0 ? 1 : 0] ? kReleased : kGrounded;
  case Controller::BoosterGrip:
    return player(port).buttons[which + 1] ? kReleased : kOpen;
  case Controller::QuadTari: // by which a program knows it
    return which == 0 ? kGrounded : kReleased;
  default:
    return kOpen;
  }
}

std::vector<emu::KeyboardRow> Controllers::layout() const {
  auto rows = keys_.layout();
  emu::KeyCap reset;
  reset.control = "Reset";
  reset.label = "RESET";
  reset.width = 1.5f;
  reset.accent = true;
  rows.front().keys.insert(rows.front().keys.begin() + 1, reset);
  return rows;
}

std::map<std::string, std::string> Controllers::bindings() {
  auto all = MatrixKeyboard::bindings(key_rows());
  const std::array<std::array<const char*, 7>, 2> kHosts = {{
      {"Up", "Down", "Left", "Right", "Space", "Left Ctrl", "Left Alt"},
      {"T", "G", "R", "Y", "H", "N", "J"},
  }};
  constexpr std::array<const char*, 7> kNames = {"Up", "Down", "Left", "Right", "Button", "Button 2", "Button 3"};
  constexpr std::array<const char*, 7> kPads = {"Up", "Down", "Left", "Right", "A", "B", "X"};
  for (std::size_t i = 0; i < kPlayers; ++i) {
    const std::string number = std::to_string(i + 1);
    for (std::size_t control = 0; control < kNames.size(); ++control) {
      std::string hosts = i < kHosts.size() ? std::string(kHosts[i][control]) + ", " : std::string();
      hosts += "Pad" + number + " " + kPads[control];
      if (control < 4) {
        hosts += ", Pad" + number + " LStick" + kPads[control];
      }
      all["P" + number + " " + kNames[control]] = hosts;
    }
  }
  all["Reset"] = "Return, Pad1 Start";
  return all;
}

void Controllers::sync_state(emu::StateArchive& archive) {
  archive.section("controllers", 2, [&] {
    for (std::size_t i = 0; i < kPlayers; ++i) {
      Player& who = players_[i];
      const std::string number = std::to_string(i + 1);
      archive.sync("position" + number, who.position);
      archive.sync("axis_at" + number, who.axis_at);
      archive.sync("wheel" + number, who.wheel);
      who.position = std::clamp(who.position, std::int32_t{0}, kMostTurn);
      who.axis_at = std::clamp(who.axis_at, std::int32_t{0}, kMostTurn);
      who.wheel &= 4 * kWheelPerStep - 1;
    }
    archive.sync("switches_before", switches_before_);
    for (std::size_t port = 0; port < kPorts; ++port) {
      const std::string number = std::to_string(port + 1);
      Ball& ball = balls_[port];
      for (std::size_t way = 0; way < ball.wheels.size(); ++way) {
        Wheel& wheel = ball.wheels[way];
        const std::string name = (way == 0 ? "across" : "up") + number;
        archive.sync(name, wheel.count);
        archive.sync(name + "_steps", wheel.steps);
        archive.sync(name + "_part", wheel.part);
        archive.sync(name + "_forward", wheel.forward);
        wheel.steps = std::clamp(wheel.steps, -kMostSteps, kMostSteps);
      }
      archive.sync("ball_pressed" + number, ball.pressed);
      archive.sync("thought" + number, thought_[port]);
      archive.sync("thought_bit" + number, thought_bit_[port]);
    }
    archive.sync("window", frame_cycles_);
    archive.sync("second", second_);
    archive.sync("memory_used", memory_used_);
    if (memory_used_) {
      memory_.sync_state(archive);
    }
    frame_cycles_ = std::max(frame_cycles_, std::int32_t{1});
  });
}

} // namespace vitrine::cores::atari2600
