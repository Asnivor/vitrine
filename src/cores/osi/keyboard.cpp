// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/osi/osi.cpp (the 8 x 8 keyboard matrix and key legends of the OSI machines)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/osi/keyboard.h"

#include <string>

namespace vitrine::cores::osi {

namespace {

using emu::KeyboardRow;
using emu::KeyCap;
using emu::KeyLegend;
using Place = KeyLegend::Place;

// MAME's osi600 input ports: row 0 is the control row, rows 1-7 the keyed matrix. The key names
// and legends follow the machine's keycaps (the UK101's caret in place of LINE FEED is applied
// where the key is named and drawn).
constexpr std::array<MatrixKey, kKeyCount> kKeys = {{
    // row 0: the control keys (bit 0 SHIFT LOCK, 1 right shift, 2 left shift, 5 ESC, 6 CTRL, 7 REPEAT)
    {"Key Shift Lock", "SHIFT LOCK", "", 0, 0, true, false, true, "CapsLock"},
    {"Key Right Shift", "SHIFT", "", 0, 1, true, true, false, "Right Shift"},
    {"Key Left Shift", "SHIFT", "", 0, 2, true, true, false, "Left Shift"},
    {"Key Esc", "ESC", "", 0, 5, true, false, false, "Escape"},
    {"Key Ctrl", "CTRL", "", 0, 6, true, true, false, "Left Ctrl, Right Ctrl"},
    {"Key Repeat", "REPEAT", "", 0, 7, false, false, false, "Right Alt"},
    // row 1
    {"Key P", "P", "@", 1, 1, false, false, false, "P"},
    {"Key Semicolon", ";", "+", 1, 2, false, false, false, ";"},
    {"Key Slash", "/", "?", 1, 3, false, false, false, "/"},
    {"Key Space", "SPACE", "", 1, 4, false, false, false, "Space"},
    {"Key Z", "Z", "", 1, 5, false, false, false, "Z"},
    {"Key A", "A", "", 1, 6, false, false, false, "A"},
    {"Key Q", "Q", "", 1, 7, false, false, false, "Q"},
    // row 2
    {"Key Comma", ",", "<", 2, 1, false, false, false, ","},
    {"Key M", "M", "]", 2, 2, false, false, false, "M"},
    {"Key N", "N", "^", 2, 3, false, false, false, "N"},
    {"Key B", "B", "", 2, 4, false, false, false, "B"},
    {"Key V", "V", "", 2, 5, false, false, false, "V"},
    {"Key C", "C", "", 2, 6, false, false, false, "C"},
    {"Key X", "X", "", 2, 7, false, false, false, "X"},
    // row 3
    {"Key K", "K", "[", 3, 1, false, false, false, "K"},
    {"Key J", "J", "", 3, 2, false, false, false, "J"},
    {"Key H", "H", "", 3, 3, false, false, false, "H"},
    {"Key G", "G", "", 3, 4, false, false, false, "G"},
    {"Key F", "F", "", 3, 5, false, false, false, "F"},
    {"Key D", "D", "", 3, 6, false, false, false, "D"},
    {"Key S", "S", "", 3, 7, false, false, false, "S"},
    // row 4
    {"Key I", "I", "", 4, 1, false, false, false, "I"},
    {"Key U", "U", "", 4, 2, false, false, false, "U"},
    {"Key Y", "Y", "", 4, 3, false, false, false, "Y"},
    {"Key T", "T", "", 4, 4, false, false, false, "T"},
    {"Key R", "R", "", 4, 5, false, false, false, "R"},
    {"Key E", "E", "", 4, 6, false, false, false, "E"},
    {"Key W", "W", "", 4, 7, false, false, false, "W"},
    // row 5 (the UK101's bit 4 is '^' in place of LINE FEED)
    {"Key Return", "RETURN", "", 5, 3, true, false, false, "Return"},
    {"Key Line Feed", "LINE FEED", "", 5, 4, false, false, false, "Backslash"},
    {"Key O", "O", "_", 5, 5, false, false, false, "O"},
    {"Key L", "L", "\\", 5, 6, false, false, false, "L"},
    {"Key Period", ".", ">", 5, 7, false, false, false, "."},
    // row 6
    {"Key Rub Out", "RUB OUT", "", 6, 2, false, false, false, "Backspace"},
    {"Key Minus", "-", "=", 6, 3, false, false, false, "-"},
    {"Key Colon", ":", "*", 6, 4, false, false, false, "'"},
    {"Key 0", "0", "", 6, 5, false, false, false, "0"},
    {"Key 9", "9", ")", 6, 6, false, false, false, "9"},
    {"Key 8", "8", "(", 6, 7, false, false, false, "8"},
    // row 7
    {"Key 7", "7", "'", 7, 1, false, false, false, "7"},
    {"Key 6", "6", "&", 7, 2, false, false, false, "6"},
    {"Key 5", "5", "%", 7, 3, false, false, false, "5"},
    {"Key 4", "4", "$", 7, 4, false, false, false, "4"},
    {"Key 3", "3", "#", 7, 5, false, false, false, "3"},
    {"Key 2", "2", "\"", 7, 6, false, false, false, "2"},
    {"Key 1", "1", "!", 7, 7, false, false, false, "1"},
}};

KeyCap make_key(const MatrixKey& key, std::string_view label, float width) {
  KeyCap cap;
  cap.control = key.name;
  cap.label = std::string(label);
  if (key.alt[0] != '\0') {
    cap.alt = key.alt;
  }
  cap.width = width;
  cap.modifier = key.modifier;
  cap.sticky = key.sticky;
  if (width == 1.0f) {
    cap.legends = {{Place::Main, cap.label}, {Place::Top, cap.alt}};
  }
  return cap;
}

KeyCap key_cap(std::string_view name, Model model, float width = 1.0f) {
  const bool caret = model == Model::Uk101 && name == "Key Caret";
  const MatrixKey* key = find_key(caret ? "Key Line Feed" : name);
  if (key == nullptr) {
    return {};
  }
  KeyCap cap = make_key(*key, caret ? "^" : key->label, width);
  if (caret) {
    cap.control = "Key Caret";
  }
  return cap;
}

KeyCap modifier_cap(std::string_view name, std::string_view label, float width = 1.0f) {
  const bool caret = name == "Key Caret";
  const MatrixKey* key = find_key(caret ? "Key Line Feed" : name);
  if (key == nullptr) {
    return {};
  }
  KeyCap cap = make_key(*key, label, width);
  if (caret) {
    cap.control = "Key Caret";
  }
  cap.modifier = true;
  return cap;
}

} // namespace

std::span<const MatrixKey> matrix_keys() { return kKeys; }

const MatrixKey* find_key(std::string_view name) {
  for (const auto& key : kKeys) {
    if (name == key.name) {
      return &key;
    }
  }
  return nullptr;
}

const char* line_feed_key_name(Model model) { return model == Model::Uk101 ? "Key Caret" : "Key Line Feed"; }

std::vector<KeyboardRow> keyboard_rows(Model model) {
  // The printed keyboard: five rows with the machine's own legends. RETURN and the two SHIFTs are
  // wide, and SPACE is the long bar along the bottom row.
  const char* line_feed = model == Model::Uk101 ? "Key Caret" : "Key Line Feed";
  std::vector<KeyboardRow> rows(5);
  rows[0].keys = {modifier_cap("Key Esc", "ESC"), key_cap("Key 1", model),
                  key_cap("Key 2", model),        key_cap("Key 3", model),
                  key_cap("Key 4", model),        key_cap("Key 5", model),
                  key_cap("Key 6", model),        key_cap("Key 7", model),
                  key_cap("Key 8", model),        key_cap("Key 9", model),
                  key_cap("Key 0", model),        key_cap("Key Colon", model),
                  key_cap("Key Minus", model),    modifier_cap("Key Rub Out", "RUB OUT", 1.5f)};
  rows[1].keys = {modifier_cap("Key Ctrl", "CTRL", 1.5f),
                  key_cap("Key Q", model),
                  key_cap("Key W", model),
                  key_cap("Key E", model),
                  key_cap("Key R", model),
                  key_cap("Key T", model),
                  key_cap("Key Y", model),
                  key_cap("Key U", model),
                  key_cap("Key I", model),
                  key_cap("Key O", model),
                  key_cap("Key P", model),
                  key_cap("Key Semicolon", model),
                  modifier_cap("Key Return", "RETURN", 1.75f)};
  rows[2].keys = {modifier_cap("Key Shift Lock", "SHIFT LOCK", 1.5f),
                  key_cap("Key A", model),
                  key_cap("Key S", model),
                  key_cap("Key D", model),
                  key_cap("Key F", model),
                  key_cap("Key G", model),
                  key_cap("Key H", model),
                  key_cap("Key J", model),
                  key_cap("Key K", model),
                  key_cap("Key L", model),
                  modifier_cap(line_feed, model == Model::Uk101 ? "^" : "LINE FEED", 1.5f)};
  rows[3].keys = {modifier_cap("Key Left Shift", "SHIFT", 1.75f),
                  key_cap("Key Z", model),
                  key_cap("Key X", model),
                  key_cap("Key C", model),
                  key_cap("Key V", model),
                  key_cap("Key B", model),
                  key_cap("Key N", model),
                  key_cap("Key M", model),
                  key_cap("Key Comma", model),
                  key_cap("Key Period", model),
                  key_cap("Key Slash", model),
                  modifier_cap("Key Right Shift", "SHIFT", 1.75f)};
  // the caret key on the UK101 takes the name its legend has; the rest of the bar is the space bar and REPEAT
  KeyCap space = key_cap("Key Space", model, 8.0f);
  space.label = "";
  space.legends.clear();
  rows[4].keys = {space, modifier_cap("Key Repeat", "REPEAT", 1.5f)};
  rows[4].indent = 2.0f;
  return rows;
}

std::map<std::string, std::string> default_bindings() {
  std::map<std::string, std::string> bindings;
  for (const auto& key : kKeys) {
    bindings[key.name] = key.binding;
  }
  // The UK101's ^ replaces LINE FEED with the same key position.
  bindings["Key Caret"] = "Backslash";
  return bindings;
}

} // namespace vitrine::cores::osi
