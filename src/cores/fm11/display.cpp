// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) 2026 sueyasu
// Derived from: fm11-emulator src/boards/DisplaySubsystem.h and MainBoard.h @ 8e517dd
// (github.com/sueyasu/fm11-emulator:
//   the display processor's registers and its handshake with the main one)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. A 6845 that runs, with a picture drawn as
// it
//   scans; the blanking and sync flags taken from it; the text's own ROM; savestates.

#include "cores/fm11/display.h"

#include "devices/video/dots/dots.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::fm11 {
namespace {

// The ROM's two tables for the CRTC (at CDE1) give 864 dots by 440 lines or 1024 by 262. With the first, Fujitsu's
// 400-line monitors run at 24.37 kHz, which is a clock of 21.0526 MHz; the second is the FM-7's picture, on its 16.128
// MHz.
constexpr int kHighDotsKhz = 21'052;
constexpr int kLowDotsKhz = 16'128;
constexpr int kHighFieldDots = 864 * 440;
constexpr int kLowFieldDots = 1024 * 262;

constexpr int kCellDots = 16; // of a CRTC character with 80 columns; twice that with 40
constexpr int kCells = 2;     // of the text in one of its characters
constexpr int kGlyphDots = 8;

// The part of the signal the monitor shows: the 640 dots in the middle of its width, and the picture's lines.
constexpr int kWidth = 704;
constexpr int kVirtualHeight = kWidth * 3 / 4;
constexpr int kHighFirstDot = 128;
constexpr int kLowFirstDot = 192;
constexpr int kHighFirstLine = 20;
constexpr int kHighLines = 440;
constexpr int kLowFirstLine = 52;
constexpr int kLowLines = 220;

constexpr int kMostLines = 4096; // where the count stops if no sync comes
constexpr int kBytesPerLine = 80;
constexpr std::size_t kTallFont = 0x1000; // where the characters of 16 lines begin, after those of 8
constexpr int kTallLines = 16;
constexpr int kShortLines = 8;

constexpr std::uint16_t kWorkBase = 0x8000;
constexpr std::uint16_t kDeviceBase = 0xA000;
constexpr std::uint16_t kLowerRomBase = 0xB000;
constexpr std::uint16_t kUpperRomBase = 0xC000;
constexpr int kFirstPort = 0xAFE0;

enum Port {
  kMode = 0xAFE0,
  kPlaneControl = 0xAFE1,
  kShownOptions = 0xAFE2,
  kAccessPage = 0xAFE3,
  kFirqCauses = 0xAFE4,
  kCancelTaken = 0xAFE5,
  kVideoStatus = 0xAFE6,
  kCallMain = 0xAFE7,
  kAccessHigh = 0xAFE8,
  kAccessLow = 0xAFE9,
  kShownHigh = 0xAFEA,
  kShownLow = 0xAFEB,
  kKeyStatus = 0xAFEC,
  kKeyData = 0xAFED,
  kCrtcSelect = 0xAFEE,
  kCrtcData = 0xAFEF,
  kMessages = 0xAFF0,
  kAttentionTaken = 0xAFF3,
  kKanjiHigh = 0xAFF4,
  kKanjiLow = 0xAFF5,
  kKanjiLeft = 0xAFF6,
  kKanjiRight = 0xAFF7,
  kBuzzer = 0xAFF8
};

// AFE6. The ROM waits for bit 7 to rise before it moves the picture (CDC6), and for bit 2 before it changes the mode
// (CDD1): a field's blanking and its sync. Bit 6 is the monitor's, and picks the CRTC's table (CD27).
constexpr std::uint8_t kBlanking = 0x80;
constexpr std::uint8_t kHighResolution = 0x40;
constexpr std::uint8_t kAlwaysSet = 0x20;
constexpr std::uint8_t kSync = 0x04;

// The text's attribute. Its lowest three bits are blue, red and green.
constexpr std::uint8_t kReversed = 0x08;
constexpr std::uint8_t kBright = 0x20;

constexpr std::uint8_t kClockChosen = 0x80; // AFF4: the clock's registers instead of the kanji
constexpr std::uint8_t kKanjiUnfitted = 0xF0;
constexpr int kKanjiBytes = 32;

constexpr std::uint16_t kWindowMask = 0x7FFF;
constexpr std::size_t kPageSize = 0x4000;

constexpr std::uint32_t kBlack = 0xFF000000;
constexpr std::uint32_t kInverse = 0x00FFFFFF;

// Blue, red, green and intensity from bit 0, on a monitor with digital inputs.
constexpr std::uint32_t colour_of(int number) {
  constexpr std::uint32_t kDim = 0xC0;
  constexpr std::uint32_t kFull = 0xFF;
  constexpr std::uint32_t kGrey = 0xFF606060; // intensity alone
  const bool bright = (number & 8) != 0;
  if ((number & 7) == 0) {
    return bright ? kGrey : kBlack;
  }
  const std::uint32_t level = bright ? kFull : kDim;
  return kBlack | ((number & 2) != 0 ? level << 16 : 0) | ((number & 4) != 0 ? level << 8 : 0) |
         ((number & 1) != 0 ? level : 0);
}

constexpr std::array<std::uint32_t, 16> kColours = [] {
  std::array<std::uint32_t, 16> colours{};
  for (int number = 0; number < 16; ++number) {
    colours[static_cast<std::size_t>(number)] = colour_of(number);
  }
  return colours;
}();

} // namespace

