// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder, Angelo Salese
// Derived from: MAME @ db241df3f0 src/devices/video/upd3301.cpp (commands and row format)
// Derived from: MAME @ db241df3f0 src/mame/nec/pc8001.cpp (attribute latches and semigraphics)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/video/upd3301/upd3301.h"

#include <algorithm>

namespace vitrine::devices {
namespace {
enum Command { kReset, kStart, kMask, kLightPen, kCursor, kAcknowledge, kCounters };
constexpr int kEnabled = 0x10;
constexpr int kUnderrun = 8;
constexpr int kColourMode = 2;
} // namespace

int Upd3301::columns() const { return std::min(80, (format_[0] & 127) + 2); }

int Upd3301::attributes() const { return (format_[4] >> 5) == 1 ? 0 : std::min(20, (format_[4] & 31) + 1); }

void Upd3301::write(bool command, std::uint8_t value) {
  if (!command) {
    if (command_ == kReset && index_ < 5) {
      format_[index_++] = value;
      if (index_ == 5) {
        programmed_ = true;
      }
    } else if (command_ == kCursor && index_ < 2) {
      cursor_[index_++] = value;
    }
    return;
  }
  command_ = value >> 5;
  index_ = 0;
  switch (command_) {
  case kReset:
    remaining_ = 0;
    status_ = 0x80; // MAME upd3301 write sets the undocumented ready flag
    break;
  case kStart:
    reverse_ = (value & 1) != 0;
    status_ = 0x80 | kEnabled;
    break;
  case kCursor:
    cursor_on_ = (value & 1) != 0;
    break;
  case kAcknowledge:
  case kCounters:
    status_ &= 0x90;
    break;
  }
}

std::uint8_t Upd3301::status() {
  const auto result = static_cast<std::uint8_t>(status_);
  status_ &= 0x90;
  return result;
}

void Upd3301::begin_frame() {
  colour_ = 0xE8;
  effect_ = 0;
  blink_ = (blink_ + 1) % (64 * ((format_[1] >> 6) + 1));
}

void Upd3301::request(int row) {
  received_ = 0;
  remaining_ = (status_ & kEnabled) != 0 && row <= (format_[1] & 63) ? columns() + 2 * attributes() : 0;
}

void Upd3301::accept(std::uint8_t value) {
  if (requesting()) {
    buffer_[received_++] = value;
    --remaining_;
  }
}

void Upd3301::latch(int row) {
  row_ = row;
  colours_.fill(0);
  if (remaining_ != 0 || received_ < columns() + 2 * attributes()) {
    if (remaining_ != 0) {
      status_ |= kUnderrun;
    }
    remaining_ = 0;
    return;
  }
  // PC-8001 attr_fetch retains the other latch across row boundaries.
  const bool colour = (format_[4] >> 5) == kColourMode;
  int pair = columns();
  for (int column = 0; column < columns(); ++column) {
    while (pair < received_ && buffer_[pair] <= column) {
      const auto attribute = buffer_[pair + 1];
      if (colour && (attribute & 8) != 0) {
        colour_ = attribute;
      } else {
        effect_ = attribute;
      }
      pair += 2;
    }
    characters_[column] = buffer_[column];
    colours_[column] = colour ? colour_ : 0xE0;
    effects_[column] = effect_;
  }
}

int Upd3301::pattern(int column, int scan, std::span<const std::uint8_t, 2048> font, bool high) const {
  if ((status_ & kEnabled) == 0 || colours_[column] == 0) {
    return 0;
  }
  const int glyph = characters_[column];
  const int line = high ? scan / 2 : scan;
  const auto effect = effects_[column];
  int bits = line < 8 ? font[glyph * 8 + line] : 0;
  // PC-8001 draw_character uses the low nibble for the left four blocks.
  if ((format_[4] >> 5) == kColourMode ? (colours_[column] & 16) != 0 : (effect & 128) != 0) {
    const int mask = 1 << ((line / 2) & 3);
    bits = ((glyph & mask) != 0 ? 0xF0 : 0) | ((glyph & (mask << 4)) != 0 ? 15 : 0);
  }
  const int phase = blink_ / (16 * ((format_[1] >> 6) + 1));
  const bool bottom = scan == height() - 1;
  const int mode = format_[2] >> 5;
  if ((effect & 1) != 0) { // secret
    bits = 0;
  }
  if (cursor_on_ && column == cursor_[0] && row_ == cursor_[1] && ((mode & 2) != 0 || bottom) &&
      ((mode & 1) == 0 || (phase & 1) != 0)) {
    bits ^= 255;
  } else if ((effect & 2) != 0 && phase >= 2) {
    bits = 0;
  }
  if ((scan == 0 && (effect & 16) != 0) || (bottom && (effect & 32) != 0)) {
    bits = 255;
  }
  return reverse_ != ((effect & 4) != 0) ? bits ^ 255 : bits;
}

void Upd3301::sync_state(emu::StateArchive& archive) {
  archive.section("upd3301", 2, [&] {
    archive.sync_array("format", std::span(format_));
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync_array("characters", std::span(characters_));
    archive.sync_array("colours", std::span(colours_));
    archive.sync_array("effects", std::span(effects_));
    archive.sync_array("cursor", std::span(cursor_));
    archive.sync("colour", colour_);
    archive.sync("effect", effect_);
    archive.sync("command", command_);
    archive.sync("index", index_);
    archive.sync("remaining", remaining_);
    if (archive.section_version() >= 2) {
      archive.sync("programmed", programmed_);
    }
    archive.sync("received", received_);
    archive.sync("row", row_);
    archive.sync("blink", blink_);
    archive.sync("status", status_);
    archive.sync("reverse", reverse_);
    archive.sync("cursor_on", cursor_on_);
  });
}
} // namespace vitrine::devices
