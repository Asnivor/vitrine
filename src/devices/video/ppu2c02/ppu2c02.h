// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ricoh's 2C02, the Famicom's and NES's picture processing unit, dot by dot: the 2C07 of the PAL consoles, the copies
// in Asian and Russian ones, and the 2C03 to 2C05 with RGB outputs are the same with other times or colours. See
// README.md.

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// What differs between the chips.
struct PpuKind {
  int lines;        // of a picture, the one before the first included
  int blank_line;   // on which the program is told of the blank
  bool skips_a_dot; // on every other picture
  bool swapped;     // the emphasis bits for red and green
  bool dark_edges;  // two dots at either side and the first line are never drawn
};
inline constexpr PpuKind kPpuNtsc = {262, 241, true, false, false};
inline constexpr PpuKind kPpuPal = {312, 241, false, true, true};
inline constexpr PpuKind kPpuDendy = {312, 291, false, true, false};

// Bus is called directly and has:
//   std::uint8_t ppu_read(std::uint16_t address);          // 0000h to 3EFFh: the cartridge's memory and the names'
//   void ppu_write(std::uint16_t address, std::uint8_t value);
//   void ppu_address(std::uint16_t address);               // it is on the bus now
template <class Bus>
class Ppu2c02 {
public:
  static constexpr int kWidth = 256;
  static constexpr int kHeight = 240;
  static constexpr int kLineDots = 341;
  static constexpr std::size_t kPixels = static_cast<std::size_t>(kWidth) * kHeight;

  // A dot: bits 0 to 5 the colour, 6 to 8 the emphasis of red, green and blue.
  using Picture = std::array<std::uint16_t, kPixels>;

  Ppu2c02(Bus& bus, const PpuKind& kind) : bus_(bus), kind_(kind) {}

  void power_on() {
    oam_.fill(0);
    palette_ = kFirstPalette;
    line_ = 0;
    dot_ = 0;
    v_ = 0;
    status_ = 0;
    oam_address_ = 0;
    odd_ = false;
    reset();
  }
  // The reset button. The Famicom's doesn't reach the chip.
  void reset() {
    control_ = 0;
    mask_ = 0;
    drawing_ = false;
    t_ = 0;
    fine_x_ = 0;
    second_ = false;
    buffer_ = 0;
    latch_ = 0;
    latch_age_.fill(pictures_);
    address_wait_ = 0;
    evaluation_ = {};
    next_line_.fill(0);
    this_line_.fill(0);
    second_oam_.fill(kNoSprite);
  }

  // ---- what the machine asks ----
  [[nodiscard]] bool nmi() const { return (status_ & kBlank) != 0 && (control_ & kNmiOn) != 0; }
  [[nodiscard]] int line() const { return line_; }
  [[nodiscard]] int dot() const { return dot_; }
  [[nodiscard]] bool drawing() const { return drawing_; }
  [[nodiscard]] bool tall_sprites() const { return (control_ & kTallSprites) != 0; }
  // It is fetching a sprite's tile now, not the background's.
  [[nodiscard]] bool fetching_sprites() const { return dot_ > kWidth && dot_ <= 320; }
  [[nodiscard]] const Picture& picture() const { return picture_; }
  [[nodiscard]] std::span<std::uint8_t> oam() { return oam_; }
  [[nodiscard]] std::span<std::uint8_t> palette() { return palette_; }
  // The dot's colour as it was drawn last, for a light gun.
  [[nodiscard]] std::uint16_t drawn(int x, int y) const {
    return picture_[static_cast<std::size_t>(y) * kWidth + static_cast<std::size_t>(x)];
  }

