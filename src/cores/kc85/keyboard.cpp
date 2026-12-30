// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Kevin Thacker, Sandro Ronco
// Derived from: MAME @ db241df3f0 src/mame/ddr/kc_keyb.cpp, kc_keyb.h (the key matrix, the U807 pulse protocol and
//   the scan-code bit order)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/kc85/keyboard.h"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace vitrine::cores::kc85 {
namespace {
using emu::KeyboardRow;
using emu::KeyCap;

struct KeyLegendDef {
  int code;
  const char* control;
  const char* label;
  const char* alt;
};

// One entry per wired key contact: the U807 scan code (line * 8 + bit) and the two legends the CAOS
// translation table gives it (ROM offsets E29A in CAOS 2.2, E213 in CAOS 3.1, FC3A in CAOS 4.2). The
// table's order is the matrix order of MAME's kc_keyb.cpp.
constexpr KeyLegendDef kKeys[] = {
    {0, "Key W", "W", "w"},         {1, "Key A", "A", "a"},       {2, "Key 2", "2", "\""},
    {3, "Key LEFT", "LEFT", ""},    {4, "Key HOME", "HOME", ""},  {5, "Key -", "-", "="},
    {6, "Key F2", "F2", ""},        {7, "Key Y", "Y", "y"},       {8, "Key E", "E", "e"},
    {9, "Key S", "S", "s"},         {10, "Key 3", "3", "#"},      {11, "Key ^", "^", "]"},
    {12, "Key CLR", "CLR", ""},     {13, "Key :", ":", "*"},      {14, "Key F3", "F3", ""},
    {15, "Key X", "X", "x"},        {16, "Key T", "T", "t"},      {17, "Key F", "F", "f"},
    {18, "Key 5", "5", "%"},        {19, "Key P", "P", "p"},      {20, "Key DEL", "DEL", ""},
    {21, "Key 0", "0", "@"},        {22, "Key F5", "F5", ""},     {23, "Key V", "V", "v"},
    {24, "Key U", "U", "u"},        {25, "Key H", "H", "h"},      {26, "Key 7", "7", "'"},
    {27, "Key O", "O", "o"},        {28, "Key INS", "INS", ""},   {29, "Key 9", "9", ")"},
    {30, "Key BRK", "BRK", ""},     {31, "Key N", "N", "n"},      {32, "Key I", "I", "i"},
    {33, "Key J", "J", "j"},        {34, "Key 8", "8", "("},      {35, "Key SPACE", "SPACE", ""},
    {36, "Key K", "K", "k"},        {37, "Key ,", ",", "<"},      {38, "Key STOP", "STOP", ""},
    {39, "Key M", "M", "m"},        {40, "Key Z", "Z", "z"},      {41, "Key G", "G", "g"},
    {42, "Key 6", "6", "&"},        {44, "Key L", "L", "l"},      {45, "Key .", ".", ">"},
    {46, "Key F6", "F6", ""},       {47, "Key B", "B", "b"},      {48, "Key R", "R", "r"},
    {49, "Key D", "D", "d"},        {50, "Key 4", "4", "$"},      {51, "Key _", "_", "\\"},
    {52, "Key +", "+", ";"},        {53, "Key /", "/", "?"},      {54, "Key F4", "F4", ""},
    {55, "Key C", "C", "c"},        {56, "Key Q", "Q", "q"},      {57, "Key SHIFT LOCK", "SHIFT LOCK", ""},
    {58, "Key 1", "1", "!"},        {59, "Key DOWN", "DOWN", ""}, {60, "Key UP", "UP", ""},
    {61, "Key RIGHT", "RIGHT", ""}, {62, "Key F1", "F1", ""},     {63, "Key ENTER", "ENTER", ""},
};

KeyCap make_key(const char* control, const char* label, const char* alt, float width = 1.0f) {
  KeyCap key;
  key.control = control;
  key.label = label;
  key.alt = alt;
  key.width = width;
  return key;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) {
  buttons_.fill(-1);
  for (const auto& def : kKeys) {
    buttons_[static_cast<std::size_t>(def.code)] = static_cast<int>(controller.add_button(def.control, "Keyboard"));
  }
  shift_button_ = static_cast<int>(controller.add_button("Key SHIFT", "Keyboard"));
}

std::map<std::string, std::string> Keyboard::bindings() {
  // MAME's host-key choices for the punctuation keys, so the letters and symbols type where the
  // US PC keyboard has them; the KC's own legends are in the controller.
  std::map<std::string, std::string> out{
      {"Key ENTER", "Return"},
      {"Key SPACE", "Space"},
      {"Key SHIFT", "Left Shift, Right Shift"},
      {"Key SHIFT LOCK", "CapsLock"},
      {"Key CLR", "Backspace"},
      {"Key DEL", "Delete"},
      {"Key INS", "Insert"},
      {"Key HOME", "Home"},
      {"Key BRK", "Escape"},
      {"Key STOP", "End"},
      {"Key LEFT", "Left"},
      {"Key RIGHT", "Right"},
      {"Key UP", "Up"},
      {"Key DOWN", "Down"},
      {"Key -", "="},
      {"Key :", "-"},
      {"Key ^", "["},
      {"Key _", "'"},
      {"Key +", ";"},
      {"Key ,", ","},
      {"Key .", "."},
      {"Key /", "/"},
      {"Key F1", "Ctrl+1"},
      {"Key F2", "Ctrl+2"},
      {"Key F3", "Ctrl+3"},
      {"Key F4", "Ctrl+4"},
      {"Key F5", "Ctrl+5"},
      {"Key F6", "Ctrl+6"},
  };
  for (const char* letter : {"A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M",
                             "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z"}) {
    out[std::string("Key ") + letter] = letter;
  }
  for (char digit = '0'; digit <= '9'; ++digit) {
    out[std::string("Key ") + digit] = std::string(1, digit);
  }
  return out;
}

std::vector<emu::KeyboardRow> Keyboard::layout() {
  // The rows as a photograph of the KC 85/3's keyboard has them (Wikimedia Commons, "KC 85-3 (VCFB 2022) 04
  // Keyboard.jpg"): the function keys along the back, and to the right of the letters the arrows, with ENTER below
  // them.
  constexpr float kPad = 14.0f; // where the arrows begin
  const auto letters = [](KeyboardRow& row, const char* keys) {
    for (const char* key = keys; *key != '\0'; ++key) {
      const std::string label(1, *key);
      row.keys.push_back(make_key(("Key " + label).c_str(), label.c_str(), ""));
    }
  };
  const auto pad = [](KeyboardRow& row, float at, KeyCap key) {
    float width = row.indent;
    for (const KeyCap& cap : row.keys) {
      width += cap.width;
    }
    row.keys.push_back(make_key("", "", "", at - width));
    row.keys.push_back(std::move(key));
  };
  std::vector<KeyboardRow> rows(6);
  for (const char* key : {"F1", "F2", "F3", "F4", "F5", "F6", "BRK", "STOP", "INS", "DEL", "CLR", "HOME"}) {
    rows[0].keys.push_back(make_key((std::string("Key ") + key).c_str(), key, ""));
    rows[0].keys.back().modifier = true;
  }
  rows[0].indent = 0.75f;
  rows[1].keys = {make_key("Key 1", "1", "!"), make_key("Key 2", "2", "\""), make_key("Key 3", "3", "#"),
                  make_key("Key 4", "4", "$"), make_key("Key 5", "5", "%"),  make_key("Key 6", "6", "&"),
                  make_key("Key 7", "7", "'"), make_key("Key 8", "8", "("),  make_key("Key 9", "9", ")"),
                  make_key("Key 0", "0", "@"), make_key("Key :", ":", "*"),  make_key("Key -", "-", "=")};
  rows[1].indent = 0.25f;
  rows[2].indent = 0.75f;
  letters(rows[2], "QWERTZUIOP");
  rows[2].keys.push_back(make_key("Key ^", "^", "\u00AC"));
  rows[3].keys.push_back(make_key("Key SHIFT LOCK", "\u2191\u2193", ""));
  letters(rows[3], "ASDFGHJKL");
  rows[3].keys.push_back(make_key("Key +", "+", ";"));
  rows[3].keys.push_back(make_key("Key _", "_", "|"));
  KeyCap shift = make_key("Key SHIFT", "SHIFT", "", 1.25f);
  shift.sticky = true;
  shift.modifier = true;
  rows[4].keys.push_back(shift);
  letters(rows[4], "YXCVBNM");
  rows[4].keys.push_back(make_key("Key ,", ",", "<"));
  rows[4].keys.push_back(make_key("Key .", ".", ">"));
  rows[4].keys.push_back(make_key("Key /", "/", "?"));
  rows[5].indent = 1.5f;
  rows[5].keys.push_back(make_key("Key SPACE", "SPACE", "", 8.0f));
  pad(rows[1], kPad + 1.0f, make_key("Key UP", "UP", ""));
  pad(rows[2], kPad, make_key("Key LEFT", "LEFT", ""));
  pad(rows[2], kPad + 2.0f, make_key("Key RIGHT", "RIGHT", ""));
  pad(rows[4], kPad + 1.0f, make_key("Key DOWN", "DOWN", ""));
  pad(rows[5], kPad + 0.75f, make_key("Key ENTER", "ENTER", "", 1.5f));
  return rows;
}

void Keyboard::reset() {
  lines_.fill(0);
  shift_ = false;
  queue_head_ = 0;
  queue_count_ = 0;
  gaps_.fill(0);
  gap_index_ = 0;
  countdown_ = 0;
  active_ = false;
  idle_ticks_ = 0;
}

void Keyboard::sample(const emu::InputFrame& input) {
  lines_.fill(0);
  for (int code = 0; code < kKeyCount; ++code) {
    const int button = buttons_[static_cast<std::size_t>(code)];
    if (button >= 0 && input.pressed(static_cast<std::size_t>(button))) {
      lines_[static_cast<std::size_t>(code >> 3)] |= static_cast<std::uint8_t>(1 << (code & 7));
    }
  }
  shift_ = shift_button_ >= 0 && input.pressed(static_cast<std::size_t>(shift_button_));
}

// Snapshots the keys held into the queue of words to send.
void Keyboard::scan() {
  queue_head_ = 0;
  queue_count_ = 0;
  for (int line = 0; line < 8; ++line) {
    const std::uint8_t bits = lines_[static_cast<std::size_t>(line)];
    for (int bit = 0; bit < 8; ++bit) {
      if ((bits & (1 << bit)) != 0 && queue_count_ < kKeyCount) {
        queue_[static_cast<std::size_t>(queue_count_++)] = Pending{(line << 3) | bit, shift_};
      }
    }
  }
}

// Takes the next queued word and lays out its eight gaps: the shift key's bit, the six scan-code
// bits least significant first, then the 14-tick end-of-code gap.
bool Keyboard::build_word() {
  if (queue_count_ == 0) {
    scan();
  }
  if (queue_count_ == 0) {
    return false;
  }
  const Pending pending = queue_[static_cast<std::size_t>(queue_head_)];
  queue_head_ = (queue_head_ + 1) % kKeyCount;
  --queue_count_;
  // The U807 starts a word with the shift key's state: a 1 bit (7 ticks) when shift is up.
  gaps_[0] = pending.shift ? 5 : 7;
  for (int bit = 0; bit < 6; ++bit) {
    gaps_[static_cast<std::size_t>(1 + bit)] = (pending.code & (1 << bit)) != 0 ? 7 : 5;
  }
  gaps_[7] = 14;
  return true;
}

bool Keyboard::tick() {
  if (active_) {
    if (--countdown_ > 0) {
      return false;
    }
    // An interval has ended: the impulse.
    if (gap_index_ < 8) {
      countdown_ = gaps_[static_cast<std::size_t>(gap_index_++)];
      return true;
    }
    // The end-of-code gap has ended with this impulse: carry on with another word if a key is held.
    gap_index_ = 0;
    if (build_word()) {
      countdown_ = gaps_[0];
      gap_index_ = 1;
    } else {
      active_ = false;
      idle_ticks_ = 0;
    }
    return true;
  }
  // Idle: the start impulse waits until the CTC's keyboard timer has timed out and cleared the
  // shift register (about 20.4 ticks), as the real chip's pause lets it.
  if (idle_ticks_ < 21) {
    ++idle_ticks_;
    return false;
  }
  if (!build_word()) {
    return false;
  }
  gap_index_ = 1;
  countdown_ = gaps_[0];
  active_ = true;
  return true;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("lines", std::span(lines_));
    archive.sync("shift", shift_);
    archive.sync_array("gaps", std::span(gaps_));
    archive.sync("gap_index", gap_index_);
    archive.sync("countdown", countdown_);
    archive.sync("active", active_);
    archive.sync("idle_ticks", idle_ticks_);
    archive.sync("queue_head", queue_head_);
    archive.sync("queue_count", queue_count_);
    for (std::size_t i = 0; i < queue_.size(); ++i) {
      archive.sync("queue_code", queue_[i].code);
      archive.sync("queue_shift", queue_[i].shift);
    }
  });
}

} // namespace vitrine::cores::kc85
