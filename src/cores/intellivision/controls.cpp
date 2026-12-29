// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Fabio Priuli
// Derived from: MAME @ db241df3f0 src/devices/bus/intv_ctrl/handctrl.cpp, ecs_ctrl.cpp (the codes, and the keyboards'
// matrix) Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

#include "cores/intellivision/controls.h"

#include <cstdlib>
#include <span>
#include <utility>

namespace vitrine::cores::intellivision {
namespace {

// The matrix lines of a MatrixKeyboard: one for each controller's keys, and the computer's seven.
constexpr int kKeyboardLine = 8;
constexpr std::size_t kKeyboardLines = 7;

// ---- the hand controllers ----
struct Contact {
  const char* name;
  const char* label;
  std::uint8_t code; // the lines that it closes
  const char* first; // the default keys
  const char* second;
};
constexpr std::size_t kContacts = 15;
constexpr std::array<Contact, kContacts> kContactList = {
    {{"1", "1", 0x81, "Keypad 1, 1, Pad1 LB", "Q, Pad2 LB"},
     {"2", "2", 0x41, "Keypad 2, 2, Pad1 RStickUp", "W, Pad2 RStickUp"},
     {"3", "3", 0x21, "Keypad 3, 3, Pad1 RB", "E, Pad2 RB"},
     {"4", "4", 0x82, "Keypad 4, 4, Pad1 RStickLeft", "A, Pad2 RStickLeft"},
     {"5", "5", 0x42, "Keypad 5, 5, Pad1 Y", "S, Pad2 Y"},
     {"6", "6", 0x22, "Keypad 6, 6, Pad1 RStickRight", "D, Pad2 RStickRight"},
     {"7", "7", 0x84, "Keypad 7, 7, Pad1 LT", "R, Pad2 LT"},
     {"8", "8", 0x44, "Keypad 8, 8, Pad1 RStickDown", "T, Pad2 RStickDown"},
     {"9", "9", 0x24, "Keypad 9, 9, Pad1 RT", "Y, Pad2 RT"},
     {"Clear", "CLEAR", 0x88, "Keypad -, Backspace, Pad1 Back", "F, Pad2 Back"},
     {"0", "0", 0x48, "Keypad 0, 0, Pad1 RStick", "G, Pad2 RStick"},
     {"Enter", "ENTER", 0x28, "Keypad Enter, Return, Pad1 Start", "H, Pad2 Start"},
     {"Left Action", "LEFT", 0x60, "Z, Keypad /, Pad1 X", "U, Pad2 X"},
     {"Top Action", "TOP", 0xA0, "X, Space, Keypad *, Pad1 A", "O, Pad2 A"},
     {"Right Action", "RIGHT", 0xC0, "C, Keypad +, Pad1 B", "P, Pad2 B"}}};
constexpr std::size_t kPerRow = 3;

// From up, clockwise.
constexpr std::array<std::uint8_t, HandControllers::kDirections> kDisc = {
    0x04, 0x14, 0x16, 0x06, 0x02, 0x12, 0x13, 0x03, 0x01, 0x11, 0x19, 0x09, 0x08, 0x18, 0x1C, 0x0C};

const std::string& contact_name(std::size_t player, std::size_t contact) {
  static const auto kNames = [] {
    std::array<std::array<std::string, kContacts>, HandControllers::kMost> names;
    for (std::size_t who = 0; who < names.size(); ++who) {
      for (std::size_t index = 0; index < kContacts; ++index) {
        names[who][index] = "P" + std::to_string(who + 1) + " " + kContactList[index].name;
      }
    }
    return names;
  }();
  return kNames[player][contact];
}

// The players' keys side by side, two controllers from `first`.
void add_controllers(std::vector<MatrixRow>& rows, std::size_t first) {
  for (std::size_t row = 0; row < kContacts / kPerRow; ++row) {
    MatrixRow drawn;
    for (std::size_t side = 0; side < 2; ++side) {
      const std::size_t player = first + side;
      if (side != 0) {
        drawn.keys.emplace_back(); // a gap
      }
      for (std::size_t column = 0; column < kPerRow; ++column) {
        const std::size_t index = row * kPerRow + column;
        const Contact& contact = kContactList[index];
        MatrixKey key;
        key.control = contact_name(player, index).c_str();
        key.label = contact.label;
        key.line = static_cast<int>(player);
        key.bit = static_cast<int>(index);
        key.host = player == 0 ? contact.first : player == 1 ? contact.second : "";
        key.width = 1.5f;
        key.look = contact.code == 0x88 || contact.code == 0x28 ? MatrixKey::kModifier : MatrixKey::kPlain;
        drawn.keys.push_back(key);
      }
    }
    rows.push_back(std::move(drawn));
  }
}

// ---- the computer's keyboard ----
struct Cap {
  const char* control;
  const char* label;
  const char* shifted;
  int line;
  int bit;
  const char* host;
  float width = 1.0f;
  std::uint8_t look = MatrixKey::kPlain;
};
constexpr auto kModifier = MatrixKey::kModifier;
constexpr std::array<Cap, 12> kDigits = {{{"Key Escape", "ESC", "", 0, 4, "End", 1.0f, kModifier},
                                          {"Key 1", "1", "=", 5, 4, "1"},
                                          {"Key 2", "2", "\"", 4, 5, "2"},
                                          {"Key 3", "3", "#", 4, 4, "3"},
                                          {"Key 4", "4", "$", 3, 5, "4"},
                                          {"Key 5", "5", "+", 3, 4, "5"},
                                          {"Key 6", "6", "-", 2, 5, "6"},
                                          {"Key 7", "7", "/", 2, 4, "7"},
                                          {"Key 8", "8", "*", 1, 5, "8"},
                                          {"Key 9", "9", "(", 1, 4, "9"},
                                          {"Key 0", "0", ")", 0, 5, "0"},
                                          {"Key Left", "←", "%", 0, 0, "Left, Backspace"}}};
constexpr std::array<Cap, 12> kUpper = {{{"Key Control", "CTL", "", 5, 6, "Left Ctrl", 1.0f, kModifier},
                                         {"Key Q", "Q", "", 5, 3, "Q"},
                                         {"Key W", "W", "", 4, 3, "W"},
                                         {"Key E", "E", "", 4, 6, "E"},
                                         {"Key R", "R", "", 3, 3, "R"},
                                         {"Key T", "T", "", 3, 6, "T"},
                                         {"Key Y", "Y", "", 2, 3, "Y"},
                                         {"Key U", "U", "", 2, 6, "U"},
                                         {"Key I", "I", "", 1, 3, "I"},
                                         {"Key O", "O", "", 1, 6, "O"},
                                         {"Key P", "P", "", 0, 3, "P"},
                                         {"Key Right", "→", "'", 5, 5, "Right"}}};
constexpr std::array<Cap, 12> kMiddle = {{{"Key A", "A", "", 5, 7, "A"},
                                          {"Key S", "S", "", 4, 2, "S"},
                                          {"Key D", "D", "", 4, 7, "D"},
                                          {"Key F", "F", "", 3, 2, "F"},
                                          {"Key G", "G", "", 3, 7, "G"},
                                          {"Key H", "H", "", 2, 2, "H"},
                                          {"Key J", "J", "", 2, 7, "J"},
                                          {"Key K", "K", "", 1, 2, "K"},
                                          {"Key L", "L", "", 1, 7, "L"},
                                          {"Key Semicolon", ";", ":", 0, 2, ";"},
                                          {"Key Up", "↑", "^", 5, 2, "Up"},
                                          {"Key Return", "RTN", "", 0, 6, "Return", 1.5f, kModifier}}};
constexpr std::array<Cap, 12> kLower = {
    {{"Key Shift", "SHIFT", "", 6, 7, "Left Shift, Right Shift", 1.5f, MatrixKey::kShift},
     {"Key Z", "Z", "", 4, 1, "Z"},
     {"Key X", "X", "", 4, 0, "X"},
     {"Key C", "C", "", 3, 1, "C"},
     {"Key V", "V", "", 3, 0, "V"},
     {"Key B", "B", "", 2, 1, "B"},
     {"Key N", "N", "", 2, 0, "N"},
     {"Key M", "M", "", 1, 1, "M"},
     {"Key Comma", ",", "<", 1, 0, ","},
     {"Key Period", ".", ">", 0, 1, "."},
     {"Key Down", "↓", "?", 5, 1, "Down"},
     {"Key Space", "SPACE", "", 5, 0, "Space", 2.0f}}};

void add_caps(std::vector<MatrixRow>& rows, std::span<const Cap> caps, float indent) {
  MatrixRow row;
  row.indent = indent;
  for (const Cap& cap : caps) {
    MatrixKey key;
    key.control = cap.control;
    key.label = cap.label;
    key.shifted = cap.shifted;
    key.line = kKeyboardLine + cap.line;
    key.bit = cap.bit;
    key.host = cap.host;
    key.width = cap.width;
    key.look = cap.look;
    row.keys.push_back(key);
  }
  rows.push_back(std::move(row));
}

// ---- the synthesizer's 49 keys, from the C two octaves below the middle ----
constexpr std::size_t kNotes = 49;
constexpr std::size_t kOctave = 12;
constexpr std::array<const char*, kOctave> kNoteNames = {"C",  "C#", "D",  "D#", "E",  "F",
                                                         "F#", "G",  "G#", "A",  "A#", "B"};
// Two octaves from the middle of it, as other programs have them on a computer's keyboard.
constexpr std::size_t kFirstOnHost = kOctave;
constexpr std::array<const char*, 2 * kOctave + 1> kNoteHosts = {"Z", "S", "X", "D", "C", "V", "G", "B", "H",
                                                                 "N", "J", "M", "Q", "2", "W", "3", "E", "R",
                                                                 "5", "T", "6", "Y", "7", "U", "I"};

const std::array<std::string, kNotes>& note_names() {
  static const auto kNames = [] {
    std::array<std::string, kNotes> names;
    for (std::size_t note = 0; note < kNotes; ++note) {
      names[note] = std::string("Note ") + kNoteNames[note % kOctave] + std::to_string(note / kOctave + 2);
    }
    return names;
  }();
  return kNames;
}

void add_synthesizer(std::vector<MatrixRow>& rows) {
  constexpr std::size_t kInRow = 2 * kOctave;
  MatrixRow row;
  for (std::size_t note = 0; note < kNotes; ++note) {
    const bool on_host = note >= kFirstOnHost && note - kFirstOnHost < kNoteHosts.size();
    MatrixKey key;
    key.control = note_names()[note].c_str();
    key.label = kNoteNames[note % kOctave];
    key.line = kKeyboardLine + static_cast<int>(note / 8);
    // The last is alone on its line, at the far end
    key.bit = note == kNotes - 1 ? 7 : static_cast<int>(note % 8);
    key.host = on_host ? kNoteHosts[note - kFirstOnHost] : "";
    key.look = key.label[1] != '\0' ? kModifier : MatrixKey::kPlain;
    key.width = 0.6f;
    row.keys.push_back(key);
    if (row.keys.size() == kInRow || note == kNotes - 1) {
      rows.push_back(std::exchange(row, {}));
    }
  }
}

} // namespace

std::vector<MatrixRow> key_rows(Extra extra) {
  std::vector<MatrixRow> rows;
  switch (extra) {
  case Extra::Keyboard:
    add_caps(rows, kDigits, 0.0f);
    add_caps(rows, kUpper, 0.25f);
    add_caps(rows, kMiddle, 0.75f);
    add_caps(rows, kLower, 0.0f);
    break;
  case Extra::Synthesizer:
    add_synthesizer(rows);
    break;
  case Extra::None:
  case Extra::Controllers:
    break;
  }
  add_controllers(rows, 0);
  if (extra == Extra::Controllers) {
    add_controllers(rows, 2);
  }
  return rows;
}

std::map<std::string, std::string> default_controls() {
  auto bindings = MatrixKeyboard::bindings(key_rows(Extra::Keyboard));
  bindings.merge(MatrixKeyboard::bindings(key_rows(Extra::Synthesizer)));
  constexpr std::array<std::pair<const char*, const char*>, 4> kWays = {
      {{"Up", "I"}, {"Down", "K"}, {"Left", "J"}, {"Right", "L"}}};
  for (std::size_t player = 0; player < 2; ++player) {
    const std::string number = std::to_string(player + 1);
    for (const auto& [way, second_key] : kWays) {
      const std::string name = way;
      std::string control = "P" + number + " " + name;
      bindings[std::move(control)] = (player == 0 ? name : std::string(second_key)) + ", Pad" + number + " " + name +
                                     ", Pad" + number + " LStick" + name;
    }
  }
  return bindings;
}

HandControllers::HandControllers(emu::ControllerDefinition& controller, std::size_t count) {
  for (std::size_t player = 0; player < count; ++player) {
    const std::string group = "P" + std::to_string(player + 1);
    Disc disc;
    disc.up = controller.add_button(group + " Up", group);
    disc.down = controller.add_button(group + " Down", group);
    disc.left = controller.add_button(group + " Left", group);
    disc.right = controller.add_button(group + " Right", group);
    disc.across = controller.add_axis(group + " Horizontal", {-kEdge, kEdge, 0}, group);
    disc.along = controller.add_axis(group + " Vertical", {-kEdge, kEdge, 0}, group);
    discs_.push_back(disc);
  }
}

int HandControllers::direction(std::int32_t right, std::int32_t down) {
  // The tangents of 11.25, 33.75, 56.25 and 78.75 degrees, in thousandths
  constexpr std::array<std::int64_t, 4> kTurns = {199, 668, 1497, 5027};
  constexpr int kHalf = kDirections / 2;
  const std::int64_t across = 1000 * std::int64_t{std::abs(right)};
  const std::int64_t along = std::abs(down);
  int turned = 0; // from the vertical
  for (const std::int64_t turn : kTurns) {
    turned += across > turn * along ? 1 : 0;
  }
  if (right >= 0) {
    return down < 0 ? turned : kHalf - turned;
  }
  return down < 0 ? (kDirections - turned) % kDirections : kHalf + turned;
}

void HandControllers::sample(const emu::InputFrame& input, const MatrixKeyboard& keys) {
  constexpr std::int32_t kLeast = 40; // the disc has to be pressed
  for (std::size_t player = 0; player < discs_.size(); ++player) {
    unsigned closed = 0;
    const std::uint32_t held = keys.line(player);
    for (std::size_t contact = 0; contact < kContacts; ++contact) {
      if (((held >> contact) & 1) != 0) {
        closed |= kContactList[contact].code;
      }
    }
    const Disc& disc = discs_[player];
    const auto pull = [&](std::size_t more, std::size_t less) {
      return (input.pressed(more) ? kEdge : 0) - (input.pressed(less) ? kEdge : 0);
    };
    std::int32_t right = pull(disc.right, disc.left);
    std::int32_t down = pull(disc.down, disc.up);
    if (right == 0 && down == 0) {
      right = input.axis(disc.across);
      down = input.axis(disc.along);
    }
    if (right * right + down * down >= kLeast * kLeast) {
      closed |= kDisc[static_cast<std::size_t>(direction(right, down))];
    }
    lines_[player] = static_cast<std::uint8_t>(~closed & 0xFF);
  }
}

std::uint8_t keyboard_lines(const MatrixKeyboard& keys, std::uint8_t selected) {
  std::uint32_t closed = 0;
  for (std::size_t line = 0; line < kKeyboardLines; ++line) {
    if (((selected >> line) & 1) == 0) {
      closed |= keys.line(static_cast<std::size_t>(kKeyboardLine) + line);
    }
  }
  return static_cast<std::uint8_t>(~closed & 0xFF);
}

} // namespace vitrine::cores::intellivision
