// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
//
// Derived from: neo6502-firmware @ a0bc7c9592 core/firmware/common/sources/interface/editor.cpp

#include "cores/neo6502/editor.h"

#include <cstddef>
#include <string>

namespace vitrine::neo6502 {

namespace {

constexpr int kParameters = kControlPort + 4;
constexpr int kLongest = 250;
constexpr int kInk = 0x80;
constexpr int kPaper = 0x90;

constexpr bool shows(int code) { return code < 0x80 || code >= 0xC0; }

} // namespace

void Editor::sync_state(emu::StateArchive& s) {
  s.section("editor", 1, [&] {
    s.sync("state", state_);
    s.sync("lines", lines_);
    s.sync("x", x_);
    s.sync("y", y_);
    s.sync("top_line", top_line_);
    s.sync("pending", pending_);
    s.sync("repaint", repaint_);
    s.sync("repaint_last", repaint_last_);
    s.sync("indent", indent_);
    s.sync_array("line", std::span(line_));
    s.sync("length", length_);
    s.sync("buffer", buffer_);
    s.sync("message", message_);
    s.sync("cursor_shown", cursor_shown_);
    s.sync("changed", changed_);
  });
}

std::uint8_t Editor::start() {
  message_ = static_cast<std::uint16_t>(memory_.word(kParameters));
  state_ = State::kInitialise;
  return kBegin;
}

std::uint8_t Editor::resume() {
  while (true) {
    std::uint8_t wanted = kFinish;
    switch (state_) {
    case State::kInitialise:
      wanted = initialise();
      break;
    case State::kRepaint:
      wanted = repaint();
      break;
    case State::kPaint:
      wanted = paint();
      break;
    case State::kLoadLine:
      wanted = load_line();
      break;
    case State::kEdit:
      wanted = edit();
      break;
    case State::kDispatch:
      wanted = dispatch();
      break;
    }
    if (wanted != kNothing) {
      return wanted;
    }
  }
}

void Editor::ask_for(int line) { memory_.write_word(kParameters + 1, line); }

void Editor::scroll() {
  repaint_ = 0;
  repaint_last_ = kLines - kTop;
}

std::uint8_t Editor::initialise() {
  lines_ = static_cast<std::int16_t>(memory_.word(kParameters));
  x_ = y_ = 0;
  indent_ = 0;
  top_line_ = 1;
  scroll();
  state_ = State::kRepaint;
  return kNothing;
}

std::uint8_t Editor::repaint() {
  if (repaint_ > repaint_last_) {
    state_ = State::kLoadLine;
    ask_for(top_line_ + y_);
    return kGetLine;
  }
  const int line = repaint_ + top_line_;
  if (line <= lines_) {
    ask_for(line);
    state_ = State::kPaint;
    return kGetLine;
  }
  static_cast<void>(display_.set_cursor(0, repaint_ + kTop));
  for (int i = 0; i < kColumns; ++i) {
    display_.write(' ');
  }
  ++repaint_;
  return kNothing;
}

std::uint8_t Editor::paint() {
  const int line = memory_.word(kParameters);
  const int length = memory_.read(line);
  int left = kColumns;
  static_cast<void>(display_.set_cursor(0, repaint_ + kTop));
  for (int i = 0; i < length && left > 0; ++i) {
    const int code = memory_.read(line + i + 1);
    display_.write(code);
    left -= shows(code) ? 1 : 0;
  }
  for (; left > 0; --left) {
    display_.write(' ');
  }
  ++repaint_;
  state_ = State::kRepaint;
  return kNothing;
}

void Editor::paint_edited_line() {
  if (length_ < kColumns) {
    indent_ = 0;
  }
  static_cast<void>(display_.set_cursor(0, y_ + kTop));
  display_.write(kInk + 2);
  display_.write(kPaper + 4);
  for (int i = 0; i < kColumns; ++i) {
    display_.write(indent_ + i < length_ ? line_[static_cast<std::size_t>(indent_ + i)] : ' ');
  }
  display_.write(kPaper);
  cursor_shown_ = false;
}

void Editor::paint_status() {
  constexpr int kNumbers = kColumns - 11;
  static_cast<void>(display_.set_cursor(0, 0));
  display_.write(kInk + 3);
  display_.write(kPaper + 1);
  for (int i = 0; i < kColumns; ++i) {
    display_.write(' ');
  }
  static_cast<void>(display_.set_cursor(kNumbers, 0));
  display_.print(std::to_string(y_ + top_line_));
  display_.print(" / ");
  display_.print(std::to_string(lines_));
  if (message_ != 0) {
    static_cast<void>(display_.set_cursor(1, 0));
    for (int i = 0; i < memory_.read(message_); ++i) {
      display_.write(memory_.read(message_ + i + 1));
    }
  }
  static_cast<void>(display_.set_cursor(kNumbers, 0));
  display_.write(kPaper);
}

std::uint8_t Editor::load_line() {
  buffer_ = static_cast<std::uint16_t>(memory_.word(kParameters));
  length_ = 0;
  for (int i = 0; i < memory_.read(buffer_); ++i) {
    if (const std::uint8_t code = memory_.read(buffer_ + i + 1); shows(code)) {
      line_[length_++] = code;
    }
  }
  changed_ = false;
  paint_status();
  paint_edited_line();
  state_ = State::kEdit;
  return kGetKey;
}

void Editor::invert_cursor(bool shown) {
  if (cursor_shown_ != shown) {
    static_cast<void>(display_.set_cursor(x_ - indent_, kTop + y_));
    display_.write(kReverse);
    cursor_shown_ = shown;
  }
}

bool Editor::edit_key(int key) {
  bool used = true;
  if (key == kBackspace && x_ > 0) {
    key = kDelete;
    --x_;
  }
  switch (key) {
  case kLeft:
    --x_;
    break;
  case kRight:
    ++x_;
    break;
  case kTab:
    x_ = static_cast<std::int16_t>((x_ + 8) & 0xF8);
    break;
  case kHome:
    x_ = 0;
    break;
  case kEnd:
    x_ = length_;
    break;
  case kDelete:
    if (length_ > 0) {
      for (std::size_t i = static_cast<std::size_t>(x_); i < length_; ++i) {
        line_[i] = line_[i + 1];
      }
      --length_;
      changed_ = true;
    }
    break;
  default:
    used = length_ < kLongest && key >= ' ' && key < 0x7F;
    if (used) {
      for (int i = length_; i > x_; --i) {
        line_[static_cast<std::size_t>(i)] = line_[static_cast<std::size_t>(i - 1)];
      }
      line_[static_cast<std::size_t>(x_)] = static_cast<std::uint8_t>(key);
      changed_ = true;
      ++length_;
      ++x_;
    }
  }
  // The firmware meant to stop at the left here too, but tests for 255: the board's cursor goes past the edge.
  if (x_ < 0) {
    x_ = 0;
  }
  if (x_ > length_) {
    x_ = length_;
  }
  if (x_ - indent_ >= kColumns) {
    indent_ = static_cast<std::uint8_t>(x_ - kColumns + 1);
  }
  if (x_ < indent_) {
    indent_ = static_cast<std::uint8_t>(x_);
  }
  return used;
}

std::uint8_t Editor::edit() {
  const int key = memory_.read(kParameters);
  if (key == 0) {
    invert_cursor(true);
    return kGetKey;
  }
  invert_cursor(false);
  if (edit_key(key)) {
    paint_edited_line();
    return kGetKey;
  }
  pending_ = static_cast<std::int16_t>(key);
  state_ = State::kDispatch;
  if (!changed_) {
    return kNothing;
  }
  for (int i = 0; i < length_; ++i) {
    memory_.write(buffer_ + i + 1, line_[static_cast<std::size_t>(i)]);
  }
  memory_.write(buffer_, length_);
  ask_for(top_line_ + y_);
  return kPutLine;
}

std::uint8_t Editor::dispatch() {
  constexpr int kPage = (kLines - kTop) / 3 + 1;
  constexpr int kLast = kLines - kTop;
  if (pending_ == kEscape) {
    display_.write(kClear);
    return kFinish;
  }
  std::uint8_t wanted = kNothing;
  bool all = false;
  repaint_ = repaint_last_ = y_;
  state_ = State::kRepaint;
  switch (pending_) {
  case kUp:
    --y_;
    break;
  case kDown:
    ++y_;
    break;
  case kEnter:
    x_ = 0;
    ++y_;
    break;
  case kPageUp:
    y_ = static_cast<std::int16_t>(y_ - kPage);
    break;
  case kPageDown:
    y_ = static_cast<std::int16_t>(y_ + kPage);
    break;
  case kInsertLine:
    ask_for(top_line_ + y_);
    ++lines_;
    wanted = kInsertALine;
    break;
  case kDeleteLine:
    ask_for(top_line_ + y_);
    if (top_line_ + y_ < lines_ - 1) {
      --lines_;
    }
    wanted = kDeleteALine;
    break;
  case 0:
    all = true;
    break;
  default:
    break;
  }
  if (wanted != kNothing) {
    pending_ = 0; // all of it is painted when the program comes back
    state_ = State::kDispatch;
  }
  if (y_ < 0) {
    if (top_line_ != 1) {
      top_line_ = static_cast<std::int16_t>(top_line_ + y_ < 1 ? 1 : top_line_ + y_);
      all = true;
    }
    y_ = 0;
  }
  if (y_ > kLast) {
    top_line_ = static_cast<std::int16_t>(top_line_ + y_ - kLast);
    y_ = kLast;
    all = true;
  }
  if (top_line_ + y_ > lines_ + 1) {
    y_ = static_cast<std::int16_t>(lines_ - top_line_ + 1);
  }
  if (all) {
    scroll();
  }
  return wanted;
}

} // namespace vitrine::neo6502
