// SPDX-License-Identifier: LGPL-3.0-or-later
// Copyright (C) UKNCBTL contributors
// Derived from: UKNCBTL @ 0c3e44a468 emulator/emubase/Board.cpp and Memory.cpp (how the keys are scanned) and
// emulator/Keyboard.cpp and KeyboardView.cpp (the keys' codes)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The rows and legends are the machine's, from photographs.

#include "cores/uknc/keyboard.h"

#include <span>

namespace vitrine::cores::uknc {
namespace {

constexpr std::uint16_t kReady = 0200;
constexpr std::uint16_t kEnable = 0100;
constexpr std::size_t kNumber = 3;
constexpr std::uint16_t kVector = 0300;

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

// A key by the code it sends: the row in the low four bits and the column above.
MatrixKey key(int code, const char* control, const char* label, const char* shifted, const char* third,
              const char* host, float width = 1.0f, std::uint8_t look = MatrixKey::kPlain) {
  return {control, label, shifted, third, code & 0x0F, code >> 4, host, width, look};
}
MatrixKey dark(int code, const char* control, const char* label, const char* host, float width = 1.0f) {
  return key(code, control, label, "", "", host, width, kModifier);
}

const std::vector<MatrixRow>& rows() {
  static const std::vector<MatrixRow> kRows = {
      {{dark(0010, "Key K1", "К1", "Insert", 1.5f), dark(0011, "Key K2", "К2", "Home", 1.5f),
        dark(0012, "Key K3", "К3", "PageUp", 1.5f), dark(0014, "Key K4", "К4", "Delete", 1.5f),
        dark(0015, "Key K5", "К5", "Right Alt", 1.5f), gap(3.5f), dark(0172, "Key Help", "ПОМ", "PageDown", 1.5f),
        dark(0152, "Key Setup", "УСТ", "PrintScreen", 1.5f), dark(0151, "Key Execute", "ИСП", "Right Ctrl", 1.5f),
        gap(1.0f), dark(0171, "Key Clear", "СБРОС", "Application", 1.5f),
        key(0004, "Key Stop", "СТОП", "", "", "End", 1.5f, kAccent)},
       0.0f},
      {{dark(0006, "Key Alternate", "АР2", "Left Alt"), key(0007, "Key ;", ";", "+", "", ";"),
        key(0030, "Key 1", "1", "!", "", "1"), key(0031, "Key 2", "2", "\"", "", "2"),
        key(0032, "Key 3", "3", "#", "", "3"), key(0013, "Key 4", "4", "¤", "", "4"),
        key(0034, "Key 5", "5", "%", "", "5"), key(0035, "Key 6", "6", "&", "", "6"),
        key(0016, "Key 7", "7", "'", "", "7"), key(0017, "Key 8", "8", "(", "", "8"),
        key(0177, "Key 9", "9", ")", "", "9"), key(0176, "Key 0", "0", "", "", "0"),
        key(0175, "Key -", "-", "=", "", "-"), key(0173, "Key /", "/", "?", "", "/"),
        dark(0132, "Key Backspace", "⌫", "Backspace", 1.5f), gap(1.0f),
        key(0131, "Key Keypad +", "+", "×", "", "Keypad Plus"), key(0025, "Key Keypad -", "-", "÷", "", "Keypad -"),
        key(0005, "Key Keypad ,", ",", "", "", "Keypad *")},
       0.0f},
      {{dark(0026, "Key Tab", "ТАБ", "Tab", 1.5f), key(0027, "Key J", "J", "", "Й", "J"),
        key(0050, "Key C", "C", "", "Ц", "C"), key(0051, "Key U", "U", "", "У", "U"),
        key(0052, "Key K", "K", "", "К", "K"), key(0033, "Key E", "E", "", "Е", "E"),
        key(0054, "Key N", "N", "", "Н", "N"), key(0055, "Key G", "G", "", "Г", "G"),
        key(0036, "Key [", "[", "{", "Ш", "["), key(0037, "Key ]", "]", "}", "Щ", "]"),
        key(0157, "Key Z", "Z", "", "З", "Z"), key(0156, "Key H", "H", "", "Х", "H"),
        key(0155, "Key _", "_", "", "Ъ", "="), key(0174, "Key :", ":", "*", "", "'"),
        dark(0153, "Key Enter", "↵", "Return"), gap(1.0f), key(0125, "Key Keypad 7", "7", "", "", "Keypad 7"),
        key(0145, "Key Keypad 8", "8", "", "", "Keypad 8"), key(0165, "Key Keypad 9", "9", "", "", "Keypad 9")},
       0.0f},
      {{key(0046, "Key Ctrl", "УПР", "", "", "Left Ctrl", 1.75f, kShift), key(0047, "Key F", "F", "", "Ф", "F"),
        key(0070, "Key Y", "Y", "", "Ы", "Y"), key(0071, "Key W", "W", "", "В", "W"),
        key(0072, "Key A", "A", "", "А", "A"), key(0053, "Key P", "P", "", "П", "P"),
        key(0074, "Key R", "R", "", "Р", "R"), key(0075, "Key O", "O", "", "О", "O"),
        key(0056, "Key L", "L", "", "Л", "L"), key(0057, "Key D", "D", "", "Д", "D"),
        key(0137, "Key V", "V", "", "Ж", "V"), key(0136, "Key \\", "\\", "|", "Э", "\\"),
        key(0135, "Key .", ".", ">", "", "."), dark(0153, "Key Enter", "ВВОД", "Return", 1.75f), gap(1.0f),
        key(0130, "Key Keypad 4", "4", "", "", "Keypad 4"), key(0150, "Key Keypad 5", "5", "", "", "Keypad 5"),
        key(0170, "Key Keypad 6", "6", "", "", "Keypad 6")},
       0.0f},
      {{dark(0106, "Key Alphabet", "АЛФ", "CapsLock", 1.25f),
        dark(0066, "Key Graphics", "ГРАФ", "Numlock"),
        key(0067, "Key Q", "Q", "", "Я", "Q"),
        key(0110, "Key ^", "^", "‾", "Ч", "NonUSBackslash"),
        key(0111, "Key S", "S", "", "С", "S"),
        key(0112, "Key M", "M", "", "М", "M"),
        key(0073, "Key I", "I", "", "И", "I"),
        key(0114, "Key T", "T", "", "Т", "T"),
        key(0115, "Key X", "X", "", "Ь", "X"),
        key(0076, "Key B", "B", "", "Б", "B"),
        key(0077, "Key @", "@", "`", "Ю", "`"),
        key(0117, "Key ,", ",", "<", "", ","),
        gap(0.25f),
        dark(0116, "Key Left", "←", "Left"),
        dark(0154, "Key Up", "↑", "Up"),
        dark(0133, "Key Right", "→", "Right"),
        gap(1.0f),
        key(0127, "Key Keypad 1", "1", "", "", "Keypad 1"),
        key(0147, "Key Keypad 2", "2", "", "", "Keypad 2"),
        key(0167, "Key Keypad 3", "3", "", "", "Keypad 3")},
       0.0f},
      {{key(0105, "Key Shift", "⇧", "", "", "Left Shift, Right Shift", 2.0f, kShift),
        dark(0107, "Key Lock", "ФИКС", "ScrollLock", 1.25f), key(0113, "Key Space", "", "", "", "Space", 7.25f),
        key(0105, "Key Shift", "⇧", "", "", "Left Shift, Right Shift", 2.0f, kShift), gap(1.0f),
        dark(0134, "Key Down", "↓", "Down"), gap(2.0f), key(0126, "Key Keypad 0", "0", "", "", "Keypad 0"),
        key(0146, "Key Keypad .", ".", "", "", "Keypad ."),
        key(0166, "Key Keypad Enter", "ВВОД", "", "", "Keypad Enter")},
       0.0f}};
  return kRows;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) : matrix_(controller, rows()) {}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

void Keyboard::reset() {
  place_ = 0;
  status_ = 0;
  data_ = 0;
  down_.fill(false);
}

void Keyboard::scan(VectorRequests& requests) {
  if ((status_ & kReady) != 0) {
    return;
  }
  const std::size_t row = place_ & 0x0Fu;
  const std::uint32_t contacts = matrix_.line(row);
  data_ = place_;
  if ((place_ & 0x80) == 0) {
    if (!down_[row] && ((contacts >> (place_ >> 4)) & 1) != 0) {
      down_[row] = true;
      found(requests);
    }
  } else if (down_[row] && contacts == 0) {
    down_[row] = false;
    data_ = place_ & 0x8F;
    found(requests);
  }
  ++place_;
}

void Keyboard::found(VectorRequests& requests) {
  status_ |= kReady;
  if ((status_ & kEnable) != 0) {
    requests.raise(kNumber, kVector);
  }
}

void Keyboard::write_status(std::uint16_t value, VectorRequests& requests) {
  if ((value & kEnable) == 0) {
    requests.withdraw(kNumber);
  } else if ((status_ & kEnable) == 0 && (status_ & kReady) != 0) {
    requests.raise(kNumber, kVector);
  }
  status_ = static_cast<std::uint16_t>((status_ & ~kEnable) | (value & kEnable));
}

std::uint16_t Keyboard::read_data(VectorRequests& requests) {
  const std::uint16_t value = data_;
  if ((status_ & kReady) != 0) {
    data_ = place_;
  }
  status_ = static_cast<std::uint16_t>(status_ & ~kReady);
  requests.withdraw(kNumber);
  return value;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync("place", place_);
    archive.sync("status", status_);
    archive.sync("data", data_);
    archive.sync_array("down", std::span(down_));
  });
}

} // namespace vitrine::cores::uknc
