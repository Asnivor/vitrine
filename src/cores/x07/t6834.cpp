// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (C) Sandro Ronco
//
// Derived from: MAME @ db241df3f0 src/mame/canon/x07.cpp (BSD-3-Clause), its T6834: the commands and their lengths.

#include "cores/x07/t6834.h"

#include "cores/x07/keyboard.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <string_view>

namespace vitrine::cores::x07 {
namespace {

// The RAM: the function keys' texts, the characters that programs define, the keyboard's buffer and the start program.
constexpr std::size_t kFunctionKeys = 12;
constexpr std::size_t kFunctionKeyPlace[kFunctionKeys] = {0x000, 0x02A, 0x054, 0x07E, 0x0A8, 0x0D2,
                                                          0x100, 0x12A, 0x154, 0x17E, 0x1A8, 0x1D2};
constexpr std::string_view kFunctionKeyText[kFunctionKeys] = {"tim?TIME$\r", "cldCLOAD\"", "locLOCATE ",  "lstLIST ",
                                                              "runRUN\r",    "",           "dat?DATE$\r", "csvCSAVE\"",
                                                              "prtPRINT ",   "slpSLEEP",   "cntCONT\r",   ""};
constexpr std::size_t kLabel = 3; // the text's first letters, which only name the key
constexpr std::size_t kOwnCharacters = 0x200;
constexpr std::size_t kOwnCharactersSize = 0x100; // of each of the two groups, from 80 and from E0
constexpr std::size_t kKeyBuffer = 0x400;
constexpr std::size_t kKeyBufferSize = 0xFF;
constexpr std::size_t kStartProgram = 0x500;
constexpr std::size_t kStartProgramSize = 0x80;

constexpr int kCharacterWidth = 6;
constexpr int kCharacterHeight = 8;
constexpr int kColumns = kLcdWidth / kCharacterWidth;
constexpr int kRows = kLcdHeight / kCharacterHeight;

// A command's bytes with its own number. The marked ones end with a zero.
constexpr std::uint8_t kToZero = 0x80;
constexpr std::uint8_t kLengths[] = {
    1, 1, 1, 1, 1, 3,           4,           3, 1, 2, 9,  1, 9, 1,           1,           2, // 00
    3, 3, 3, 3, 5, 4,           kToZero | 2, 2, 1, 1, 10, 2, 1, kToZero | 1, kToZero | 1, 1, // 10
    1, 1, 1, 1, 4, 1,           1,           3, 2, 1, 2,  1, 1, 1,           1,           1, // 20
    1, 1, 1, 1, 1, kToZero | 2, 1,           1, 1, 1, 1,  1, 1, 1,           1,           1, // 30
    1, 9, 1, 3, 3, 1,           1,                                                           // 40
};

std::size_t length_of(std::uint8_t command) { return command < std::size(kLengths) ? kLengths[command] : 1; }

} // namespace

T6834::T6834(std::span<const std::uint8_t> font, int clock_hz) : font_(font), clock_hz_(clock_hz) {}

void T6834::power_on(const Calendar& now) {
  std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
  reset_function_keys();
  std::copy_n(font_.begin() + 0x400, kOwnCharactersSize, ram_.begin() + kOwnCharacters);
  std::copy_n(font_.begin() + 0x700, kOwnCharactersSize, ram_.begin() + kOwnCharacters + kOwnCharactersSize);
  dots_.fill(0);
  alarm_ = {};
  clock_ = now;
  next_second_ = 0;
  warm_ = false;
  sleep_ = false;
  main_reset();
}

void T6834::main_reset() {
  written_ = read_ = replies_ = replied_ = 0;
  keys_ = 0;
  event_ = 0;
  has_byte_ = false;
  power_off_ = false;
  lcd_on_ = true;
  keyboard_on_ = false;
  click_on_ = true;
  repeats_ = false;
  repeating_ = false;
  function_keys_shown_ = false;
  cursor_on_ = false;
  scroll_first_ = 0;
  scroll_last_ = kRows - 1;
}

void T6834::woken_with(std::span<const std::uint8_t> memory) {
  std::copy_n(memory.begin(), std::min(memory.size(), ram_.size()), ram_.begin());
  warm_ = true;
  sleep_ = false;
}

bool T6834::take_power_off() {
  const bool asked = power_off_;
  power_off_ = false;
  return asked;
}

// ---- bytes to and from the main processor ----

void T6834::write(std::uint8_t value) {
  constexpr std::uint8_t kLast = 0x80; // the main processor's own mark on a command that nothing follows
  if (written_ == 0) {
    value = static_cast<std::uint8_t>(value & ~kLast);
  }
  in_[written_++] = value;
  const std::size_t length = length_of(in_[0]);
  const bool to_zero = (length & kToZero) != 0;
  const bool whole = to_zero ? written_ > (length & ~std::size_t{kToZero}) && value == 0 : written_ == length;
  if (!whole && written_ < kRoom) {
    return;
  }
  replies_ = replied_ = 0;
  read_ = 1;
  execute();
  written_ = 0;
  offer();
}

void T6834::reply(int value) {
  if (replies_ < kRoom) {
    out_[replies_++] = static_cast<std::uint8_t>(value);
  }
}

void T6834::event(std::uint8_t code) {
  event_ = code;
  offer();
}

// Puts the next byte where the main processor finds it: an event before replies, and those before keys.
void T6834::offer() {
  if (has_byte_) {
    return;
  }
  has_byte_ = true;
  if (event_ != 0) {
    kind_ = Kind::Event;
    byte_ = event_;
    event_ = 0;
  } else if (replied_ < replies_) {
    kind_ = Kind::Reply;
    byte_ = out_[replied_++];
  } else if (keys_ > 0) {
    kind_ = Kind::Key;
    byte_ = ram_[kKeyBuffer];
    --keys_;
    std::copy_n(ram_.begin() + kKeyBuffer + 1, keys_, ram_.begin() + kKeyBuffer);
  } else {
    has_byte_ = false;
  }
}

void T6834::taken() {
  has_byte_ = false;
  offer();
}

// ---- commands ----

void T6834::execute() {
  switch (in_[0]) {
  case 0x01:
    read_time();
    break;
  case 0x02: { // the cursor keys as a joystick: 1 is up, and on clockwise
    constexpr std::uint8_t kDirections[16] = {'0', '3', '7', '0', '1', '2', '8', '1', '5', '4', '6', '5'};
    reply(std::max<std::uint8_t>(kDirections[(lines_[kCursorLine] >> 2) & 0x0F], '0'));
    break;
  }
  case 0x03:
    reply((lines_[kFunctionLine] & 0x20) != 0 ? 0x00 : 0xFF);
    break; // F6
  case 0x04:
    reply((lines_[kCursorLine] & 0x40) != 0 ? 0x00 : 0xFF);
    break; // the space bar
  case 0x05: {
    const int low = next();
    reply(read_memory(low | next() << 8));
    break;
  }
  case 0x06: {
    const std::uint8_t value = next();
    const int low = next();
    write_memory(low | next() << 8, value);
    break;
  }
  case 0x07:
    scroll_first_ = next();
    scroll_last_ = next();
    break;
  case 0x08:
    scroll();
    break;
  case 0x09:
    clear_lines((next() % kRows) * kCharacterHeight, kCharacterHeight);
    break;
  case 0x0A:
    set_time();
    break;
  case 0x0B:
    reply(clock_.weekday);
    break;
  case 0x0C:
    std::generate(alarm_.begin(), alarm_.end(), [this] { return next(); });
    break;
  case 0x0F: {
    const std::size_t row = next();
    for (std::size_t x = 0; x < kLcdWidth; ++x) {
      reply(row < kLcdHeight ? dots_[row * kLcdWidth + x] : 0);
    }
    break;
  }
  case 0x10: {
    const std::size_t x = next();
    const std::size_t y = next();
    reply(x < kLcdWidth && y < kLcdHeight && dots_[y * kLcdWidth + x] != 0 ? 0xFF : 0x00);
    break;
  }
  case 0x11:
  case 0x12: {
    const int x = next();
    dot(x, next(), in_[0] == 0x11);
    break;
  }
  case 0x13: {
    const std::size_t x = next();
    const std::size_t y = next();
    if (x < kLcdWidth && y < kLcdHeight) {
      dots_[y * kLcdWidth + x] ^= 1;
    }
    break;
  }
  case 0x14:
    line(in_[1], in_[2], in_[3], in_[4]);
    break;
  case 0x15:
    circle(in_[1], in_[2], in_[3]);
    break;
  case 0x16:
    write_function_key(false);
    break;
  case 0x17:
    read_function_key();
    break;
  case 0x1A: {
    const int code = next();
    const int place = code >= 0xE0 ? (code << 3) - 0x400 : (code << 3) - 0x200;
    if (code >= 0xE0 || (code >= 0x80 && code < 0xA0)) {
      std::copy_n(in_.begin() + 2, kCharacterHeight, ram_.begin() + place);
    }
    break;
  }
  case 0x1B: {
    const int code = next();
    for (int row = 0; row < kCharacterHeight; ++row) {
      reply(font_line((code << 3) + row));
    }
    break;
  }
  case 0x1C:
    std::copy_n(font_.begin() + 0x400, kOwnCharactersSize, ram_.begin() + kOwnCharacters);
    std::copy_n(font_.begin() + 0x700, kOwnCharactersSize, ram_.begin() + kOwnCharacters + kOwnCharactersSize);
    break;
  case 0x1D:
    write_start_program(false);
    break;
  case 0x1E:
    write_start_program(true);
    break;
  case 0x21:
    for (std::size_t index = 0; index < kStartProgramSize; ++index) {
      reply(ram_[kStartProgram + index]);
      if (ram_[kStartProgram + index] == 0) {
        break;
      }
    }
    break;
  case 0x22: { // how the machine came on
    constexpr int kAlways = 0x04;
    constexpr int kSleep = 0x40;
    reply(kAlways | (sleep_ ? kSleep : 0) | (warm_ ? 1 : 0));
    break;
  }
  case 0x23: // off
  case 0x3F: // sleep: the program goes on where it was
    warm_ = true;
    sleep_ = in_[0] == 0x3F;
    power_off_ = true;
    break;
  case 0x24:
    column_ = next();
    row_ = next();
    if (in_[3] != 0) {
      character(column_, row_, in_[3]);
    }
    break;
  case 0x25:
    cursor_on_ = true;
    break;
  case 0x26:
    cursor_on_ = false;
    break;
  case 0x27: { // the lines that are asked for, together
    const int asked = in_[1] | in_[2] << 8;
    int down = 0;
    for (std::size_t index = 0; index < kLines; ++index) {
      down |= ((asked >> index) & 1) != 0 ? lines_[index] : 0;
    }
    reply(down);
    break;
  }
  case 0x28: {
    const Contact contact = contact_of(next());
    reply((lines_[contact.line] & contact.mask) != 0 ? 0x00 : 0xFF);
    break;
  }
  case 0x2B:
    lcd_on_ = false;
    break;
  case 0x2C:
    lcd_on_ = true;
    break;
  case 0x2D:
    keys_ = 0;
    break;
  case 0x2E:
    dots_.fill(0);
    break;
  case 0x2F:
    column_ = row_ = 0;
    break;
  case 0x30:
    function_keys_shown_ = true;
    draw_function_keys();
    break;
  case 0x31:
    function_keys_shown_ = false;
    clear_lines((kRows - 1) * kCharacterHeight, kCharacterHeight);
    break;
  case 0x32:
    repeats_ = true;
    break;
  case 0x33:
    repeats_ = false;
    break;
  case 0x35:
    write_function_key(true);
    break;
  case 0x36:
    std::for_each(alarm_.begin(), alarm_.end(), [this](std::uint8_t part) { reply(part); });
    break;
  case 0x37:
    reply(0xFF);
    break; // the buzzer is quiet
  case 0x38:
    click_on_ = false;
    break;
  case 0x39:
    click_on_ = true;
    break;
  case 0x3B:
    keyboard_on_ = true;
    break;
  case 0x3C:
    keyboard_on_ = false;
    break;
  case 0x40:
    reset_function_keys();
    break;
  case 0x41: // a character's dots, at the cursor
    for (int y = 0; y < kCharacterHeight; ++y) {
      const int dots = next();
      for (int x = 0; x < kCharacterWidth; ++x) {
        dot(column_ * kCharacterWidth + x, row_ * kCharacterHeight + y, (dots & (0x80 >> x)) != 0);
      }
    }
    break;
  case 0x42:
    for (int y = 0; y < kCharacterHeight; ++y) {
      int dots = 0;
      for (int x = 0; x < kCharacterWidth && column_ < kColumns && row_ < kRows; ++x) {
        const int place = (row_ * kCharacterHeight + y) * kLcdWidth + column_ * kCharacterWidth + x;
        dots |= dots_[static_cast<std::size_t>(place)] != 0 ? 0x80 >> x : 0;
      }
      reply(dots);
    }
    break;
  case 0x43: // a search along the display to either side, whose answer isn't known
  case 0x44:
    reply(0);
    reply(0);
    break;
  case 0x45: // whether the time was set, and the alarm
  case 0x46:
    reply(0);
    break;
  default:
    break;
  }
}

void T6834::read_time() {
  reply(clock_.year >> 8);
  reply(clock_.year);
  reply(clock_.month);
  reply(clock_.day);
  reply(0xFF << (7 - clock_.weekday)); // a bit for each day from Sunday, bit 7, to today
  reply(clock_.hour);
  reply(clock_.minute);
  reply(clock_.second);
}

// The same eight bytes. Of the days that are marked, the last is today.
void T6834::set_time() {
  clock_.year = static_cast<std::uint16_t>(in_[1] << 8 | in_[2]);
  clock_.month = in_[3];
  clock_.day = in_[4];
  for (int day = 0; day < 7; ++day) {
    if ((in_[5] & (0x80 >> day)) != 0) {
      clock_.weekday = static_cast<std::uint8_t>(day);
    }
  }
  clock_.hour = in_[6];
  clock_.minute = in_[7];
  clock_.second = in_[8];
}

// ---- memory ----

// E000 to E1FF is the display, sixteen bytes to a row, the last of which has no dots.
std::uint8_t T6834::read_memory(int address) const {
  constexpr int kVersion = 0xC00E;
  constexpr int kBatteries = 0xD000;
  if (address == kVersion) {
    return 0x0A;
  }
  if (address == kBatteries) {
    return 0x30; // they are good
  }
  if (address >= 0xE000 && address < 0xE200 && (address & 0x0F) != 0x0F) {
    const int start = ((address >> 4) & 0x1F) * kLcdWidth + (address & 0x0F) * 8;
    int value = 0;
    for (int x = 0; x < 8; ++x) {
      value |= dots_[static_cast<std::size_t>(start + x)] != 0 ? 0x80 >> x : 0;
    }
    return static_cast<std::uint8_t>(value);
  }
  return ram_[static_cast<std::size_t>(address) % ram_.size()];
}

void T6834::write_memory(int address, std::uint8_t value) {
  if (address >= 0xE000 && address < 0xE200) {
    for (int x = 0; x < 8; ++x) {
      dot((address & 0x0F) * 8 + x, (address >> 4) & 0x1F, (value & (0x80 >> x)) != 0);
    }
    return;
  }
  ram_[static_cast<std::size_t>(address) % ram_.size()] = value;
}

std::uint8_t T6834::font_line(int offset) const {
  const int code = offset >> 3;
  if (code >= 0x80 && code < 0xA0) {
    return ram_[static_cast<std::size_t>(offset - 0x200)];
  }
  return code >= 0xE0 ? ram_[static_cast<std::size_t>(offset - 0x400)] : font_[static_cast<std::size_t>(offset)];
}

void T6834::reset_function_keys() {
  std::fill_n(ram_.begin(), kOwnCharacters, std::uint8_t{0});
  for (std::size_t number = 0; number < kFunctionKeys; ++number) {
    std::ranges::copy(kFunctionKeyText[number], ram_.begin() + static_cast<std::ptrdiff_t>(kFunctionKeyPlace[number]));
  }
}

// A text's bytes to its zero, or after those it has.
void T6834::write_function_key(bool adds) {
  const std::size_t number = std::size_t{next()} - 1;
  if (number >= kFunctionKeys) {
    return;
  }
  const std::size_t size = number % 6 == 5 ? 0x2E : 0x2A;
  const auto place = ram_.begin() + static_cast<std::ptrdiff_t>(kFunctionKeyPlace[number]);
  std::size_t at = 0;
  while (adds && at < size && place[static_cast<std::ptrdiff_t>(at)] != 0) {
    ++at;
  }
  for (; at < size; ++at) {
    const std::uint8_t value = next();
    place[static_cast<std::ptrdiff_t>(at)] = value;
    if (value == 0) {
      break;
    }
  }
  draw_function_keys();
}

void T6834::read_function_key() {
  const std::size_t number = std::size_t{next()} - 1;
  if (number >= kFunctionKeys) {
    reply(0);
    return;
  }
  const std::size_t size = number % 6 == 5 ? 0x2E : 0x2A;
  for (std::size_t at = 0; at < size; ++at) {
    const std::uint8_t value = ram_[kFunctionKeyPlace[number] + at];
    reply(value);
    if (value == 0) {
      break;
    }
  }
}

void T6834::write_start_program(bool adds) {
  std::size_t at = 0;
  while (adds && at < kStartProgramSize && ram_[kStartProgram + at] != 0) {
    ++at;
  }
  for (; at < kStartProgramSize; ++at) {
    const std::uint8_t value = next();
    ram_[kStartProgram + at] = value;
    if (value == 0) {
      break;
    }
  }
}

// ---- the display ----

void T6834::dot(int x, int y, bool on) {
  if (x >= 0 && x < kLcdWidth && y >= 0 && y < kLcdHeight) {
    dots_[static_cast<std::size_t>(y * kLcdWidth + x)] = on ? 1 : 0;
  }
}

void T6834::clear_lines(int first, int count) {
  std::fill_n(dots_.begin() + first * kLcdWidth, count * kLcdWidth, std::uint8_t{0});
}

void T6834::scroll() {
  if (scroll_first_ > scroll_last_ || scroll_last_ >= kRows) {
    return;
  }
  constexpr int kRowDots = kCharacterHeight * kLcdWidth;
  std::copy(dots_.begin() + (scroll_first_ + 1) * kRowDots, dots_.begin() + (scroll_last_ + 1) * kRowDots,
            dots_.begin() + scroll_first_ * kRowDots);
  clear_lines(scroll_last_ * kCharacterHeight, kCharacterHeight);
}

void T6834::line(int x, int y, int to_x, int to_y) {
  const int width = std::abs(to_x - x);
  const int height = std::abs(to_y - y);
  const int step_x = to_x < x ? -1 : 1;
  const int step_y = to_y < y ? -1 : 1;
  const bool flat = width > height;
  const int longer = flat ? width : height;
  const int shorter = flat ? height : width;
  int error = 2 * shorter - longer;
  dot(x, y, true);
  for (int step = 0; step < longer; ++step) {
    const bool both = error >= 0;
    error += 2 * shorter - (both ? 2 * longer : 0);
    x += flat || both ? step_x : 0;
    y += !flat || both ? step_y : 0;
    dot(x, y, true);
  }
}

void T6834::circle(int x, int y, int radius) {
  int down = radius;
  for (int across = 0; 2 * across * across <= radius * radius; ++across) {
    const int outer = across * across + down * down - radius * radius;
    const int inner = across * across + (down - 1) * (down - 1) - radius * radius;
    if (std::abs(outer) > std::abs(inner)) {
      --down;
    }
    for (const int side : {-1, 1}) {
      for (const int half : {-1, 1}) {
        dot(x + side * across, y + half * down, true);
        dot(x + side * down, y + half * across, true);
      }
    }
  }
}

void T6834::character(int column, int row, std::uint8_t code) {
  if (column >= kColumns || row >= kRows) {
    return;
  }
  for (int y = 0; y < kCharacterHeight; ++y) {
    const std::uint8_t dots = font_line((code << 3) + y);
    for (int x = 0; x < kCharacterWidth; ++x) {
      dot(column * kCharacterWidth + x, row * kCharacterHeight + y, (dots & (0x80 >> x)) != 0);
    }
  }
}

// The names of F1 to F5 on the last row, or with Shift those of the texts it gives.
void T6834::draw_function_keys() {
  constexpr std::uint8_t kFrame = 0x83;
  constexpr int kShown = 5;
  if (!function_keys_shown_) {
    return;
  }
  const std::size_t first = (lines_[kShiftLine] & 1) != 0 ? 6 : 0;
  int column = 0;
  for (int number = 0; number < kShown; ++number) {
    const std::size_t place = kFunctionKeyPlace[first + static_cast<std::size_t>(number)];
    character(column++, kRows - 1, kFrame);
    for (std::size_t letter = 0; letter < kLabel; ++letter) {
      character(column++, kRows - 1, ram_[place + letter]);
    }
  }
}

void T6834::draw(std::uint32_t* pixels, std::size_t stride, std::uint32_t ink) const {
  if (!lcd_on_) {
    return;
  }
  for (std::size_t y = 0; y < kLcdHeight; ++y) {
    for (std::size_t x = 0; x < kLcdWidth; ++x) {
      bool on = dots_[y * kLcdWidth + x] != 0;
      if (cursor_on_ && cursor_blink_ && x / kCharacterWidth == column_ && y / kCharacterHeight == row_) {
        on = y % kCharacterHeight == kCharacterHeight - 1;
      }
      if (on) {
        pixels[y * stride + x] = ink;
      }
    }
  }
}

// ---- time and keys ----

bool T6834::run_to(std::int64_t now, const MatrixKeyboard& keyboard) {
  now_ = now;
  if (now >= next_second_) {
    if (next_second_ != 0) {
      clock_.count_second();
    }
    next_second_ = now + clock_hz_ - (next_second_ != 0 ? now - next_second_ : 0);
  }
  if (now >= next_blink_) {
    next_blink_ = now + clock_hz_ * std::int64_t{3} / 10;
    cursor_blink_ = !cursor_blink_;
  }
  if (now < next_scan_) {
    return false;
  }
  next_scan_ = now + clock_hz_ / 100;
  const std::uint8_t shifts = lines_[kShiftLine];
  for (std::size_t line = kLines; line-- > 0;) { // Shift and Ctrl first
    const auto down = static_cast<std::uint8_t>(keyboard.line(line));
    const int pressed = down & ~lines_[line];
    lines_[line] = down;
    for (int bit = 0; bit < 8; ++bit) {
      if (((pressed >> bit) & 1) != 0) {
        key(line, bit);
      }
    }
  }
  if (((shifts ^ lines_[kShiftLine]) & 1) != 0) {
    draw_function_keys();
  }
  if (repeating_ && ((lines_[repeat_line_] >> repeat_bit_) & 1) == 0) {
    repeating_ = false;
  }
  if (repeating_ && repeats_ && now >= repeat_time_) {
    key(repeat_line_, repeat_bit_);
    repeat_time_ = now + clock_hz_ / 10; // an estimate, as is the half second before it
  }
  return true;
}

void T6834::key(std::size_t line, int bit) {
  constexpr int kGraphBit = 0x04;
  constexpr int kNumBit = 0x08;
  constexpr int kOffBit = 4;
  constexpr int kFunctionKeyCount = 6;
  if (line == kOtherLine && bit == kOffBit) {
    event(kOffPressed);
    return;
  }
  if (!keyboard_on_) {
    return;
  }
  const bool shift = (lines_[kShiftLine] & 1) != 0;
  if (line == kFunctionLine && bit < kFunctionKeyCount) {
    const std::size_t number = static_cast<std::size_t>(bit) + (shift ? kFunctionKeyCount : 0);
    for (std::size_t at = kFunctionKeyPlace[number] + kLabel; ram_[at] != 0 && at < kOwnCharacters; ++at) {
      queue(ram_[at]);
    }
    return;
  }
  const Shifted shifted = shift                                   ? Shifted::Shift
                          : (lines_[kShiftLine] & 2) != 0         ? Shifted::Ctrl
                          : (lines_[kOtherLine] & kNumBit) != 0   ? Shifted::Num
                          : (lines_[kOtherLine] & kGraphBit) != 0 ? Shifted::Graph
                                                                  : Shifted::Plain;
  const std::uint8_t character = character_of(line, bit, shifted);
  if (character == 0) {
    return;
  }
  queue(character);
  if (!repeating_ || repeat_line_ != line || repeat_bit_ != bit) {
    repeating_ = true;
    repeat_line_ = static_cast<std::uint8_t>(line);
    repeat_bit_ = static_cast<std::uint8_t>(bit);
    repeat_time_ = now_ + clock_hz_ / 2;
  }
}

void T6834::queue(std::uint8_t character) {
  if (keys_ >= kKeyBufferSize) {
    return;
  }
  ram_[kKeyBuffer + keys_++] = character;
  if (click_on_) {
    click_end_ = now_ + clock_hz_ / 100;
  }
  offer();
}

void T6834::sync_state(emu::StateArchive& archive) {
  archive.section("t6834", 1, [&] {
    archive.sync_vector("ram", ram_);
    archive.sync_array("dots", std::span(dots_));
    archive.sync_array("in", std::span(in_));
    archive.sync_array("out", std::span(out_));
    archive.sync("written", written_);
    archive.sync("read", read_);
    archive.sync("replies", replies_);
    archive.sync("replied", replied_);
    archive.sync("keys", keys_);
    archive.sync("event", event_);
    archive.sync("has_byte", has_byte_);
    auto kind = static_cast<std::uint8_t>(kind_);
    archive.sync("kind", kind);
    kind_ = static_cast<Kind>(kind);
    archive.sync("byte", byte_);
    archive.sync("warm", warm_);
    archive.sync("sleep", sleep_);
    archive.sync("power_off", power_off_);
    archive.sync("lcd_on", lcd_on_);
    archive.sync("keyboard_on", keyboard_on_);
    archive.sync("click_on", click_on_);
    archive.sync("repeats", repeats_);
    archive.sync("function_keys_shown", function_keys_shown_);
    archive.sync("cursor_on", cursor_on_);
    archive.sync("cursor_blink", cursor_blink_);
    archive.sync("column", column_);
    archive.sync("row", row_);
    archive.sync("scroll_first", scroll_first_);
    archive.sync("scroll_last", scroll_last_);
    clock_.sync_state(archive);
    archive.sync_array("alarm", std::span(alarm_));
    archive.sync_array("lines", std::span(lines_));
    archive.sync("repeat_line", repeat_line_);
    archive.sync("repeat_bit", repeat_bit_);
    archive.sync("repeating", repeating_);
    archive.sync("repeat_time", repeat_time_);
    archive.sync("now", now_);
    archive.sync("next_scan", next_scan_);
    archive.sync("next_second", next_second_);
    archive.sync("next_blink", next_blink_);
    archive.sync("click_end", click_end_);
  });
}

} // namespace vitrine::cores::x07