Display::Display(int clock_hz, bool high_resolution)
    : clock_hz_(clock_hz), high_resolution_(high_resolution), dots_khz_(high_resolution ? kHighDotsKhz : kLowDotsKhz),
      pixels_(static_cast<std::size_t>(kWidth) * static_cast<std::size_t>(high_resolution ? kHighLines : kLowLines),
              kBlack) {}

void Display::load_roms(std::span<const std::uint8_t> upper, std::span<const std::uint8_t> lower,
                        std::span<const std::uint8_t> font, std::span<const std::uint8_t> kanji) {
  upper_rom_.assign(upper.begin(), upper.end());
  lower_rom_.assign(lower.begin(), lower.end());
  font_.assign(font.begin(), font.end());
  kanji_.assign(kanji.begin(), kanji.end());
}

void Display::power_on() {
  planes.fill(0);
  work_.fill(0);
  clock_registers_.fill(0);
  std::fill(pixels_.begin(), pixels_.end(), kBlack);
  crtc_.hard_reset();
  dots_owed_ = 0;
  field_ = false;
  line_shown_ = false;
  blank_ = true;
  line_ = 0;
  shown_line_ = 0;
  place_ = 0;
  column_ = 0;
  reset();
}

void Display::reset() {
  crtc_.reset();
  device_ram_.fill(0);
  palette_.fill(0);
  messages_.fill(0);
  mode_ = 0;
  plane_control_ = 0;
  shown_options_ = 0;
  access_page_ = 0;
  access_high_ = 0;
  access_offset_ = 0;
  shown_high_ = 0;
  shown_offset_ = 0;
  kanji_high_ = 0;
  kanji_code_ = 0;
  kanji_left_ = 0;
  kanji_right_ = 0;
  key_status_ = 0;
  key_data_ = 0;
  firq_causes_ = 0;
  started_ = false;
  halted_ = false;
  busy_ = true;
  cancel_ = false;
  acknowledged_ = false;
  call_read_ = false;
  buzzer_ = false;
  events_ = 0;
}

std::uint64_t Display::dots_per_field() const {
  return static_cast<std::uint64_t>(high_resolution_ ? kHighFieldDots : kLowFieldDots);
}

// ---- the main processor's side ----

void Display::control(std::uint8_t value) {
  constexpr std::uint8_t kHalt = 0x80;
  constexpr std::uint8_t kCancel = 0x40;
  halted_ = (value & kHalt) != 0;
  if (halted_) {
    busy_ = true; // until the display's program says that it is ready again
  }
  cancel_ = (value & kCancel) != 0;
}

std::uint8_t Display::take_events() {
  if ((events_ & kAttention) != 0) {
    call_read_ = true;
  }
  return std::exchange(events_, std::uint8_t{0});
}

void Display::acknowledge() {
  events_ = static_cast<std::uint8_t>(events_ & ~kAttention);
  acknowledged_ = true;
  call_read_ = false;
}

// The display's program asks whether its call was heard. If nobody has it still, the call is made again.
std::uint8_t Display::answer_attention() {
  const bool heard = std::exchange(acknowledged_, false);
  if (!heard) {
    events_ |= kAttention;
  }
  return heard ? 0x80 : 0;
}

void Display::give_key(int code) {
  key_status_ = static_cast<std::uint8_t>(code >> 8);
  key_data_ = static_cast<std::uint8_t>(code & 0xFF);
  firq_causes_ |= kKeyCause;
}

// ---- memory ----

std::size_t Display::window_address(std::uint16_t address) const {
  const std::size_t page = (access_page_ >> 3) & 3;
  return (page * kPageSize + ((access_offset_ + address) & kWindowMask)) % kPlaneSize;
}

