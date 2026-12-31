// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Sergey Svishchev
// Derived from: MAME @ db241df3f0 src/mame/pc/kb_poisk1.h and kb_7007_3.h (where each key is in the matrix)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/poisk/keyboard.h"

#include "cores/ibmpc/keyboard_layouts.h"

#include <algorithm>
#include <map>
#include <span>
#include <string>
#include <string_view>

namespace vitrine::cores::poisk {
namespace {

// Both have the keys of IBM's PC, with a few more, but no controller to give them its codes: the ROM does. The code
// here only says which key of ibmpc's table is meant.
struct Contact {
  int code;
  int line;
  int bit;
};

constexpr Contact kPoisk[] = {
    {0x1B, 0, 0},  {0x4C, 0, 1},  {0x27, 0, 3},  {0x4E, 0, 4},  {0x1C, 0, 5},  {0x48, 0, 6},  {0x50, 0, 7},
    {0x0B, 0, 8},  {0x18, 0, 9},  {0x0C, 0, 10}, {0x28, 0, 11}, {0x0D, 1, 0},  {0x4B, 1, 1},  {0x52, 1, 2},
    {0x40, 1, 3},  {0x2B, 1, 4},  {0x0E, 1, 5},  {0x47, 1, 6},  {0x4F, 1, 7},  {0x09, 1, 8},  {0x0A, 1, 9},
    {0x19, 1, 10}, {0x1A, 1, 11}, {0x21, 2, 0},  {0x49, 2, 1},  {0x51, 2, 2},  {0x31, 2, 3},  {0x20, 2, 4},
    {0x1F, 2, 5},  {0x2C, 2, 6},  {0x32, 2, 8},  {0x25, 2, 9},  {0x30, 2, 10}, {0x22, 2, 11}, {0x3C, 3, 0},
    {0x3F, 3, 3},  {0x3B, 3, 4},  {0x01, 3, 5},  {0x29, 3, 6},  {0x07, 3, 8},  {0x08, 3, 9},  {0x3E, 3, 10},
    {0x3D, 3, 11}, {0x12, 4, 0},  {0x3A, 4, 2},  {0x23, 4, 3},  {0x11, 4, 4},  {0x10, 4, 5},  {0x1E, 4, 6},
    {0x24, 4, 8},  {0x17, 4, 9},  {0x14, 4, 10}, {0x13, 4, 11}, {0x2A, 5, 0},  {0x1D, 5, 2},  {0x2E, 5, 3},
    {0x2D, 5, 4},  {0x38, 5, 5},  {0x36, 5, 7},  {0x34, 5, 8},  {0x33, 5, 9},  {0x2F, 5, 10}, {0x39, 5, 11},
    {0x45, 6, 1},  {0x53, 6, 2},  {0x4A, 6, 4},  {0x43, 6, 5},  {0x46, 6, 6},  {0x4D, 6, 7},  {0x26, 6, 8},
    {0x41, 6, 9},  {0x35, 6, 10}, {0x42, 6, 11}, {0x04, 7, 0},  {0x37, 7, 1},  {0x0F, 7, 2},  {0x15, 7, 3},
    {0x03, 7, 4},  {0x44, 7, 5},  {0x02, 7, 6},  {0x16, 7, 9},  {0x06, 7, 10}, {0x05, 7, 11}};

constexpr Contact kMs1502[] = {
    {0x4A, 0, 0},  {0x46, 0, 1},  {0x36, 0, 3},  {0x2A, 0, 4},  {0x47, 0, 5},  {0x48, 0, 6},  {0x49, 0, 7},
    {0x01, 1, 0},  {0x0F, 1, 1},  {0x1D, 1, 2},  {0x38, 1, 3},  {0x52, 1, 5},  {0x53, 1, 6},  {0x4E, 1, 7},
    {0x02, 2, 0},  {0x10, 2, 1},  {0x1E, 2, 2},  {0x2C, 2, 3},  {0x3A, 2, 4},  {0x4F, 2, 5},  {0x50, 2, 6},
    {0x51, 2, 7},  {0x3B, 3, 0},  {0x03, 3, 1},  {0x11, 3, 2},  {0x1F, 3, 3},  {0x2D, 3, 4},  {0x4B, 3, 5},
    {0x4C, 3, 6},  {0x4D, 3, 7},  {0x3C, 4, 0},  {0x04, 4, 1},  {0x12, 4, 2},  {0x20, 4, 3},  {0x2E, 4, 4},
    {0x45, 4, 5},  {0x42, 4, 6},  {0x43, 4, 7},  {0x3D, 5, 0},  {0x05, 5, 1},  {0x13, 5, 2},  {0x21, 5, 3},
    {0x2F, 5, 4},  {0x0E, 5, 5},  {0x41, 5, 6},  {0x40, 5, 7},  {0x06, 6, 0},  {0x14, 6, 1},  {0x22, 6, 2},
    {0x30, 6, 3},  {0x39, 6, 4},  {0x1C, 6, 6},  {0x37, 6, 7},  {0x3E, 7, 0},  {0x07, 7, 1},  {0x15, 7, 2},
    {0x23, 7, 3},  {0x31, 7, 4},  {0x2B, 7, 7},  {0x3F, 8, 0},  {0x08, 8, 1},  {0x16, 8, 2},  {0x24, 8, 3},
    {0x32, 8, 4},  {0x29, 8, 5},  {0x1B, 8, 6},  {0x0D, 8, 7},  {0x09, 9, 0},  {0x17, 9, 1},  {0x25, 9, 2},
    {0x33, 9, 3},  {0x28, 9, 5},  {0x1A, 9, 6},  {0x0C, 9, 7},  {0x0A, 10, 0}, {0x18, 10, 1}, {0x26, 10, 2},
    {0x34, 10, 3}, {0x35, 10, 4}, {0x27, 10, 5}, {0x19, 10, 6}, {0x0B, 10, 7}, {0x44, 11, 2}};

// The Russian typewriter's letters.
struct Letter {
  int code;
  const char* cyrillic;
};
constexpr Letter kLetters[] = {
    {0x10, "Й"}, {0x11, "Ц"}, {0x12, "У"}, {0x13, "К"}, {0x14, "Е"}, {0x15, "Н"}, {0x16, "Г"}, {0x17, "Ш"},
    {0x18, "Щ"}, {0x19, "З"}, {0x1A, "Х"}, {0x1B, "Ъ"}, {0x1E, "Ф"}, {0x1F, "Ы"}, {0x20, "В"}, {0x21, "А"},
    {0x22, "П"}, {0x23, "Р"}, {0x24, "О"}, {0x25, "Л"}, {0x26, "Д"}, {0x27, "Ж"}, {0x28, "Э"}, {0x2C, "Я"},
    {0x2D, "Ч"}, {0x2E, "С"}, {0x2F, "М"}, {0x30, "И"}, {0x31, "Т"}, {0x32, "Ь"}, {0x33, "Б"}, {0x34, "Ю"}};

const char* cyrillic_of(int code) {
  const auto letter = std::ranges::find(kLetters, code, &Letter::code);
  return letter == std::end(kLetters) ? "" : letter->cyrillic;
}

// "Key A" and so on, as an IBM PC's are named; the table of the keyboard only points to them.
const char* control_of(const ibmpc::Key& key) {
  static const std::map<int, std::string> kControls = [] {
    std::map<int, std::string> controls;
    for (const ibmpc::Key& each : ibmpc::keyboard_keys(ibmpc::KeyboardKind::kPc83).keys) {
      controls.emplace(each.code, ibmpc::key_control(each));
    }
    return controls;
  }();
  return kControls.at(key.code).c_str();
}

std::uint8_t look_of(const ibmpc::Key& key) {
  constexpr int kLeftShift = 0x2A;
  constexpr int kRightShift = 0x36;
  constexpr int kControl = 0x1D;
  constexpr int kAlt = 0x38;
  if (key.code == kLeftShift || key.code == kRightShift || key.code == kControl || key.code == kAlt) {
    return MatrixKey::kShift;
  }
  return key.grey ? MatrixKey::kModifier : MatrixKey::kPlain;
}

std::vector<MatrixRow> make_rows(std::span<const Contact> contacts) {
  const ibmpc::KeyboardKeys keyboard = ibmpc::keyboard_keys(ibmpc::KeyboardKind::kPc83);
  std::vector<MatrixRow> rows(keyboard.rows);
  for (const ibmpc::Key& key : keyboard.keys) {
    const auto contact = std::ranges::find(contacts, key.code, &Contact::code);
    MatrixKey place{.width = key.width};
    if (key.code != 0 && contact != contacts.end()) {
      place = {.control = control_of(key),
               .label = key.legend,
               .shifted = key.shifted,
               .third = cyrillic_of(key.code),
               .line = contact->line,
               .bit = contact->bit,
               .host = key.host,
               .width = key.width,
               .look = look_of(key)};
    }
    rows[static_cast<std::size_t>(key.row)].keys.push_back(place);
  }
  return rows;
}

} // namespace

std::vector<MatrixRow> poisk_keys() {
  std::vector<MatrixRow> rows = make_rows(kPoisk);
  auto& last = rows.back().keys;
  last.push_back({.width = 0.5F});
  last.push_back(
      {.control = "Key Cyrillic", .label = "Рус", .line = 5, .bit = 1, .host = "Right Alt", .look = MatrixKey::kShift});
  last.push_back({.control = "Key Right Alt",
                  .label = "Alt",
                  .line = 5,
                  .bit = 6,
                  .host = "Right GUI",
                  .look = MatrixKey::kShift});
  last.push_back(
      {.control = "Key Pause", .label = "Pause", .line = 3, .bit = 7, .host = "Pause", .look = MatrixKey::kModifier});
  last.push_back({.control = "Key Ukrainian I", .label = "І", .line = 7, .bit = 7, .host = "NonUSBackslash"});
  last.push_back({.control = "Key Ukrainian Yi", .label = "Ї", .line = 4, .bit = 7, .host = "Application"});
  return rows;
}

// As it lies on the machine: its function keys are along the top, and it has arrow keys beside the keypad's, which
// leaves the host's arrows to them.
std::vector<MatrixRow> ms1502_keys() {
  std::map<int, MatrixKey> keys;
  for (const MatrixRow& row : make_rows(kMs1502)) {
    for (const MatrixKey& key : row.keys) {
      const auto contact = std::ranges::find_if(
          kMs1502, [&](const Contact& each) { return each.line == key.line && each.bit == key.bit; });
      if (*key.control != 0 && contact != std::end(kMs1502)) {
        keys.emplace(contact->code, key);
      }
    }
  }
  keys.at(0x48).host = "Keypad 8";
  keys.at(0x4B).host = "Keypad 4";
  keys.at(0x4D).host = "Keypad 6";
  keys.at(0x50).host = "Keypad 2";

  std::vector<MatrixRow> rows;
  const auto gap = [&](float width) { rows.back().keys.push_back({.width = width}); };
  const auto put = [&](int code, float width = 1.0F) {
    MatrixKey key = keys.at(code);
    key.width = width;
    rows.back().keys.push_back(key);
  };
  const auto put_all = [&](int first, int last) {
    for (int code = first; code <= last; ++code) {
      put(code);
    }
  };
  const auto put_own = [&](const char* control, const char* label, int line, int bit, const char* host) {
    rows.back().keys.push_back(
        {.control = control, .label = label, .line = line, .bit = bit, .host = host, .look = MatrixKey::kModifier});
  };

  rows.emplace_back();
  put_all(0x3B, 0x3F); // F1 to F5
  gap(4.0F);
  put_all(0x40, 0x42);
  gap(3.5F);
  put_all(0x43, 0x44);

  rows.emplace_back();
  put_all(0x01, 0x0D); // Esc to =
  put(0x37);
  put(0x0E);
  gap(0.5F);
  put(0x45);
  put(0x46);
  put(0x4A);

  rows.emplace_back();
  put(0x0F, 1.5F);
  put_all(0x10, 0x1B); // Q to ]
  put(0x2B, 1.5F);
  gap(0.5F);
  put_all(0x47, 0x49);

  rows.emplace_back();
  put(0x1D, 1.75F);
  put_all(0x1E, 0x29); // A to `
  put(0x1C, 1.25F);
  gap(0.5F);
  put_all(0x4B, 0x4D);

  rows.emplace_back();
  put_own("Key Rus/Lat", "Рус Lat", 1, 4, "Right Alt");
  put(0x38);
  put_all(0x2C, 0x35); // Z to /
  put_own("Key Left", "\u2190", 9, 4, "Left");
  put_own("Key Up", "\u2191", 7, 6, "Up");
  put_own("Key Right", "\u2192", 6, 5, "Right");
  gap(0.5F);
  put_all(0x4F, 0x51);

  rows.emplace_back();
  put(0x2A, 2.0F);
  put(0x3A);
  put(0x39, 7.0F);
  put(0x36, 3.0F);
  put_own("Key Down", "\u2193", 7, 5, "Down");
  gap(1.5F);
  put_all(0x52, 0x53);
  put(0x4E);
  return rows;
}

} // namespace vitrine::cores::poisk