  // One dot. True when the last line has been drawn.
  bool tick() {
    if (dot_ == kLineDots - 1) {
      dot_ = 0;
      ++line_;
      if (line_ == kind_.lines) {
        line_ = 0;
        odd_ = !odd_;
        ++pictures_;
      }
      if (line_ < kHeight) {
        this_line_ = next_line_;
      }
      after_dot();
      return line_ == kHeight;
    }
    ++dot_;
    if (line_ < kHeight) {
      drawn_line_dot();
    } else if (line_ == kind_.lines - 1) {
      line_before_dot();
    } else if (line_ == kind_.blank_line && dot_ == 1) {
      if (!blank_missed_) {
        status_ |= kBlank;
      }
      blank_missed_ = false;
    }
    after_dot();
    return false;
  }

  // ---- the eight registers ----
  std::uint8_t read(unsigned reg) {
    switch (reg & 7) {
    case 2:
      drive_latch(static_cast<std::uint8_t>(status_ & 0xE0), 0xE0);
      if (line_ == kind_.blank_line && dot_ == 0) {
        blank_missed_ = true; // read just before it begins, the blank is never told
      }
      status_ &= static_cast<std::uint8_t>(~kBlank);
      second_ = false;
      break;
    case 4:
      drive_latch(read_oam(), 0xFF);
      break;
    case 7:
      read_memory();
      break;
    default:
      break;
    }
    return latch();
  }
  // Without what the reading does, for a debugger.
  [[nodiscard]] std::uint8_t peek(unsigned reg) const {
    switch (reg & 7) {
    case 2:
      return static_cast<std::uint8_t>((status_ & 0xE0) | (latch_ & 0x1F));
    case 4:
      return oam_[oam_address_];
    case 7:
      return (v_ & 0x3FFF) >= kPaletteStart ? palette_[palette_place(v_)] : buffer_;
    default:
      return latch_;
    }
  }
  void write(unsigned reg, std::uint8_t value) {
    drive_latch(value, 0xFF);
    switch (reg & 7) {
    case 0:
      control_ = value;
      t_ = static_cast<std::uint16_t>((t_ & ~0x0C00) | (value & 3) << 10);
      break;
    case 1:
      mask_ = value;
      break;
    case 3:
      oam_address_ = value;
      break;
    case 4:
      if (fetching()) { // it takes nothing, and goes on by a whole sprite
        oam_address_ = static_cast<std::uint8_t>((oam_address_ + 4) & 0xFC);
      } else {
        constexpr std::uint8_t kKept = 0xE3; // of a sprite's third byte
        oam_[oam_address_] = (oam_address_ & 3) == 2 ? static_cast<std::uint8_t>(value & kKept) : value;
        ++oam_address_;
      }
      break;
    case 5:
      if (!second_) {
        t_ = static_cast<std::uint16_t>((t_ & ~0x001F) | value >> 3);
        fine_x_ = value & 7;
      } else {
        t_ = static_cast<std::uint16_t>((t_ & ~0x73E0) | (value & 7) << 12 | (value & 0xF8) << 2);
      }
      second_ = !second_;
      break;
    case 6:
      if (!second_) {
        t_ = static_cast<std::uint16_t>((t_ & 0x00FF) | (value & 0x3F) << 8);
      } else {
        constexpr std::uint8_t kDots = 3;
        t_ = static_cast<std::uint16_t>((t_ & 0x7F00) | value);
        address_wait_ = kDots;
      }
      second_ = !second_;
      break;
    case 7:
      write_memory(value);
      break;
    default:
      break;
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("ppu2c02", 1, [&] {
      archive.sync_array("oam", std::span(oam_));
      archive.sync_array("second_oam", std::span(second_oam_));
      archive.sync_array("palette", std::span(palette_));
      archive.sync_array("this_line", std::span(this_line_));
      archive.sync_array("next_line", std::span(next_line_));
      archive.sync_array("latch_age", std::span(latch_age_));
      archive.sync("line", line_);
      archive.sync("dot", dot_);
      archive.sync("odd", odd_);
      archive.sync("pictures", pictures_);
      archive.sync("control", control_);
      archive.sync("mask", mask_);
      archive.sync("status", status_);
      archive.sync("drawing", drawing_);
      archive.sync("blank_missed", blank_missed_);
      archive.sync("v", v_);
      archive.sync("t", t_);
      archive.sync("fine_x", fine_x_);
      archive.sync("second", second_);
      archive.sync("address_wait", address_wait_);
      archive.sync("buffer", buffer_);
      archive.sync("latch", latch_);
      archive.sync("oam_address", oam_address_);
      archive.sync("fetch_address", fetch_address_);
      archive.sync("name", name_);
      archive.sync("attribute", attribute_);
      archive.sync("low", low_);
      archive.sync("high", high_);
      archive.sync("low_bits", low_bits_);
      archive.sync("high_bits", high_bits_);
      archive.sync("low_colours", low_colours_);
      archive.sync("high_colours", high_colours_);
      archive.sync("ev_byte", evaluation_.byte);
      archive.sync("ev_filled", evaluation_.filled);
      archive.sync("ev_left", evaluation_.left);
      archive.sync("ev_over", evaluation_.over);
      archive.sync("ev_first", evaluation_.first);
      archive.sync("sprites", sprites_);
      archive.sync("first_there", first_there_);
      archive.sync("sprite_low", sprite_low_);
      archive.sync_array("picture", std::span(picture_));
    });
    if (archive.is_reading()) {
      line_ = std::clamp(line_, 0, kind_.lines - 1);
      dot_ = std::clamp(dot_, 0, kLineDots - 1);
      evaluation_.filled = std::min<std::uint8_t>(evaluation_.filled, kSecondOam);
      sprites_ = std::min<std::uint8_t>(sprites_, kLineSprites);
    }
  }

private:
  static constexpr std::uint8_t kSecondOam = 32;
  static constexpr std::uint8_t kLineSprites = 8;
  static constexpr std::uint8_t kNoSprite = 0xFF;
  static constexpr std::uint16_t kPaletteStart = 0x3F00;
  // The control register.
  static constexpr std::uint8_t kDown = 0x04;
  static constexpr std::uint8_t kSpriteTable = 0x08;
  static constexpr std::uint8_t kBackTable = 0x10;
  static constexpr std::uint8_t kTallSprites = 0x20;
  static constexpr std::uint8_t kNmiOn = 0x80;
  // The mask register.
  static constexpr std::uint8_t kGrey = 0x01;
  static constexpr std::uint8_t kBackAtLeft = 0x02;
  static constexpr std::uint8_t kSpritesAtLeft = 0x04;
  static constexpr std::uint8_t kBack = 0x08;
  static constexpr std::uint8_t kSprites = 0x10;
  // The status.
  static constexpr std::uint8_t kOverflow = 0x20;
  static constexpr std::uint8_t kHit = 0x40;
  static constexpr std::uint8_t kBlank = 0x80;
  // A dot of a line's sprites: bits 0 and 1 of the colour, 2 and 3 the palette.
  static constexpr std::uint8_t kBehind = 0x20;
  static constexpr std::uint8_t kFirstSprite = 0x40;

  // What a console had at power on, as blargg read it out.
  static constexpr std::array<std::uint8_t, 32> kFirstPalette = {
      0x09, 0x01, 0x00, 0x01, 0x00, 0x02, 0x02, 0x0D, 0x08, 0x10, 0x08, 0x24, 0x00, 0x00, 0x04, 0x2C,
      0x09, 0x01, 0x34, 0x03, 0x00, 0x04, 0x00, 0x14, 0x08, 0x3A, 0x00, 0x02, 0x00, 0x20, 0x2C, 0x08};

  // ---- the lines ----
  [[nodiscard]] bool fetching() const { return drawing_ && (line_ < kHeight || line_ == kind_.lines - 1); }

  void drawn_line_dot() {
    if (dot_ <= kWidth) {
      put_dot();
    }
    if (!drawing_) {
      if (dot_ == kWidth + 1) {
        next_line_.fill(0);
      }
      return;
    }
    if (dot_ <= 64) {
      second_oam_[static_cast<std::size_t>(dot_ - 1) / 2] = kNoSprite;
      if (dot_ == 64) {
        evaluation_ = {};
      }
    } else if (dot_ <= kWidth) {
      evaluate();
    }
    fetch();
  }
  void line_before_dot() {
    if (dot_ == 1) {
      status_ = 0;
    }
    if (!drawing_) {
      return;
    }
    fetch();
    if (dot_ >= 280 && dot_ <= 304) {
      constexpr std::uint16_t kVertical = 0x7BE0;
      v_ = static_cast<std::uint16_t>((v_ & ~kVertical) | (t_ & kVertical));
    }
    if (dot_ == kLineDots - 2 && odd_ && kind_.skips_a_dot) {
      ++dot_;
    }
  }

  void after_dot() {
    if (address_wait_ != 0 && --address_wait_ == 0) {
      v_ = t_;
      if (!fetching()) {
        bus_.ppu_address(v_ & 0x3FFF);
      }
    }
    drawing_ = (mask_ & (kBack | kSprites)) != 0; // from the dot after on
  }

  // ---- the fetches: two dots each, the address on the first ----
  void put_address(unsigned address) {
    fetch_address_ = static_cast<std::uint16_t>(address & 0x3FFF);
    bus_.ppu_address(fetch_address_);
  }
  [[nodiscard]] std::uint8_t take() { return bus_.ppu_read(fetch_address_); }

  void fetch() {
    if (dot_ <= kWidth || (dot_ > 320 && dot_ <= 336)) {
      shift();
      fetch_background();
      if (dot_ == kWidth) {
        next_row();
      }
    } else if (dot_ <= 320) {
      if (dot_ == kWidth + 1) {
        constexpr std::uint16_t kHorizontal = 0x041F;
        v_ = static_cast<std::uint16_t>((v_ & ~kHorizontal) | (t_ & kHorizontal));
        sprites_ = static_cast<std::uint8_t>(evaluation_.filled / 4);
        first_there_ = evaluation_.first;
        if (line_ == kind_.lines - 1) { // nothing was looked for
          sprites_ = 0;
          first_there_ = false;
        }
        next_line_.fill(0);
      }
      oam_address_ = 0;
      fetch_sprite();
    } else if ((dot_ & 1) != 0) { // two of the next line's names, for nothing
      put_address(0x2000U | (v_ & 0x0FFFU));
    } else {
      name_ = take();
    }
  }

  void fetch_background() {
    switch (dot_ & 7) {
    case 1:
      put_address(0x2000U | (v_ & 0x0FFFU));
      break;
    case 2:
      name_ = take();
      break;
    case 3:
      put_address(0x23C0U | (v_ & 0x0C00U) | (v_ >> 4 & 0x38U) | (v_ >> 2 & 0x07U));
      break;
    case 4:
      attribute_ = static_cast<std::uint8_t>(take() >> ((v_ >> 4 & 4) | (v_ & 2)) & 3);
      break;
    case 5:
      put_address(back_tile());
      break;
    case 6:
      low_ = take();
      break;
    case 7:
      put_address(back_tile() | 8U);
      break;
    default:
      high_ = take();
      low_bits_ = static_cast<std::uint16_t>(low_bits_ | low_);
      high_bits_ = static_cast<std::uint16_t>(high_bits_ | high_);
      low_colours_ = static_cast<std::uint16_t>(low_colours_ | ((attribute_ & 1) != 0 ? 0xFF : 0));
      high_colours_ = static_cast<std::uint16_t>(high_colours_ | ((attribute_ & 2) != 0 ? 0xFF : 0));
      next_column();
      break;
    }
  }
  [[nodiscard]] unsigned back_tile() const {
    return ((control_ & kBackTable) != 0 ? 0x1000U : 0U) | static_cast<unsigned>(name_) << 4 | (v_ >> 12 & 7U);
  }
  void shift() {
    low_bits_ = static_cast<std::uint16_t>(low_bits_ << 1);
    high_bits_ = static_cast<std::uint16_t>(high_bits_ << 1);
    low_colours_ = static_cast<std::uint16_t>(low_colours_ << 1);
    high_colours_ = static_cast<std::uint16_t>(high_colours_ << 1);
  }

  // Fifteen bits: three of the row in a tile, two of the page, five down, five across.
  void next_column() { v_ = static_cast<std::uint16_t>((v_ & 0x1F) == 0x1F ? (v_ & ~0x1F) ^ 0x0400 : v_ + 1); }
  void next_row() {
    if ((v_ & 0x7000) != 0x7000) {
      v_ = static_cast<std::uint16_t>(v_ + 0x1000);
      return;
    }
    unsigned down = v_ >> 5 & 31U;
    unsigned page = v_ & 0x0C00U;
    if (down == 29) {
      down = 0;
      page ^= 0x0800U;
    } else {
      down = (down + 1) & 31U;
    }
    v_ = static_cast<std::uint16_t>((v_ & 0x001FU) | page | down << 5);
  }

  // ---- the sprites of the next line ----
  struct Evaluation {
    std::uint8_t byte = 0;   // read on the odd dots
    std::uint8_t filled = 0; // of the second OAM
    std::uint8_t left = 0;   // of the sprite that is being copied
    bool over = false;       // all 64 have been looked at
    bool first = false;      // the first one looked at is on the line
  };

  [[nodiscard]] bool on_line(std::uint8_t top) const {
    const int row = line_ - top;
    return row >= 0 && row < (tall_sprites() ? 16 : 8);
  }
  void evaluate() {
    Evaluation& now = evaluation_;
    if ((dot_ & 1) != 0) {
      now.byte = oam_[oam_address_];
      return;
    }
    const auto next_sprite = [&](unsigned wrong) {
      const unsigned next = (oam_address_ & 0xFCU) + 4U;
      now.over = now.over || next > 0xFF;
      oam_address_ = static_cast<std::uint8_t>((next & 0xFCU) | wrong);
    };
    if (now.over) {
      next_sprite(0);
      return;
    }
    if (now.filled < kSecondOam) {
      second_oam_[now.filled] = now.byte;
      if (now.left == 0) {
        if (!on_line(now.byte)) {
          next_sprite(0);
          return;
        }
        now.first = now.first || dot_ == 66;
        now.left = 4;
      }
      ++now.filled;
      --now.left;
      if (now.left == 0) {
        next_sprite(0);
      } else {
        ++oam_address_;
      }
      return;
    }
    // The line is full. From here on the chip looks at the wrong bytes
    const unsigned wrong = (oam_address_ + 1U) & 3U;
    if (now.left != 0) {
      ++oam_address_;
      if (--now.left == 0) {
        now.over = true;
      }
    } else if (on_line(now.byte)) {
      status_ |= kOverflow;
      now.left = 3;
      ++oam_address_;
    } else {
      next_sprite(wrong);
    }
  }

  void fetch_sprite() {
    const auto place = static_cast<std::size_t>(dot_ - kWidth - 1) / 8 * 4;
    switch (dot_ & 7) {
    case 1:
    case 3:
      put_address(0x2000U | (v_ & 0x0FFFU));
      break;
    case 5:
      put_address(sprite_tile(place));
      break;
    case 6:
      sprite_low_ = take();
      break;
    case 7:
      put_address(sprite_tile(place) | 8U);
      break;
    case 0:
      keep_sprite(place, sprite_low_, take());
      break;
    default:
      static_cast<void>(take());
      break;
    }
  }
  [[nodiscard]] unsigned sprite_tile(std::size_t place) const {
    const unsigned tile = second_oam_[place + 1];
    unsigned row = static_cast<unsigned>(line_ - second_oam_[place]) & 15U;
    if ((second_oam_[place + 2] & 0x80) != 0) {
      row ^= 15U;
    }
    if (tall_sprites()) {
      return (tile & 1U) << 12 | (tile & 0xFEU) << 4 | (row & 8U) << 1 | (row & 7U);
    }
    return ((control_ & kSpriteTable) != 0 ? 0x1000U : 0U) | tile << 4 | (row & 7U);
  }
  void keep_sprite(std::size_t place, std::uint8_t low, std::uint8_t high) {
    if (place / 4 >= sprites_) {
      return;
    }
    constexpr unsigned kTurned = 0x40;
    const unsigned look = second_oam_[place + 2];
    const std::size_t left = second_oam_[place + 3];
    const auto marks = static_cast<std::uint8_t>((look & 3U) << 2 | (look & kBehind) |
                                                 (place == 0 && first_there_ ? kFirstSprite : 0U));
    for (std::size_t x = 0; x < 8 && left + x < next_line_.size(); ++x) {
      const std::size_t bit = (look & kTurned) != 0 ? x : 7 - x;
      const unsigned colour = (low >> bit & 1U) | (high >> bit & 1U) << 1;
      std::uint8_t& there = next_line_[left + x];
      if (colour != 0 && there == 0) { // the first sprite is in front of the others
        there = static_cast<std::uint8_t>(marks | colour);
      }
    }
  }

  // ---- a dot of the picture ----
  void put_dot() {
    const int x = dot_ - 1;
    unsigned place = 0;
    if (drawing_) {
      unsigned back = 0;
      if ((mask_ & kBack) != 0 && (x >= 8 || (mask_ & kBackAtLeft) != 0)) {
        const unsigned bit = 15U - fine_x_;
        back = (low_bits_ >> bit & 1U) | (high_bits_ >> bit & 1U) << 1;
        if (back != 0) {
          back |= (low_colours_ >> bit & 1U) << 2 | (high_colours_ >> bit & 1U) << 3;
        }
      }
      place = back;
      const unsigned sprite = this_line_[static_cast<std::size_t>(x)];
      if (sprite != 0 && (mask_ & kSprites) != 0 && (x >= 8 || (mask_ & kSpritesAtLeft) != 0)) {
        if (back != 0 && (sprite & kFirstSprite) != 0 && x != kWidth - 1) {
          status_ |= kHit;
        }
        if (back == 0 || (sprite & kBehind) == 0) {
          place = 0x10U | (sprite & 15U);
        }
      }
    } else if ((v_ & 0x3FFF) >= kPaletteStart) {
      place = palette_place(v_); // where the program left the address shows
    }
    unsigned colour = palette_[place] & ((mask_ & kGrey) != 0 ? 0x30U : 0x3FU);
    unsigned emphasis = mask_ >> 5;
    if (kind_.swapped) {
      emphasis = (emphasis & 4U) | (emphasis & 1U) << 1 | (emphasis >> 1 & 1U);
    }
    if (kind_.dark_edges && (line_ == 0 || x < 2 || x >= kWidth - 2)) {
      constexpr unsigned kBlack = 0x0E;
      colour = kBlack;
      emphasis = 0;
    }
    picture_[static_cast<std::size_t>(line_) * kWidth + static_cast<std::size_t>(x)] =
        static_cast<std::uint16_t>(emphasis << 6 | colour);
  }

  // ---- the registers' work ----
  [[nodiscard]] static std::size_t palette_place(unsigned address) { // the sprites' transparent colours are the others'
    return (address & 0x13) == 0x10 ? address & 0x0F : address & 0x1F;
  }

  // The bus to the processor keeps what was on it for about half a second.
  static constexpr std::uint32_t kLatchPictures = 36;
  void drive_latch(std::uint8_t value, unsigned bits) {
    fade_latch();
    latch_ = static_cast<std::uint8_t>((latch_ & ~bits) | (value & bits));
    for (std::size_t bit = 0; bit < latch_age_.size(); ++bit) {
      if ((bits >> bit & 1U) != 0) {
        latch_age_[bit] = pictures_;
      }
    }
  }
  void fade_latch() {
    for (std::size_t bit = 0; bit < latch_age_.size(); ++bit) {
      if (pictures_ - latch_age_[bit] > kLatchPictures) {
        latch_ = static_cast<std::uint8_t>(latch_ & ~(1U << bit));
      }
    }
  }
  [[nodiscard]] std::uint8_t latch() {
    fade_latch();
    return latch_;
  }

  [[nodiscard]] std::uint8_t read_oam() const {
    if (!fetching() || line_ >= kHeight) {
      return oam_[oam_address_];
    }
    if (dot_ <= 64) {
      return kNoSprite;
    }
    if (dot_ <= kWidth) {
      return evaluation_.byte;
    }
    if (dot_ <= 320) {
      const int step = std::min((dot_ - kWidth - 1) % 8, 3);
      return second_oam_[static_cast<std::size_t>((dot_ - kWidth - 1) / 8 * 4 + step)];
    }
    return second_oam_[0];
  }

  void read_memory() {
    const auto address = static_cast<std::uint16_t>(v_ & 0x3FFF);
    if (address >= kPaletteStart) {
      const unsigned grey = (mask_ & kGrey) != 0 ? 0x30U : 0x3FU;
      drive_latch(static_cast<std::uint8_t>(palette_[palette_place(address)] & grey), 0x3F);
      buffer_ = bus_.ppu_read(static_cast<std::uint16_t>(address & 0x2FFF)); // the names behind the colours
    } else {
      drive_latch(buffer_, 0xFF);
      buffer_ = bus_.ppu_read(address);
    }
    step_address();
  }
  void write_memory(std::uint8_t value) {
    const auto address = static_cast<std::uint16_t>(v_ & 0x3FFF);
    if (address >= kPaletteStart) {
      palette_[palette_place(address)] = value & 0x3F;
    } else {
      bus_.ppu_write(address, value);
    }
    step_address();
  }
  void step_address() {
    if (fetching()) { // both of the picture's own counters move
      next_column();
      next_row();
      return;
    }
    v_ = static_cast<std::uint16_t>((v_ + ((control_ & kDown) != 0 ? 32 : 1)) & 0x7FFF);
    bus_.ppu_address(v_ & 0x3FFF);
  }

  Bus& bus_;
  const PpuKind kind_;
  std::array<std::uint8_t, 256> oam_{};
  std::array<std::uint8_t, kSecondOam> second_oam_{};
  std::array<std::uint8_t, 32> palette_{};
  std::array<std::uint8_t, kWidth> this_line_{}; // the sprites' dots
  std::array<std::uint8_t, kWidth> next_line_{};
  Picture picture_{};

  std::int32_t line_ = 0;
  std::int32_t dot_ = 0;
  bool odd_ = false;
  std::uint8_t control_ = 0;
  std::uint8_t mask_ = 0;
  std::uint8_t status_ = 0;
  bool drawing_ = false; // the background or the sprites are on
  bool blank_missed_ = false;

  std::uint16_t v_ = 0; // the address, and where the picture is being fetched
  std::uint16_t t_ = 0; // what it begins with
  std::uint8_t fine_x_ = 0;
  bool second_ = false; // the next write to 5 or 6 is a pair's second
  std::uint8_t address_wait_ = 0;
  std::uint8_t buffer_ = 0;
  std::uint8_t latch_ = 0;
  std::array<std::uint32_t, 8> latch_age_{}; // the picture in which each bit was driven last
  std::uint32_t pictures_ = 0;
  std::uint8_t oam_address_ = 0;

  std::uint16_t fetch_address_ = 0;
  std::uint8_t name_ = 0;
  std::uint8_t attribute_ = 0;
  std::uint8_t low_ = 0;
  std::uint8_t high_ = 0;
  std::uint16_t low_bits_ = 0;
  std::uint16_t high_bits_ = 0;
  std::uint16_t low_colours_ = 0;
  std::uint16_t high_colours_ = 0;

  Evaluation evaluation_;
  std::uint8_t sprites_ = 0; // on the next line
  bool first_there_ = false;
  std::uint8_t sprite_low_ = 0;
};

} // namespace vitrine::devices
