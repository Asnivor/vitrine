// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The codes and what they mean were read out of the КСМ's ROM, which has a table of them; the places of the keys are
// the LK201's, whose copy the keyboard is, with the Soviet standard's letters.

#include "cores/dvk/keyboard.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::dvk {
namespace {

constexpr int kShiftCode = 0xAE;
constexpr int kCtrlCode = 0xAF;
constexpr int kAllUp = 0xB3;
constexpr int kRepeat = 0xB4;

// The LK201's usual repeat: after half a second, about thirty times a second.
constexpr int kRepeatDelay = 25;
constexpr int kRepeatFrames = 2;

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }
MatrixKey key(int code, const char* control, const char* label, const char* shifted, const char* third,
              const char* host, float width = 1.0f, std::uint8_t look = MatrixKey::kPlain) {
  return {control, label, shifted, third, code >> 3, code & 7, host, width, look};
}
MatrixKey dark(int code, const char* control, const char* label, const char* host, float width = 1.0f) {
  return key(code, control, label, "", "", host, width, kModifier);
}

const std::vector<MatrixRow>& rows() {
  static const std::vector<MatrixRow> kRows = {
      {{dark(0x56, "Key Hold", "СТОП КАДР", "F13"), dark(0x57, "Key Print", "ПЕЧ КАДР", "PrintScreen"),
        dark(0x58, "Key Pause", "ПАУЗА", "F14"), dark(0x59, "Key Setup", "УСТ РЕЖ", "F15"),
        dark(0x5A, "Key F5", "Ф5", "F16"), gap(0.5f), dark(0x64, "Key Interrupt", "ПРЕРЫВ", "F17"),
        dark(0x65, "Key Resume", "ПРОДОЛЖ", "F18"), dark(0x66, "Key Cancel", "ОТМЕН", "F19"),
        dark(0x67, "Key Main", "ОСН КАДР", "F20"), dark(0x68, "Key Exit", "ВЫХОД", "F21"), gap(0.5f),
        dark(0x71, "Key AR2", "АР2", "Left Alt"), dark(0x72, "Key BS", "ВШ", "F22"), dark(0x73, "Key LF", "ПС", "F23"),
        dark(0x74, "Key Options", "ДОП ВАР", "F24"), gap(0.5f), dark(0x7C, "Key Help", "ПМ", "Application"),
        dark(0x7D, "Key Do", "ИСП", "Right Ctrl", 2.0f)},
       0.0f},
      {{key(0xBF, "Key ;", ";", "+", "", ";"),
        key(0xC0, "Key 1", "1", "!", "", "1"),
        key(0xC5, "Key 2", "2", "\"", "", "2"),
        key(0xCB, "Key 3", "3", "#", "", "3"),
        key(0xD0, "Key 4", "4", "$", "", "4"),
        key(0xD6, "Key 5", "5", "%", "", "5"),
        key(0xDB, "Key 6", "6", "&", "", "6"),
        key(0xE0, "Key 7", "7", "'", "", "7"),
        key(0xE5, "Key 8", "8", "(", "", "8"),
        key(0xEA, "Key 9", "9", ")", "", "9"),
        key(0xEF, "Key 0", "0", "", "", "0"),
        key(0xF9, "Key -", "-", "=", "", "-"),
        key(0xCA, "Key /", "/", "?", "", "/"),
        dark(0xBC, "Key Delete", "ЗБ", "Backspace", 1.5f),
        gap(0.5f),
        dark(0x8A, "Key Find", "НТ", "Home"),
        dark(0x8B, "Key Insert", "ВСТ", "Insert"),
        dark(0x8C, "Key Remove", "УДАЛ", "Delete"),
        gap(0.5f),
        key(0xA1, "Key PF1", "ПФ1", "", "", "Numlock"),
        key(0xA2, "Key PF2", "ПФ2", "", "", "Keypad /"),
        key(0xA3, "Key PF3", "ПФ3", "", "", "Keypad *"),
        key(0xA4, "Key PF4", "ПФ4", "", "", "Keypad -")},
       0.0f},
      {{dark(0xBE, "Key Tab", "ТАБ", "Tab", 1.5f),
        key(0xC1, "Key J", "J", "", "Й", "J"),
        key(0xC6, "Key C", "C", "", "Ц", "C"),
        key(0xCC, "Key U", "U", "", "У", "U"),
        key(0xD1, "Key K", "K", "", "К", "K"),
        key(0xD7, "Key E", "E", "", "Е", "E"),
        key(0xDC, "Key N", "N", "", "Н", "N"),
        key(0xE1, "Key G", "G", "", "Г", "G"),
        key(0xE6, "Key [", "[", "{", "Ш", "["),
        key(0xEB, "Key ]", "]", "}", "Щ", "]"),
        key(0xF0, "Key Z", "Z", "", "З", "Z"),
        key(0xF6, "Key H", "H", "", "Х", "H"),
        key(0xFA, "Key :", ":", "*", "", "'"),
        dark(0xBD, "Key Enter", "ВК", "Return", 2.0f),
        gap(0.5f),
        dark(0x8D, "Key Select", "ВЫБР", "End"),
        dark(0x8E, "Key Previous", "ПРЕД", "PageUp"),
        dark(0x8F, "Key Next", "СЛЕД", "PageDown"),
        gap(0.5f),
        key(0x9D, "Key Keypad 7", "7", "", "", "Keypad 7"),
        key(0x9E, "Key Keypad 8", "8", "", "", "Keypad 8"),
        key(0x9F, "Key Keypad 9", "9", "", "", "Keypad 9"),
        key(0xA0, "Key Keypad -", "-", "", "", "Keypad Plus")},
       0.0f},
      {{key(kCtrlCode, "Key Ctrl", "СУ", "", "", "Left Ctrl", 1.0f, kShift),
        dark(0xB0, "Key Lock", "ФКС", "CapsLock", 0.75f),
        key(0xC2, "Key F", "F", "", "Ф", "F"),
        key(0xC7, "Key Y", "Y", "", "Ы", "Y"),
        key(0xCD, "Key W", "W", "", "В", "W"),
        key(0xD2, "Key A", "A", "", "А", "A"),
        key(0xD8, "Key P", "P", "", "П", "P"),
        key(0xDD, "Key R", "R", "", "Р", "R"),
        key(0xE2, "Key O", "O", "", "О", "O"),
        key(0xE7, "Key L", "L", "", "Л", "L"),
        key(0xEC, "Key D", "D", "", "Д", "D"),
        key(0xF2, "Key V", "V", "", "Ж", "V"),
        key(0xFB, "Key \\", "\\", "|", "Э", "\\"),
        key(0xF7, "Key .", ".", ">", "", "."),
        key(0xC4, "Key Hard Sign", "", "", "Ъ", "#", 0.75f),
        gap(1.5f),
        dark(0xAA, "Key Up", "↑", "Up"),
        gap(1.5f),
        key(0x99, "Key Keypad 4", "4", "", "", "Keypad 4"),
        key(0x9A, "Key Keypad 5", "5", "", "", "Keypad 5"),
        key(0x9B, "Key Keypad 6", "6", "", "", "Keypad 6"),
        key(0x9C, "Key Keypad ,", ",", "", "", "")},
       0.0f},
      {{key(kShiftCode, "Key Shift", "ВР", "", "", "Left Shift, Right Shift", 1.25f, kShift),
        dark(0xB2, "Key Rus/Lat", "РУС", "Right Alt"),
        key(0xC3, "Key Q", "Q", "", "Я", "Q"),
        key(0xC8, "Key ^", "^", "~", "Ч", "NonUSBackslash"),
        key(0xCE, "Key S", "S", "", "С", "S"),
        key(0xD3, "Key M", "M", "", "М", "M"),
        key(0xD9, "Key I", "I", "", "И", "I"),
        key(0xDE, "Key T", "T", "", "Т", "T"),
        key(0xE3, "Key X", "X", "", "Ь", "X"),
        key(0xE8, "Key B", "B", "", "Б", "B"),
        key(0xED, "Key @", "@", "`", "Ю", "`"),
        key(0xF3, "Key ,", ",", "<", "", ","),
        key(0xF1, "Key _", "_", "", "", "="),
        key(kShiftCode, "Key Shift", "ВР", "", "", "Left Shift, Right Shift", 1.25f, kShift),
        gap(0.5f),
        dark(0xA7, "Key Left", "←", "Left"),
        dark(0xA9, "Key Down", "↓", "Down"),
        dark(0xA8, "Key Right", "→", "Right"),
        gap(0.5f),
        key(0x96, "Key Keypad 1", "1", "", "", "Keypad 1"),
        key(0x97, "Key Keypad 2", "2", "", "", "Keypad 2"),
        key(0x98, "Key Keypad 3", "3", "", "", "Keypad 3"),
        dark(0x95, "Key Keypad Enter", "ВВОД", "Keypad Enter")},
       0.0f},
      {{dark(0xB1, "Key Compose", "КМП", "ScrollLock", 1.5f), key(0xD4, "Key Space", "", "", "", "Space", 9.0f),
        gap(5.5f), key(0x92, "Key Keypad 0", "0", "", "", "Keypad 0", 2.0f),
        key(0x94, "Key Keypad .", ".", "", "", "Keypad .")},
       2.0f}};
  return kRows;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) : matrix_(controller, rows()) {}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

