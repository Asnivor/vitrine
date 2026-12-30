// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Miodrag Milanovic
// Derived from: MAME @ db241df3f0 src/devices/bus/idpartner/gdp.cpp (the card's ports)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/idpartner/graphics_card.h"

#include <algorithm>
#include <cmath>

namespace vitrine::cores::idpartner {

namespace {

// Port 30, the PIO's port A.
constexpr std::uint8_t kShownPage = 0x01, kWrittenPage = 0x02, kInvert = 0x04, kGdpInterrupt = 0x20,
                       kAvdcInterrupt = 0x40, kScrollCuts = 0x80;
// Port 32, its port B.
constexpr std::uint8_t kStretch = 0x01, kNoText = 0x08, kLightScreen = 0x10, kFastDots = 0x80;
// A character's attributes.
constexpr std::uint8_t kBlink = 0x01, kUnderline = 0x02, kSoftCharacter = 0x04, kHighlight = 0x10, kReverse = 0x20,
                       kSecondExtra = 0x40, kFirstExtra = 0x80;

// What the text's four outputs add to the picture: the card's resistors, as their shares of the strongest. The graphics
// use the strongest one, too.
constexpr double kGray = 1.0 / 1.5, kWhite = 1.0, kSecond = 1.0 / 1.8, kFirst = 1.0 / 2.2;

// Brightnesses, 0 to 255, where a highlighted character has the most.
std::uint8_t brightness(double signal) {
  return static_cast<std::uint8_t>(255.0 * std::sqrt(std::min(1.0, signal / (kWhite + kGray))) + 0.5);
}

} // namespace

GraphicsCard::GraphicsCard(std::span<const std::uint8_t> font, std::span<const std::uint8_t> gdp_font)
    : font_(font), gdp_(gdp_font), screen_(kWidth, kHeight, 32, 16) {
  avdc_.set_external_frame(true);
  pio_.strobes_without_ready = true;
  pio_.in_pa = [this] {
    return static_cast<std::uint8_t>((avdc_.interrupt() ? 0 : kAvdcInterrupt) | (gdp_.interrupt() ? 0 : kGdpInterrupt) |
                                     (port_a_ & ~(kAvdcInterrupt | kGdpInterrupt)));
  };
  pio_.in_pb = [this] { return port_b_; };
  pio_.out_pa = [this](std::uint8_t value) {
    port_a_ = value;
    gdp_.set_tall(tall());
  };
  pio_.out_pb = [this](std::uint8_t value) { port_b_ = value; };
  set_phosphor("Green");
}

void GraphicsCard::set_phosphor(std::string_view name) {
  screen_.set_phosphor(name);
  const auto full = screen_.ink(cpm::MonoScreen::kBright);
  for (std::uint32_t level = 0; level < inks_.size(); ++level) {
    inks_[level] = 0xFF000000;
    for (int shift = 0; shift < 24; shift += 8) {
      inks_[level] |= (full >> shift & 0xFF) * level / 255 << shift;
    }
  }
}

void GraphicsCard::reset() {
  avdc_.reset();
  gdp_.reset();
  pio_.reset();
  gdp_.set_tall(tall());
  avdc_interrupt_ = gdp_interrupt_ = false;
}

std::uint8_t GraphicsCard::read(int port, std::int64_t time) {
  run_to(time);
  next_event_ = time;
  switch (port >> 2) {
  case 0x30 >> 2:
    return pio_.read_alt(port & 3);
  case 0x34 >> 2:
    switch (port & 3) {
    case 0:
      return avdc_.character();
    case 1:
      return avdc_.attributes();
    case 2:
      return static_cast<std::uint8_t>(0x6F | (dot_read_ ? 0 : 0x80) | (avdc_.last_scan() ? 0x10 : 0));
    default:
      return 0xFF;
    }
  case 0x38 >> 2:
  case 0x3C >> 2:
    return avdc_.read(port & 7);
  default:
    return port < 0x30 ? gdp_.read(port & 15) : 0xFF;
  }
}

void GraphicsCard::write(int port, std::uint8_t value, std::int64_t time) {
  run_to(time);
  next_event_ = time;
  switch (port >> 2) {
  case 0x30 >> 2:
    pio_.write_alt(port & 3, value);
    break;
  case 0x34 >> 2:
    if ((port & 3) == 0) {
      avdc_.write_character(value);
    } else if ((port & 3) == 1) {
      avdc_.write_attributes(value);
    } else if ((port & 3) == 2) {
      scroll_ = value;
    }
    break;
  case 0x38 >> 2:
  case 0x3C >> 2:
    avdc_.write(port & 7, value, *this);
    break;
  default:
    if (port < 0x30) {
      gdp_.write(port & 15, value, *this);
    }
    break;
  }
  interrupts();
}

// The strobes of the PIO's ports are the chips' interrupts, as pulses.
void GraphicsCard::interrupts() {
  if (avdc_.interrupt() && !avdc_interrupt_) {
    pio_.strobe_b(false);
    pio_.strobe_b(true);
  }
  if (gdp_.interrupt() && !gdp_interrupt_) {
    pio_.strobe_a(false);
    pio_.strobe_a(true);
  }
  avdc_interrupt_ = avdc_.interrupt();
  gdp_interrupt_ = gdp_.interrupt();
}

bool GraphicsCard::run_to(std::int64_t time) {
  constexpr std::int64_t kShownCycles = 180; // 45 of the 64 microseconds: 80 characters of nine 16 MHz dots
  constexpr int kSyncLine = 3;               // where the sync starts in the graphics chip's blanking
  bool frame = false;
  while (true) {
    const std::int64_t end = line_at_ + kShownCycles;
    if (!line_ended_ && time >= end) {
      avdc_.end_line(*this);
      line_ended_ = true;
    }
    if (time < line_at_ + kLineCycles) {
      break;
    }
    line_at_ += kLineCycles;
    line_ended_ = false;
    line_ = line_ + 1 == kLines ? 0 : line_ + 1;
    gdp_.run_to(line_at_ * devices::Ef9367::kClocksPerLine / kLineCycles);
    // the text's first line comes after its own sync and back porch
    const int blank = avdc_.total_lines() - avdc_.active_lines();
    if (line_ == std::min(kSyncLine + blank, kLines - kTextLines)) {
      avdc_.start_frame();
    }
    text_line_.fill(0);
    avdc_.start_line(*this);
    if (avdc_.line() >= 0 && avdc_.line() < kTextLines) {
      draw_line(avdc_.line());
    }
    frame = frame || line_ == 0;
  }
  gdp_.run_to(time * devices::Ef9367::kClocksPerLine / kLineCycles);
  interrupts();
  next_event_ = line_ended_ ? line_at_ + kLineCycles : line_at_ + kShownCycles;
  const std::int64_t gdp = gdp_.next_event() * kLineCycles / devices::Ef9367::kClocksPerLine + 1;
  next_event_ = std::max(time + 1, std::min(next_event_, gdp));
  return frame;
}

// ---- the text ----

// 4K of characters and as much of attributes; from 2000 a memory for the shapes of 128 more characters.
std::uint16_t GraphicsCard::avdc_read(std::uint16_t address) {
  if ((address & 0x2000) != 0) {
    return static_cast<std::uint16_t>(0xFF00 | soft_font_[address % kSoftFontBytes]);
  }
  const std::size_t at = address % kTextBytes;
  return static_cast<std::uint16_t>(text_[kTextBytes + at] << 8 | text_[at]);
}

void GraphicsCard::avdc_write(std::uint16_t address, std::uint16_t value) {
  if ((address & 0x2000) != 0) {
    soft_font_[address % kSoftFontBytes] = static_cast<std::uint8_t>(value);
    return;
  }
  const std::size_t at = address % kTextBytes;
  text_[at] = static_cast<std::uint8_t>(value);
  text_[kTextBytes + at] = static_cast<std::uint8_t>(value >> 8);
}

// The attribute controller's part (Signetics SCB2675, in its monochrome mode).
void GraphicsCard::avdc_character(int column, int /*line*/, const devices::Scn2674Character& character) {
  static constexpr std::array<int, 4> kDots = {10, 7, 8, 9};
  const int width = kDots[port_b_ >> 5 & 3];
  const auto attributes = character.attributes;
  const auto has = [attributes](std::uint8_t bit) { return (attributes & bit) != 0; };

  const std::size_t shape =
      static_cast<std::size_t>(character.code) << 4 | static_cast<std::size_t>(character.scan & 15);
  unsigned dots = has(kSoftCharacter) ? soft_font_[shape % kSoftFontBytes] : font_[shape];
  dots |= dots << 1 & 0x100;    // the last dot again, for shapes that join up
  if (character.double_width) { // each is written twice, and shows one half of itself
    unsigned wide = 0;
    const unsigned half = (column & 1) != 0 ? dots >> width / 2 : dots;
    for (int dot = 0; dot < width; ++dot) {
      wide |= (half >> dot / 2 & 1) << dot;
    }
    dots = wide;
  }
  if ((port_b_ & kStretch) != 0) {
    dots |= dots << 1;
  }
  if (has(kUnderline) && character.underline) {
    dots = ~0u;
  }

  const bool reverse = has(kReverse) != ((port_b_ & kLightScreen) != 0);
  double ink = reverse ? 0.0 : has(kHighlight) ? kWhite + kGray : kWhite;
  double paper = !reverse ? 0.0 : has(kHighlight) ? kWhite : kGray;
  if (has(kBlink) && character.blink) {
    ink = reverse ? kWhite : has(kHighlight) ? kWhite : kGray;
    paper = reverse ? 0.0 : paper;
  }
  if ((port_b_ & kNoText) != 0) {
    ink = paper;
  }
  if (character.cursor) {
    std::swap(ink, paper);
    ink = paper > 0.0 && ink == paper ? 0.0 : ink;
  }
  const double extra = (has(kFirstExtra) ? kFirst : 0.0) + (has(kSecondExtra) ? kSecond : 0.0);
  const auto lit = brightness(ink + extra);
  const auto dark = brightness(paper + extra);
  const auto shade = [&](int dot) { return (dots >> dot & 1) != 0 ? lit : dark; };

  if ((port_b_ & kFastDots) != 0) { // 24 MHz, as the graphics
    const int left = (kWidth - avdc_.columns() * width) / 2 + column * width;
    if (left >= 0 && left + width <= kWidth) {
      for (int dot = 0; dot < width; ++dot) {
        text_line_[static_cast<std::size_t>(left + dot)] = shade(dot);
      }
    }
    return;
  }
  // 16 MHz: two dots are as wide as three
  const int start = (kWidth * 2 / 3 - avdc_.columns() * width) / 2 + column * width;
  if (start < 0 || start + width > kWidth * 2 / 3) {
    return;
  }
  for (int dot = 0; dot < width; ++dot) {
    const int at = start + dot;
    const auto level = shade(dot);
    const auto out = static_cast<std::size_t>(at / 2 * 3);
    if ((at & 1) == 0) {
      text_line_[out] = level;
      text_line_[out + 1] = static_cast<std::uint8_t>(level / 2);
    } else {
      text_line_[out + 1] = static_cast<std::uint8_t>(text_line_[out + 1] + (level + 1) / 2);
      text_line_[out + 2] = level;
    }
  }
}

// ---- the graphics ----

// The scroll register is added to the lines' numbers, for writing and for showing alike.
int GraphicsCard::scrolled(int y) const {
  const int height = tall() ? 512 : 256;
  return (y + scroll_ * (tall() ? 2 : 1)) & (height - 1);
}

std::size_t GraphicsCard::place(int page, int x, int y) const {
  return static_cast<std::size_t>(page) * kPage + static_cast<std::size_t>(scrolled(y)) * 128 +
         static_cast<std::size_t>(x >> 3);
}

void GraphicsCard::gdp_plot(int x, int y, bool pen) {
  auto& dots = dots_[place((port_a_ & kWrittenPage) != 0 ? 1 : 0, x, y)];
  const auto bit = static_cast<std::uint8_t>(0x80 >> (x & 7));
  if ((port_a_ & kInvert) != 0) {
    dots ^= pen ? bit : 0;
  } else {
    dots = static_cast<std::uint8_t>(pen ? dots | bit : dots & ~bit);
  }
}

void GraphicsCard::gdp_fill(bool pen) {
  const auto page = std::span(dots_).subspan((port_a_ & kWrittenPage) != 0 ? kPage : 0, kPage);
  std::ranges::fill(page, static_cast<std::uint8_t>(pen ? 0xFF : 0x00));
}

void GraphicsCard::gdp_access(int x, int y) {
  dot_read_ = (dots_[place((port_a_ & kWrittenPage) != 0 ? 1 : 0, x, y)] << (x & 7) & 0x80) != 0;
}

// Two lines of the picture for one of the text: the graphics' 256 lines are as tall, their 512 half.
void GraphicsCard::draw_line(int line) {
  constexpr int kGraphicsWidth = 1024;
  constexpr int kGraphicsTop = (kHeight - 512) / 2;
  constexpr int kGraphicsLeft = (kWidth - kGraphicsWidth) / 2;
  const auto white = brightness(kWhite);
  for (int half = 0; half < 2; ++half) {
    const int y = line * 2 + half;
    std::uint32_t* const out = screen_.line(y);
    for (int x = 0; x < kWidth; ++x) {
      out[x] = inks_[text_line_[static_cast<std::size_t>(x)]];
    }
    const int down = y - kGraphicsTop;
    if (down < 0 || down >= 512 || !gdp_.showing()) {
      continue;
    }
    const int up = tall() ? 511 - down : 255 - down / 2;
    const int height = tall() ? 512 : 256;
    if ((port_a_ & kScrollCuts) != 0 && up + scroll_ * (tall() ? 2 : 1) >= height) {
      continue; // what scrolled out doesn't come in again on the other side
    }
    const std::size_t from = place((port_a_ & kShownPage) != 0 ? 1 : 0, 0, up);
    for (int byte = 0; byte < kGraphicsWidth / 8; ++byte) {
      const unsigned dots = dots_[from + static_cast<std::size_t>(byte)];
      for (int dot = 0; dots != 0 && dot < 8; ++dot) {
        if ((dots << dot & 0x80) == 0) {
          continue;
        }
        const int x = kGraphicsLeft + byte * 8 + dot;
        const unsigned text = text_line_[static_cast<std::size_t>(x)];
        out[x] = inks_[text >= white ? text : std::min(255u, text + white)];
      }
    }
  }
}

void GraphicsCard::sync_state(emu::StateArchive& archive) {
  archive.section("graphics_card", 1, [&] {
    archive.sync_array("text", std::span(text_));
    archive.sync_array("soft_font", std::span(soft_font_));
    archive.sync_array("dots", std::span(dots_));
    archive.sync("port_a", port_a_);
    archive.sync("port_b", port_b_);
    archive.sync("scroll", scroll_);
    archive.sync("dot_read", dot_read_);
    archive.sync("avdc_interrupt", avdc_interrupt_);
    archive.sync("gdp_interrupt", gdp_interrupt_);
    archive.sync("line_ended", line_ended_);
    archive.sync("line", line_);
    archive.sync("line_at", line_at_);
    archive.sync("next_event", next_event_);
    avdc_.sync_state(archive);
    gdp_.sync_state(archive);
    pio_.sync_state(archive);
  });
}

} // namespace vitrine::cores::idpartner
