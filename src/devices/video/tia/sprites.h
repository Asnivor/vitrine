// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 1995-2026 Bradford W. Mott, Stephen Anthony and the Stella Team (GPL-2.0-or-later)
// Derived from: Stella @ c0541eba79 src/emucore/tia/{Player,Missile,Ball,Playfield}.{cxx,hxx}, DrawCounterDecodes.cxx
// Modifications: Copyright (C) 2026 Vitrine contributors: made plain state machines of a clock at a time (no cache of
// unchanged lines, no debug colours), their common parts taken out.

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace vitrine::devices::tia {

constexpr int kLineDots = 160;

// The chip has no positions: each object has a counter of 160 dots, which starts its drawing as it passes certain
// values. RESxx puts the counter back, and HMOVE gives it extra clocks.
constexpr int kDrawAt = 156;       // the main copy, whatever NUSIZ says
constexpr int kResetInFrame = 157; // where RESxx puts the counter

// Which copy of a player or a missile starts at each count (1 the main one, 0 none), by NUSIZ's low bits.
constexpr std::array<std::array<std::uint8_t, kLineDots>, 8> make_copies() {
  std::array<std::array<std::uint8_t, kLineDots>, 8> copies{};
  for (auto& row : copies) {
    row[kDrawAt] = 1;
  }
  constexpr std::size_t kClose = 12;
  constexpr std::size_t kMedium = 28;
  constexpr std::size_t kWide = 60;
  copies[1][kClose] = 2;
  copies[2][kMedium] = 2;
  copies[3][kClose] = 2;
  copies[3][kMedium] = 3;
  copies[4][kWide] = 2;
  copies[6][kMedium] = 2;
  copies[6][kWide] = 3;
  return copies;
}
inline constexpr auto kCopies = make_copies();

// What the five moving objects share: the counter, the extra clocks of HMOVE, and how some makes of the chip differ.
class Sprite {
public:
  [[nodiscard]] bool on() const { return on_; }
  [[nodiscard]] bool moving() const { return moving_; }
  void start_moving() { moving_ = true; }
  void set_motion(std::uint8_t value) { motion_ = (value >> 4) ^ 8; }

  // A motion clock outside the blanking cancels the ordinary one that follows, in place of vanishing in it.
  void set_inverted_phase(bool on) { inverted_phase_ = on; }
  // The first motion clock is lost if it falls on the line's first dot.
  void set_short_late_hmove(bool on) { short_late_hmove_ = on; }
  // RESxx just after HMOVE lands a dot further right.
  void set_late_reset(bool on) { late_reset_ = on; }

protected:
  void reset_motion() {
    counter_ = 0;
    motion_ = 0;
    moving_ = false;
    slipped_ = false;
    on_ = false;
  }

  template <class Tick>
  void move(int clock, int dot, bool blank, Tick tick) {
    if (!moving_) {
      return;
    }
    if (clock == motion_) {
      moving_ = false;
    } else if (!short_late_hmove_ || dot != 0) {
      if (blank) {
        tick();
      }
      slipped_ = !blank;
    }
  }

  [[nodiscard]] bool clock_lost() {
    const bool lost = inverted_phase_ && slipped_;
    slipped_ = slipped_ && !lost;
    return lost;
  }

  void set_counter(int counter, bool late) {
    counter_ = late_reset_ && late ? (counter + kLineDots - 1) % kLineDots : counter;
  }
  void count() { counter_ = counter_ + 1 < kLineDots ? counter_ + 1 : 0; }

  void sync_motion(emu::StateArchive& archive) {
    archive.sync("counter", counter_);
    archive.sync("motion", motion_);
    archive.sync("moving", moving_);
    archive.sync("slipped", slipped_);
    archive.sync("on", on_);
    counter_ = std::clamp(counter_, 0, kLineDots - 1);
  }

  int counter_ = 0;
  int motion_ = 0;
  bool moving_ = false;
  bool slipped_ = false;
  bool on_ = false; // its dot is lit

private:
  bool inverted_phase_ = false;
  bool short_late_hmove_ = false;
  bool late_reset_ = false;
};

class Player : public Sprite {
public:
  void reset() {
    reset_motion();
    drawing_ = false;
    step_ = 0;
    bit_ = 0;
    copy_ = 1;
    copies_ = 0;
    pattern_new_ = 0;
    pattern_old_ = 0;
    reflected_ = false;
    delayed_ = false;
    width_next_ = 1;
    width_change_ = -1;
    set_width(1);
    update_pattern();
  }

  void set_graphics(std::uint8_t pattern) {
    pattern_new_ = pattern;
    update_pattern();
  }
  // What the other player's GRPx does to this one.
  void shuffle() {
    pattern_old_ = pattern_new_;
    update_pattern();
  }
  void set_reflected(bool on) {
    reflected_ = on;
    update_pattern();
  }
  void set_delayed(bool on) {
    delayed_ = on;
    update_pattern();
  }

  void set_size(std::uint8_t value, bool blank) {
    const std::size_t before = copies_;
    copies_ = value & 7u;
    width_next_ = copies_ == 5 ? 2 : copies_ == 7 ? 4 : 1;

    // The new decode may see the count just passed as a start, or the start just made as none
    const std::uint8_t start = kCopies[copies_][static_cast<std::size_t>((counter_ + kLineDots - 1) % kLineDots)];
    if (!drawing_ && start != 0) {
      begin(start);
    }
    const int since = step_ - kLead;
    if (!same_starts(before, copies_) && drawing_ && since < 2 &&
        kCopies[copies_][static_cast<std::size_t>((counter_ - since + 2 * kLineDots - 1) % kLineDots)] == 0) {
      drawing_ = false;
    }

    if (width_next_ == width_) {
      return;
    }
    if (!drawing_) {
      set_width(width_next_);
      return;
    }
    if (width_ == 1) {
      if (since < (blank ? 4 : 3)) {
        set_width(width_next_);
      } else {
        width_change_ = blank && since >= 5 ? 0 : 1;
      }
    } else if (width_next_ == 1) {
      if (since < (blank ? 4 : 3)) {
        set_width(width_next_);
      } else if (since < (blank ? 6 : 5)) {
        set_width(width_next_);
        --step_;
      } else {
        width_change_ = blank ? 0 : 1;
      }
    } else if (step_ < 1 || (blank && step_ % width_ == 1)) {
      set_width(width_next_);
    } else {
      width_change_ = width_ - (step_ - 1) % width_;
    }
  }

  void reset_position(int counter, bool late) {
    set_counter(counter, late);
    if (drawing_ && step_ - kLead < 4) {
      step_ = kLead + (counter_ - kResetInFrame);
    }
  }

  void move_clock(int clock, int dot, bool blank) {
    move(clock, dot, blank, [this] { tick(); });
  }
  // The latch behind the picture goes on by the dot clock while the line is blanked.
  void tick_blanked() {
    if (!clock_lost()) {
      latch();
    }
  }
  void tick() {
    if (clock_lost()) {
      return;
    }
    latch();
    if (const std::uint8_t start = kCopies[copies_][static_cast<std::size_t>(counter_)]; start != 0) {
      begin(start);
    } else if (drawing_) {
      advance();
    }
    count();
  }
  void latch() { on_ = drawing_ && step_ >= first_step_ && ((pattern_ >> bit_) & 1) != 0; }

  // A missile locked to this player takes its place as the main copy's middle is drawn.
  [[nodiscard]] bool main_copy_middle() const { return drawing_ && bit_ == 4 && copy_ == 1; }
  [[nodiscard]] int middle_count() const {
    const int back = width_ == 1 ? 5 : width_ == 2 ? 8 : 12;
    return (counter_ + kLineDots - back) % kLineDots;
  }

  void sync_state(emu::StateArchive& archive, std::string_view name) {
    archive.section(name, 1, [&] {
      sync_motion(archive);
      archive.sync("drawing", drawing_);
      archive.sync("step", step_);
      archive.sync("bit", bit_);
      archive.sync("copy", copy_);
      archive.sync("copies", copies_);
      archive.sync("width", width_);
      archive.sync("width_next", width_next_);
      archive.sync("width_change", width_change_);
      archive.sync("pattern_new", pattern_new_);
      archive.sync("pattern_old", pattern_old_);
      archive.sync("reflected", reflected_);
      archive.sync("delayed", delayed_);
    });
    copies_ &= 7u;
    bit_ &= 7;
    width_ = width_ == 2 || width_ == 4 ? width_ : 1;
    first_step_ = width_ == 1 ? 0 : 1;
    pattern_ = pattern();
  }

private:
  static constexpr int kLead = -5; // the clocks from the decode to the first dot

  // The sizes of one copy (single, double and quadruple) begin at the same counts.
  static bool same_starts(std::size_t a, std::size_t b) {
    const auto single = [](std::size_t size) { return size == 5 || size == 7 ? std::size_t{0} : size; };
    return single(a) == single(b);
  }

  void begin(std::uint8_t copy) {
    drawing_ = true;
    bit_ = 0;
    step_ = kLead;
    copy_ = copy;
  }
  void advance() {
    ++step_;
    if (width_ == 1) {
      bit_ += step_ > 0 ? 1 : 0;
    } else {
      bit_ += step_ > 1 && (step_ - 1) % width_ == 0 ? 1 : 0;
    }
    if (step_ >= first_step_ && width_change_ >= 0 && width_change_-- == 0) {
      set_width(width_next_);
    }
    if (bit_ > 7) {
      drawing_ = false;
      bit_ = 0;
    }
  }
  void set_width(int width) {
    width_ = width;
    first_step_ = width == 1 ? 0 : 1;
  }

  // The dots in the order they are drawn, bit 0 first.
  [[nodiscard]] std::uint8_t pattern() const {
    const std::uint8_t shown = delayed_ ? pattern_old_ : pattern_new_;
    if (reflected_) {
      return shown;
    }
    unsigned turned = 0;
    for (unsigned bit = 0; bit < 8; ++bit) {
      turned |= ((shown >> bit) & 1u) << (7 - bit);
    }
    return static_cast<std::uint8_t>(turned);
  }
  void update_pattern() {
    pattern_ = pattern();
    if (drawing_ && step_ >= first_step_) {
      latch();
    }
  }

  bool drawing_ = false;
  int step_ = 0;
  int bit_ = 0;
  std::uint8_t copy_ = 1;
  std::uint32_t copies_ = 0;
  int width_ = 1;
  int width_next_ = 1;
  int width_change_ = -1; // the clocks until the new width holds
  int first_step_ = 0;
  std::uint8_t pattern_new_ = 0;
  std::uint8_t pattern_old_ = 0;
  std::uint8_t pattern_ = 0;
  bool reflected_ = false;
  bool delayed_ = false;
};

class Missile : public Sprite {
public:
  void reset() {
    reset_motion();
    drawing_ = false;
    lit_ = false;
    step_ = 0;
    copies_ = 0;
    width_ = 1;
    moving_width_ = 1;
    enable_ = false;
    locked_ = false;
  }

  void set_enabled(bool on) {
    enable_ = on;
    show();
  }
  void set_locked(bool on) {
    locked_ = on;
    show();
  }
  void set_size(std::uint8_t value) {
    copies_ = value & 7u;
    width_ = 1 << ((value >> 4) & 3);
    if (drawing_ && step_ >= width_) {
      drawing_ = false;
    }
  }

  void reset_position(int counter, bool blank, bool late) {
    set_counter(counter, late);
    if (!drawing_) {
      return;
    }
    const int moved = counter_ - kResetInFrame;
    if (step_ < 0) {
      step_ = kLead + moved;
    } else if (width_ == 8) {
      step_ = moved + (step_ >= 4 ? 4 : 0);
    } else if (width_ == 4) {
      step_ = moved;
    } else if (blank) {
      drawing_ = step_ > (width_ == 2 ? 1 : 0);
    } else if (width_ == 2 && step_ == 0) {
      ++step_;
    }
  }

  void move_clock(int clock, int dot, bool blank) {
    move(clock, dot, blank, [this, dot] { tick(dot, false); });
  }
  void tick_blanked() {
    if (!clock_lost()) {
      latch();
    }
  }
  // `picture`: the picture's own clock and not a motion one. The two together, when HMOVE runs into the picture, give
  // the missile another width (the "starfield" of Cosmic Ark).
  void tick(int dot, bool picture) {
    if (clock_lost()) {
      return;
    }
    const bool both = moving_ && picture;
    const int phase = (dot + 1) % 4;
    lit_ = drawing_ && (step_ >= 0 || (both && step_ == -1 && width_ < 4 && phase == 3));
    show();
    if (!locked_ && kCopies[copies_][static_cast<std::size_t>(counter_)] != 0) {
      drawing_ = true;
      step_ = kLead;
    } else if (drawing_) {
      if (step_ == -1) {
        moving_width_ = width_;
        if (both && phase == 3) {
          moving_width_ = width_ == 1 ? 2 : width_;
          step_ += width_ < 4 ? 1 : 0;
        } else if (both && phase == 2) {
          moving_width_ = 0;
        }
      }
      ++step_;
      drawing_ = step_ < (moving_ ? moving_width_ : width_);
    }
    count();
  }
  void follow(const Player& player) {
    if (locked_ && player.main_copy_middle()) {
      counter_ = player.middle_count();
    }
  }
  void latch() {
    lit_ = drawing_ && step_ >= 0;
    show();
  }

  void sync_state(emu::StateArchive& archive, std::string_view name) {
    archive.section(name, 1, [&] {
      sync_motion(archive);
      archive.sync("drawing", drawing_);
      archive.sync("lit", lit_);
      archive.sync("step", step_);
      archive.sync("copies", copies_);
      archive.sync("width", width_);
      archive.sync("moving_width", moving_width_);
      archive.sync("enable", enable_);
      archive.sync("locked", locked_);
    });
    copies_ &= 7u;
  }

private:
  static constexpr int kLead = -4;
  void show() { on_ = lit_ && enable_ && !locked_; }

  bool drawing_ = false;
  bool lit_ = false;
  int step_ = 0;
  std::uint32_t copies_ = 0;
  int width_ = 1;
  int moving_width_ = 1;
  bool enable_ = false;
  bool locked_ = false;
};

class Ball : public Sprite {
public:
  void reset() {
    reset_motion();
    drawing_ = false;
    lit_ = false;
    step_ = 0;
    width_ = 1;
    moving_width_ = 1;
    moved_at_ = 0;
    enable_new_ = false;
    enable_old_ = false;
    delayed_ = false;
  }

  void set_enabled(bool on) {
    enable_new_ = on;
    show();
  }
  void set_delayed(bool on) {
    delayed_ = on;
    show();
  }
  void shuffle() {
    enable_old_ = enable_new_;
    show();
  }
  void set_size(std::uint8_t value) { width_ = 1 << ((value >> 4) & 3); }

  void reset_position(int counter, bool late) {
    set_counter(counter, late);
    drawing_ = true;
    step_ = kLead + (counter_ - kResetInFrame);
  }

  void move_clock(int clock, int dot, bool blank) {
    moved_at_ = counter_;
    move(clock, dot, blank, [this] { tick(false); });
  }
  void tick_blanked() {
    if (!clock_lost()) {
      latch();
    }
  }
  void tick(bool picture) {
    if (clock_lost()) {
      return;
    }
    latch();
    const bool both = moving_ && picture;
    if (counter_ == kDrawAt) {
      drawing_ = true;
      step_ = kLead;
      const int phase = (counter_ + kLineDots - moved_at_) % 4;
      step_ += both && phase == 3 && width_ < 4 ? 1 : 0;
      moving_width_ = phase == 3 && width_ == 1 ? 2 : phase == 2 ? 0 : width_;
    } else if (drawing_) {
      ++step_;
      drawing_ = step_ < (both ? moving_width_ : width_);
    }
    count();
  }
  void latch() {
    lit_ = drawing_ && step_ >= 0;
    show();
  }

  void sync_state(emu::StateArchive& archive, std::string_view name) {
    archive.section(name, 1, [&] {
      sync_motion(archive);
      archive.sync("drawing", drawing_);
      archive.sync("lit", lit_);
      archive.sync("step", step_);
      archive.sync("width", width_);
      archive.sync("moving_width", moving_width_);
      archive.sync("moved_at", moved_at_);
      archive.sync("enable_new", enable_new_);
      archive.sync("enable_old", enable_old_);
      archive.sync("delayed", delayed_);
    });
  }

private:
  static constexpr int kLead = -4;
  void show() { on_ = lit_ && (delayed_ ? enable_old_ : enable_new_); }

  bool drawing_ = false;
  bool lit_ = false;
  int step_ = 0;
  int width_ = 1;
  int moving_width_ = 1;
  int moved_at_ = 0;
  bool enable_new_ = false;
  bool enable_old_ = false;
  bool delayed_ = false;
};

// Twenty dots, four of the picture's wide, for each half of the line.
class Playfield {
public:
  void reset() { *this = Playfield{}; }

  [[nodiscard]] bool on() const { return on_; }
  // `part`: PF0, PF1 or PF2.
  void set(int part, std::uint8_t value) {
    if (part == 0) {
      pattern_ = (pattern_ & 0xFFFF0u) | (value >> 4);
    } else if (part == 1) {
      unsigned turned = 0;
      for (unsigned bit = 0; bit < 8; ++bit) {
        turned |= ((value >> bit) & 1u) << (7 - bit);
      }
      pattern_ = (pattern_ & 0xFF00Fu) | (turned << 4);
    } else {
      pattern_ = (pattern_ & 0x00FFFu) | (std::uint32_t{value} << 12);
    }
  }
  void set_reflected(bool on) { reflect_ = on; }

  void tick(int x) {
    constexpr int kHalf = kLineDots / 2;
    if (x == 0 || x == kHalf - 1) {
      reflected_ = reflect_; // which the chip looks at only there
    }
    if (x % 4 != 0) {
      return;
    }
    const int column = x / 4;
    const int bit = x < kHalf ? column : reflected_ ? 39 - column : column - 20;
    on_ = bit >= 0 && bit < 20 && ((pattern_ >> bit) & 1u) != 0; // RSYNC can put x past the line's end
  }
  void next_line() { on_ = false; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("playfield", 1, [&] {
      archive.sync("pattern", pattern_);
      archive.sync("reflect", reflect_);
      archive.sync("reflected", reflected_);
      archive.sync("on", on_);
    });
  }

private:
  std::uint32_t pattern_ = 0;
  bool reflect_ = false;
  bool reflected_ = false;
  bool on_ = false;
};

} // namespace vitrine::devices::tia