void Keyboard::reset() {
  down_.fill(0);
  queue_.fill(0);
  queued_ = 0;
  held_ = 0;
  held_frames_ = 0;
}

void Keyboard::send(int code) {
  if (queued_ < kQueue) {
    queue_[queued_] = static_cast<std::uint8_t>(code);
    ++queued_;
  }
}

int Keyboard::next() {
  if (queued_ == 0) {
    return -1;
  }
  const int code = queue_[0];
  std::copy(queue_.begin() + 1, queue_.end(), queue_.begin());
  --queued_;
  return code;
}

void Keyboard::sample(const emu::InputFrame& input) {
  matrix_.sample(input);
  constexpr auto kShiftLine = static_cast<std::size_t>(kShiftCode >> 3);
  constexpr std::uint32_t kShifts = (1u << (kShiftCode & 7)) | (1u << (kCtrlCode & 7)); // both are on this line
  const std::uint32_t shifts = matrix_.line(kShiftLine) & kShifts;
  const std::uint32_t before = down_[kShiftLine] & kShifts;
  // the shifts first, for the keys pressed with them
  for (const int code : {kShiftCode, kCtrlCode}) {
    if (((shifts & ~before) >> (code & 7) & 1) != 0) {
      send(code);
    }
  }
  for (std::size_t line = 0; line < kLines; ++line) {
    const std::uint32_t now = matrix_.line(line);
    const std::uint32_t pressed = now & ~down_[line] & ~(line == kShiftLine ? kShifts : 0u);
    down_[line] = now;
    for (std::size_t contact = 0; contact < 8; ++contact) {
      if (((pressed >> contact) & 1) != 0) {
        held_ = static_cast<std::uint8_t>(line * 8 + contact);
        held_frames_ = 0;
        send(held_);
      }
    }
  }
  if (before != 0 && shifts == 0) {
    send(kAllUp);
  }
  if (held_ == 0) {
    return;
  }
  if (((down_[held_ >> 3] >> (held_ & 7)) & 1) == 0) {
    held_ = 0;
    return;
  }
  ++held_frames_;
  if (held_frames_ >= kRepeatDelay && (held_frames_ - kRepeatDelay) % kRepeatFrames == 0) {
    send(kRepeat);
  }
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("down", std::span(down_));
    archive.sync_array("queue", std::span(queue_));
    archive.sync("queued", queued_);
    archive.sync("held", held_);
    archive.sync("held_frames", held_frames_);
  });
}

} // namespace vitrine::cores::dvk
