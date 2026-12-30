// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Sergey Svishchev
// Derived from: MAME @ db241df3f0 src/devices/machine/ie15_kbd.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/dvk/ie15_keyboard.h"

#include "cores/dvk/ie15.h"

#include <algorithm>
#include <span>
#include <string_view>

namespace vitrine::cores::dvk {
namespace {

constexpr int kShiftLine = 4;
constexpr std::uint32_t kCtrlBit = 1;
constexpr std::uint32_t kShiftBit = 2;
constexpr std::uint32_t kSetupBit = 4;

// Its repeat: estimates.
constexpr int kRepeatDelay = 25;
constexpr int kRepeatFrames = 4;

constexpr int kContactShift = 5; // 32 contacts to a line of the matrix

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

// What the PROM holds for the first sixteen contacts of the four rows: Cyrillic, Latin, and both with the shift.
constexpr std::array<std::string_view, 16> kCharacters = {
    ";1234567890-.789",   "jcukeng{}zh:.456",   "fywaproldv|.\x7F" "123", "q~smitxb`,/\x7F 00,",
    ";1234567890-.789",   "JCUKENG[]ZH:.456",   "FYWAPROLDV\\.\x7F" "123", "Q^SMITXB@,/_ 00,",
    "+!\"#$%&'()0=.789",  "JCUKENG[]ZH*.456",   "FYWAPROLDV\\>\x7F" "123", "Q^SMITXB@<?_ 00,",
    "+!\"#$%&'()0=.789",  "jcukeng{}zh*.456",   "fywaproldv|>\x7F" "123", "q~smitxb`<?\x7F 00,"};
// And for the other eight, whatever the shift.
constexpr std::array<std::array<std::uint8_t, 8>, 4> kControls = {{
    {0x18, 0x09, 0x0C, 0x1F, 0x0B, 0x15, 0x1C, 0x0D},
    {0x0A, 0x0D, 0x10, 0x01, 0x1B, 0x1A, 0x08, 0x19},
    {0x7F, 0x7F, 0x1E, 0x11, 0x06, 0x14, 0x1D, 0x13},
    {0x0E, 0x0F, 0x7F, 0x7F, 0x7F, 0x16, 0x02, 0x12},
}};
constexpr std::size_t kCharacterContacts = 16;

std::uint16_t key_of(std::size_t row, std::size_t contact, bool latin, bool shift, bool ctrl) {
  constexpr std::size_t kLatinRows = 4;
  constexpr std::size_t kShiftedRows = 8;
  std::uint8_t code = 0;
  if (contact < kCharacterContacts) {
    code = static_cast<std::uint8_t>(kCharacters[row + (latin ? kLatinRows : 0) + (shift ? kShiftedRows : 0)][contact]);
  } else {
    code = kControls[row][contact - kCharacterContacts];
  }
  if (ctrl) {
    code &= 0x1F;
  }
  const bool keypad = (contact >= 13 && contact < 16) || contact >= 21;
  return static_cast<std::uint16_t>(code | (keypad ? Ie15Terminal::kKeypadKey : 0));
}

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }
// `contact` counts from 0 in its row of the matrix.
MatrixKey key(int row, int contact, const char* control, const char* label, const char* shifted, const char* third,
              const char* host, float width = 1.0f, std::uint8_t look = MatrixKey::kPlain) {
  return {control, label, shifted, third, row, contact, host, width, look};
}
MatrixKey dark(int row, int contact, const char* control, const char* label, const char* host, float width = 1.0f) {
  return key(row, contact, control, label, "", "", host, width, kModifier);
}

const std::vector<MatrixRow>& rows() {
  static const std::vector<MatrixRow> kRows = {
      {{key(0, 0, "Key ;", ";", "+", "", ";"),
        key(0, 1, "Key 1", "1", "!", "", "1"),
        key(0, 2, "Key 2", "2", "\"", "", "2"),
        key(0, 3, "Key 3", "3", "#", "", "3"),
        key(0, 4, "Key 4", "4", "$", "", "4"),
        key(0, 5, "Key 5", "5", "%", "", "5"),
        key(0, 6, "Key 6", "6", "&", "", "6"),
        key(0, 7, "Key 7", "7", "'", "", "7"),
        key(0, 8, "Key 8", "8", "(", "", "8"),
        key(0, 9, "Key 9", "9", ")", "", "9"),
        key(0, 10, "Key 0", "0", "", "", "0"),
        key(0, 11, "Key -", "-", "=", "", "-"),
        dark(0, 16, "Key VT", "ТАБ", "F23, F24"),
        dark(0, 17, "Key Tab", "ГТ", "Tab"),
        gap(0.5f),
        key(0, 13, "Key Keypad 7", "7", "", "", "Keypad 7"),
        key(0, 14, "Key Keypad 8", "8", "", "", "Keypad 8"),
        key(0, 15, "Key Keypad 9", "9", "", "", "Keypad 9"),
        gap(0.5f),
        dark(0, 18, "Key SBR", "СБР", "F13"),
        dark(0, 19, "Key STR", "СТР", "F14"),
        dark(0, 20, "Key STS", "СТС", "F15, Left Alt+T"),
        gap(0.5f),
        dark(0, 21, "Key Begin", "⇤", "End"),
        dark(0, 22, "Key Up", "↑", "Up"),
        dark(0, 23, "Key Keypad Enter", "ВВОД", "Keypad Enter")},
       0.0f},
      {{key(1, 0, "Key J", "J", "", "Й", "J"),
        key(1, 1, "Key C", "C", "", "Ц", "C"),
        key(1, 2, "Key U", "U", "", "У", "U"),
        key(1, 3, "Key K", "K", "", "К", "K"),
        key(1, 4, "Key E", "E", "", "Е", "E"),
        key(1, 5, "Key N", "N", "", "Н", "N"),
        key(1, 6, "Key G", "G", "", "Г", "G"),
        key(1, 7, "Key [", "[", "", "Ш", "["),
        key(1, 8, "Key ]", "]", "", "Щ", "]"),
        key(1, 9, "Key Z", "Z", "", "З", "Z"),
        key(1, 10, "Key H", "H", "", "Х", "H"),
        key(1, 11, "Key :", ":", "*", "", "'"),
        dark(1, 16, "Key LF", "ПС", "F24"),
        gap(1.0f),
        key(1, 13, "Key Keypad 4", "4", "", "", "Keypad 4"),
        key(1, 14, "Key Keypad 5", "5", "", "", "Keypad 5"),
        key(1, 15, "Key Keypad 6", "6", "", "", "Keypad 6"),
        gap(0.5f),
        dark(1, 18, "Key AR1", "АР1", "F16"),
        dark(1, 19, "Key S1", "С1", "F17"),
        dark(1, 20, "Key AR2", "АР2", "Left Alt"),
        gap(0.5f),
        dark(1, 21, "Key Left", "←", "Left"),
        dark(1, 22, "Key Home", "⌂", "Home"),
        dark(1, 23, "Key Right", "→", "Right")},
       0.5f},
      {{key(2, 0, "Key F", "F", "", "Ф", "F"),
        key(2, 1, "Key Y", "Y", "", "Ы", "Y"),
        key(2, 2, "Key W", "W", "", "В", "W"),
        key(2, 3, "Key A", "A", "", "А", "A"),
        key(2, 4, "Key P", "P", "", "П", "P"),
        key(2, 5, "Key R", "R", "", "Р", "R"),
        key(2, 6, "Key O", "O", "", "О", "O"),
        key(2, 7, "Key L", "L", "", "Л", "L"),
        key(2, 8, "Key D", "D", "", "Д", "D"),
        key(2, 9, "Key V", "V", "", "Ж", "V"),
        key(2, 10, "Key \\", "\\", "", "Э", "\\"),
        key(2, 11, "Key .", ".", ">", "", "."),
        dark(2, 12, "Key Delete", "ЗБ", "Backspace"),
        dark(1, 17, "Key Enter", "ВК", "Return", 1.0f),
        gap(0.5f),
        key(2, 13, "Key Keypad 1", "1", "", "", "Keypad 1"),
        key(2, 14, "Key Keypad 2", "2", "", "", "Keypad 2"),
        key(2, 15, "Key Keypad 3", "3", "", "", "Keypad 3"),
        gap(0.5f),
        dark(2, 18, "Key PRD", "ПРД", "F18"),
        dark(2, 19, "Key PRM", "ПРМ", "F19"),
        dark(2, 20, "Key PRS", "ПРС", "F20"),
        gap(0.5f),
        dark(2, 21, "Key Remove", "УДС", "Delete"),
        dark(2, 22, "Key Down", "↓", "Down"),
        dark(2, 23, "Key Insert", "ВСТ", "Insert")},
       0.0f},
      {{key(kShiftLine, 1, "Key Shift", "ВР", "", "", "Left Shift, Right Shift", 1.0f, kShift),
        key(3, 0, "Key Q", "Q", "", "Я", "Q"),
        key(3, 1, "Key ^", "^", "", "Ч", "NonUSBackslash"),
        key(3, 2, "Key S", "S", "", "С", "S"),
        key(3, 3, "Key M", "M", "", "М", "M"),
        key(3, 4, "Key I", "I", "", "И", "I"),
        key(3, 5, "Key T", "T", "", "Т", "T"),
        key(3, 6, "Key X", "X", "", "Ь", "X"),
        key(3, 7, "Key B", "B", "", "Б", "B"),
        key(3, 8, "Key @", "@", "", "Ю", "`"),
        key(3, 9, "Key ,", ",", "<", "", ","),
        key(3, 10, "Key /", "/", "?", "", "/"),
        key(3, 11, "Key _", "_", "", "", "="),
        gap(1.5f),
        key(3, 13, "Key Keypad 0", "0", "", "", "Keypad 0", 2.0f),
        key(3, 15, "Key Keypad ,", ",", "", "", "Keypad ,"),
        gap(4.0f),
        dark(3, 21, "Key Page Down", "СЛЕД", "PageDown, Keypad /"),
        dark(3, 22, "Key Next", "СДВ", "Keypad /"),
        dark(3, 23, "Key Page Up", "ПРЕД", "PageUp")},
       0.0f},
      {{key(kShiftLine, 0, "Key Ctrl", "СУ", "", "", "Left Ctrl", 1.0f, kShift),
        dark(3, 16, "Key Latin", "ЛАТ", "Right Ctrl"), key(3, 12, "Key Space", "", "", "", "Space", 8.0f),
        dark(3, 17, "Key Russian", "РУС", "Right Alt"), dark(kShiftLine, 2, "Key Setup", "СДВ РЕЖ", "F21", 1.5f)},
       1.0f}};
  return kRows;
}

} // namespace