std::uint8_t Display::peek(std::uint16_t address) const {
  if (address < kWorkBase) {
    const std::size_t plane = std::min<std::size_t>(plane_control_ >> 6, kPlanes - 1);
    return planes[plane * kPlaneSize + window_address(address)];
  }
  if (address < kDeviceBase) {
    return work_[address - kWorkBase];
  }
  if (address >= kUpperRomBase) {
    return upper_rom_[address - kUpperRomBase];
  }
  if (address >= kLowerRomBase) {
    return lower_rom_.empty() ? std::uint8_t{0xFF} : lower_rom_[address - kLowerRomBase];
  }
  return address >= kFirstPort ? peek_device(address) : device_ram_[address - kDeviceBase];
}

std::uint8_t Display::read(std::uint16_t address) {
  return address >= kFirstPort && address < kLowerRomBase ? read_device(address) : peek(address);
}

void Display::write(std::uint16_t address, std::uint8_t value) {
  if (address < kWorkBase) {
    write_window(address, value);
  } else if (address < kDeviceBase) {
    work_[address - kWorkBase] = value;
  } else if (address < kLowerRomBase) {
    device_ram_[address - kDeviceBase] = value;
    if (address >= kFirstPort) {
      write_device(address, value);
    }
  }
}

// A plane is written, left alone, or cleared.
void Display::write_window(std::uint16_t address, std::uint8_t value) {
  constexpr int kKeptShift = 3;
  const std::size_t place = window_address(address);
  for (std::size_t plane = 0; plane < kPlanes; ++plane) {
    if (((plane_control_ >> plane) & 1) != 0) {
      planes[plane * kPlaneSize + place] = value;
    } else if (((plane_control_ >> (plane + kKeptShift)) & 1) == 0) {
      planes[plane * kPlaneSize + place] = 0;
    }
  }
}

// ---- the devices ----

std::uint8_t Display::kanji_byte(int place) const {
  const auto address = static_cast<std::size_t>(kanji_code_ * kKanjiBytes + place);
  return place < kKanjiBytes && address < kanji_.size() ? kanji_[address] : std::uint8_t{0};
}

std::uint8_t Display::peek_device(int port) const {
  switch (port) {
  case kMode:
    return static_cast<std::uint8_t>((mode_ & ~kReady) | (busy_ ? 0 : kReady));
  case kFirqCauses:
    return firq_causes_;
  case kVideoStatus:
    return static_cast<std::uint8_t>((blank_ ? kBlanking : 0) | (high_resolution_ ? kHighResolution : 0) | kAlwaysSet |
                                     (crtc_.vsync() ? kSync : 0));
  case kAccessLow:
    return static_cast<std::uint8_t>(access_offset_ & 0xFF);
  case kShownLow:
    return static_cast<std::uint8_t>(shown_offset_ & 0xFF);
  case kKeyStatus:
    return key_status_;
  case kKeyData:
    return key_data_;
  case kCrtcSelect:
    return static_cast<std::uint8_t>(crtc_.index());
  case kCrtcData:
    return crtc_.reg(crtc_.index());
  case kAttentionTaken:
    return acknowledged_ ? 0x80 : 0;
  case kKanjiLeft:
    return (kanji_high_ & kClockChosen) != 0 ? std::uint8_t{0} : kanji_byte(kanji_left_);
  case kKanjiRight:
    return (kanji_high_ & kClockChosen) != 0 ? clock_registers_[kanji_high_ & 0x0F] : kanji_byte(kanji_right_);
  case kCancelTaken:
  case kCallMain:
  case kBuzzer:
  case kBuzzer + 1:
    return 0;
  default:
    return device_ram_[static_cast<std::size_t>(port - kDeviceBase)];
  }
}

std::uint8_t Display::read_device(int port) {
  const std::uint8_t value = peek_device(port);
  switch (port) {
  case kFirqCauses:
    firq_causes_ = 0;
    break;
  case kCancelTaken:
    cancel_ = false;
    break;
  case kCallMain:
    acknowledged_ = false;
    call_read_ = false;
    events_ |= kAttention;
    break;
  case kKeyStatus:
    key_status_ = 0;
    break;
  case kKeyData:
    key_data_ = 0;
    break;
  case kAttentionTaken:
    return answer_attention();
  case kKanjiLeft:
    if ((kanji_high_ & kClockChosen) == 0 && kanji_left_ < kKanjiBytes) {
      kanji_left_ += 2;
    }
    break;
  case kKanjiRight:
    if ((kanji_high_ & kClockChosen) == 0 && kanji_right_ < kKanjiBytes) {
      kanji_right_ += 2;
    }
    break;
  case kBuzzer:
  case kBuzzer + 1:
    buzzer_ = true;
    break;
  default:
    break;
  }
  return value;
}

