// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (C) Curt Coder
//
// Derived from: MAME @ db241df3f0
//               src/mame/epson/px8_m.cpp (GPL-2.0-or-later), its HD6303: the commands, their parameters and return
//               codes, and the display.

#include "cores/px8/slave.h"

#include <algorithm>
#include <cstdlib>

namespace vitrine::cores::px8 {
namespace {

// The return codes, by their numbers in Epson's manual.
constexpr std::uint8_t kGood = 0;          // RCD00
constexpr std::uint8_t kUnknown = 2;       // RCD02
constexpr std::uint8_t kOutside = 11;      // RCD04
constexpr std::uint8_t kNoPattern = 12;    // RCD05
constexpr std::uint8_t kFixedPattern = 13; // RCD06
constexpr std::uint8_t kNoTape = 41;       // RCD07
constexpr std::uint8_t kNoAnswer = 61;     // RCD12
constexpr std::uint8_t kNothingSent = 62;  // RCD13

constexpr int kUserCharacters = 0x8000;
constexpr int kDisplayRam = 0x8000;
constexpr int kDisplayMask = 0x1FFF;
constexpr std::size_t kPatternRoom = 258; // a pattern's width, height and at most 255 bytes
constexpr std::size_t kReplyRoom = 512;
constexpr int kLongMessage = 7; // what comes before and after a message's text

int all_or(std::uint8_t count) { return count != 0 ? count : 256; }

void combine(std::uint8_t& data, std::uint8_t value, int operation) {
  switch (operation) {
  case 1:
    data &= value;
    break;
  case 2:
    data |= value;
    break;
  case 3:
    data ^= value;
    break;
  default:
    data = value;
    break;
  }
}

} // namespace

Slave::Slave(int ticks_per_cycle, int clock_hz, ParallelPrinter& printer)
    : ticks_per_cycle_(ticks_per_cycle), clock_hz_(clock_hz), printer_(printer), ram_(0x10000, 0),
      patterns_(256 * kPatternRoom, 0) {
  reply_.reserve(kReplyRoom);
}

void Slave::power_on() {
  std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
  reset();
}

void Slave::reset() {
  command_ = 0;
  count_ = 0;
  reply_.clear();
  taken_ = 0;
  ready_ = 0;
  std::fill(patterns_.begin(), patterns_.end(), std::uint8_t{0});
  text_ = 0x8100;
  graphics_ = 0x8380;
  display_ = text_;
  first_user_character_ = 0xE0;
  lcd_on_ = true;
  text_mode_ = true;
  seven_lines_ = false;
  cursor_mode_ = 0;
  cursor_x_ = cursor_y_ = window_x_ = window_y_ = 0;
  tape_counter_ = 0;
  tape_protected_ = false;
  half_period_ = 0;
  if (drives_ != nullptr) {
    drives_->reset();
  }
}

// ---- the ports ----

std::uint8_t Slave::status(std::int64_t now) const {
  constexpr std::uint8_t kOutput = 0x02;
  constexpr std::uint8_t kIsReturnCode = 0x08;
  if (taken_ >= reply_.size() || now < ready_) {
    return 0;
  }
  return static_cast<std::uint8_t>(taken_ == 0 ? kOutput | kIsReturnCode : kOutput);
}

std::uint8_t Slave::read_data(std::int64_t now) {
  if (taken_ >= reply_.size() || now < ready_) {
    return 0xFF;
  }
  return reply_[taken_++];
}

void Slave::write_command(std::uint8_t value, std::int64_t now) {
  command_ = value;
  count_ = 0;
  reply_.clear();
  taken_ = 0;
  ready_ = 0;
  if (wanted() == 0) {
    execute(now);
  }
}

void Slave::write_data(std::uint8_t value, std::int64_t now) {
  if (count_ < kParameterRoom) {
    parameters_[count_] = value;
  }
  ++count_;
  if (count_ >= wanted()) {
    execute(now);
    count_ = 0;
  }
}

// How many parameters the command has, as far as those that came tell.
std::size_t Slave::wanted() const {
  constexpr std::size_t kMore = 0x20000;
  const auto counted = [&](std::size_t fixed, auto length) -> std::size_t {
    return count_ < fixed ? kMore : fixed + static_cast<std::size_t>(length());
  };
  switch (command_) {
  case 0x11:
  case 0x12:
  case 0x15:
  case 0x16:
  case 0x19:
  case 0x1B:
  case 0x61:
  case 0x63:
  case 0x70:
  case 0x72:
    return 1;
  case 0x00:
  case 0x02:
  case 0x14:
  case 0x18:
  case 0x33:
  case 0x43:
  case 0x44:
  case 0x4D:
  case 0x55:
    return 2;
  case 0x23:
  case 0x24:
  case 0x28:
  case 0x34:
  case 0x53:
  case 0x54:
  case 0x73:
  case 0x74:
    return 3;
  case 0x01:
  case 0x1A:
  case 0x22:
  case 0x27:
  case 0x71:
    return 4;
  case 0x26:
  case 0x36:
    return 6;
  case 0x30:
    return 9;
  case 0x29:
    return 11;
  case 0x10:
    return 16;
  case 0x20:
    return counted(3, [&] { return parameters_[1] * parameters_[2]; });
  case 0x21:
  case 0x31:
    return counted(1, [&] { return parameters_[0] * 3; });
  case 0x25:
    return counted(5, [&] { return parameters_[2] * parameters_[3]; });
  case 0x35:
    return counted(3, [&] { return static_cast<int>(parameters_[2]); });
  case 0x51:
  case 0x52:
    return counted(3, [&] { return word(0) != 0 ? word(0) : 0x10000; });
  case 0x64:
    return counted(kLongMessage - 1, [&] { return parameters_[5] + 1; });
  default:
    return 0;
  }
}

void Slave::answer(std::uint8_t code) {
  reply_.clear();
  taken_ = 0;
  reply_.push_back(code);
}

void Slave::execute(std::int64_t now) {
  switch (command_ >> 4) {
  case 0x1:
    execute_screen();
    break;
  case 0x2:
    execute_graphics();
    break;
  case 0x3:
    execute_text();
    break;
  case 0x4:
  case 0x5:
    execute_cassette();
    break;
  default:
    execute_other(now);
    break;
  }
}

// ---- 10 to 1B: the display ----

void Slave::execute_screen() {
  answer(kGood);
  switch (command_) {
  case 0x10:
    text_ = word(0);
    graphics_ = word(2);
    first_user_character_ = parameters_[11];
    break;
  case 0x11:
    lcd_on_ = parameters_[0] != 0;
    break;
  case 0x12:
    text_mode_ = parameters_[0] != 0;
    if (!text_mode_) {
      // The ROM leaves the clearing to this command: the graphics lie where the text screens were, and BASIC's SCREEN 3
      // would show those as dots.
      for (int i = 0; i < kGraphicsWidth * kLcdHeight; ++i) {
        at(graphics_ + i) = 0;
      }
    }
    display_ = text_mode_ ? text_ + window_y_ * kTextWidth + window_x_ : graphics_;
    break;
  case 0x13:
    add(static_cast<std::uint8_t>(0x80 | ((display_ >> 8) & 0x1F)));
    add(static_cast<std::uint8_t>(display_));
    break;
  case 0x14:
    display_ = word(0);
    break;
  case 0x15:
    seven_lines_ = parameters_[0] != 0;
    break;
  case 0x16:
    cursor_mode_ = parameters_[0] & 0x07;
    break;
  case 0x17:
    add(cursor_x_);
    add(cursor_y_);
    break;
  case 0x18:
    cursor_x_ = parameters_[0];
    cursor_y_ = parameters_[1];
    break;
  case 0x19:
    break; // characters that flash: no program is known to use them
  case 0x1A: {
    // Fills lines: of text, or of dots. BASIC's CLS fills 56 of dots, which spares the function keys below them.
    const bool text = parameters_[0] != 0;
    const int width = text ? kTextWidth : kGraphicsWidth;
    const int last = std::min(parameters_[2] + all_or(parameters_[3]), kLcdHeight);
    for (int line = parameters_[2]; line < last; ++line) {
      for (int x = 0; x < width; ++x) {
        at((text ? text_ : graphics_) + line * width + x) = parameters_[1];
      }
    }
    break;
  }
  case 0x1B: {
    const std::uint8_t* shape = glyph(parameters_[0]);
    reply_.insert(reply_.end(), shape, shape + 8);
    break;
  }
  default:
    answer(kUnknown);
    break;
  }
}

// ---- 20 to 29: graphics ----

void Slave::execute_graphics() {
  const int x = word(0);
  const int column = parameters_[0];
  const int line = parameters_[1];
  switch (command_) {
  case 0x20:
    define_pattern();
    break;
  case 0x21:
    answer(places_valid(kGraphicsWidth, 144) ? kGood : kOutside);
    break;
  case 0x22: {
    const std::uint8_t* shape = glyph(parameters_[3]);
    for (int dot = 0; dot < 48; ++dot) {
      const bool set = ((shape[dot / 6] >> (5 - dot % 6)) & 1) != 0;
      set_point((x + dot % 6) % kLcdWidth, parameters_[2] + dot / 6, set ? 2 : 1);
    }
    answer(kGood);
    break;
  }
  case 0x23:
    put_pattern();
    break;
  case 0x24:
    if (column >= kGraphicsWidth || line >= kLcdHeight) {
      answer(kOutside);
      break;
    }
    answer(kGood);
    for (int i = 0; i < all_or(parameters_[2]); ++i) {
      add(at(graphics_ + line * kGraphicsWidth + column + i));
    }
    break;
  case 0x25: {
    const int width = parameters_[2];
    const int height = parameters_[3];
    if (width == 0 || height == 0 || width * height > 255 || column >= kGraphicsWidth || line >= kLcdHeight) {
      answer(kOutside);
      break;
    }
    for (int i = 0; i < width * height; ++i) {
      const int to_x = column + i % width;
      const int to_y = line + i / width;
      if (to_x < kGraphicsWidth && to_y < kLcdHeight) {
        combine(at(graphics_ + to_y * kGraphicsWidth + to_x), parameters_[static_cast<std::size_t>(5 + i)],
                parameters_[4]);
      }
    }
    answer(kGood);
    break;
  }
  case 0x26:
    move_block(graphics_, kGraphicsWidth);
    break;
  case 0x27:
  case 0x28:
    if (x >= kLcdWidth || parameters_[2] >= kLcdHeight) {
      answer(kOutside);
      break;
    }
    answer(kGood);
    if (command_ == 0x27) {
      set_point(x, parameters_[2], parameters_[3]);
    } else {
      const int data = at(graphics_ + parameters_[2] * kGraphicsWidth + x / 8);
      add(static_cast<std::uint8_t>((data >> (7 - x % 8)) & 1));
    }
    break;
  case 0x29:
    draw_line();
    break;
  default:
    answer(kUnknown);
    break;
  }
}

void Slave::set_point(int x, int y, int operation) {
  if (x < 0 || x >= kLcdWidth || y < 0 || y >= kLcdHeight) {
    return;
  }
  std::uint8_t& data = at(graphics_ + y * kGraphicsWidth + x / 8);
  const auto mask = static_cast<std::uint8_t>(0x80 >> (x % 8));
  switch (operation) {
  case 1:
    data &= static_cast<std::uint8_t>(~mask);
    break;
  case 2:
    data |= mask;
    break;
  case 3:
    data ^= mask;
    break;
  default:
    break;
  }
}

// Bresenham's method, with a pattern of sixteen dots along the line.
void Slave::draw_line() {
  int x = static_cast<std::int16_t>(word(0));
  int y = static_cast<std::int16_t>(word(2));
  const int end_x = static_cast<std::int16_t>(word(4));
  const int end_y = static_cast<std::int16_t>(word(6));
  int pattern = word(8);
  const int width = std::abs(end_x - x);
  const int height = -std::abs(end_y - y);
  const int step_x = x < end_x ? 1 : -1;
  const int step_y = y < end_y ? 1 : -1;
  int error = width + height;
  while (true) {
    const int dot = (pattern >> 15) & 1;
    if (dot != 0) {
      set_point(x, y, parameters_[10]);
    }
    pattern = ((pattern << 1) | dot) & 0xFFFF;
    if (x == end_x && y == end_y) {
      break;
    }
    const int twice = error * 2;
    if (twice >= height) {
      error += height;
      x += step_x;
    }
    if (twice <= width) {
      error += width;
      y += step_y;
    }
  }
  answer(kGood);
}

void Slave::define_pattern() {
  const int bytes = parameters_[1] * parameters_[2];
  if (parameters_[0] == 0) { // forget them all
    std::fill(patterns_.begin(), patterns_.end(), std::uint8_t{0});
    answer(kGood);
  } else if (bytes == 0 || bytes > 255) {
    answer(kOutside);
  } else {
    std::copy_n(parameters_.begin() + 1, 2 + bytes,
                patterns_.begin() + static_cast<std::ptrdiff_t>(parameters_[0] * kPatternRoom));
    answer(kGood);
  }
}

void Slave::put_pattern() {
  const std::uint8_t* pattern = patterns_.data() + parameters_[2] * kPatternRoom;
  const int width = pattern[0];
  if (width == 0) {
    answer(kNoPattern);
    return;
  }
  for (int i = 0; i < width * pattern[1]; ++i) {
    const int x = parameters_[0] + i % width;
    const int y = parameters_[1] + i / width;
    if (x < kGraphicsWidth && y < kLcdHeight) {
      at(graphics_ + y * kGraphicsWidth + x) = pattern[2 + i];
    }
  }
  answer(kGood);
}

void Slave::move_block(int base, int width) {
  const int from_x = parameters_[0];
  const int from_y = parameters_[1];
  const int columns = parameters_[2];
  const int lines = parameters_[3];
  const int to_x = parameters_[4];
  const int to_y = parameters_[5];
  if (columns == 0 || lines == 0 || from_x + columns > width || from_y + lines > kLcdHeight || to_x + columns > width ||
      to_y + lines > kLcdHeight) {
    answer(kOutside);
    return;
  }
  // From the end if it moves to later addresses, so that no byte is lost where the two overlap.
  const int from = base + from_y * width + from_x;
  const int to = base + to_y * width + to_x;
  const int bytes = columns * lines;
  for (int i = 0; i < bytes; ++i) {
    const int place = to > from ? bytes - 1 - i : i;
    const int offset = place / columns * width + place % columns;
    at(to + offset) = at(from + offset);
  }
  answer(kGood);
}

bool Slave::places_valid(int width, int most) const {
  if (parameters_[0] > most) {
    return false;
  }
  for (std::size_t i = 0; i < parameters_[0]; ++i) {
    if (parameters_[1 + i * 3] >= width || parameters_[2 + i * 3] >= kLcdHeight) {
      return false;
    }
  }
  return true;
}

// ---- 30 to 36: text ----

const std::uint8_t* Slave::glyph(std::uint8_t code) const {
  if (code >= first_user_character_) {
    return &ram_[static_cast<std::size_t>(kUserCharacters + (code - first_user_character_) * 8)];
  }
  return &font_[static_cast<std::size_t>(code) * 8];
}

void Slave::execute_text() {
  const int place = text_ + parameters_[1] * kTextWidth + parameters_[0];
  switch (command_) {
  case 0x30:
    if (parameters_[0] < first_user_character_) {
      answer(kFixedPattern);
      break;
    }
    for (int line = 0; line < 8; ++line) {
      at(kUserCharacters + (parameters_[0] - first_user_character_) * 8 + line) =
          parameters_[static_cast<std::size_t>(1 + line)];
    }
    answer(kGood);
    break;
  case 0x31:
    answer(places_valid(kTextWidth, 40) ? kGood : kOutside);
    break;
  case 0x32:
    answer(kGood);
    add(window_x_);
    add(window_y_);
    break;
  case 0x33:
    window_x_ = parameters_[0];
    window_y_ = parameters_[1];
    if (text_mode_) {
      display_ = text_ + window_y_ * kTextWidth + window_x_;
    }
    answer(kGood);
    break;
  case 0x34:
    answer(kGood);
    for (int i = 0; i < all_or(parameters_[2]); ++i) {
      add(at(place + i));
    }
    break;
  case 0x35:
    for (int i = 0; i < parameters_[2] && place + i < text_ + kTextWidth * kLcdHeight; ++i) {
      at(place + i) = parameters_[static_cast<std::size_t>(3 + i)];
    }
    answer(kGood);
    break;
  case 0x36:
    move_block(text_, kTextWidth);
    break;
  default:
    answer(kUnknown);
    break;
  }
}

// ---- 40 to 56: the microcassette, which has no tape in it ----

void Slave::execute_cassette() {
  switch (command_) {
  case 0x40:
    answer(kGood);
    add(tape_protected_ ? 0x01 : 0x00);
    break;
  case 0x41: // to the start of the tape, play, record, read and write
  case 0x43:
  case 0x44:
  case 0x45:
  case 0x47:
  case 0x51:
  case 0x52:
  case 0x53:
  case 0x54:
    answer(kNoTape);
    break;
  case 0x42:
  case 0x46:
  case 0x48:
  case 0x49:
  case 0x4A:
    answer(kGood);
    break;
  case 0x4B:
    answer(kGood);
    add(0x00);
    break;
  case 0x4C:
    answer(kGood);
    add(static_cast<std::uint8_t>(tape_counter_ >> 8));
    add(static_cast<std::uint8_t>(tape_counter_));
    break;
  case 0x4D:
    tape_counter_ = static_cast<std::uint16_t>(word(0));
    answer(kGood);
    break;
  case 0x55:
  case 0x56:
    tape_protected_ = command_ == 0x55;
    answer(kGood);
    break;
  default:
    answer(kUnknown);
    break;
  }
}

// ---- its memory, the serial line, the capsules and the loudspeaker ----

void Slave::execute_other(std::int64_t now) {
  constexpr std::uint8_t kPrinterReady = 0x20;
  switch (command_) {
  case 0x00:
    answer(kGood);
    add(at(word(0)));
    break;
  case 0x01:
    combine(at(word(0)), parameters_[2], parameters_[3]);
    answer(kGood);
    break;
  case 0x02:
    answer(kGood);
    break; // runs a program in its memory: nothing here could
  case 0x0A:
  case 0x0B:
  case 0x0D:
  case 0x75:
    answer(kGood);
    break;
  case 0x0C:
    answer(1);
    break; // the main processor asks until it hears this, then has the power cut
  case 0x60:
    answer(kGood);
    add(kPrinterReady);
    break;
  case 0x61:
    answer(kGood);
    break;
  case 0x62:
    answer(kNothingSent);
    break;
  case 0x63:
    printer_.data(parameters_[0]);
    printer_.strobe(true);
    printer_.strobe(false);
    answer(kGood);
    break;
  case 0x64:
    send_message(now);
    break;
  case 0x65:
    answer(kNoAnswer);
    break;
  case 0x70:
  case 0x72: // the capsules' and the loudspeaker's power
  case 0x74:
    answer(kGood);
    break;
  case 0x71:
    read_capsule();
    break;
  case 0x73:
    beep(now);
    break;
  default:
    answer(kUnknown);
    break;
  }
}

void Slave::read_capsule() {
  answer(kGood);
  const int from = word(1);
  for (int i = 0; i < all_or(parameters_[3]); ++i) {
    const auto address = static_cast<std::size_t>((from + i) & 0xFFFF);
    const Capsule& capsule = capsules_[address / kCapsuleSpace];
    add(capsule.empty() ? 0xFF : capsule[address % kCapsuleSpace]);
  }
}

// A message to a unit on the serial line, with Epson's protocol round it: 01, 00, to, from, function, the text's length
// less 1, the text. The answer has 01, from, to, the same function, its text's length and the text.
void Slave::send_message(std::int64_t now) {
  constexpr std::size_t kText = 6;
  if (drives_ == nullptr || parameters_[2] != EpsonDrives::kDevice) {
    answer(kNoAnswer);
    return;
  }
  const auto text = drives_->execute(parameters_[4], std::span(parameters_).subspan(kText, parameters_[5] + 1u), now);
  answer(kGood);
  add(0x00);
  add(0x01);
  add(parameters_[3]);
  add(parameters_[2]);
  add(parameters_[4]);
  add(static_cast<std::uint8_t>(text.size() - 1));
  reply_.insert(reply_.end(), text.begin(), text.end());
  ready_ = drives_->reply_time();
}

// The pitch in its own clock cycles and the length in tenths of a second. It answers when the tone is over.
void Slave::beep(std::int64_t now) {
  const int pitch = word(0);
  answer(kGood);
  if (pitch == 0 || parameters_[2] == 0) {
    return;
  }
  half_period_ = static_cast<std::int64_t>(pitch) * ticks_per_cycle_;
  next_edge_ = now + half_period_;
  sound_end_ = now + static_cast<std::int64_t>(clock_hz_) * parameters_[2] / 10;
  ready_ = sound_end_;
}

void Slave::run_sound(devices::StereoSynth& synth, std::int64_t now, std::int64_t frame_start) {
  while (half_period_ != 0 && next_edge_ < now) {
    const bool over = next_edge_ >= sound_end_;
    const auto time = static_cast<std::uint32_t>(std::max<std::int64_t>(next_edge_ - frame_start, 0));
    speaker_.set_level(synth, time, !over && !speaker_.level());
    next_edge_ += half_period_;
    if (over) {
      half_period_ = 0;
    }
  }
}

void Slave::draw(std::uint32_t* pixels, int stride, std::uint32_t dark, bool blink) const {
  constexpr std::uint8_t kCursorOn = 0x01;
  constexpr std::uint8_t kCursorFlashes = 0x02;
  constexpr std::uint8_t kCursorBlock = 0x04;
  constexpr int kCell = 6;
  if (!lcd_on_) {
    return;
  }
  if (!text_mode_) {
    for (int y = 0; y < kLcdHeight; ++y) {
      for (int x = 0; x < kLcdWidth; ++x) {
        const std::uint8_t data = at(kDisplayRam | ((display_ + y * kGraphicsWidth + x / 8) & kDisplayMask));
        if ((data & (0x80 >> (x % 8))) != 0) {
          pixels[y * stride + x] = dark;
        }
      }
    }
    return;
  }
  const int rows = seven_lines_ ? 7 : 8;
  const int pitch = seven_lines_ ? 9 : 8;
  const bool cursor_shows = (cursor_mode_ & kCursorOn) != 0 && ((cursor_mode_ & kCursorFlashes) == 0 || blink);
  for (int cell = 0; cell < rows * kTextWidth; ++cell) {
    const int row = cell / kTextWidth;
    const int column = cell % kTextWidth;
    const std::uint8_t* shape = glyph(at(kDisplayRam | ((display_ + cell) & kDisplayMask)));
    const bool cursor = cursor_shows && column == cursor_x_ && row == cursor_y_;
    for (int line = 0; line < 8; ++line) {
      const bool solid = cursor && ((cursor_mode_ & kCursorBlock) != 0 || line == 7);
      const int dots = solid ? 0x3F : shape[line];
      std::uint32_t* out = pixels + (row * pitch + line) * stride + column * kCell;
      for (int x = 0; x < kCell; ++x) {
        if (((dots >> (kCell - 1 - x)) & 1) != 0) {
          out[x] = dark;
        }
      }
    }
  }
}

void Slave::sync_state(emu::StateArchive& archive) {
  archive.section("hd6303", 1, [&] {
    archive.sync_vector("ram", ram_);
    archive.sync_vector("patterns", patterns_);
    archive.sync("command", command_);
    archive.sync_array("parameters", std::span(parameters_));
    archive.sync("count", count_);
    archive.sync_vector("reply", reply_);
    archive.sync("taken", taken_);
    archive.sync("ready", ready_);
    archive.sync("text", text_);
    archive.sync("graphics", graphics_);
    archive.sync("display", display_);
    archive.sync("first_user_character", first_user_character_);
    archive.sync("lcd_on", lcd_on_);
    archive.sync("text_mode", text_mode_);
    archive.sync("seven_lines", seven_lines_);
    archive.sync("cursor_mode", cursor_mode_);
    archive.sync("cursor_x", cursor_x_);
    archive.sync("cursor_y", cursor_y_);
    archive.sync("window_x", window_x_);
    archive.sync("window_y", window_y_);
    archive.sync("tape_counter", tape_counter_);
    archive.sync("tape_protected", tape_protected_);
    speaker_.sync_state(archive);
    archive.sync("half_period", half_period_);
    archive.sync("next_edge", next_edge_);
    archive.sync("sound_end", sound_end_);
  });
}

} // namespace vitrine::cores::px8