Ie15Keyboard::Ie15Keyboard(emu::ControllerDefinition& controller) : matrix_(controller, rows()) {}

std::map<std::string, std::string> Ie15Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

void Ie15Keyboard::reset() {
  down_.fill(0);
  queue_.fill(0);
  queued_ = 0;
  held_ = -1;
  held_key_ = 0;
  held_frames_ = 0;
  setup_down_ = false;
  setup_ = false;
}

void Ie15Keyboard::send(std::uint16_t key) {
  if (queued_ < kQueue) {
    queue_[queued_] = key;
    ++queued_;
  }
}

int Ie15Keyboard::next() {
  if (queued_ == 0) {
    return -1;
  }
  const int key = queue_[0];
  std::copy(queue_.begin() + 1, queue_.end(), queue_.begin());
  --queued_;
  return key;
}

void Ie15Keyboard::sample(const emu::InputFrame& input, bool latin) {
  matrix_.sample(input);
  const std::uint32_t others = matrix_.line(kShiftLine);
  const bool setup = (others & kSetupBit) != 0;
  if (setup && !setup_down_) {
    setup_ = !setup_;
  }
  setup_down_ = setup;
  for (std::size_t row = 0; row < kRows; ++row) {
    const std::uint32_t now = matrix_.line(row);
    const std::uint32_t pressed = now & ~down_[row];
    down_[row] = now;
    for (std::size_t contact = 0; contact < kCharacterContacts + kControls[row].size(); ++contact) {
      if (((pressed >> contact) & 1) != 0) {
        held_ = static_cast<std::int32_t>((row << kContactShift) | contact);
        held_key_ = key_of(row, contact, latin, (others & kShiftBit) != 0, (others & kCtrlBit) != 0);
        held_frames_ = 0;
        send(held_key_);
      }
    }
  }
  if (held_ < 0) {
    return;
  }
  constexpr std::int32_t kContactMask = (1 << kContactShift) - 1;
  if (((down_[static_cast<std::size_t>(held_ >> kContactShift)] >> (held_ & kContactMask)) & 1) == 0) {
    held_ = -1;
    return;
  }
  ++held_frames_;
  if (held_frames_ >= kRepeatDelay && (held_frames_ - kRepeatDelay) % kRepeatFrames == 0 && queued_ == 0) {
    send(held_key_);
  }
}

void Ie15Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("ie15_keyboard", 1, [&] {
    archive.sync_array("down", std::span(down_));
    archive.sync_array("queue", std::span(queue_));
    archive.sync("queued", queued_);
    archive.sync("held", held_);
    archive.sync("held_key", held_key_);
    archive.sync("held_frames", held_frames_);
    archive.sync("setup_down", setup_down_);
    archive.sync("setup", setup_);
  });
}

} // namespace vitrine::cores::dvk