void Display::write_device(int port, std::uint8_t value) {
  switch (port) {
  case kMode:
    mode_ = value;
    started_ = true;
    busy_ = (value & kReady) == 0;
    break;
  case kPlaneControl:
    plane_control_ = value;
    break;
  case kShownOptions:
    shown_options_ = value;
    break;
  case kAccessPage:
    access_page_ = value;
    break;
  case kAccessHigh:
    access_high_ = value;
    break;
  case kAccessLow: // the window moves by words
    access_offset_ = static_cast<std::uint16_t>((access_high_ << 8 | value) & kWindowMask & ~1);
    break;
  case kShownHigh:
    shown_high_ = value;
    break;
  case kShownLow:
    shown_offset_ = static_cast<std::uint16_t>((shown_high_ << 8 | value) & kWindowMask);
    break;
  case kCrtcSelect:
    crtc_.write_index(value);
    break;
  case kCrtcData:
    crtc_.write_data(value);
    break;
  case kMessages:
  case kMessages + 1:
  case kMessages + 2:
    messages_[static_cast<std::size_t>(port - kMessages)] = value;
    break;
  case kKanjiHigh:
    kanji_high_ = value;
    break;
  case kKanjiLow:
    write_kanji_code(value);
    break;
  case kKanjiRight:
    if ((kanji_high_ & kClockChosen) != 0) {
      clock_registers_[kanji_high_ & 0x0F] = value;
    }
    break;
  case kBuzzer:
  case kBuzzer + 1:
    buzzer_ = false;
    break;
  default:
    break;
  }
}

// The code chooses a glyph and starts both halves at its top. The second level's ROM (AFF4 bit 4) isn't fitted.
void Display::write_kanji_code(std::uint8_t low) {
  if ((kanji_high_ & kKanjiUnfitted) != 0) {
    return;
  }
  kanji_code_ = static_cast<std::uint16_t>((kanji_high_ & 0x0F) << 8 | low);
  kanji_left_ = 0;
  kanji_right_ = 1;
}

// ---- the scan ----

bool Display::clock() {
  field_ = false;
  const int width = (mode_ & kEightyColumns) != 0 ? 1 : 2;
  const int character = clock_hz_ / 1000 * kCellDots * width;
  dots_owed_ += dots_khz_;
  if (dots_owed_ >= character) {
    dots_owed_ -= character;
    clock_character();
  }
  return field_;
}

void Display::crtc_hsync_on() {
  blank_ = !line_shown_;
  if (line_ < kMostLines) {
    ++line_;
    if (line_shown_) {
      ++shown_line_;
    }
  }
  line_shown_ = false;
  place_ = 0;
  column_ = 0;
}

void Display::crtc_vsync_on() {
  field_ = true;
  line_ = 0;
  shown_line_ = 0;
}

void Display::clock_character() {
  crtc_.clock();
  const int width = (mode_ & kEightyColumns) != 0 ? 1 : 2;
  const int first_line = high_resolution_ ? kHighFirstLine : kLowFirstLine;
  const int lines = high_resolution_ ? kHighLines : kLowLines;
  const int row = line_ - first_line;
  const int dot = place_ * kCellDots - (high_resolution_ ? kHighFirstDot : kLowFirstDot);
  const int dots = width * kCellDots;
  const bool visible = drawing_ && row >= 0 && row < lines && dot >= 0 && dot + dots <= kWidth;
  std::uint32_t* const out = visible ? pixels_.data() + static_cast<std::ptrdiff_t>(row) * kWidth + dot : nullptr;
  if (crtc_.disptmg()) {
    line_shown_ = true;
    if (visible) {
      draw_character(out, width);
    }
    column_ += kCells * width;
  } else if (visible) {
    std::fill_n(out, dots, kBlack);
  }
  place_ += width;
}

// Where in a plane the page on show begins. One of 400 lines is two of the others.
std::size_t Display::shown_page() const {
  const int page = (shown_options_ >> 3) & ((shown_options_ & kFourHundredLines) != 0 ? 2 : 3);
  return static_cast<std::size_t>(page) * kPageSize;
}

// Of the byte under the beam, from there.
int Display::shown_offset() const {
  const bool doubled = high_resolution_ && (shown_options_ & kFourHundredLines) == 0;
  return shown_offset_ + (doubled ? shown_line_ / 2 : shown_line_) * kBytesPerLine + column_;
}

// A glyph's dots in this line, the leftmost in bit 7.
std::uint8_t Display::glyph_line(std::uint8_t character) const {
  const int line = crtc_.ra();
  const int lines = high_resolution_ ? kTallLines : kShortLines;
  if (line >= lines) {
    return 0;
  }
  const int place = character * kTallLines + line; // the short ones have as much room
  return font_[(high_resolution_ ? kTallFont : 0) + static_cast<std::size_t>(place)];
}

// The text lies over the planes, which show wherever a character has no dot.
void Display::draw_character(std::uint32_t* out, int dot_width) {
  const std::size_t page = shown_page();
  int offset = shown_offset();
  std::array<std::uint32_t, 8> colours{};
  for (std::size_t pen = 0; pen < colours.size(); ++pen) {
    colours[pen] = kColours[palette_[pen & shown_options_ & kShownPlanes]];
  }
  for (int cell = 0; cell < kCells; ++cell) {
    const auto place = static_cast<std::size_t>((crtc_.vma() * kCells + cell) * 2) & 0x0FFF;
    const std::uint8_t attribute = work_[place + 1];
    std::uint8_t glyph = glyph_line(work_[place]);
    if ((attribute & kReversed) != 0) {
      glyph = static_cast<std::uint8_t>(~glyph);
    }
    const std::uint32_t ink =
        kColours[static_cast<std::size_t>((attribute & 7) | ((attribute & kBright) != 0 ? 8 : 0))];
    const bool cursor = crtc_.cudisp() && ((mode_ & kCursorRight) != 0) == (cell == 1);
    const std::uint32_t inverse = cursor ? kInverse : 0;
    for (int byte = 0; byte < dot_width; ++byte) {
      const std::size_t address = (page + static_cast<std::size_t>(offset & kWindowMask)) % kPlaneSize;
      const std::uint8_t blue = planes[address];
      const std::uint8_t red = planes[kPlaneSize + address];
      const std::uint8_t green = planes[2 * kPlaneSize + address];
      ++offset;
      const devices::Dots lit = devices::dots_of(blue) | devices::dots_of(red) << 1 | devices::dots_of(green) << 2;
      for (int dot = 0; dot < kGlyphDots; ++dot) {
        const int glyph_dot = kGlyphDots - 1 - (byte * kGlyphDots + dot) / dot_width;
        const std::uint32_t behind = colours[devices::dot_at(lit, dot)];
        *out++ = ((glyph >> glyph_dot) & 1) != 0 ? ink ^ inverse : behind ^ inverse;
      }
    }
  }
}

emu::VideoView Display::view() const {
  return {pixels_.data(), kWidth, high_resolution_ ? kHighLines : kLowLines, kWidth, kWidth, kVirtualHeight, 1};
}

void Display::sync_state(emu::StateArchive& archive) {
  archive.section("fm11_display", 1, [&] {
    archive.sync_array("planes", std::span(planes));
    archive.sync_array("work", std::span(work_));
    archive.sync_array("device_ram", std::span(device_ram_));
    archive.sync_array("palette", std::span(palette_));
    archive.sync("dots_owed", dots_owed_);
    archive.sync("line_shown", line_shown_);
    archive.sync("blank", blank_);
    archive.sync("line", line_);
    archive.sync("shown_line", shown_line_);
    archive.sync("place", place_);
    archive.sync("column", column_);
    archive.sync("mode", mode_);
    archive.sync("plane_control", plane_control_);
    archive.sync("shown_options", shown_options_);
    archive.sync("access_page", access_page_);
    archive.sync("access_high", access_high_);
    archive.sync("access_offset", access_offset_);
    archive.sync("shown_high", shown_high_);
    archive.sync("shown_offset", shown_offset_);
    archive.sync("kanji_high", kanji_high_);
    archive.sync("kanji_code", kanji_code_);
    archive.sync("kanji_left", kanji_left_);
    archive.sync("kanji_right", kanji_right_);
    archive.sync_array("clock_registers", std::span(clock_registers_));
    archive.sync("key_status", key_status_);
    archive.sync("key_data", key_data_);
    archive.sync("firq_causes", firq_causes_);
    archive.sync("started", started_);
    archive.sync("halted", halted_);
    archive.sync("busy", busy_);
    archive.sync("cancel", cancel_);
    archive.sync("acknowledged", acknowledged_);
    archive.sync("call_read", call_read_);
    archive.sync("buzzer", buzzer_);
    archive.sync("events", events_);
    archive.sync_array("messages", std::span(messages_));
    crtc_.sync_state(archive);
  });
}

} // namespace vitrine::cores::fm11
